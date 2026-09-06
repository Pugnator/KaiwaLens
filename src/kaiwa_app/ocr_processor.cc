#include <thread>
#include <chrono>
#include <string>
#include "logger/log.hpp"
#include "kaiwa_app.hpp"
#include "kaiwa_ocr.hpp"
#include "kaiwa_snippet.hpp"

#include "metrics/profiler.hpp"

#ifndef KAIWA_HAS_PADDLEOCR
std::shared_mutex ocrids_mutex;
#endif
std::string base64_encode(char const *bytes_to_encode, size_t in_len);

#ifndef KAIWA_HAS_PADDLEOCR
void ocrProcessorThread()
{
    RECORD_CALL();
    std::string processedID = "";
    while (isAppRunning)
    {
        {
            std::shared_lock lock(ocrids_mutex);
            for (auto &[id, ocr] : ocrids)
            {
                LOG_DEBUG("ID {}\n", id);
                nlohmann::json response = http_get_json("http://localhost:6868/ocr/" + id);
                if (response.empty())
                {
                    LOG_DEBUG("Empty response\n");
                    processedID = id;
                    goto cleanup;
                }
                bool found = false;
                OCRResultList results;
                for (auto &[key, value] : response.items())
                {
                    if (key == "error")
                    {
                        LOG_DEBUG("Error: {}\n", value.get<std::string>());
                        found = false;
                        break;
                    }

                    for (const auto &ocrEntry : value)
                    {
                        std::string text = ocrEntry["text"];
                        double confidence = ocrEntry["confidence"];
                        std::vector<Point> box;
                        for (const auto &coord : ocrEntry["box"])
                        {
                            Point pt;
                            pt.x = coord[0].get<float>();
                            pt.y = coord[1].get<float>();
                            box.push_back(pt);
                            LOG_DEBUG("Box: ({}, {})\n", pt.x, pt.y);
                        }
                        LOG_DEBUG("Extracted Text: {}\n", text);
                        LOG_DEBUG("Confidence: {}\n", confidence);
                        OCRItem result;
                        result.text = text;
                        result.confidence = confidence;
                        result.box = box;
                        results.push_back(result);
                    }
                    found = true;
                }

                if (found)
                {
                    OCRProcessor::get().addResult(id, ocr, results);
                    kaiwaCurrentMode.store(KaiwaMode::OCR_result, std::memory_order_relaxed);
                    processedID = id;
                    goto cleanup;
                }
            }
        }
    cleanup:
        if (!processedID.empty())
        {
            std::unique_lock lock(ocrids_mutex);
            ocrids.erase(processedID);
            LOG_DEBUG("Processed ID: {}\n", processedID);
            processedID = "";
        }

        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    LOG_DEBUG("OCR poller thread stopped\n");
}

void ocrWindowSector(double x, double y)
{
    RECORD_CALL();
    HBITMAP bitmap = takeScreenshot(initial_x, initial_y, x - initial_x, y - initial_y);
    CLSID pngClsid = GetEncoderClsid(L"image/png");
    std::vector<BYTE> imageData = HBITMAPToByteArray(bitmap, &pngClsid);
    // llama.cpp server expects image data to be in Base64 format
    // std::string base64Image = base64_encode(imageData.data(), imageData.size());
    LOG_DEBUG("Image size: {}\n", imageData.size());
    nlohmann::json response = http_post_image("http://localhost:8080/v1/chat/completions", imageData);
    if (response.empty())
    {
        LOG_DEBUG("Empty response\n");
        return;
    }

    if (response.contains("id"))
    {
        std::unique_lock lock(ocrids_mutex);
        ocrids[response["id"].get<std::string>().c_str()] = {imageData, initial_x, initial_y, x - initial_x,
                                                             y - initial_y};
        LOG_DEBUG("Response: {}\n", response.dump());
    }

    DeleteObject(bitmap);
}
#endif // !KAIWA_HAS_PADDLEOCR

#ifndef KAIWA_HAS_PADDLEOCR
OCRProcessor &OCRProcessor::get()
{
    RECORD_CALL();
    static OCRProcessor instance;
    return instance;
}

void OCRProcessor::addResult(const std::string &id, const OCRRequest &request, std::vector<OCRItem> &results)
{
    RECORD_CALL();
    std::unique_lock lock(ocr_mutex_);
    OCRResult result;
    result.id = id;
    result.request = request;
    result.results = results;
    ocrResults_[id] = result;
}

OCRResult OCRProcessor::getResult()
{
    RECORD_CALL();
    std::unique_lock lock(ocr_mutex_);
    if (ocrResults_.empty())
    {
        return OCRResult{};
    }
    auto it = ocrResults_.begin();
    OCRResult result = it->second;
    return result;
}
#endif // !KAIWA_HAS_PADDLEOCR