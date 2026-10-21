#pragma once
#include <cstdint>
/// @file paddleocr_engine.hh
/// @brief PaddleOCR engine implementation using ONNX Runtime for inference.

#ifdef KAIWA_HAS_PADDLEOCR

#include "ocr_engine.hh"
#include "postprocess.hh"
#include <atomic>
#include <algorithm>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <string>
#include <vector>
#include <onnxruntime_cxx_api.h>

namespace Kaiwa::OCR
{

/// Configuration for the PaddleOCR ONNX engine.
struct PaddleOCRConfig
{
    std::string det_model_path; ///< Path to det.onnx
    std::string rec_model_path; ///< Path to rec.onnx
    std::string dict_path;      ///< Path to japan_dict.txt
    /// "auto": the platform's GPU provider for large captures, the CPU for
    /// small ones (the CPU alone where the runtime has no GPU provider).
    /// "cpu", or "directml", "coreml", "openvino": that device for every
    /// capture; an accelerator falls back to the CPU when unavailable.
    std::string execution_provider = "cpu";
    /// The least work that goes to the accelerator: the detector's input in
    /// pixels, and the recognition lines' total width at rec_height. Smaller
    /// captures go to the CPU. -1 takes the mode's default: the measured
    /// sizes in auto, 0 (everything) for a provider named outright.
    int64_t gpu_min_det_pixels = -1;
    int64_t gpu_min_rec_columns = -1;
    int32_t cpu_threads = 4;
    bool allow_spinning = true;     ///< Worker spin policy; benchmark before changing.
    std::string precision = "fp32"; ///< "fp32" | "fp16"
    float det_thresh = 0.3f;
    float rec_thresh = 0.3f;
    int32_t max_side = 960;
    int32_t rec_height = 48;
    int32_t rec_width = 1280; ///< Max rec input width; model supports dynamic dims
};

/// PaddleOCR inference via ONNX Runtime.
///
/// Runs PP-OCRv4 detection + recognition on a three-channel BGR image.
/// Models are loaded lazily on first `recognize()` call.
class PaddleOCREngine : public IOCREngine
{
  public:
    explicit PaddleOCREngine(const PaddleOCRConfig &config);
    ~PaddleOCREngine() override;

    // IOCREngine interface
    OCREngineResult recognize(const Raster::ImageView &image) override;
    OCREngineResult recognizeRaw(const uint8_t *bgrData, int32_t width, int32_t height, int32_t stride) override;
    std::string name() const override
    {
        return "PaddleOCR (ONNX Runtime)";
    }
    bool isReady() const override
    {
        return ready_.load(std::memory_order_acquire);
    }
    bool modelsMissing() const override
    {
        return models_missing_.load(std::memory_order_acquire);
    }

    /// Load the ONNX sessions and character dictionary.
    bool init() override;

    /// Reinitialise with new config (e.g. after settings change).
    bool reinitialize(const PaddleOCRConfig &config);

    /// Last inference time in milliseconds.
    double lastInferenceMs() const
    {
        return last_inference_ms_;
    }

    /// Read-only access to the load-time configuration: model paths, thread
    /// count, precision. Everything here is fixed once init() has run.
    ///
    /// The three live-tunable values are deliberately NOT read from here.
    /// They are settings-window sliders, so the UI thread writes them while
    /// the OCR worker's inference thread reads them, and plain struct fields
    /// made that a data race. Use detThreshold()/recThreshold()/maxSide().
    const PaddleOCRConfig &config() const
    {
        return config_;
    }

    /// Update thresholds without reloading models (takes effect on the next
    /// inference — one already in flight keeps the values it started with).
    void setDetThreshold(float t)
    {
        det_thresh_.store(t, std::memory_order_relaxed);
    }
    void setRecThreshold(float t)
    {
        rec_thresh_.store(t, std::memory_order_relaxed);
    }
    void setMaxSide(int32_t s)
    {
        // Keep live recognition above the detector's reliable lower bound.
        // The benchmark can still pass smaller values directly to its own
        // configuration for controlled experiments.
        max_side_.store((std::max)(480, s), std::memory_order_relaxed);
    }
    float detThreshold() const
    {
        return det_thresh_.load(std::memory_order_relaxed);
    }
    float recThreshold() const
    {
        return rec_thresh_.load(std::memory_order_relaxed);
    }
    int32_t maxSide() const
    {
        return max_side_.load(std::memory_order_relaxed);
    }
    std::string executionProvider() const override
    {
        return active_provider_;
    }
    std::string gpuProvider() const override;

