/**
 * @file reading_strip_window.hh
 * @brief The reading strip, drawn (spec 022, US1 — task T016).
 *
 * Everything the strip DECIDES is in `reading_strip.hh` and is unit-tested
 * without a renderer. This is the other half: measure with the live font, and
 * blit. It computes no geometry beyond text measurement — where the strip
 * goes is `placeStrip`, how it wraps is `wrapTokens`, what a word's colour
 * means is `familiarityOf`, and none of those is re-decided here.
 *
 * Two calls, in this order, inside one ImGui frame:
 *
 *   desiredSize(maxWidth)   what the line wants, measured
 *   draw()                  the line, into the current ImGui window
 *
 * Measured twice rather than cached because the caller needs the size BEFORE
 * it sizes the host window and the contents AFTER — and a subtitle is a
 * handful of tokens, so the second pass is not worth a cache that could go
 * stale against a font change. What no font changes - which characters each
 * reading sits over - is worked out once, when the line is set.
 */
#pragma once

#include "reading_strip.hh"
#include <cstdint>

namespace Kaiwa::Platform
{
struct Image;
}

struct GLFWwindow;
namespace KaiwaUI
{
class HostWindow;
}

namespace KaiwaUI::Strip
{

/// Place and show the native strip host after selection hid it, without
/// taking focus from the video. Called after the strip has been measured.
void presentHost(GLFWwindow *window, const Rect &rect);

/// OCR line geometry in screen pixels, and its range in the joined subtitle.
struct SourceLine
{
    Rect box;
    std::size_t beginCp = 0;
    std::size_t endCp = 0;
    bool vertical = false;
};

/// Only the annotation ink and the original span it belongs above/beside.
struct SourceReading
{
    std::string text;
    Rect anchor;
    bool vertical = false;
    std::size_t sourceIndex = 0;
};

struct ReadingAppearance
{
    std::uint32_t color = 0xffffffffu;
    float sizePercent = 50.0f;
    bool autoContrast = true;
    bool below = false;
    float offsetX = 0, offsetY = 0;
    bool meanings = false;
    bool meaningBelow = true;
    std::uint32_t meaningColor = 0xffffffffu;
    float meaningSizePercent = 35;
    float meaningOffsetX = 0, meaningOffsetY = 0;
    bool hover = true;
};
ReadingAppearance sourceReadingAppearance();
/// Apply the recording preference; false means hide helpers during our own capture.
bool sourceReadingsExcludedFromCapture(GLFWwindow *window);
struct SourceWord
{
    std::size_t token = 0;
    Rect anchor;
    bool vertical = false;
};
struct SourceInteraction
{
    int token = -1;
    bool openCard = false;
    Rect input;
    Rect cardButton;
};
std::vector<SourceWord> sourceWords(const Line &line, const std::vector<SourceLine> &sources);
std::size_t drawSourceMeanings(const Line &line, const std::vector<SourceLine> &sources, float originX, float originY,
                               const ReadingAppearance &appearance);
SourceInteraction drawSourceWordInfo(const Line &line, const std::vector<SourceLine> &sources, float originX,
                                     float originY, const ReadingAppearance &appearance);

std::vector<SourceReading> sourceReadings(const Line &line, const std::vector<SourceLine> &sources);
/// Present the reading-only overlay in its own per-pixel transparent host.
std::size_t presentSourceReadings(KaiwaUI::HostWindow &host, const Line &line, const std::vector<SourceLine> &sources,
                                  const Rect &bounds, const ReadingAppearance &appearance = {},
                                  Kaiwa::Platform::Image *capture = nullptr, SourceInteraction *interaction = nullptr);
/// Draw only readings: no Japanese copy or background over the source text.
std::size_t drawAboveSubtitles(const Line &line, const std::vector<SourceLine> &sources, float originX, float originY,
                               const ReadingAppearance &appearance = {});

/// Hand the window the line to show. Called per OCR result and again when
/// its words come back, never per frame (research R7).
void setLine(Line line);

/// The line's translation, arrived after the line did: it is looked up
/// off the UI thread (the corpus scan alone is about 25 ms).
void setTranslation(TranslationLine translation);

/// Forget it: Watch ended, or the strip was switched off.
void clearLine();

/// Whether there is anything to draw.
bool hasLine();

/// The line currently on the strip. For the log line and for tests.
const Line &currentLine();

/**
 * @brief What the strip wants, measured with the live font.
 *
 * Wraps at @p maxWidth using `wrapTokens`, so the returned height already
 * accounts for a second row. Must be called inside an ImGui frame.
 */
Rect desiredSize(float maxWidth);

/// Lines shown under the translation while the learner points at
/// something that explains itself: the legend's swatches, or the
/// translation. Not a tooltip - an ImGui tooltip cannot leave the host
/// window, and the host is exactly the strip - so the strip grows to
/// hold it. "" hides it. Measured by desiredSize.
void setNote(std::string note);

/// What the pointer is over after a draw. The strip draws and measures;
/// watch mode decides what pointing at something means.
struct Hover
{
    int32_t token = -1;       ///< index into currentLine().tokens, or -1
    bool legend = false;      ///< the familiarity legend's swatches
    bool translation = false; ///< the translation line
};

/// Draw the line into the current ImGui window, filling it.
Hover draw();

/// The same, for a line that is not the strip's: the tour's pretend reading
/// line (spec 031 T015). @p note as setNote's.
Hover draw(const Line &line, const std::string &note = {});
Rect desiredSize(const Line &line, float maxWidth, const std::string &note = {});

/// The numbers a line is laid out with at @p fontSize (a Line's fontSize):
/// one row's height, its readings' room included (kept even where a word has
/// none), the padding, and the gap after each word. For a preview that must
/// promise what the strip will show (spec 066). Inside an ImGui frame.
struct Metrics
{
    float rowHeight = 0.0f;
    float padX = 0.0f;
    float padY = 0.0f;
    float tokenGap = 0.0f;
    float rubyScale = 0.0f; ///< a reading's size as a share of the glyphs'
};
Metrics metrics(float fontSize);

/// The font size the strip drew its words at last (spec 036), for the
/// interface tests: the source's glyph size turned into this font's size.
float lastWordSize();

} // namespace KaiwaUI::Strip
