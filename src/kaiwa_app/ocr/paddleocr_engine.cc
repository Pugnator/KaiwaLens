#include <cstdint>
#include <algorithm>
/// @file paddleocr_engine.cc
/// @brief PaddleOCR ONNX Runtime engine implementation.

#ifdef KAIWA_HAS_PADDLEOCR

#include "paddleocr_engine.hh"
#include "preprocess.hh"
#include "postprocess.hh"
#include "path_utils.hh"
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <condition_variable>
#include <exception>
#include <optional>
#include <filesystem>
#include <initializer_list>
#include <numeric>
#include <string_view>
#include "ocr/ocr_log.hh"
#include "metrics/profiler.hh"

namespace Kaiwa::OCR
{

namespace fs = std::filesystem;

namespace
{

// The names each accelerator goes by in Ort::GetAvailableProviders().
const std::initializer_list<std::string_view> kDirectmlNames = {"DmlExecutionProvider", "DirectMLExecutionProvider",
                                                                "DML"};
const std::initializer_list<std::string_view> kCoremlNames = {"CoreMLExecutionProvider", "CoreML"};
const std::initializer_list<std::string_view> kOpenvinoNames = {"OpenVINOExecutionProvider", "OpenVINO"};

// In auto mode a capture goes to the GPU only when it holds enough work to
// repay the cost of a Run there, tens of milliseconds on DirectML. The sizes
// are the detector's input in pixels and the recognition lines' total width
// at the model's height, measured with kaiwa_bench on DirectML
// (docs/BUILDING.md); CoreML and OpenVINO use them unmeasured.
constexpr int64_t kAutoMinDetPixels = 250000;
constexpr int64_t kAutoMinRecColumns = 1500;
// Lines recognised per Run on the GPU, one fixed cost for the batch. The CPU
// runs one line at a time: padding a line to its batch's width costs it real
// work there.
constexpr std::size_t kGpuRecBatch = 6;

bool runtimeHas(const std::vector<std::string> &available, std::initializer_list<std::string_view> names)
{
    return std::any_of(available.begin(), available.end(), [&](const std::string &name)
                       { return std::find(names.begin(), names.end(), name) != names.end(); });
}

} // namespace

std::string PaddleOCREngine::gpuProvider() const
{
    const auto available = Ort::GetAvailableProviders();
#if defined(_WIN32)
    return runtimeHas(available, kDirectmlNames) ? "directml" : "";
#elif defined(__APPLE__)
    return runtimeHas(available, kCoremlNames) ? "coreml" : "";
#else
    return runtimeHas(available, kOpenvinoNames) ? "openvino" : "";
#endif
}

PaddleOCREngine::PaddleOCREngine(const PaddleOCRConfig &config) : config_(config)
{
    det_thresh_.store(config.det_thresh, std::memory_order_relaxed);
    rec_thresh_.store(config.rec_thresh, std::memory_order_relaxed);
    // PP-OCR's detector is unstable on a few subtitle aspect ratios below
    // 480px (the model can emit malformed polygons). All callers use this floor.
    max_side_.store((std::max)(480, config.max_side), std::memory_order_relaxed);
}

PaddleOCREngine::~PaddleOCREngine()
{
    joinStragglers();
}

void PaddleOCREngine::joinStragglers()
{
    std::vector<Straggler> waiting;
    {
        std::lock_guard<std::mutex> lock(straggler_mutex_);
        waiting.swap(stragglers_);
    }
    for (auto &straggler : waiting)
    {
        if (straggler.thread.joinable())
        {
            straggler.thread.join();
        }
    }
}

GpuRacePolicy::Choice PaddleOCREngine::autoRoute(GpuRacePolicy::Stage stage, int64_t work) const
{
    if (gpu_in_flight_.load(std::memory_order_acquire) > 0)
    {
        return GpuRacePolicy::Choice::Cpu;
    }
    const auto now =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count();
    return routing_.choice(stage, work, now);
}

template <typename T>
std::pair<T, bool> PaddleOCREngine::race(GpuRacePolicy::Stage stage, int64_t work,
                                         std::function<T(Ort::RunOptions &)> cpu,
                                         std::function<T(Ort::RunOptions &)> gpu)
{
    struct State
    {
        std::mutex mutex;
        std::condition_variable changed;
        std::optional<T> value[2];
        std::exception_ptr error[2];
        bool done[2] = {false, false};
        int winner = -1;
    };
    auto state = std::make_shared<State>();
    std::array<std::shared_ptr<std::atomic<bool>>, 2> finished = {std::make_shared<std::atomic<bool>>(false),
                                                                  std::make_shared<std::atomic<bool>>(false)};
    gpu_in_flight_.fetch_add(1, std::memory_order_acq_rel);
    const std::array<std::shared_ptr<Ort::RunOptions>, 2> options = {std::make_shared<Ort::RunOptions>(),
                                                                     std::make_shared<Ort::RunOptions>()};
    const auto start = [&](int which, std::function<T(Ort::RunOptions &)> work)
    {
        auto flag = finished[static_cast<std::size_t>(which)];
        auto runOptions = options[static_cast<std::size_t>(which)];
        return std::thread(
            [this, state, flag, which, runOptions, work = std::move(work)]()
            {
                std::optional<T> value;
                std::exception_ptr error;
                try
                {
                    value = work(*runOptions);
                }
                catch (...)
                {
                    error = std::current_exception();
                }
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    if (value && state->winner < 0)
                    {
                        state->winner = which;
                        state->value[which] = std::move(value);
                    }
                    state->error[which] = error;
                    state->done[which] = true;
                }
                if (which == 1)
                {
                    gpu_in_flight_.fetch_sub(1, std::memory_order_acq_rel);
                }
                state->changed.notify_all();
                flag->store(true, std::memory_order_release);
            });
    };
    // Both devices start immediately. The old 300 ms GPU head start could
    // select a 250 ms GPU over an 80 ms CPU without ever measuring the CPU.
    std::array<std::thread, 2> threads;
    threads[0] = start(0, std::move(cpu));
    threads[1] = start(1, std::move(gpu));

