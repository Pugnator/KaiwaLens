/**
 * @file jtext_layout.cc
 * @brief Words to glyph cells and word rectangles, in either writing
 *        direction (spec 025, T008 horizontal, T033 vertical).
 */

#include "jtext_layout.hpp"

#include "metrics/profiler.hpp"

#include <algorithm>
#include <cmath>

namespace JText
{

std::vector<uint32_t> codepoints(std::string_view utf8)
{
    std::vector<uint32_t> out;
    out.reserve(utf8.size());
    std::size_t i = 0;
    while (i < utf8.size())
    {
        const auto lead = static_cast<unsigned char>(utf8[i]);
        std::size_t length = 1;
        uint32_t cp = lead;
        if (lead >= 0xF0)
        {
            length = 4;
            cp = lead & 0x07u;
        }
        else if (lead >= 0xE0)
        {
            length = 3;
            cp = lead & 0x0Fu;
        }
        else if (lead >= 0xC0)
        {
            length = 2;
            cp = lead & 0x1Fu;
        }
        if (i + length > utf8.size())
        {
            break;
        }
        for (std::size_t k = 1; k < length; ++k)
        {
            cp = (cp << 6) | (static_cast<unsigned char>(utf8[i + k]) & 0x3Fu);
        }
        out.push_back(cp);
        i += length;
    }
    return out;
}

namespace
{

/// How far past the wrap a line may run and still count as fitting: float
/// rounding, not layout. Ten glyphs of a measured em of 32.0001 px are a
/// 320 px column, and broke after nine without it (spec 025 T031).
constexpr float kWrapSlack = 0.01f;

/// One glyph of a token with where its bytes are, so a run can be handed
/// back to the renderer as a substring.
struct Glyph
{
    uint32_t codepoint = 0;
    int byteBegin = 0;
    int byteEnd = 0;
    float advance = 0.0f; ///< Along the writing direction, at the layout's size.
};

/// UTF-8 of one codepoint, for measuring a substitute the text does not hold.
std::string utf8Of(uint32_t cp)
{
    std::string out;
    if (cp < 0x80)
    {
        out += static_cast<char>(cp);
    }
    else if (cp < 0x800)
    {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
    else if (cp < 0x10000)
    {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
    else
    {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
    return out;
}

/// @p vertical: a glyph drawn as its vertical presentation form is measured
/// as that form. The source's own advance is the horizontal one - 536 units
/// for the en dash, 894 for the em dash, where their forms are a full em -
/// and measuring by it shortened their cells and pulled every glyph after
/// them up the column (spec 025 T031, the dashes set).
std::vector<Glyph> glyphsOf(std::string_view text, const Measure &measure, float size, bool vertical = false)
{
    std::vector<Glyph> out;
    std::size_t i = 0;
    while (i < text.size())
    {
        const auto lead = static_cast<unsigned char>(text[i]);
        std::size_t length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
        if (i + length > text.size())
        {
            break;
        }
        Glyph g;
        g.byteBegin = static_cast<int>(i);
        g.byteEnd = static_cast<int>(i + length);
        g.codepoint = codepoints(text.substr(i, length)).front();
        const VerticalFormEntry form = vertical ? verticalForm(g.codepoint) : VerticalFormEntry{};
        g.advance = form.form == VerticalForm::Substitute ? measure.width(utf8Of(form.substitute), size)
                                                          : measure.width(text.substr(i, length), size);
        out.push_back(g);
        i += length;
    }
    return out;
}

/// A word measured: its glyphs, and its ruby segments with the extent each
/// covers along the writing direction (a wide ruby widens its base run, as
/// the card's headline does: the kanji sits under the middle of its reading).
struct MeasuredWord
{
    std::vector<Glyph> glyphs;
    /// Offset of each glyph along the writing direction, from the word's start.
    std::vector<float> glyphAt;
    float length = 0.0f;
    std::vector<Nihongo::FuriganaSegment> rubySegments;
    /// Offset and extent of each ruby segment's base run, and of its ruby text.
    std::vector<float> segmentAt, segmentExtent, rubyAt;
};

MeasuredWord measureWord(const Token &token, const Measure &measure, float size, float rubyScale, bool vertical = false)
{
    MeasuredWord w;
    w.glyphs = glyphsOf(token.text, measure, size, vertical);
    w.glyphAt.resize(w.glyphs.size(), 0.0f);
    if (token.ruby.empty() && token.rubySegments.empty())
    {
        float pen = 0.0f;
        for (std::size_t i = 0; i < w.glyphs.size(); ++i)
        {
            w.glyphAt[i] = pen;
            pen += w.glyphs[i].advance;
        }
        w.length = pen;
        return w;
    }
    w.rubySegments =
        token.rubySegments.empty() ? Nihongo::distributeFurigana(token.text, token.ruby) : token.rubySegments;
    float pen = 0.0f;
    std::size_t glyph = 0;
    for (const auto &segment : w.rubySegments)
    {
        const std::size_t count = codepoints(segment.text).size();
        float baseWidth = 0.0f;
        for (std::size_t k = 0; k < count && glyph + k < w.glyphs.size(); ++k)
        {
            baseWidth += w.glyphs[glyph + k].advance;
        }
        const float rubyWidth = segment.furigana.empty() ? 0.0f : measure.width(segment.furigana, size * rubyScale);
        const float column = (std::max)(baseWidth, rubyWidth);
        // Both centred within the column, so a reading wider than its kanji
        // shifts the kanji under the middle of it rather than overlapping
        // the neighbour.
        const float baseStart = pen + (column - baseWidth) * 0.5f;
        float glyphPen = baseStart;
        for (std::size_t k = 0; k < count && glyph < w.glyphs.size(); ++k, ++glyph)
        {
            w.glyphAt[glyph] = glyphPen;
            glyphPen += w.glyphs[glyph].advance;
        }
        w.segmentAt.push_back(pen);
        w.segmentExtent.push_back(column);
        w.rubyAt.push_back(segment.furigana.empty() ? baseStart : pen + (column - rubyWidth) * 0.5f);
        pen += column;
    }
    // Glyphs the segments did not cover (a reading shorter than the word):
    // appended in order, so nothing is lost.
    for (; glyph < w.glyphs.size(); ++glyph)
    {
        w.glyphAt[glyph] = pen;
        pen += w.glyphs[glyph].advance;
    }
    w.length = pen;
    return w;
}

bool anyRuby(const std::vector<Token> &tokens)
{
    return std::any_of(tokens.begin(), tokens.end(),
                       [](const Token &t)
                       {
                           if (!t.ruby.empty())
                           {
                               return true;
                           }
                           return std::any_of(t.rubySegments.begin(), t.rubySegments.end(),
                                              [](const auto &s) { return !s.furigana.empty(); });
                       });
}

/// Rows left to right, top to bottom.
Layout layoutHorizontal(const Request &r, const Measure &m, float size)
{
    Layout out;
    out.direction = Direction::Horizontal;
    out.fontSize = size;
    out.rubyScale = r.rubyScale;
    const float lineH = size * m.lineHeight;
    const float rubyBand = anyRuby(r.tokens) ? size * r.rubyScale * m.lineHeight + r.lineGap : 0.0f;
    const float rowStride = rubyBand + lineH + r.lineGap;

    float penX = 0.0f;
    int row = 0;
    float widest = 0.0f;

    const auto rowTop = [&](int line) { return static_cast<float>(line) * rowStride; };
    const auto newRow = [&]
    {
        widest = (std::max)(widest, penX);
        penX = 0.0f;
        ++row;
    };

    for (std::size_t t = 0; t < r.tokens.size(); ++t)
    {
        const Token &token = r.tokens[t];
        const MeasuredWord w = measureWord(token, m, size, r.rubyScale);
        if (w.glyphs.empty())
        {
            continue;
        }
        float gap = penX > 0.0f ? r.wordGap : 0.0f;
        const bool breaks = r.wrap > 0.0f && w.length > r.wrap + kWrapSlack;
        if (r.wrap > 0.0f && penX > 0.0f && penX + gap + w.length > r.wrap + kWrapSlack && !breaks)
        {
            newRow();
            gap = 0.0f;
        }

        if (!breaks)
        {
            const float start = penX + gap;
            for (std::size_t g = 0; g < w.glyphs.size(); ++g)
            {
                Cell cell;
                cell.token = static_cast<int>(t);
                cell.codepoint = w.glyphs[g].codepoint;
                cell.byteBegin = w.glyphs[g].byteBegin;
                cell.byteEnd = w.glyphs[g].byteEnd;
                cell.pos = {start + w.glyphAt[g], rowTop(row) + rubyBand};
                cell.size = {w.glyphs[g].advance, lineH};
                cell.line = row;
                out.cells.push_back(cell);
            }
            if (!w.rubySegments.empty())
            {
                RubyRun run;
                run.token = static_cast<int>(t);
                run.segments = w.rubySegments;
                for (std::size_t s = 0; s < w.rubySegments.size(); ++s)
                {
                    run.positions.push_back({start + w.rubyAt[s], rowTop(row)});
                }
                out.ruby.push_back(std::move(run));
            }
            out.words.push_back(
                {static_cast<int>(t), {start, rowTop(row)}, {start + w.length, rowTop(row) + rubyBand + lineH}, row});
            penX = start + w.length;
            continue;
        }

        // A word longer than the line on its own: glyph by glyph, breaking
        // where the next glyph would cross the wrap, both parts keeping the
        // word's index. Its ruby, if any, goes with the first part.
        float partStart = penX + gap;
        float pen = partStart;
        int partRow = row;
        bool first = true;
        for (std::size_t g = 0; g < w.glyphs.size(); ++g)
        {
            const float advance = w.glyphs[g].advance;
            if (pen > partStart && pen + advance > r.wrap + kWrapSlack)
            {
                out.words.push_back({static_cast<int>(t),
                                     {partStart, rowTop(partRow)},
                                     {pen, rowTop(partRow) + rubyBand + lineH},
                                     partRow});
                newRow();
                partRow = row;
                partStart = 0.0f;
                pen = 0.0f;
            }
            Cell cell;
            cell.token = static_cast<int>(t);
            cell.codepoint = w.glyphs[g].codepoint;
            cell.byteBegin = w.glyphs[g].byteBegin;
            cell.byteEnd = w.glyphs[g].byteEnd;
            cell.pos = {pen, rowTop(partRow) + rubyBand};
            cell.size = {advance, lineH};
            cell.line = partRow;
            out.cells.push_back(cell);
            if (first && !w.rubySegments.empty())
            {
                RubyRun run;
                run.token = static_cast<int>(t);
                run.segments = w.rubySegments;
                for (std::size_t s = 0; s < w.rubySegments.size(); ++s)
                {
                    run.positions.push_back({partStart + w.rubyAt[s], rowTop(partRow)});
                }
                out.ruby.push_back(std::move(run));
            }
            first = false;
            pen += advance;
        }
        out.words.push_back(
            {static_cast<int>(t), {partStart, rowTop(partRow)}, {pen, rowTop(partRow) + rubyBand + lineH}, partRow});
        penX = pen;
    }
    widest = (std::max)(widest, penX);
    out.lines = out.cells.empty() ? 0 : row + 1;
    out.size = {widest, out.lines > 0 ? static_cast<float>(out.lines) * rowStride - r.lineGap : 0.0f};
    return out;
}

/// Columns top to bottom, right to left. Laid out with columns numbered in
/// reading order, then mirrored so column 0 is the rightmost.
Layout layoutVertical(const Request &r, const Measure &m, float size)
{
    Layout out;
    out.direction = Direction::Vertical;
    out.fontSize = size;
    out.rubyScale = r.rubyScale;
    const float colW = size * m.em; // a column is one em wide: a full-width glyph's square
    const float rubyBand = anyRuby(r.tokens) ? colW * r.rubyScale + r.lineGap : 0.0f;
    const float colStride = colW + rubyBand + r.lineGap;

    float penY = 0.0f;
    int col = 0;
    float tallest = 0.0f;
    const auto newCol = [&]
    {
        tallest = (std::max)(tallest, penY);
        penY = 0.0f;
        ++col;
    };

    // Positions are recorded with x = column index; mirrored at the end.
    const auto place = [&](int t, const Glyph &g, float y, int column)
    {
        Cell cell;
        cell.token = t;
        cell.codepoint = g.codepoint;
        cell.byteBegin = g.byteBegin;
        cell.byteEnd = g.byteEnd;
        cell.pos = {static_cast<float>(column), y};
        cell.size = {colW, g.advance};
        cell.line = column;
        const VerticalFormEntry form = verticalForm(g.codepoint);
        cell.form = form.form;
        if (form.form == VerticalForm::Substitute)
        {
            cell.codepoint = form.substitute;
        }
        else if (form.form == VerticalForm::Rotate)
        {
            cell.rotate = true;
        }
        out.cells.push_back(cell);
    };

    for (std::size_t t = 0; t < r.tokens.size(); ++t)
    {
        const Token &token = r.tokens[t];
        const MeasuredWord w = measureWord(token, m, size, r.rubyScale, /*vertical=*/true);
        if (w.glyphs.empty())
        {
            continue;
        }
        float gap = penY > 0.0f ? r.wordGap : 0.0f;
        const bool breaks = r.wrap > 0.0f && w.length > r.wrap + kWrapSlack;
        if (r.wrap > 0.0f && penY > 0.0f && penY + gap + w.length > r.wrap + kWrapSlack && !breaks)
        {
            newCol();
            gap = 0.0f;
        }
        if (!breaks)
        {
            const float start = penY + gap;
            for (std::size_t g = 0; g < w.glyphs.size(); ++g)
            {
                place(static_cast<int>(t), w.glyphs[g], start + w.glyphAt[g], col);
            }
            if (!w.rubySegments.empty())
            {
                RubyRun run;
                run.token = static_cast<int>(t);
                run.segments = w.rubySegments;
                for (std::size_t s = 0; s < w.rubySegments.size(); ++s)
                {
                    run.positions.push_back({static_cast<float>(col), start + w.rubyAt[s]});
                }
                out.ruby.push_back(std::move(run));
            }
            out.words.push_back({static_cast<int>(t),
                                 {static_cast<float>(col), start},
                                 {static_cast<float>(col), start + w.length},
                                 col});
            penY = start + w.length;
            continue;
        }
        float partStart = penY + gap;
        float pen = partStart;
        int partCol = col;
        bool first = true;
        for (std::size_t g = 0; g < w.glyphs.size(); ++g)
        {
            const float advance = w.glyphs[g].advance;
            if (pen > partStart && pen + advance > r.wrap + kWrapSlack)
            {
                out.words.push_back({static_cast<int>(t),
                                     {static_cast<float>(partCol), partStart},
                                     {static_cast<float>(partCol), pen},
                                     partCol});
                newCol();
                partCol = col;
                partStart = 0.0f;
                pen = 0.0f;
            }
            place(static_cast<int>(t), w.glyphs[g], pen, partCol);
            if (first && !w.rubySegments.empty())
            {
                RubyRun run;
                run.token = static_cast<int>(t);
                run.segments = w.rubySegments;
                for (std::size_t s = 0; s < w.rubySegments.size(); ++s)
                {
                    run.positions.push_back({static_cast<float>(partCol), partStart + w.rubyAt[s]});
                }
                out.ruby.push_back(std::move(run));
            }
            first = false;
            pen += advance;
        }
        out.words.push_back({static_cast<int>(t),
                             {static_cast<float>(partCol), partStart},
                             {static_cast<float>(partCol), pen},
                             partCol});
        penY = pen;
    }
    tallest = (std::max)(tallest, penY);
    out.lines = out.cells.empty() ? 0 : col + 1;

    // Mirror: column c sits at x = (lines - 1 - c) * stride; ruby to its right.
    const auto columnX = [&](float c) { return static_cast<float>(out.lines - 1) * colStride - c * colStride; };
    for (auto &cell : out.cells)
    {
        cell.pos.x = columnX(cell.pos.x);
        if (cell.form == VerticalForm::Offset)
        {
            cell.pos.x += kSmallKanaOffset * colW;
            cell.pos.y -= kSmallKanaOffset * colW;
        }
    }
    for (auto &word : out.words)
    {
        const float x = columnX(word.min.x);
        word.min.x = x;
        word.max.x = x + colW + rubyBand;
    }
    for (auto &run : out.ruby)
    {
        for (auto &p : run.positions)
        {
            p.x = columnX(p.x) + colW + r.lineGap;
        }
    }
    out.size = {out.lines > 0 ? static_cast<float>(out.lines) * colStride - r.lineGap : 0.0f, tallest};
    return out;
}

Layout at(const Request &r, const Measure &m, float size)
{
    return r.direction == Direction::Vertical ? layoutVertical(r, m, size) : layoutHorizontal(r, m, size);
}

/// Whether any word had to break inside itself: a fit that needs that is
/// not a fit, the popups' boxes hold whole words.
bool breaksAWord(const Layout &l)
{
    for (std::size_t i = 1; i < l.words.size(); ++i)
    {
        if (l.words[i].token == l.words[i - 1].token)
        {
            return true;
        }
    }
    return false;
}

} // namespace

Layout layout(const Request &request, const Measure &measure)
{
    RECORD_CALL();
    if (!measure.width)
    {
        return {};
    }
    if (request.fontSize > 0.0f || (request.fit.x <= 0.0f && request.fit.y <= 0.0f))
    {
        return at(request, measure, request.fontSize > 0.0f ? request.fontSize : 1.0f);
    }

    // Fit a box: the largest size, in 0.5 px steps, at which the words fit.
    // The cross-axis extent bounds the first guess (a row can be no taller
    // than the box, ruby band included); the box's length is the wrap when
    // the caller gave none. [H] the step and the 4 px floor.
    Request fitted = request;
    const bool vertical = request.direction == Direction::Vertical;
    if (fitted.wrap <= 0.0f)
    {
        fitted.wrap = vertical ? request.fit.y : request.fit.x;
    }
    const float rubyFactor = anyRuby(request.tokens) ? 1.0f + request.rubyScale : 1.0f;
    const float cross = vertical ? request.fit.x : request.fit.y;
    // Across a row the extent is a line; across a column, an em.
    const float perSize = vertical ? (measure.em > 0.0f ? measure.em : 1.0f) : measure.lineHeight;
    float size = std::floor((cross / (rubyFactor * perSize)) * 2.0f) * 0.5f;
    constexpr float kFloor = 4.0f;
    size = (std::max)(size, kFloor);
    Layout best = at(fitted, measure, size);
    while (size > kFloor &&
           (best.size.x > request.fit.x + 0.01f || best.size.y > request.fit.y + 0.01f || breaksAWord(best)))
    {
        size -= 0.5f;
        best = at(fitted, measure, size);
    }
    return best;
}

} // namespace JText
