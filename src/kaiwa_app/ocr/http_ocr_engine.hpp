#pragma once
/// @file http_ocr_engine.hpp
/// @brief Legacy HTTP OCR engine adapter — wraps the existing POST+poll flow
///        behind the IOCREngine interface.

#include "ocr_engine.hpp"
#include <string>

namespace Kaiwa::OCR
{

    /// Configuration for the HTTP OCR engine.
    struct HttpOCRConfig
    {
        std::string post_url = "http://localhost:8080/v1/chat/completions";
        std::string poll_url = "http://localhost:6868/ocr";
        int timeout_ms = 30000;
    };

    /// IOCREngine implementation using HTTP POST + poll.
    ///
    /// This wraps the legacy `http_post_image` / `http_get_json` logic from
    /// `ocr_http.cc` behind the unified interface, fixing several bugs along the way
    /// (reusable CURL handle, configurable URLs, proper error propagation).
    class HttpOCREngine : public IOCREngine
    {
    public:
        explicit HttpOCREngine(const HttpOCRConfig &config);
        ~HttpOCREngine() override;

        // IOCREngine interface
#ifdef KAIWA_HAS_PADDLEOCR
        OCREngineResult recognize(const cv::Mat &image) override;
#endif
        OCREngineResult recognizeRaw(const uint8_t *bgrData, int width, int height, int stride) override;
        std::string name() const override { return "HTTP OCR (legacy)"; }
        bool isReady() const override { return true; } // Assumes server is running

    private:
        /// POST image data and poll for result.
        OCREngineResult doRecognize(const std::vector<uint8_t> &pngData);

        HttpOCRConfig config_;
    };

} // namespace Kaiwa::OCR
