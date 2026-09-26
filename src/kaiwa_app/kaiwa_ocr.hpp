#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include <shared_mutex>
#include "kaiwalens.hpp"
#include "logger/log.hpp"

// ── New OCR abstraction layer ────────────────────────────────────────
#include "ocr/ocr_engine.hpp"

struct Point
{
    float x;
    float y;
};

struct OCRRequest
{
    std::vector<std::uint8_t> imageData;
    double initial_x;
    double initial_y;
    double width;
    double height;
};

struct OCRItem
{
    std::string text;
    double confidence;
    std::vector<Point> box;
};

struct OCRResult
{
    std::string id;
    OCRRequest request;
    std::vector<OCRItem> results;
};

typedef std::vector<OCRItem> OCRResultList;

// ── Conversion helpers: new types ↔ legacy types ─────────────────────

/// Convert an OCR::OCRTextResult to a legacy OCRItem.
inline OCRItem toOCRItem(const Kaiwa::OCR::OCRTextResult &src)
{
    OCRItem item;
    item.text = src.text;
    item.confidence = static_cast<double>(src.confidence);
    item.box.reserve(src.polygon.size());
    for (const auto &p : src.polygon)
    {
        item.box.push_back({p.x, p.y});
    }
    return item;
}

/// Convert a legacy OCRItem to an OCR::OCRTextResult.
inline Kaiwa::OCR::OCRTextResult fromOCRItem(const OCRItem &src)
{
    Kaiwa::OCR::OCRTextResult r;
    r.text = src.text;
    r.confidence = static_cast<float>(src.confidence);
    r.polygon.reserve(src.box.size());
    for (const auto &p : src.box)
    {
        r.polygon.push_back({p.x, p.y});
    }
    return r;
}

/// Convert an OCR::OCREngineResult to a legacy OCRResultList.
inline OCRResultList toOCRResultList(const Kaiwa::OCR::OCREngineResult &src)
{
    OCRResultList list;
    list.reserve(src.items.size());
    for (const auto &item : src.items)
    {
        list.push_back(toOCRItem(item));
    }
    return list;
}

// ── Legacy globals (deprecated – prefer OCRManager) ──────────────────

#ifndef KAIWA_HAS_PADDLEOCR
extern std::map<std::string, OCRRequest> ocrids;
extern std::shared_mutex ocrids_mutex;
#endif

#ifndef KAIWA_HAS_PADDLEOCR
class OCRProcessor
{
  public:
    static OCRProcessor &get();
    void addResult(const std::string &id, const OCRRequest &request, std::vector<OCRItem> &results);
    OCRResult getResult();

  private:
    std::map<std::string, OCRResult> ocrResults_;
    std::shared_mutex ocr_mutex_;
    OCRProcessor() = default;
    OCRProcessor(const OCRProcessor &) = delete;
    OCRProcessor(OCRProcessor &&) = delete;
    OCRProcessor &operator=(const OCRProcessor &) = delete;
    OCRProcessor &operator=(OCRProcessor &&) = delete;
    ~OCRProcessor() = default;
};
#endif // !KAIWA_HAS_PADDLEOCR