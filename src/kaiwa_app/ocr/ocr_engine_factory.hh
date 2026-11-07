#pragma once
/// @file ocr_engine_factory.hh
/// @brief Factory that creates the appropriate IOCREngine based on settings.

#include "ocr_engine.hh"
#include <memory>
#include <string>

// Forward-declare SettingsManager to avoid heavy header include
namespace Settings
{
class SettingsManager;
}

namespace Kaiwa::OCR
{

#ifdef KAIWA_HAS_PADDLEOCR
struct PaddleOCRConfig;
/// The application's effective configuration, also used by the benchmark.
PaddleOCRConfig paddleConfig(const Settings::SettingsManager &settings);
#endif
/// Pay the same first inference cost in the app and measurement tools.
void warmUpEngine(IOCREngine &engine);

/// Create an OCR engine based on the "ocr.engine" setting.
///
/// Returns:
///   - PaddleOCREngine when engine="paddleocr" and KAIWA_HAS_PADDLEOCR is defined
///   - nullptr         for engine="none", and for anything else
///   - nullptr          when engine="none"
std::unique_ptr<IOCREngine> createEngine(const Settings::SettingsManager &settings);

/// Create an OCR engine from explicit engine name (for testing).
std::unique_ptr<IOCREngine> createEngine(const std::string &engineName, const Settings::SettingsManager &settings);

} // namespace Kaiwa::OCR