    int winner = -1;
    std::exception_ptr failure;
    {
        std::unique_lock<std::mutex> lock(state->mutex);
        state->changed.wait(lock, [&] { return state->winner >= 0 || (state->done[0] && state->done[1]); });
        winner = state->winner;
        if (winner < 0)
        {
            failure = state->error[0] ? state->error[0] : state->error[1];
        }
    }
    // The loser is told to stop, so it lets go of the device and the cores.
    if (winner >= 0)
    {
        options[static_cast<std::size_t>(1 - winner)]->SetTerminate();
    }
    // The winner is joined at once; a loser still running is left to finish,
    // and the next race waits for it (mayRaceGpu).
    for (int which = 0; which < 2; ++which)
    {
        auto &thread = threads[static_cast<std::size_t>(which)];
        if (!thread.joinable())
        {
            continue;
        }
        if (which == winner || finished[static_cast<std::size_t>(which)]->load(std::memory_order_acquire))
        {
            thread.join();
        }
        else
        {
            std::lock_guard<std::mutex> lock(straggler_mutex_);
            stragglers_.push_back({std::move(thread), finished[static_cast<std::size_t>(which)]});
        }
    }
    {
        // Reap the losers that have finished since.
        std::vector<Straggler> done;
        {
            std::lock_guard<std::mutex> lock(straggler_mutex_);
            for (auto it = stragglers_.begin(); it != stragglers_.end();)
            {
                if (it->finished->load(std::memory_order_acquire))
                {
                    done.push_back(std::move(*it));
                    it = stragglers_.erase(it);
                }
                else
                {
                    ++it;
                }
            }
        }
        for (auto &straggler : done)
        {
            straggler.thread.join();
        }
    }
    if (winner < 0)
    {
        std::rethrow_exception(failure);
    }

    const auto now =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count();
    if (routing_.observe(stage, work, winner == 1, now))
    {
        LOG_INFO("PaddleOCR: stage {} at work {} uses {} after three probes\n", static_cast<int>(stage), work,
                 routing_.choice(stage, work, now) == GpuRacePolicy::Choice::Gpu ? "GPU" : "CPU");
    }
    std::lock_guard<std::mutex> lock(state->mutex);
    return {std::move(*state->value[winner]), winner == 1};
}

bool PaddleOCREngine::init()
{
    RECORD_CALL();
    return loadModels();
}

bool PaddleOCREngine::reinitialize(const PaddleOCRConfig &config)
{
    joinStragglers();
    config_ = config;
    routing_.reset();
    det_thresh_.store(config.det_thresh, std::memory_order_relaxed);
    rec_thresh_.store(config.rec_thresh, std::memory_order_relaxed);
    max_side_.store((std::max)(480, config.max_side), std::memory_order_relaxed);
    ready_ = false;
    init_attempted_ = false;
    det_session_.reset();
    rec_session_.reset();
    det_gpu_session_.reset();
    rec_gpu_session_.reset();
    dictionary_.clear();
    return loadModels();
}

