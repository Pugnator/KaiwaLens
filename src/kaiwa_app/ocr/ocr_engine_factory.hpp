#pragma once
/// @file ocr_engine_factory.hpp
/// @brief Factory that creates the appropriate IOCREngine based on settings.

#include "ocr_engine.hpp"
#include <memory>
#include <string>

// Forward-declare SettingsManager to avoid heavy header include
namespace Settings
{
    class SettingsManager;
}

namespace Kaiwa::OCR
{

    /// Create an OCR engine based on the "ocr.engine" setting.
    ///
    /// Returns:
    ///   - PaddleOCREngine when engine="paddleocr" and KAIWA_HAS_PADDLEOCR is defined
    ///   - HttpOCREngine   when engine="http" or as fallback
    ///   - nullptr          when engine="none"
    std::unique_ptr<IOCREngine> createEngine(const Settings::SettingsManager &settings);

    /// Create an OCR engine from explicit engine name (for testing).
    std::unique_ptr<IOCREngine> createEngine(const std::string &engineName,
                                             const Settings::SettingsManager &settings);

} // namespace Kaiwa::OCR
