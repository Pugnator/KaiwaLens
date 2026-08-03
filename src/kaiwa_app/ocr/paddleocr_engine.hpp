#pragma once
/// @file paddleocr_engine.hpp
/// @brief PaddleOCR engine implementation using ONNX Runtime for inference.

#ifdef KAIWA_HAS_PADDLEOCR

#include "ocr_engine.hpp"
#include <atomic>
#include <memory>
#include <string>
#include <vector>
#include <opencv2/core.hpp>
#include <onnxruntime_cxx_api.h>

namespace Kaiwa::OCR
{

    /// Configuration for the PaddleOCR ONNX engine.
    struct PaddleOCRConfig
    {
        std::string det_model_path; ///< Path to det.onnx
        std::string rec_model_path; ///< Path to rec.onnx
        std::string dict_path;      ///< Path to japan_dict.txt
        bool use_gpu = false;
        int cpu_threads = 4;
        std::string precision = "fp32"; ///< "fp32" | "fp16"
        float det_thresh = 0.3f;
        float rec_thresh = 0.3f;
        int max_side = 960;
        int rec_height = 48;
        int rec_width = 1280; ///< Max rec input width; model supports dynamic dims
    };

    /// PaddleOCR inference via ONNX Runtime.
    ///
    /// Runs PP-OCRv4 detection + recognition on a BGR cv::Mat.
    /// Models are loaded lazily on first `recognize()` call.
    class PaddleOCREngine : public IOCREngine
    {
    public:
        explicit PaddleOCREngine(const PaddleOCRConfig &config);
        ~PaddleOCREngine() override;

        // IOCREngine interface
        OCREngineResult recognize(const cv::Mat &image) override;
        OCREngineResult recognizeRaw(const uint8_t *bgrData, int width, int height, int stride) override;
        std::string name() const override { return "PaddleOCR (ONNX Runtime)"; }
        bool isReady() const override { return ready_.load(std::memory_order_acquire); }

        /// Load the ONNX sessions and character dictionary.
        bool init() override;

        /// Reinitialise with new config (e.g. after settings change).
        bool reinitialize(const PaddleOCRConfig &config);

        /// Last inference time in milliseconds.
        double lastInferenceMs() const { return last_inference_ms_; }

        /// Read-only access to the current configuration.
        const PaddleOCRConfig &config() const { return config_; }

        /// Update thresholds without reloading models (takes effect on next inference).
        void setDetThreshold(float t) { config_.det_thresh = t; }
        void setRecThreshold(float t) { config_.rec_thresh = t; }
        void setMaxSide(int s) { config_.max_side = s; }

    private:
        bool loadModels();

        PaddleOCRConfig config_;
        /// Read from the UI thread (status indicator, tray tooltip) while the
        /// OCR worker thread performs the load.
        std::atomic<bool> ready_{false};
        bool init_attempted_ = false;
        double last_inference_ms_ = 0.0;

        // ONNX Runtime objects
        Ort::Env env_{ORT_LOGGING_LEVEL_WARNING, "ppocr"};
        std::unique_ptr<Ort::Session> det_session_;
        std::unique_ptr<Ort::Session> rec_session_;

        // Character dictionary
        std::vector<std::string> dictionary_;
    };

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
