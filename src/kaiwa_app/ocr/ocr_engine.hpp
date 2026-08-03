#pragma once
/// @file ocr_engine.hpp
/// @brief IOCREngine interface and result types for the OCR abstraction layer.

#include <string>
#include <vector>

#ifdef KAIWA_HAS_PADDLEOCR
#include <opencv2/core.hpp>
#endif

namespace Kaiwa::OCR
{

    /// A 2D point (float).  Used regardless of OpenCV availability.
    struct Point2f
    {
        float x = 0.f;
        float y = 0.f;
    };

    /// A single recognised text region.
    struct OCRTextResult
    {
        std::string text;
        float confidence = 0.f;
        std::vector<Point2f> polygon; ///< 4-point bounding quad (clockwise from top-left)
        /// Presentation form of @ref text, filled in by the result post-processor
        /// (word-separated for display). Empty when no post-processor ran.
        std::string display_text;
    };

    /// Aggregate result of a single OCR invocation.
    struct OCREngineResult
    {
        std::vector<OCRTextResult> items;
        double elapsed_ms = 0.0;
    };

    /// Abstract OCR engine interface.
    /// Implementations: PaddleOCREngine (ONNX Runtime), HttpOCREngine (legacy HTTP).
    class IOCREngine
    {
    public:
        virtual ~IOCREngine() = default;

#ifdef KAIWA_HAS_PADDLEOCR
        /// Run OCR on a BGR cv::Mat image.
        virtual OCREngineResult recognize(const cv::Mat &image) = 0;
#endif

        /// Run OCR on raw BGR pixel data (fallback for non-OpenCV builds).
        virtual OCREngineResult recognizeRaw(const uint8_t *bgrData, int width, int height, int stride) = 0;

        /// Human-readable engine name for logging / UI.
        virtual std::string name() const = 0;

        /// Whether the engine is ready (models loaded, etc.).
        virtual bool isReady() const = 0;

        /// Eagerly acquire whatever the engine needs to serve a request.
        /// Called once on the OCR worker thread during start-up so the cost is
        /// not charged to the first capture (and its inference timeout).
        /// Engines with nothing to preload keep the default.
        virtual bool init() { return true; }
    };

} // namespace Kaiwa::OCR
