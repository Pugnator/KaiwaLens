/// @file reader.cc
/// @brief The screen text session's reads, on OCRManager's background lane
/// (spec 067 R7): see reader.hh.

#include "screen_text/reader.hh"

#include "ocr/image_utils.hh"
#include "ocr/ocr_engine.hh"
#include "ocr/ocr_manager.hh"

#include <utility>

namespace Kaiwa::ScreenText::Reader
{

bool ready()
{
    return Kaiwa::OCR::OCRManager::get().isReady();
}

void setResultCallback(std::function<void(uint64_t, Kaiwa::OCR::OCREngineResult &&)> callback)
{
    auto &ocr = Kaiwa::OCR::OCRManager::get();
    if (!callback)
    {
        ocr.setBackgroundCallback(nullptr);
        return;
    }
    ocr.setBackgroundCallback([callback = std::move(callback)](uint64_t id, Kaiwa::OCR::OCREngineResult &&result,
                                                               const Kaiwa::OCR::OCRManager::CaptureRegion &)
                              { callback(id, std::move(result)); });
}

void submit(uint64_t jobId, const Platform::Image &crop)
{
    auto image = Kaiwa::OCR::captureToImage(crop);
    const double w = image.width;
    const double h = image.height;
    Kaiwa::OCR::OCRManager::get().submitBackground(jobId, std::move(image), crop.originX, crop.originY, w, h);
}

int32_t timeoutMs()
{
    return Kaiwa::OCR::OCRManager::get().timeoutMs();
}

} // namespace Kaiwa::ScreenText::Reader