bool PaddleOCREngine::loadModels()
{
    RECORD_CALL();
    if (init_attempted_)
    {
        return ready_;
    }
    init_attempted_ = true;

    auto t0 = std::chrono::high_resolution_clock::now();

    // Validate paths (UTF-8 → wide: the configured paths may contain
    // non-ASCII characters, e.g. under a user profile directory).
    const fs::path detPath = pathFromUtf8(config_.det_model_path);
    const fs::path recPath = pathFromUtf8(config_.rec_model_path);
    const fs::path dictPath = pathFromUtf8(config_.dict_path);

    // With an error_code: an unreadable folder is a missing model, not an
    // exception on the OCR worker's thread.
    std::error_code ec;
    models_missing_.store(false, std::memory_order_release);
    if (!fs::exists(detPath, ec))
    {
        LOG_ERROR("Detection model not found: {}\n", config_.det_model_path);
        models_missing_.store(true, std::memory_order_release);
        return false;
    }
    if (!fs::exists(recPath, ec))
    {
        LOG_ERROR("Recognition model not found: {}\n", config_.rec_model_path);
        models_missing_.store(true, std::memory_order_release);
        return false;
    }
    if (!fs::exists(dictPath, ec))
    {
        LOG_ERROR("Character dictionary not found: {}\n", config_.dict_path);
        models_missing_.store(true, std::memory_order_release);
        return false;
    }

    try
    {
        const auto configureOptions = [this](Ort::SessionOptions &options, bool directml, bool coreml, bool openvino)
        {
            options.SetIntraOpNumThreads(config_.cpu_threads);
            options.AddConfigEntry("session.intra_op.allow_spinning", config_.allow_spinning ? "1" : "0");
            options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_EXTENDED);
            if (directml)
            {
                // The GPU does the work; ORT keeps only shape arithmetic on
                // the CPU. A full pool of spinning threads here would take
                // the CPU from the CPU pair, which runs the small captures.
                options.SetIntraOpNumThreads(1);
                options.AddConfigEntry("session.intra_op.allow_spinning", "0");
                // DirectML supports neither memory patterns nor parallel
                // execution of a graph's nodes.
                options.DisableMemPattern();
                options.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
                // The generic API, not OrtSessionOptionsAppendExecutionProvider_DML:
                // importing that factory would keep the program from starting
                // beside a CPU-only onnxruntime.dll.
                options.AppendExecutionProvider("DML", {});
            }
            if (coreml)
            {
                // The generic API, for the archive (Apple Silicon) and the source
                // build (Intel) alike: 1.28's headers no longer declare the old
                // OrtSessionOptionsAppendExecutionProvider_CoreML. ORT keeps
                // unsupported graph nodes on its CPU provider.
                options.AppendExecutionProvider("CoreML", {});
            }
            if (openvino)
            {
                // AUTO picks the Intel GPU when the runtime sees one and keeps
                // the CPU as the second device; ORT keeps unsupported nodes on
                // its own CPU provider.
                options.AppendExecutionProvider("OpenVINO", {{"device_type", "AUTO:GPU,CPU"}});
            }
        };
        // Auto takes the platform's GPU provider when the runtime has one, and
        // the CPU alone when it has none; a provider named outright takes
        // every capture.
        const bool autoMode = config_.execution_provider == "auto";
        auto_mode_ = autoMode;
        const std::string requested = autoMode ? gpuProvider() : config_.execution_provider;
        const auto availableProviders = Ort::GetAvailableProviders();
        const bool useDirectml = requested == "directml" && runtimeHas(availableProviders, kDirectmlNames);
        const bool useCoreml = requested == "coreml" && runtimeHas(availableProviders, kCoremlNames);
        const bool useOpenvino = requested == "openvino" && runtimeHas(availableProviders, kOpenvinoNames);
        if (!autoMode && requested != "cpu" && !useDirectml && !useCoreml && !useOpenvino)
        {
            LOG_WARN("{} provider is not installed; using CPU\n", requested);
        }

        // The CPU pair always loads: with an accelerator, the captures too
        // small to repay its cost per Run still go to the CPU.
        Ort::SessionOptions det_opts;
        Ort::SessionOptions rec_opts;
        configureOptions(det_opts, false, false, false);
        configureOptions(rec_opts, false, false, false);
        det_session_ = std::make_unique<Ort::Session>(env_, detPath.c_str(), det_opts);
        rec_session_ = std::make_unique<Ort::Session>(env_, recPath.c_str(), rec_opts);
        active_provider_ = "CPU";
        serialize_gpu_.store(false, std::memory_order_release);
        if (useDirectml || useCoreml || useOpenvino)
        {
            const char *accelerator = useDirectml ? "DirectML" : (useCoreml ? "CoreML" : "OpenVINO");
            try
            {
                Ort::SessionOptions det_gpu_opts;
                Ort::SessionOptions rec_gpu_opts;
                configureOptions(det_gpu_opts, useDirectml, useCoreml, useOpenvino);
                configureOptions(rec_gpu_opts, useDirectml, useCoreml, useOpenvino);
                det_gpu_session_ = std::make_unique<Ort::Session>(env_, detPath.c_str(), det_gpu_opts);
                rec_gpu_session_ = std::make_unique<Ort::Session>(env_, recPath.c_str(), rec_gpu_opts);
                active_provider_ = autoMode ? std::string(accelerator) + " + CPU" : std::string(accelerator);
                serialize_gpu_.store(useDirectml, std::memory_order_release);
                gpu_min_det_pixels_ =
                    config_.gpu_min_det_pixels >= 0 ? config_.gpu_min_det_pixels : (autoMode ? kAutoMinDetPixels : 0);
                gpu_min_rec_columns_ = config_.gpu_min_rec_columns >= 0 ? config_.gpu_min_rec_columns
                                                                        : (autoMode ? kAutoMinRecColumns : 0);
            }
            catch (const Ort::Exception &providerError)
            {
                LOG_WARN("Requested execution provider unavailable ({}); falling back to CPU\n", providerError.what());
                det_gpu_session_.reset();
                rec_gpu_session_.reset();
                active_provider_ = std::string("CPU (") + accelerator + " fallback)";
            }
        }
        LOG_INFO("PaddleOCR execution provider: {}\n", active_provider_);

        // Load dictionary
        dictionary_ = loadDictionary(config_.dict_path);
        if (dictionary_.empty())
        {
            LOG_ERROR("Failed to load character dictionary\n");
            return false;
        }

        // ── Model contract validation (issue #282) ─────────────────────
        // A dictionary that doesn't line up with the recognition head
        // mis-maps every character with no error; fail loudly instead of
        // producing garbage.
        if (det_session_->GetInputCount() != 1 || det_session_->GetOutputCount() != 1 ||
            rec_session_->GetInputCount() != 1 || rec_session_->GetOutputCount() != 1)
        {
            LOG_ERROR("Unexpected model I/O layout (det {}in/{}out, rec {}in/{}out) — expected 1/1 each\n",
                      det_session_->GetInputCount(), det_session_->GetOutputCount(), rec_session_->GetInputCount(),
                      rec_session_->GetOutputCount());
            return false;
        }

        // Trust the model over the config for the rec input height: v2-era
        // models need 32, v3/v4 need 48, and the config has no key for it.
        const auto recInputShape =
            rec_session_->GetInputTypeInfo(0).GetTensorTypeAndShapeInfo().GetShape(); // [N,C,H,W]
        if (recInputShape.size() == 4 && recInputShape[2] > 0 && recInputShape[2] != config_.rec_height)
        {
            LOG_WARN("Recognition model expects input height {} (configured {}); using the model's value\n",
                     recInputShape[2], config_.rec_height);
            config_.rec_height = static_cast<int32_t>(recInputShape[2]);
        }

        const auto recOutputShape =
            rec_session_->GetOutputTypeInfo(0).GetTensorTypeAndShapeInfo().GetShape(); // [N,seq,classes]
        if (!recOutputShape.empty() && recOutputShape.back() > 0)
        {
            const auto numClasses = static_cast<std::size_t>(recOutputShape.back());
            if (numClasses == dictionary_.size() + 2)
            {
                // use_space_char export: the final class is the space
                // character, which the plain dictionary file does not
                // contain. Append it so CTC decode can emit it instead of
                // silently dropping that class.
                dictionary_.push_back(" ");
            }
            else if (numClasses != dictionary_.size() + 1)
            {
                LOG_ERROR("Recognition model outputs {} classes but the dictionary has {} entries "
                          "(expected dict+1 or dict+2). Wrong dictionary for this model — refusing "
                          "to run with mis-mapped characters\n",
                          numClasses, dictionary_.size());
                return false;
            }
        }

        auto t1 = std::chrono::high_resolution_clock::now();
        double load_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        LOG_INFO("PaddleOCR models loaded in {:.0f}ms (det: {}, rec: {}, dict: {} chars)\n", load_ms,
                 config_.det_model_path, config_.rec_model_path, dictionary_.size());

        ready_ = true;
    }
    catch (const Ort::Exception &e)
    {
        LOG_ERROR("ONNX Runtime error loading models: {}\n", e.what());
        ready_ = false;
    }
    catch (const std::exception &e)
    {
        LOG_ERROR("Error loading PaddleOCR models: {}\n", e.what());
        ready_ = false;
    }

    return ready_;
}

