/**
 * @file tst_stroke_groups.cc
 * @brief The KanjiVG SVG nesting → stroke/group flattening (Jukugo D17).
 *
 * Cut's answer key comes from this parse: which strokes sit under which
 * group. The fixture is 学 as KanjiVG actually structures it — a
 * StrokePaths wrapper, an element-less positional group, nested parts,
 * and the radical group 子 owning the last three strokes.
 */
#include <gtest/gtest.h>

#include <dicts/kanji_vg_stroke_groups.hpp>

#include <string>

namespace
{
/// 学, structurally faithful to kanjivg (paths trimmed to stubs; the
/// parser reads ids and nesting, never geometry).
const char *kGakuSvg = R"kvg(<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="109" height="109" viewBox="0 0 109 109">
<g id="kvg:StrokePaths_05b66" style="fill:none;">
  <g id="kvg:05b66" kvg:element="学" xmlns:kvg="http://kanjivg.tagaini.net">
    <g id="kvg:05b66-g1" kvg:position="top">
      <g id="kvg:05b66-g2" kvg:element="&#x2E8D;" kvg:original="&#x3064;">
        <path id="kvg:05b66-s1" kvg:type="&#x3407;" d="M1,1"/>
        <path id="kvg:05b66-s2" kvg:type="&#x3407;" d="M2,2"/>
        <path id="kvg:05b66-s3" kvg:type="&#x3406;" d="M3,3"/>
      </g>
      <g id="kvg:05b66-g3" kvg:element="&#x5196;">
        <path id="kvg:05b66-s4" kvg:type="&#x3407;" d="M4,4"/>
        <path id="kvg:05b66-s5" kvg:type="&#x3416;b" d="M5,5"/>
      </g>
    </g>
    <g id="kvg:05b66-g4" kvg:element="&#x5B50;" kvg:position="bottom" kvg:radical="general">
      <path id="kvg:05b66-s6" kvg:type="&#x3416;" d="M6,6"/>
      <path id="kvg:05b66-s7" kvg:type="&#x3401;" d="M7,7"/>
      <path id="kvg:05b66-s8" kvg:type="&#x3400;" d="M8,8"/>
    </g>
  </g>
</g>
<g id="kvg:StrokeNumbers_05b66">
  <text transform="matrix(1 0 0 1 10 10)">1</text>
</g>
</svg>)kvg";
} // namespace

TEST(KanjiVgStrokeGroups, FlattensNestingIntoAncestorChains)
{
    const auto rows = DictManagement::strokeGroupsFromKanjiVgSvg(kGakuSvg);
    ASSERT_EQ(rows.size(), 8u) << "every stroke, in document order";

    // The wrapper (StrokePaths) contributes nothing; the kanji's own
    // group is 0; -gN suffixes are taken verbatim.
    EXPECT_EQ(rows[0].strokeID, "05b66-s1");
    EXPECT_EQ(rows[0].groups, ",0,1,2,");
    EXPECT_EQ(rows[3].strokeID, "05b66-s4");
    EXPECT_EQ(rows[3].groups, ",0,1,3,");
    // The radical group: exactly the last three strokes carry g4.
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const bool inRadical = rows[i].groups.find(",4,") != std::string::npos;
        EXPECT_EQ(inRadical, i >= 5) << "stroke " << rows[i].strokeID;
    }
}

TEST(KanjiVgStrokePaths, ReadsEveryStrokeInStrokeOrder)
{
    // What the card falls back to when the corpus has no KanjiVG_stroke
    // table: the same d and type, from the SVG.
    const auto paths = DictManagement::strokePathsFromKanjiVgSvg(kGakuSvg);
    ASSERT_EQ(paths.size(), 8u);
    for (std::size_t i = 0; i < paths.size(); ++i)
    {
        EXPECT_EQ(paths[i].d, "M" + std::to_string(i + 1) + "," + std::to_string(i + 1)) << "stroke " << i + 1;
    }
    EXPECT_EQ(paths[4].type, "\xE3\x90\x96"
                             "b")
        << "kvg:type, as the table stores it";
}

TEST(KanjiVgStrokePaths, OrderComesFromTheStrokeNumberNotTheDocument)
{
    const std::string svg = R"kvg(<svg xmlns="http://www.w3.org/2000/svg" xmlns:kvg="http://kanjivg.tagaini.net">
<g id="kvg:04e00"><path id="kvg:04e00-s10" d="M10"/><path id="kvg:04e00-s2" d="M2"/>
<path id="kvg:04e00-s1" d="M1"/><path id="other" d="X"/></g></svg>)kvg";
    const auto paths = DictManagement::strokePathsFromKanjiVgSvg(svg);
    ASSERT_EQ(paths.size(), 3u) << "a path without a kvg stroke id is not a stroke";
    EXPECT_EQ(paths[0].d, "M1");
    EXPECT_EQ(paths[1].d, "M2");
    EXPECT_EQ(paths[2].d, "M10") << "numeric order: s10 after s2";
    EXPECT_TRUE(DictManagement::strokePathsFromKanjiVgSvg("not xml").empty());
}

TEST(KanjiVgStrokeGroups, GarbageParsesToNothing)
{
    EXPECT_TRUE(DictManagement::strokeGroupsFromKanjiVgSvg("").empty());
    EXPECT_TRUE(DictManagement::strokeGroupsFromKanjiVgSvg("not xml at all").empty());
    EXPECT_TRUE(DictManagement::strokeGroupsFromKanjiVgSvg("<svg><g id=\"kvg:StrokeNumbers_x\"/></svg>").empty());
}
