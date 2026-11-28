#pragma once
/// @file ocr_engine.hh
/// @brief IOCREngine interface and result types for the OCR abstraction layer.

#include <cstdint>
#include <string>
#include <stop_token>
#include <vector>

#include "char_span.hh"

#ifdef KAIWA_HAS_PADDLEOCR
#include "raster.hh"
#endif

namespace Kaiwa::OCR
{

/// A 2D point (float).
struct Point2f
{
    float x = 0.f;
    float y = 0.f;
};

/// A grammar construction in a recognised line, found by the result
/// post-processor (#271): codepoints [from, to) of the line's text.
struct OCRConstruction
{
    std::string surface;
    std::string name;
    std::size_t from = 0;
    std::size_t to = 0;
};

/// A single recognised text region.
struct OCRTextResult
{
    std::string text;
    float confidence = 0.f;
    std::vector<Point2f> polygon; ///< 4-point bounding quad (clockwise from top-left)
    /// Presentation form of @ref text, filled in by the result post-processor
    /// (word-separated for display). Empty when no post-processor ran.
    std::string display_text{};
    /// The constructions in @ref text, filled in by the result
    /// post-processor beside @ref display_text: the grammar catalogue is
    /// Lua, and the popups are built on the UI thread.
    std::vector<OCRConstruction> constructions{};
    /// Vertical writing: the region was recognised as a column (spec 025
    /// FR-013). Decided once, here, by isVerticalTextCrop; the popups and
    /// the reading order used to re-derive it from the box with the same
    /// ratio, in three places.
    bool vertical = false;
    /// How big the glyphs are, measured in the captured image (spec 036):
    /// the extent of the ink across the line - its height for a row, its
    /// width for a column - in the image's pixels. 0 when it could not be
    /// measured. The box itself is padded by the detector, so it is not
    /// this; what KaiwaLens draws at the source's size is sized from this.
    float glyph_size = 0.f;
    /// One per character of @ref text: where it sits along the line (spec
    /// 067 R8). Empty when the engine cannot say.
    std::vector<CharSpan> spans{};
};

/// The one rule for "this region is a column": taller than 1.5x its width.
/// The engine tiles such a crop's cells into a strip before recognition
/// (#399 is about what that costs), so the decision that shaped the text
/// is the one every consumer reads.
inline bool isVerticalTextCrop(int32_t rows, int32_t cols)
{
    return static_cast<float>(rows) > static_cast<float>(cols) * 1.5f;
}

/// Aggregate result of a single OCR invocation.
struct OCREngineResult
{
    std::vector<OCRTextResult> items;
    double elapsed_ms = 0.0;
    double det_ms = 0.0;                       ///< Detection's share of elapsed_ms, retries included.
    double rec_ms = 0.0;                       ///< Recognition's share of elapsed_ms.
    int64_t det_pixels = 0;                    ///< The first detection pass's input size.
    bool det_on_gpu = false;                   ///< That pass ran on the accelerator.
    int64_t rec_columns = 0;                   ///< The recognised lines' total width.
    bool rec_on_gpu = false;                   ///< Recognition ran on the accelerator.
    bool det_raced = false, rec_raced = false; ///< Auto compared both devices on this stage.
};

/// Per-request tuning; zero inherits the engine's capture setting.
struct OCRRequest
{
    int32_t maxSide = 0;
    std::stop_token stop;
    /// What is read is not written to the log, even at debug level: the
    /// screen text cache's reads, whose text stays in memory (spec 067 FR-017).
    bool quiet = false;
};

/// Abstract OCR engine interface.
/// Implementations: PaddleOCREngine (ONNX Runtime). An HttpOCREngine also
/// existed and was removed: it posted an image and returned nothing.
class IOCREngine
{
  public:
    virtual ~IOCREngine() = default;

#ifdef KAIWA_HAS_PADDLEOCR
    /// Run OCR on a three-channel BGR image (spec 019: the image is ours,
    /// not OpenCV's).
    virtual OCREngineResult recognize(const Raster::ImageView &image) = 0;
    virtual OCREngineResult recognize(const Raster::ImageView &image, const OCRRequest &)
    {
        return recognize(image);
    }
#endif

    /// Run OCR on raw BGR pixel data: recognize() over a view of it.
    virtual OCREngineResult recognizeRaw(const uint8_t *bgrData, int32_t width, int32_t height, int32_t stride) = 0;

    /// Human-readable engine name for logging / UI.
    virtual std::string name() const = 0;

    /// Actual inference provider after initialization (for example CPU,
    /// DirectML, CoreML or OpenVINO). Engines that have no provider distinction return empty.
    virtual std::string executionProvider() const
    {
        return {};
    }

    /// The GPU provider this engine's runtime has, as the
    /// ocr.paddleocr.execution_provider setting names it (directml, coreml or
    /// openvino); empty when it has none and the CPU is the only choice.
    virtual std::string gpuProvider() const
    {
        return {};
    }

    /// Whether the engine is ready (models loaded, etc.).
    virtual bool isReady() const = 0;

    /// Whether init() failed because a model or dictionary file is not there
    /// (as opposed to one that would not load): the learner can fix that by
    /// downloading the models again.
    virtual bool modelsMissing() const
    {
        return false;
    }

    /// Eagerly acquire whatever the engine needs to serve a request.
    /// Called once on the OCR worker thread during start-up so the cost is
    /// not charged to the first capture (and its inference timeout).
    /// Engines with nothing to preload keep the default.
    virtual bool init()
    {
        return true;
    }
};

} // namespace Kaiwa::OCR
