/**
 * @file kanji_vg_stroke_groups.hpp
 * @brief Which strokes belong to which KanjiVG group (D17's Cut).
 *
 * The flat KanjiVG tables record the groups of a kanji and its strokes,
 * but not which strokes are INSIDE which group — that nesting lives only
 * in the SVG, and the game corpus ships without SVG. The Cut mechanic
 * needs exactly that mapping: the radical is a group, and the answer to
 * "select the strokes of the radical" is the set of strokes nested under
 * it (学: 子 is group g4, its strokes are s6–s8).
 *
 * So the game-corpus builder, which still has the raw SVG in front of it,
 * flattens the nesting into one small table before dropping the SVG:
 *
 *     KanjiVG_stroke_group(strokeID TEXT, groups TEXT)
 *
 * where groups is the comma-wrapped chain of group numbers above the
 * stroke (",0,1,2," for 学's s1: inside ⺍(g2), inside the top group(g1),
 * inside the kanji itself(0)). Group numbers are KanjiVG's own -gN id
 * suffixes, the same numbers KanjiVG_group.groupNUM already stores, so
 * the radical's strokes are: rows whose chain contains the groupNUM the
 * radical flag sits on.
 */
#pragma once

#include "kaiwa_api.hpp"

#include <string>
#include <vector>

namespace DictManagement
{

/// One stroke's place in the group tree: the stroke id as the DB stores
/// it ("05b66-s6") and the comma-wrapped ancestor group numbers (",0,4,").
struct KanjiVgStrokeGroup
{
    std::string strokeID;
    std::string groups;
};

/**
 * @brief Flatten one kanji's KanjiVG SVG into stroke→groups rows.
 *
 * @param svgXml The DECODED SVG text (the corpus stores it base64-coded).
 * @return One row per stroke in document order; empty when the text does
 *         not parse or holds no kvg strokes. The StrokeNumbers section
 *         and the StrokePaths wrapper are transparent — only groups with
 *         a kvg id (bare = 0, -gN = N) count as ancestors.
 */
KAIWA_API std::vector<KanjiVgStrokeGroup> strokeGroupsFromKanjiVgSvg(const std::string &svgXml);

/// One stroke's drawing, as the KanjiVG_stroke table stores it: the SVG
/// path data and KanjiVG's stroke type.
struct KanjiVgStrokePath
{
    std::string d;
    std::string type;
};

/**
 * @brief One kanji's strokes, in stroke order, read from its KanjiVG SVG.
 *
 * The same data as the KanjiVG_stroke table, for a corpus built before
 * that table existed or missing a kanji from it: the word card drew no
 * stroke order at all there (field report, 2026-09-24).
 * @param svgXml The DECODED SVG text.
 * @return Ordered by the stroke number in each path's id (-s1, -s2, ...);
 *         empty when the text does not parse or holds no kvg strokes.
 */
KAIWA_API std::vector<KanjiVgStrokePath> strokePathsFromKanjiVgSvg(const std::string &svgXml);

} // namespace DictManagement
