/**
 * @file kanji_strokes.hh
 * @brief KanjiVG stroke paths as drawable polylines (#194).
 *
 * KanjiVG describes every kanji as ordered SVG paths in a 109×109 viewBox —
 * one path per stroke, in the order a person writes them. That order is the
 * feature: a learner shown 食 as fourteen simultaneous lines has been shown a
 * picture, not how to write it.
 *
 * ImGui has no SVG. What it has is AddPolyline, so the work is a path parser
 * and a bézier flattener. The corpus data keeps it small: across all 79,865
 * stroke paths the command alphabet is exactly {M, m, C, c, S, s} — moveto,
 * cubic, smooth cubic — so this parses precisely that and refuses anything
 * else, rather than carrying half an SVG engine for inputs that cannot occur.
 * (The full-file SVG column also holds Z/L/H/V in its DTD, but the per-stroke
 * paths never use them; verified against the imported table, not the spec.)
 *
 * Coordinates are left in KanjiVG's own 109×109 space. Scaling to a widget
 * is one multiply the caller does; baking a size in here would mean a cache
 * per size.
 */

#pragma once

#include "kaiwa_api.hh"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Nihongo
{

/// One point in KanjiVG's 109×109 coordinate space.
struct StrokePoint
{
    float x = 0.0f;
    float y = 0.0f;
};

/// One stroke, flattened to a polyline in writing order.
struct KanjiStroke
{
    /// Polyline approximating the stroke's curve, in path order — the first
    /// point is where the pen lands, which is where a stroke-order hint or
    /// number belongs.
    std::vector<StrokePoint> points;

    /// KanjiVG's stroke-type annotation (㇐, ㇑, ㇒ …) when present. Kept
    /// verbatim; it names the CJK stroke shape and is useful for a legend.
    std::string type;
};

/// KanjiVG's canvas is a fixed 109×109 viewBox; every coordinate in every
/// stroke is relative to it. Callers scale by (size / kKanjiVgViewBox).
inline constexpr float kKanjiVgViewBox = 109.0f;

/**
 * @brief Flatten one SVG path `d` attribute into a polyline.
 *
 * Accepts the KanjiVG alphabet only: M/m (moveto), C/c (cubic bézier),
 * S/s (smooth cubic, control point reflected from the previous segment).
 * Numbers may be separated by commas, whitespace, or nothing at all before a
 * minus sign — "3.93-0.97" is two numbers, which is the detail that breaks
 * naive tokenisers.
 *
 * @param d SVG path data, e.g. "M52.75,10.5c0.11,0.98-0.19,2.67…".
 * @param segmentsPerCurve Straight segments approximating each cubic. 16
 *        keeps the error well under a pixel at typical widget sizes.
 * @return The polyline, or empty when @p d is empty, malformed, or uses a
 *         command outside the alphabet — a wrong-looking stroke teaches a
 *         learner something false, so refusal beats approximation.
 */
KAIWA_API std::vector<StrokePoint> flattenSvgPath(std::string_view d, int32_t segmentsPerCurve = 16);

/**
 * @brief All strokes of one kanji, in writing order, ready to draw.
 *
 * @param strokePaths The `d` attributes in stroke order (what
 *        DictSearch::GRAPHICS::stroke_paths_by_cp returns).
 * @param strokeTypes Parallel type annotations; may be shorter or empty.
 * @return One entry per parseable path. A malformed path is skipped rather
 *         than aborting the kanji: twelve good strokes and a gap is more
 *         useful than nothing, and the gap is visible enough to be reported.
 */
KAIWA_API std::vector<KanjiStroke> buildKanjiStrokes(const std::vector<std::string> &strokePaths,
                                                     const std::vector<std::string> &strokeTypes = {},
                                                     int32_t segmentsPerCurve = 16);

/**
 * @brief Where each stroke's order number goes: the centre of its label, in
 *        KanjiVG's 109×109 space, one per stroke.
 *
 * Beside the pen-down point, on the side the stroke does NOT set off
 * towards - behind a horizontal stroke's start, above a vertical one's -
 * in the clearest free space around it, inside the canvas, and apart from
 * the labels already placed. A fixed up-left nudge (what this replaced) put
 * 大's "1" off the canvas's left edge and its "3" on the crossing it
 * starts from.
 *
 * @param labelRadius Half the label's extent, in viewBox units: the caller
 *        knows its text size and the scale.
 */
KAIWA_API std::vector<StrokePoint> placeStrokeNumbers(const std::vector<KanjiStroke> &strokes, float labelRadius);

/**
 * @brief The drawing as it stands @p strokesDone strokes into its stroke
 *        order (spec 032 T039, spec 010 D001-D003): the whole strokes before
 *        it, then the next stroke drawn from its start as far as the
 *        fraction says, measured along its length, the way a pen moves.
 *
 * 2.5 is two whole strokes and half the third. The value is clamped to
 * 0..strokes.size(); a cut stroke ends on an interpolated point and keeps
 * its type. Geometry only: which order the strokes come in is the data's.
 */
KAIWA_API std::vector<KanjiStroke> partialStrokes(const std::vector<KanjiStroke> &strokes, double strokesDone);

} // namespace Nihongo
