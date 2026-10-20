#include <cstdint>
#include <algorithm>
/// @file paddleocr_engine.cc
/// @brief PaddleOCR ONNX Runtime engine implementation.

#ifdef KAIWA_HAS_PADDLEOCR

#include "paddleocr_engine.hh"
#include "preprocess.hh"
#include "postprocess.hh"
#include "path_utils.hh"
#include <chrono>
#include <filesystem>
#include <initializer_list>
#include <string_view>
#include "ocr/ocr_log.hh"
#include "metrics/profiler.hh"

// The DirectML NuGet runtime exposes an explicit provider factory. It is
// optional so CPU-only and non-Windows builds remain portable.
#if defined(_WIN32) && defined(__has_include)
#if __has_include(<dml_provider_factory.h>)
#include <dml_provider_factory.h>
#define KAIWA_HAS_DML_FACTORY 1
#endif
#endif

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
    // 480px (the model can emit malformed polygons). Keep the fast setting
    // available to the benchmark, but protect the live app from that input.
    max_side_.store((std::max)(480, config.max_side), std::memory_order_relaxed);
}

PaddleOCREngine::~PaddleOCREngine() = default;

bool PaddleOCREngine::init()
{
    RECORD_CALL();
    return loadModels();
}

bool PaddleOCREngine::reinitialize(const PaddleOCRConfig &config)
{
    config_ = config;
    det_thresh_.store(config.det_thresh, std::memory_order_relaxed);
    rec_thresh_.store(config.rec_thresh, std::memory_order_relaxed);
    max_side_.store((std::max)(480, config.max_side), std::memory_order_relaxed);
    ready_ = false;
    init_attempted_ = false;
    det_session_.reset();
    rec_session_.reset();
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
    if (!fs::exists(detPath, ec))
    {
        LOG_ERROR("Detection model not found: {}\n", config_.det_model_path);
        return false;
    }
    if (!fs::exists(recPath, ec))
    {
        LOG_ERROR("Recognition model not found: {}\n", config_.rec_model_path);
        return false;
    }
    if (!fs::exists(dictPath, ec))
    {
        LOG_ERROR("Character dictionary not found: {}\n", config_.dict_path);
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
#if defined(KAIWA_HAS_DML_FACTORY)
                // The matching DirectML runtime exports this factory. It is
                // needed by the Microsoft NuGet package, where DML is bundled
                // into onnxruntime.dll rather than a separate provider DLL.
                Ort::ThrowOnError(OrtSessionOptionsAppendExecutionProvider_DML(options, 0));
#else
                // Newer provider packages may expose the generic API and a
                // side-by-side provider DLL.
                options.AppendExecutionProvider("DML", {});
#endif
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
        const bool requestedDirectml = config_.execution_provider == "directml";
        const bool requestedCoreml = config_.execution_provider == "coreml";
        const auto availableProviders = Ort::GetAvailableProviders();
        const bool directmlAvailable = runtimeHas(availableProviders, kDirectmlNames);
#if defined(KAIWA_HAS_DML_FACTORY)
        const bool useDirectml = requestedDirectml;
        const bool dmlCapability = true;
#else
        const bool useDirectml = requestedDirectml && directmlAvailable;
        const bool dmlCapability = directmlAvailable;
#endif
        const bool coremlAvailable = runtimeHas(availableProviders, kCoremlNames);
        const bool useCoreml = requestedCoreml && coremlAvailable;
        const bool coremlCapability = coremlAvailable;
        const bool requestedOpenvino = config_.execution_provider == "openvino";
        const bool openvinoAvailable = runtimeHas(availableProviders, kOpenvinoNames);
        const bool useOpenvino = requestedOpenvino && openvinoAvailable;
        if (requestedDirectml && !dmlCapability)
        {
            LOG_WARN("DirectML provider is not installed; using CPU\n");
        }
        if (requestedCoreml && !coremlCapability)
        {
            LOG_WARN("CoreML provider is not installed; using CPU\n");
        }
        if (requestedOpenvino && !openvinoAvailable)
        {
            LOG_WARN("OpenVINO provider is not installed; using CPU\n");
        }
        try
        {
            Ort::SessionOptions det_opts;
            Ort::SessionOptions rec_opts;
            configureOptions(det_opts, useDirectml, useCoreml, useOpenvino);
            configureOptions(rec_opts, useDirectml, useCoreml, useOpenvino);
            det_session_ = std::make_unique<Ort::Session>(env_, detPath.c_str(), det_opts);
            rec_session_ = std::make_unique<Ort::Session>(env_, recPath.c_str(), rec_opts);
            active_provider_ = useDirectml ? "DirectML" : (useCoreml ? "CoreML" : (useOpenvino ? "OpenVINO" : "CPU"));
            LOG_INFO("PaddleOCR execution provider: {}\n", active_provider_);
        }
        catch (const Ort::Exception &providerError)
        {
            if (!useDirectml && !useCoreml && !useOpenvino)
            {
                throw;
            }
            LOG_WARN("Requested execution provider unavailable ({}); falling back to CPU\n", providerError.what());
            det_session_.reset();
            rec_session_.reset();
            Ort::SessionOptions det_opts;
            Ort::SessionOptions rec_opts;
            configureOptions(det_opts, false, false, false);
            configureOptions(rec_opts, false, false, false);
            det_session_ = std::make_unique<Ort::Session>(env_, detPath.c_str(), det_opts);
            rec_session_ = std::make_unique<Ort::Session>(env_, recPath.c_str(), rec_opts);
            active_provider_ = useOpenvino ? "CPU (OpenVINO fallback)"
                                           : (useCoreml ? "CPU (CoreML fallback)" : "CPU (DirectML fallback)");
            LOG_INFO("PaddleOCR execution provider: {}\n", active_provider_);
        }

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

std::vector<DetectedBox> PaddleOCREngine::detectAtScale(const Raster::ImageView &image, int32_t max_side,
                                                        float det_thresh)
{
    RECORD_CALL();
    auto det_pre = detPreprocess(image, max_side);
    if (det_pre.tensor.empty())
    {
        LOG_WARN("Detection preprocessing produced empty tensor\n");
        return {};
    }

    // Create input tensor [1, 3, H, W]
    std::array<int64_t, 4> det_shape = {1, 3, det_pre.height, det_pre.width};
    Ort::MemoryInfo mem_info = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    Ort::Value det_input = Ort::Value::CreateTensor<float>(mem_info, det_pre.tensor.data(), det_pre.tensor.size(),
                                                           det_shape.data(), det_shape.size());

    // Get input/output names
    Ort::AllocatorWithDefaultOptions allocator;
    auto det_input_name = det_session_->GetInputNameAllocated(0, allocator);
    auto det_output_name = det_session_->GetOutputNameAllocated(0, allocator);
    const char *det_in_names[] = {det_input_name.get()};
    const char *det_out_names[] = {det_output_name.get()};

    // Run detection
    auto det_outputs = det_session_->Run(Ort::RunOptions{nullptr}, det_in_names, &det_input, 1, det_out_names, 1);

    // Parse detection output [1, 1, H, W]
    const float *det_data = det_outputs[0].GetTensorData<float>();
    auto det_info = det_outputs[0].GetTensorTypeAndShapeInfo();
    auto det_dims = det_info.GetShape();
    int32_t out_h = static_cast<int32_t>(det_dims.size() > 2 ? det_dims[2] : det_pre.height);
    int32_t out_w = static_cast<int32_t>(det_dims.size() > 3 ? det_dims[3] : det_pre.width);

    return detPostprocess(det_data, out_h, out_w, det_pre.ratio_h, det_pre.ratio_w, det_thresh);
}

std::vector<DetectedBox> PaddleOCREngine::detectText(const Raster::ImageView &image, int32_t max_side, float det_thresh)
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

    auto boxes = detectAtScale(image, max_side, det_thresh);
    if (countFragments(boxes) < kShatteredFragments)
    {
        return boxes;
    }

    int32_t side = max_side;
    for (int32_t pass = 0;
         pass < kMaxRescales && countFragments(boxes) >= kShatteredFragments && side / 2 >= kMinDetectSide; ++pass)
    {
        side /= 2;
        LOG_DEBUG("PaddleOCR detection: {} fragments of {} boxes — re-detecting at max_side {}\n",
                  countFragments(boxes), boxes.size(), side);
        boxes = mergeRescaledBoxes(boxes, detectAtScale(image, side, det_thresh));
    }

    return boxes;
}

OCREngineResult PaddleOCREngine::recognize(const Raster::ImageView &image)
{
    RECORD_CALL();
    OCREngineResult result;

    if (!ready_ && !loadModels())
    {
        LOG_ERROR("PaddleOCR engine not ready\n");
        return result;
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
    const int32_t max_side = maxSide();
    const float det_thresh = detThreshold();
    const float rec_thresh = recThreshold();

    try
    {
        // ----- DETECTION -----
        auto t_det_start = std::chrono::high_resolution_clock::now();

        auto boxes = detectText(image, max_side, det_thresh);
        // Bright subtitles with a dark outline can disappear into a video
        // background at the detector's normal colour balance. Retry only when
        // the normal pass found no boxes; ordinary frames pay no second-pass
        // cost. The boosted image is also used for recognition so the outline
        // and glyph fill reach the CRNN consistently.
        Raster::Image contrastImage;
        Raster::ImageView recognitionImage = image;
        if (boxes.empty())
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
            boxes = detectText(contrastImage.view(), max_side, std::max(0.15f, det_thresh * 0.8f));
            if (!boxes.empty())
            {
                recognitionImage = contrastImage.view();
                LOG_DEBUG("PaddleOCR: contrast retry found {} boxes\n", boxes.size());
            }
        }

        auto t_det_end = std::chrono::high_resolution_clock::now();
        double det_ms = std::chrono::duration<double, std::milli>(t_det_end - t_det_start).count();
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
        Ort::AllocatorWithDefaultOptions allocator;

        for (auto &box : boxes)
        {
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

            // Preprocess for recognition
            auto rec_pre = recPreprocess(cropped.view(), config_.rec_height, config_.rec_width);
            if (rec_pre.tensor.empty())
            {
                continue;
            }

            // Create input tensor [1, 3, rec_height, padded_width]
            std::array<int64_t, 4> rec_shape = {1, 3, rec_pre.height, rec_pre.padded_width};
            Ort::Value rec_input = Ort::Value::CreateTensor<float>(
                mem_info, rec_pre.tensor.data(), rec_pre.tensor.size(), rec_shape.data(), rec_shape.size());

            auto rec_input_name = rec_session_->GetInputNameAllocated(0, allocator);
            auto rec_output_name = rec_session_->GetOutputNameAllocated(0, allocator);
            const char *rec_in_names[] = {rec_input_name.get()};
            const char *rec_out_names[] = {rec_output_name.get()};

            // Run recognition
            auto rec_outputs =
                rec_session_->Run(Ort::RunOptions{nullptr}, rec_in_names, &rec_input, 1, rec_out_names, 1);

            // Parse recognition output [1, seq_len, num_chars]
            const float *rec_data = rec_outputs[0].GetTensorData<float>();
            auto rec_info = rec_outputs[0].GetTensorTypeAndShapeInfo();
            auto rec_dims = rec_info.GetShape();
            int32_t seq_len = static_cast<int32_t>(rec_dims.size() > 1 ? rec_dims[1] : 1);
            int32_t num_chars = static_cast<int32_t>(rec_dims.size() > 2 ? rec_dims[2] : 1);

            auto rec_result = recPostprocess(rec_data, seq_len, num_chars, dictionary_);

            LOG_DEBUG("PaddleOCR rec region: {}x{} (cropped) → text=\"{}\" conf={:.3f} thresh={:.3f}{}\n",
                      cropped.width, cropped.height, rec_result.text, rec_result.confidence, rec_thresh,
                      verticalRotated ? " [vertical]" : "");

            if (!rec_result.text.empty() && rec_result.confidence >= rec_thresh)
            {
                OCRTextResult item;
                item.text = std::move(rec_result.text);
                item.confidence = rec_result.confidence;
                item.vertical = verticalRotated;
                item.glyph_size = glyphSize;
                item.polygon.reserve(box.polygon.size());
                for (auto &p : box.polygon)
                {
                    item.polygon.push_back({p.x, p.y});
                }
                result.items.push_back(std::move(item));
            }
        }

        auto t_rec_end = std::chrono::high_resolution_clock::now();
        double rec_ms = std::chrono::duration<double, std::milli>(t_rec_end - t_rec_start).count();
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
        LOG_ERROR("ONNX Runtime error during inference: {}\n", e.what());
    }
    catch (const std::exception &e)
    {
        LOG_ERROR("Error during PaddleOCR inference: {}\n", e.what());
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
