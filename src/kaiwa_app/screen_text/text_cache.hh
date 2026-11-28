/// @file text_cache.hh
/// @brief The lines of text read from the screen, and whether each is still
/// true (spec 067, data-model CacheLine).
#pragma once

#include "ocr/char_span.hh"
#include "ocr/ocr_engine.hh"
#include "screen_text/rect_ops.hh"

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Kaiwa::ScreenText
{

enum class LineState : uint8_t
{
    Current,
    Stale
};

enum class LineSource : uint8_t
{
    Screen,  ///< a job read it
    Overlay, ///< a still overlay inside a moving area (a subtitle)
    Watch,   ///< Watch read it, in its band (FR-021): the cache never holds these
};

using CharSpan = Kaiwa::OCR::CharSpan; ///< along its line, 0..1 (R8)

struct CacheLine
{
    uint64_t id = 0; ///< assigned by the cache
    std::array<Point, 4> polygon{};
    Rect bounds;
    std::string text;
    std::string displayText;
    bool vertical = false;
    float glyphSize = 0.0f;
    std::vector<CharSpan> spans;
    std::vector<Kaiwa::OCR::OCRConstruction> constructions; ///< as the post-processor found them
    float confidence = 0.0f;
    LineState state = LineState::Current;
    std::chrono::steady_clock::time_point readAt{};
    LineSource source = LineSource::Screen;
};

/// The byte offset in @p line's text of the character under @p p, or nothing
/// when @p p is outside the line. From the line's spans; a line without them
/// is split evenly by character (R8's fallback). Vertical lines run top to
/// bottom.
std::optional<uint32_t> byteOffsetAt(const CacheLine &line, Point p);

class TextCache
{
  public:
    /// A read of @p area replaces every line whose bounds lie inside it,
    /// current or stale, with @p lines (which arrive current). Ids are
    /// assigned here: a line read again with the same text in nearly the same
    /// place keeps the id it had.
    void replace(const Rect &area, std::vector<CacheLine> lines);

    /// Adds lines without replacing any (overlay lines inside a moving area).
    void add(std::vector<CacheLine> lines);

    /// Lines that overlap @p changed become stale, and stay so until
    /// replaced by a read. Returns how many turned stale.
    int32_t markStale(const Rect &changed);

    /// Forgets lines whose bounds lie inside @p area (a region going moving).
    void erase(const Rect &area);

    /// The current line holding @p p, or nullptr. Stale lines never answer.
    const CacheLine *lineAt(Point p) const;

    /// Current lines overlapping @p area, in the order they were read.
    std::vector<const CacheLine *> linesIn(const Rect &area) const;

    /// Whether a stale line holds @p p: text there is being read again.
    bool staleAt(Point p) const;

    /// Whether any stale line overlaps @p area.
    bool anyStaleIn(const Rect &area) const;

    /// Every line, any state: what a job grows over.
    const std::vector<CacheLine> &all() const
    {
        return m_lines;
    }

    /// Moves lines wholly inside @p source by (dx, dy) instead of reading
    /// them again: Windows reports blocks that moved (R4). Returns how many.
    int32_t translate(const Rect &source, int32_t dx, int32_t dy);

    void clear();
    std::size_t size() const
    {
        return m_lines.size();
    }

    /// Changes whenever a line is added, replaced, turned stale, moved or
    /// forgotten: Lens Mode redraws when it changes (spec 068 R7).
    uint64_t generation() const
    {
        return m_generation;
    }

  private:
    std::vector<CacheLine> m_lines;
    uint64_t m_nextId = 1;
    uint64_t m_generation = 0;
};

} // namespace Kaiwa::ScreenText
