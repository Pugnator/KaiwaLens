#pragma once
#include "windows.h"
#include <string>
#include <vector>
#include <map>
#include <shared_mutex>
#include "kaiwalens.hpp"
#include "logger/log.hpp"

struct Point
{
    float x;
    float y;
};

struct OCRRequest
{
    std::vector<BYTE> imageData;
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

extern std::map<std::string, OCRRequest> ocrids;
extern std::shared_mutex ocrids_mutex;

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