std::vector<Ort::Value> PaddleOCREngine::run(Ort::Session &session, bool gpu, Ort::Value &input,
                                             Ort::RunOptions &options, std::stop_token stop)
{
    RECORD_CALL();
    std::stop_callback cancelled(stop, [&options] { options.SetTerminate(); });
    Ort::AllocatorWithDefaultOptions allocator;
    auto input_name = session.GetInputNameAllocated(0, allocator);
    auto output_name = session.GetOutputNameAllocated(0, allocator);
    const char *in_names[] = {input_name.get()};
    const char *out_names[] = {output_name.get()};
    std::unique_lock<std::mutex> turn(run_mutex_, std::defer_lock);
    if (gpu && serialize_gpu_.load(std::memory_order_acquire))
    {
        turn.lock();
    }
    if (stop.stop_requested())
    {
        throw std::runtime_error("OCR cancelled");
    }
    return session.Run(options, in_names, &input, 1, out_names, 1);
}

std::vector<DetectedBox> PaddleOCREngine::detectAtScale(const Raster::ImageView &image, int32_t max_side,
                                                        float det_thresh, OCREngineResult &stats, std::stop_token stop)
{
    RECORD_CALL();
    if (stop.stop_requested())
    {
        return {};
    }
    auto det_pre = detPreprocess(image, max_side);
    if (det_pre.tensor.empty())
    {
        LOG_WARN("Detection preprocessing produced empty tensor\n");
        return {};
    }

    // Each pass is routed on its own size: a re-detection at a coarser scale
    // can go to the CPU when the first pass went to the GPU. Auto probes
    // eligible sizes, then uses their calibrated device.
    const int64_t pixels = static_cast<int64_t>(det_pre.height) * det_pre.width;
    const bool wantGpu = det_gpu_session_ && pixels >= gpu_min_det_pixels_;
    const auto route = autoRoute(GpuRacePolicy::Stage::Detection, pixels);
    const bool racing = wantGpu && auto_mode_ && route == GpuRacePolicy::Choice::Probe;
    const bool gpu = wantGpu && (!auto_mode_ || racing || route == GpuRacePolicy::Choice::Gpu);
    auto pre = std::make_shared<decltype(det_pre)>(std::move(det_pre));
    const auto detect = [this, pre, det_thresh, stop](bool onGpu, Ort::RunOptions &options) -> std::vector<DetectedBox>
    {
        // Create input tensor [1, 3, H, W]
        std::array<int64_t, 4> det_shape = {1, 3, pre->height, pre->width};
        Ort::MemoryInfo mem_info = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        Ort::Value det_input = Ort::Value::CreateTensor<float>(mem_info, pre->tensor.data(), pre->tensor.size(),
                                                               det_shape.data(), det_shape.size());
        auto det_outputs = run(onGpu ? *det_gpu_session_ : *det_session_, onGpu, det_input, options, stop);

        // Parse detection output [1, 1, H, W]
        const float *det_data = det_outputs[0].GetTensorData<float>();
        auto det_info = det_outputs[0].GetTensorTypeAndShapeInfo();
        auto det_dims = det_info.GetShape();
        int32_t out_h = static_cast<int32_t>(det_dims.size() > 2 ? det_dims[2] : pre->height);
        int32_t out_w = static_cast<int32_t>(det_dims.size() > 3 ? det_dims[3] : pre->width);

        return detPostprocess(det_data, out_h, out_w, pre->ratio_h, pre->ratio_w, det_thresh);
    };
    bool onGpu = gpu;
    std::vector<DetectedBox> found;
    if (racing)
    {
        auto answer = race<std::vector<DetectedBox>>(
            GpuRacePolicy::Stage::Detection, pixels, [detect](Ort::RunOptions &o) { return detect(false, o); },
            [detect](Ort::RunOptions &o) { return detect(true, o); });
        found = std::move(answer.first);
        onGpu = answer.second;
    }
    else
    {
        Ort::RunOptions options;
        try
        {
            found = detect(gpu, options);
        }
        catch (...)
        {
            if (!auto_mode_ || !gpu)
            {
                throw;
            }
            routing_.forget(GpuRacePolicy::Stage::Detection, pixels);
            if (stop.stop_requested())
            {
                throw;
            }
            Ort::RunOptions fallback;
            found = detect(false, fallback);
            onGpu = false;
        }
    }
    if (stats.det_pixels == 0)
    {
        stats.det_pixels = pixels;
        stats.det_on_gpu = onGpu;
        stats.det_raced = racing;
    }
    return found;
}