  private:
    bool loadModels();

    /// One Run of a single-input, single-output model. A Run on DirectML
    /// takes its turn.
    std::vector<Ort::Value> run(Ort::Session &session, bool gpu, Ort::Value &input,
                                const Ort::RunOptions &options = Ort::RunOptions{nullptr});

    /// Run detection once, at one scale. Returns boxes in source-image
    /// coordinates; the first pass's size and device go into @p stats.
    /// Throws Ort::Exception on an inference failure.
    std::vector<DetectedBox> detectAtScale(const Raster::ImageView &image, int32_t max_side, float det_thresh,
                                           OCREngineResult &stats);

    /// Run detection, re-running it at a coarser scale if the first pass
    /// came back as stroke debris rather than text (issue #386).
    std::vector<DetectedBox> detectText(const Raster::ImageView &image, int32_t max_side, float det_thresh,
                                        OCREngineResult &stats);

    /// Auto mode, on a stage the GPU would take: the CPU and the GPU both run it
    /// and the first answer wins. A GPU that is slow on this machine (a
    /// software adapter, a remote session, a weak integrated chip) then costs
    /// power, not time: the CPU answers, and after a few CPU wins in a row the
    /// GPU is left alone for a while. Returns the answer and whether the GPU
    /// gave it.
    /// Each takes the RunOptions its Run must use: the loser's is terminated as soon as
    /// the other answers, so it stops using the device.
    template <typename T>
    std::pair<T, bool> race(std::function<T(const Ort::RunOptions &)> cpu,
                            std::function<T(const Ort::RunOptions &)> gpu);

    /// False while a GPU run is still going (a loser of an earlier race, which
    /// cannot be stopped) or while the GPU is being left alone.
    bool mayRaceGpu() const;

    /// Waits for the losers of earlier races: before the sessions go away.
    void joinStragglers();

    struct Straggler
    {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> finished;
    };

    PaddleOCRConfig config_;
    bool auto_mode_ = false;
    std::atomic<int32_t> gpu_in_flight_{0};       ///< GPU runs started by races and not yet finished
    std::atomic<int32_t> gpu_losses_{0};          ///< races the CPU won in a row
    std::atomic<int64_t> gpu_paused_until_ms_{0}; ///< steady-clock milliseconds
    std::mutex straggler_mutex_;
    std::vector<Straggler> stragglers_;
    /// The live-tunable subset of config_, held separately because the
    /// settings window writes them from the UI thread while an inference
    /// reads them on another (#F03). Seeded from config_ by the constructor
    /// and by reinitialize().
    std::atomic<float> det_thresh_{0.3f};
    std::atomic<float> rec_thresh_{0.3f};
    std::atomic<int32_t> max_side_{960};
    std::string active_provider_ = "CPU";
    /// DirectML takes one Run() at a time on a session, and OCRManager can
    /// start a capture while an abandoned one still runs; on DirectML the
    /// Runs take turns.
    std::atomic<bool> serialize_gpu_{false};
    std::mutex run_mutex_;
    /// Set at load from the config or the provider's defaults.
    int64_t gpu_min_det_pixels_ = 0;
    int64_t gpu_min_rec_columns_ = 0;
    /// Read from the UI thread (status indicator, tray tooltip) while the
    /// OCR worker thread performs the load.
    std::atomic<bool> ready_{false};
    std::atomic<bool> models_missing_{false}; ///< init() found a model or dictionary file absent
    bool init_attempted_ = false;
    double last_inference_ms_ = 0.0;

    // ONNX Runtime objects
    Ort::Env env_{ORT_LOGGING_LEVEL_WARNING, "ppocr"};
    std::unique_ptr<Ort::Session> det_session_; ///< CPU
    std::unique_ptr<Ort::Session> rec_session_; ///< CPU
    /// The accelerator's pair, when one was requested and loads.
    std::unique_ptr<Ort::Session> det_gpu_session_;
    std::unique_ptr<Ort::Session> rec_gpu_session_;

    // Character dictionary
    std::vector<std::string> dictionary_;
};

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
