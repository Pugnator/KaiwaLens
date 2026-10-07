/**
 * @file tst_ac_note_type.cc
 * @brief The KaiwaLens note type and the text that goes into its fields.
 */

#include <cstdint>
#include <gtest/gtest.h>
#include "nihongo/anki/ac_note_type.hh"
#include "nihongo/anki/ac_protocol.hh"
#include "nihongo/anki/ac_json.hh"

using namespace Anki;

TEST(AcNoteType, TheNoteTypeHasTheFieldsItsTemplatesUse)
{
    const NoteTypeSpec spec = kaiwaNoteType();
    EXPECT_EQ(spec.name, "KaiwaLens Vocab");
    ASSERT_FALSE(spec.fields.empty());
    EXPECT_EQ(spec.fields.front(), "Expression"); // the sort field, and what duplicates are checked by
    ASSERT_EQ(spec.templates.size(), 1u);
    for (const auto &field : spec.fields)
    {
        const std::string used = "{{" + field + "}}";
        const std::string filtered = "{{furigana:" + field + "}}";
        const auto &card = spec.templates.front();
        EXPECT_TRUE(card.front.contains(used) || card.back.contains(used) || card.back.contains(filtered) ||
                    field == "Reading")
            << field << " is in the note but on no side of the card";
    }
    EXPECT_TRUE(spec.templates.front().front.contains("lang=\"ja\""));
    EXPECT_TRUE(spec.css.contains(".nightMode"));
}

TEST(AcNoteType, CreateModelCarriesFieldsStylingAndTheCard)
{
    const NoteTypeSpec spec = kaiwaNoteType();
    const auto parsed = parseJson(buildCreateModelRequest(spec));
    ASSERT_TRUE(parsed.has_value());
    const auto &request = *parsed;
    EXPECT_EQ(request["action"].asString(), "createModel");
    const auto &params = request["params"];
    EXPECT_EQ(params["modelName"].asString(), "KaiwaLens Vocab");
    ASSERT_EQ(params["inOrderFields"].size(), spec.fields.size());
    EXPECT_EQ(params["inOrderFields"][0].asString(), "Expression");
    EXPECT_EQ(params["css"].asString(), spec.css);
    EXPECT_FALSE(params["isCloze"].asBool());
    ASSERT_EQ(params["cardTemplates"].size(), 1u);
    EXPECT_EQ(params["cardTemplates"][0]["Name"].asString(), "Recognition");
    EXPECT_EQ(params["cardTemplates"][0]["Back"].asString(), spec.templates.front().back);
}

TEST(AcNoteType, DictionaryTextIsEscaped)
{
    EXPECT_EQ(escapeHtml("a <b> & \"c\" 'd'"), "a &lt;b&gt; &amp; &quot;c&quot; &#39;d&#39;");
    EXPECT_EQ(escapeHtml("天気予報"), "天気予報");
}

TEST(AcNoteType, FuriganaIsInAnkisBracketSyntax)
{
    EXPECT_EQ(bracketFurigana("降る", "ふる"), "降[ふ]る");
    EXPECT_EQ(bracketFurigana("天気予報", "てんきよほう"), "天気予報[てんきよほう]");
    // A bracketed run after other text starts after a space, or Anki's
    // filter would read お as part of the run.
    EXPECT_EQ(bracketFurigana("お茶", "おちゃ"), "お 茶[ちゃ]");
    // Nothing to read over: no field, so the card shows the word itself.
    EXPECT_EQ(bracketFurigana("ありがとう", "ありがとう"), "");
    EXPECT_EQ(bracketFurigana("天気", ""), "");
}

TEST(AcNoteType, OneSenseIsALineSeveralAreAList)
{
    EXPECT_EQ(meaningsHtml({{"weather forecast", "weather report"}}), "weather forecast; weather report");
    EXPECT_EQ(meaningsHtml({{"to fall"}, {"to come down", ""}, {}}),
              "<ol><li>to fall</li><li>to come down</li></ol>");
    EXPECT_EQ(meaningsHtml({{"rock & roll"}}), "rock &amp; roll");
    EXPECT_EQ(meaningsHtml({}), "");
}

TEST(AcNoteType, TheExampleMarksTheWordAsItAppears)
{
    EXPECT_EQ(markedSentence("天気予報によると、明日は雨が降るそうだ。", {"天気予報"}),
              "<span class=\"kl-mark\">天気予報</span>によると、明日は雨が降るそうだ。");
    // Examples conjugate: the scanned form is tried after the dictionary form.
    EXPECT_EQ(markedSentence("雨が降った。", {"降る", "降っ"}), "雨が<span class=\"kl-mark\">降っ</span>た。");
    EXPECT_EQ(markedSentence("a < b", {"降る"}), "a &lt; b");
    EXPECT_EQ(markedSentence("雨", {"", "雪"}), "雨");
}

TEST(AcNoteType, SearchTermsMatchAsWritten)
{
    EXPECT_EQ(escapeSearch("天気"), "天気");
    EXPECT_EQ(escapeSearch(R"(a*b_c"d\e)"), R"(a\*b\_c\"d\\e)");
}

TEST(AcNoteType, LevelsAreNamedTheJlptWay)
{
    EXPECT_EQ(jlptLabel(4), "N4");
    EXPECT_EQ(jlptLabel(1), "N1");
    EXPECT_EQ(jlptLabel(0), "");
    EXPECT_EQ(jlptLabel(6), "");
}