std::vector<DetectedBox> PaddleOCREngine::detectText(const Raster::ImageView &image, int32_t max_side, float det_thresh,
                                                     OCREngineResult &stats, std::stop_token stop)
{
    RECORD_CALL();
    // Many fragments is the signature of glyphs too large for the detector:
    // one headline shatters into dozens of stroke specks. A handful of them
    // is ordinary noise in any screenshot, so the bar is set well clear of it.
    constexpr std::size_t kShatteredFragments = 8;
    // Halving twice covers glyphs up to roughly four times the size the
    // detector handles; below this the image is too coarse to read at all.
    constexpr int32_t kMinDetectSide = 320;
    constexpr int32_t kMaxRescales = 2;

    auto boxes = detectAtScale(image, max_side, det_thresh, stats, stop);
    if (countFragments(boxes) < kShatteredFragments)
    {
        return boxes;
    }

    int32_t side = max_side;
    for (int32_t pass = 0; pass < kMaxRescales && !stop.stop_requested() &&
                           countFragments(boxes) >= kShatteredFragments && side / 2 >= kMinDetectSide;
         ++pass)
    {
        side /= 2;
        LOG_DEBUG("PaddleOCR detection: {} fragments of {} boxes — re-detecting at max_side {}\n",
                  countFragments(boxes), boxes.size(), side);
        boxes = mergeRescaledBoxes(boxes, detectAtScale(image, side, det_thresh, stats, stop));
    }

    return boxes;
}

OCREngineResult PaddleOCREngine::recognize(const Raster::ImageView &image)
{
    return recognize(image, {});
}

OCREngineResult PaddleOCREngine::recognize(const Raster::ImageView &image, const OCRRequest &request)
{
    RECORD_CALL();
    OCREngineResult result;

    if (!ready_ && !loadModels())
    {
        LOG_ERROR("PaddleOCR engine not ready\n");
        return result;
    }

    if (request.stop.stop_requested())
    {
        return {};
    }
    if (image.empty())
    {
        LOG_WARN("PaddleOCR: empty input image\n");
        return result;
    }

    auto t_start = std::chrono::high_resolution_clock::now();

    // Snapshot the live-tunable values once, so this inference runs against a
    // consistent set even if the settings window moves a slider halfway
    // through it. Reading the atomics at each use site would be race-free but
    // could still detect at one threshold and recognise at another.
    const int32_t max_side = request.maxSide > 0 ? (std::max)(480, request.maxSide) : maxSide();
    const float det_thresh = detThreshold();
    const float rec_thresh = recThreshold();

    try
    {
        // ----- DETECTION -----
        auto t_det_start = std::chrono::high_resolution_clock::now();

        auto boxes = detectText(image, max_side, det_thresh, result, request.stop);
        // Bright subtitles with a dark outline can disappear into a video
        // background at the detector's normal colour balance. Retry only when
        // the normal pass found no boxes; ordinary frames pay no second-pass
        // cost. The boosted image is also used for recognition so the outline
        // and glyph fill reach the CRNN consistently.
        Raster::Image contrastImage;
        Raster::ImageView recognitionImage = image;
        if (boxes.empty() && !request.stop.stop_requested())
        {
            contrastImage = Raster::Image(image.width, image.height, image.channels);
            for (int32_t y = 0; y < image.height; ++y)
            {
                const uint8_t *src = image.row(y);
                uint8_t *dst = contrastImage.row(y);
                for (int32_t i = 0; i < image.width * image.channels; ++i)
                {
                    const float stretched = (static_cast<float>(src[i]) - 128.0f) * 1.35f + 128.0f;
                    dst[i] = static_cast<uint8_t>(std::clamp(stretched, 0.0f, 255.0f));
                }
            }
            boxes =
                detectText(contrastImage.view(), max_side, std::max(0.15f, det_thresh * 0.8f), result, request.stop);
            if (!boxes.empty())
            {
                recognitionImage = contrastImage.view();
                LOG_DEBUG("PaddleOCR: contrast retry found {} boxes\n", boxes.size());
            }
        }

        auto t_det_end = std::chrono::high_resolution_clock::now();
        double det_ms = std::chrono::duration<double, std::milli>(t_det_end - t_det_start).count();
        result.det_ms = det_ms;
        LOG_DEBUG("PaddleOCR detection: {} boxes in {:.1f}ms\n", boxes.size(), det_ms);

        if (boxes.empty())
        {
            auto t_end = std::chrono::high_resolution_clock::now();
            result.elapsed_ms = std::chrono::duration<double, std::milli>(t_end - t_start).count();
            last_inference_ms_ = result.elapsed_ms;
            LOG_DEBUG("PaddleOCR: no text detected ({:.0f}ms)\n", result.elapsed_ms);
            return result;
        }

        // ----- RECOGNITION (per detected region) -----
        auto t_rec_start = std::chrono::high_resolution_clock::now();

        Ort::MemoryInfo mem_info = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

        // Every line is cropped and prepared first: their total width decides
        // where they are recognised, and the GPU takes them in batches.
        struct Line
        {
            const DetectedBox *box = nullptr;
            bool vertical = false;
            float glyphSize = 0.f;
            int32_t cropWidth = 0;
            int32_t cropHeight = 0;
            RecPreResult pre;
        };
        auto linesPtr = std::make_shared<std::vector<Line>>();
        std::vector<Line> &lines = *linesPtr;
        lines.reserve(boxes.size());
        for (auto &box : boxes)
        {
            if (request.stop.stop_requested())
            {
                return {};
            }
            // Crop text region
            Raster::Image cropped = cropTextRegion(recognitionImage, box.polygon);
            if (cropped.empty())
            {
                continue;
            }

            // Keep the source glyph measurement separate from the recognition
            // image. Adaptive reflow centres each separated glyph, preserves
            // small glyph sizes and turns slender column strokes horizontally.
            // Touching columns retain the model's quarter-turn convention.
            const bool verticalRotated = isVerticalTextCrop(cropped.height, cropped.width);
            float glyphSize = 0.f;
            if (verticalRotated)
            {
                // The last punctuation can touch the detector's end edge.
                // Recover its source pixels before reflow; padding an already
                // clipped crop cannot restore them. A stroke-gap-sized margin
                // is measured on the vertical fixtures (spec 040).
                auto expanded = cropTextRegion(recognitionImage, box.polygon, static_cast<float>(cropped.width) / 8.f);
                if (!expanded.empty())
                {
                    cropped = std::move(expanded);
                }
                const auto turned = Raster::rotateQuarterCounterClockwise(cropped.view());
                glyphSize = measureGlyphSize(turned.view());
                cropped = reflowVerticalText(cropped.view());
            }
            else
            {
                glyphSize = measureGlyphSize(cropped.view());
            }

            auto rec_pre = recPreprocess(cropped.view(), config_.rec_height, config_.rec_width);
            if (rec_pre.tensor.empty())
            {
                continue;
            }
            lines.push_back({&box, verticalRotated, glyphSize, cropped.width, cropped.height, std::move(rec_pre)});
        }

        int64_t columns = 0;
        for (const Line &line : lines)
        {
            columns += line.pre.width;
        }
        const bool wantGpu = rec_gpu_session_ && columns >= gpu_min_rec_columns_;
        const auto route = autoRoute(GpuRacePolicy::Stage::Recognition, columns);
        const bool racing = wantGpu && auto_mode_ && route == GpuRacePolicy::Choice::Probe;
        const bool gpu = wantGpu && (!auto_mode_ || racing || route == GpuRacePolicy::Choice::Gpu);
        result.rec_columns = columns;

        const auto recognise = [this, linesPtr, stop = request.stop](bool onGpu,
                                                                     Ort::RunOptions &options) -> std::vector<RecResult>
        {
            const std::vector<Line> &lines = *linesPtr;
            Ort::MemoryInfo mem_info = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
            Ort::Session &rec_session = onGpu ? *rec_gpu_session_ : *rec_session_;

            // Lines of similar width share a batch, so little of it is padding.
            std::vector<std::size_t> order(lines.size());
            std::iota(order.begin(), order.end(), std::size_t{0});
            std::stable_sort(order.begin(), order.end(), [&lines](std::size_t a, std::size_t b)
                             { return lines[a].pre.width < lines[b].pre.width; });

            const std::size_t batchSize = onGpu ? kGpuRecBatch : 1;
            std::vector<RecResult> recognised(lines.size());
            for (std::size_t first = 0; first < order.size(); first += batchSize)
            {
                if (stop.stop_requested())
                {
                    throw std::runtime_error("OCR cancelled");
                }
                const std::size_t count = (std::min)(batchSize, order.size() - first);
                int32_t batchWidth = 0;
                for (std::size_t k = 0; k < count; ++k)
                {
                    batchWidth = (std::max)(batchWidth, lines[order[first + k]].pre.width);
                }

                // [count, 3, rec_height, batchWidth]; each line's rows copied in,
                // the rest left zero (mid grey after normalisation).
                const std::size_t rows = static_cast<std::size_t>(3) * static_cast<std::size_t>(config_.rec_height);
                const std::size_t slot = rows * static_cast<std::size_t>(batchWidth);
                std::vector<float> batch(count * slot, 0.f);
                for (std::size_t k = 0; k < count; ++k)
                {
                    const RecPreResult &pre = lines[order[first + k]].pre;
                    const auto width = static_cast<std::size_t>(pre.width);
                    for (std::size_t row = 0; row < rows; ++row)
                    {
                        std::copy_n(pre.tensor.begin() + static_cast<std::ptrdiff_t>(row * width), width,
                                    batch.begin() + static_cast<std::ptrdiff_t>(
                                                        k * slot + row * static_cast<std::size_t>(batchWidth)));
                    }
                }
                std::array<int64_t, 4> rec_shape = {static_cast<int64_t>(count), 3, config_.rec_height, batchWidth};
                Ort::Value rec_input = Ort::Value::CreateTensor<float>(mem_info, batch.data(), batch.size(),
                                                                       rec_shape.data(), rec_shape.size());
                auto rec_outputs = run(rec_session, onGpu, rec_input, options, stop);

                // [count, seq_len, num_chars]. A line decodes only the frames over
                // its own pixels, not those over the batch's padding.
                const float *rec_data = rec_outputs[0].GetTensorData<float>();
                const auto rec_dims = rec_outputs[0].GetTensorTypeAndShapeInfo().GetShape();
                const int32_t seq_len = static_cast<int32_t>(rec_dims.size() > 1 ? rec_dims[1] : 1);
                const int32_t num_chars = static_cast<int32_t>(rec_dims.size() > 2 ? rec_dims[2] : 1);
                for (std::size_t k = 0; k < count; ++k)
                {
                    const Line &line = lines[order[first + k]];
                    const int32_t frames =
                        (std::min)(seq_len, static_cast<int32_t>(std::ceil(static_cast<float>(seq_len) *
                                                                           static_cast<float>(line.pre.width) /
                                                                           static_cast<float>(batchWidth))));
                    recognised[order[first + k]] = recPostprocess(rec_data + k * static_cast<std::size_t>(seq_len) *
                                                                                 static_cast<std::size_t>(num_chars),
                                                                  frames, num_chars, dictionary_);
                }
            }
            return recognised;
        };
        bool recOnGpu = gpu;
        std::vector<RecResult> recognised;
        if (racing)
        {
            auto answer = race<std::vector<RecResult>>(
                GpuRacePolicy::Stage::Recognition, columns, [recognise](Ort::RunOptions &o)
                { return recognise(false, o); }, [recognise](Ort::RunOptions &o) { return recognise(true, o); });
            recognised = std::move(answer.first);
            recOnGpu = answer.second;
        }
        else
        {
            Ort::RunOptions options;
            try
            {
                recognised = recognise(gpu, options);
            }
            catch (...)
            {
                if (!auto_mode_ || !gpu)
                {
                    throw;
                }
                routing_.forget(GpuRacePolicy::Stage::Recognition, columns);
                if (request.stop.stop_requested())
                {
                    throw;
                }
                Ort::RunOptions fallback;
                recognised = recognise(false, fallback);
                recOnGpu = false;
            }
        }
        result.rec_on_gpu = recOnGpu;
        result.rec_raced = racing;

        for (std::size_t i = 0; i < lines.size(); ++i)
        {
            const Line &line = lines[i];
            RecResult &rec_result = recognised[i];
            // A quiet read's text stays out of the log (OCRRequest::quiet).
            LOG_DEBUG("PaddleOCR rec region: {}x{} (cropped) → text=\"{}\" conf={:.3f} thresh={:.3f}{}\n",
                      line.cropWidth, line.cropHeight, request.quiet ? "-" : rec_result.text, rec_result.confidence,
                      rec_thresh, line.vertical ? " [vertical]" : "");

            if (!rec_result.text.empty() && rec_result.confidence >= rec_thresh)
            {
                OCRTextResult item;
                item.text = std::move(rec_result.text);
                item.confidence = rec_result.confidence;
                item.vertical = line.vertical;
                item.glyph_size = line.glyphSize;
                item.spans = std::move(rec_result.spans);
                item.polygon.reserve(line.box->polygon.size());
                for (auto &p : line.box->polygon)
                {
                    item.polygon.push_back({p.x, p.y});
                }
                result.items.push_back(std::move(item));
            }
        }

        auto t_rec_end = std::chrono::high_resolution_clock::now();
        double rec_ms = std::chrono::duration<double, std::milli>(t_rec_end - t_rec_start).count();
        result.rec_ms = rec_ms;
        LOG_DEBUG("PaddleOCR recognition: {} texts in {:.1f}ms ({} regions)\n", result.items.size(), rec_ms,
                  boxes.size());

        auto t_end = std::chrono::high_resolution_clock::now();
        result.elapsed_ms = std::chrono::duration<double, std::milli>(t_end - t_start).count();
        last_inference_ms_ = result.elapsed_ms;

        LOG_DEBUG("PaddleOCR: {} texts in {:.0f}ms\n", result.items.size(), result.elapsed_ms);

        if (result.elapsed_ms > 2000.0)
        {
            LOG_WARN("PaddleOCR inference took {:.0f}ms (>2s threshold)\n", result.elapsed_ms);
        }
    }
    catch (const Ort::Exception &e)
    {
        if (!request.stop.stop_requested())
        {
            LOG_ERROR("ONNX Runtime error during inference: {}\n", e.what());
        }
    }
    catch (const std::exception &e)
    {
        if (!request.stop.stop_requested())
        {
            LOG_ERROR("Error during PaddleOCR inference: {}\n", e.what());
        }
    }

    return result;
}

OCREngineResult PaddleOCREngine::recognizeRaw(const uint8_t *bgrData, int32_t width, int32_t height, int32_t stride)
{
    if (!bgrData || width <= 0 || height <= 0 || stride < 0)
    {
        return {};
    }
    return recognize(Raster::ImageView{bgrData, width, height, 3, stride});
}

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
