/**
 * @file tst_conjugation_tables.cc
 * @brief The analyzer's conjugation tables and its generated-form match,
 *        row by row, with no dictionary (AGENTS.md: all language rules go
 *        through Lua).
 *
 * Which class a part of speech makes a word, which forms that class shows,
 * in which order, under which names, the grammar each carries, and what the
 * word card calls a form come from inflection/conjugation_tables.lua. Until
 * 2026-09-30 WordAnalyzer and the card held the same rules in C++. These
 * cases were recorded from that C++ before it went; the Lua tables
 * reproduce every one, so the move changed nothing a learner sees.
 *
 * Adjectives ask JMdict whether a word is one of them. The fixture answers
 * for 高い and 静か through a stand-in JmdictSearch and passes every other
 * question to the real one, so the suite needs no corpus. いい needs no
 * dictionary at all.
 */
#include <gtest/gtest.h>

#include "luabind/lua_context.hh"
#include "nihongo/grammar/conjugation_tables.hh"
#include "nihongo/grammar/word_analyzer.hh"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
using Grammar::ConjugationForm;
using Grammar::ConjugationInfo;
using Grammar::WordAnalyzer;
using Row = std::pair<std::string, std::string>; // label, form

class ConjugationTables : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        // Two words JMdict would confirm as adjectives, and nothing else.
        runLua(R"LUA(
local real = JmdictSearch
kaiwa_test_real_jmdict = real
local ids = {["高い"] = {900001}, ["静か"] = {900002}}
local pos = {[900001] = {"adjective (keiyoushi)"},
             [900002] = {"adjectival nouns or quasi-adjectives (keiyodoshi)"}}
-- Called as JmdictSearch:IDbyKanji(w) and as JmdictSearch.IDbyKanji(w): the
-- word is the last argument either way.
local function last(...) return (select(select("#", ...), ...)) end
JmdictSearch = setmetatable({
    IDbyKanji = function(...) return ids[last(...)] or real.IDbyKanji(...) end,
    posByID = function(...) return pos[last(...)] or real.posByID(...) end,
}, {__index = real})
)LUA");
    }

    void TearDown() override
    {
        runLua("JmdictSearch = kaiwa_test_real_jmdict; kaiwa_test_real_jmdict = nil");
    }

    static void runLua(const char *code)
    {
        LuaScripting::LuaLock lock(LuaScripting::LuaContextManager::getInstance().stateMutex());
        auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
        if (luaL_dostring(L, code) != 0)
        {
            const std::string error = lua_tostring(L, -1);
            lua_pop(L, 1);
            FAIL() << error;
        }
    }

    std::vector<Row> table(const std::string &word, const std::string &pos) const
    {
        std::vector<Row> rows;
        for (const ConjugationForm &form : analyzer_.conjugationTable(word, pos))
        {
            rows.emplace_back(form.form_label, form.conjugation);
        }
        return rows;
    }

    WordAnalyzer analyzer_;
};

TEST_F(ConjugationTables, VerbTables)
{
    EXPECT_EQ(table("食べる", "Ichidan verb"), (std::vector<Row>{{"dictionary form", "食べる"},
                                                                 {"plain past", "食べた"},
                                                                 {"plain negative", "食べない"},
                                                                 {"past negative", "食べなかった"},
                                                                 {"polite present", "食べます"},
                                                                 {"te-form", "食べて"},
                                                                 {"potential", "食べられる"},
                                                                 {"passive", "食べられる"},
                                                                 {"causative", "食べさせる"}}));
    EXPECT_EQ(table("書く", "Godan verb"), (std::vector<Row>{{"dictionary form", "書く"},
                                                             {"plain past", "書いた"},
                                                             {"plain negative", "書かない"},
                                                             {"past negative", "書かなかった"},
                                                             {"polite present", "書きます"},
                                                             {"te-form", "書いて"},
                                                             {"potential", "書ける"},
                                                             {"passive", "書かれる"},
                                                             {"causative", "書かせる"}}));
    // 行く's past and te-form are its own (行った, 行って).
    EXPECT_EQ(table("行く", "Godan verb"), (std::vector<Row>{{"dictionary form", "行く"},
                                                             {"plain past", "行った"},
                                                             {"plain negative", "行かない"},
                                                             {"past negative", "行かなかった"},
                                                             {"polite present", "行きます"},
                                                             {"te-form", "行って"},
                                                             {"potential", "行ける"},
                                                             {"passive", "行かれる"},
                                                             {"causative", "行かせる"}}));
    // A godan verb in る conjugates as a godan verb. Until 2026-09-30 every
    // verb went to the ichidan class first, which takes any word in る:
    // 分かる came out as 分かた, 分かない.
    EXPECT_EQ(table("分かる", "Godan verb"), (std::vector<Row>{{"dictionary form", "分かる"},
                                                               {"plain past", "分かった"},
                                                               {"plain negative", "分からない"},
                                                               {"past negative", "分からなかった"},
                                                               {"polite present", "分かります"},
                                                               {"te-form", "分かって"},
                                                               {"potential", "分かれる"},
                                                               {"passive", "分かられる"},
                                                               {"causative", "分からせる"}}));
    // する and its compounds by the irregular class (before: すた, すない).
    // No potential row: する's potential is できる, a verb of its own.
    EXPECT_EQ(table("する", "Irregular verb"), (std::vector<Row>{{"dictionary form", "する"},
                                                                 {"plain past", "した"},
                                                                 {"plain negative", "しない"},
                                                                 {"past negative", "しなかった"},
                                                                 {"polite present", "します"},
                                                                 {"te-form", "して"},
                                                                 {"passive", "される"},
                                                                 {"causative", "させる"}}));
    EXPECT_EQ(table("勉強する", "Irregular verb"), (std::vector<Row>{{"dictionary form", "勉強する"},
                                                                     {"plain past", "勉強した"},
                                                                     {"plain negative", "勉強しない"},
                                                                     {"past negative", "勉強しなかった"},
                                                                     {"polite present", "勉強します"},
                                                                     {"te-form", "勉強して"},
                                                                     {"passive", "勉強される"},
                                                                     {"causative", "勉強させる"}}));
    EXPECT_EQ(table("くる", "Irregular verb"), (std::vector<Row>{{"dictionary form", "くる"},
                                                                 {"plain past", "きた"},
                                                                 {"plain negative", "こない"},
                                                                 {"past negative", "こなかった"},
                                                                 {"polite present", "きます"},
                                                                 {"te-form", "きて"},
                                                                 {"passive", "こられる"},
                                                                 {"causative", "こさせる"}}));
    // A word the irregular class does not take goes to the ichidan and godan
    // classes, as before: 来る in kanji conjugates like an ichidan verb in
    // writing.
    EXPECT_EQ(table("来る", "Irregular verb"), (std::vector<Row>{{"dictionary form", "来る"},
                                                                 {"plain past", "来た"},
                                                                 {"plain negative", "来ない"},
                                                                 {"past negative", "来なかった"},
                                                                 {"polite present", "来ます"},
                                                                 {"te-form", "来て"},
                                                                 {"potential", "来られる"},
                                                                 {"passive", "来られる"},
                                                                 {"causative", "来させる"}}));
    // 死ぬ is godan only: the ichidan class's classical nidan list, which
    // claimed it (死た), is gone (review, 2026-10-01).
    EXPECT_EQ(table("死ぬ", "Godan verb"), (std::vector<Row>{{"dictionary form", "死ぬ"},
                                                             {"plain past", "死んだ"},
                                                             {"plain negative", "死なない"},
                                                             {"past negative", "死ななかった"},
                                                             {"polite present", "死にます"},
                                                             {"te-form", "死んで"},
                                                             {"potential", "死ねる"},
                                                             {"passive", "死なれる"},
                                                             {"causative", "死なせる"}}));
}

TEST_F(ConjugationTables, AdjectiveTables)
{
    // An adjective's table names the tense grid by tense alone.
    EXPECT_EQ(table("高い", "I-adjective"), (std::vector<Row>{{"present", "高い"},
                                                              {"past", "高かった"},
                                                              {"negative", "高くない"},
                                                              {"past negative", "高くなかった"},
                                                              {"te-form", "高くて"},
                                                              {"adverbial", "高く"}}));
    // いい conjugates on the よ stem.
    EXPECT_EQ(table("いい", "I-adjective"), (std::vector<Row>{{"present", "いい"},
                                                              {"past", "よかった"},
                                                              {"negative", "よくない"},
                                                              {"past negative", "よくなかった"},
                                                              {"te-form", "よくて"},
                                                              {"adverbial", "よく"}}));
    EXPECT_EQ(table("静か", "Na-adjective"), (std::vector<Row>{{"present", "静か"},
                                                               {"past", "静かだった"},
                                                               {"negative", "静かではない"},
                                                               {"past negative", "静かではなかった"},
                                                               {"polite present", "静かです"},
                                                               {"te-form", "静かで"},
                                                               // Until 2026-09-30 the te-form again.
                                                               {"adverbial", "静かに"}}));
}

TEST_F(ConjugationTables, WordsThatDoNotConjugateHaveNoTable)
{
    EXPECT_TRUE(table("本", "Noun").empty());
    EXPECT_TRUE(table("とても", "Adverb").empty());
    EXPECT_TRUE(table("は", "Particle").empty());
    // No class at all: no rows, and nothing guessed.
    EXPECT_TRUE(table("この", "Prenominal").empty());
}

struct Detection
{
    const char *surface;
    const char *dictionaryForm;
    const char *pos;
    /// tense, polarity, formality, form type; nullptr: no form matches.
    const char *tense;
    const char *polarity = nullptr;
    const char *formality = nullptr;
    const char *formType = nullptr;
    bool dictionaryFormFlag = false;
};

TEST_F(ConjugationTables, GeneratedFormsNameTheInflectedWord)
{
    const std::vector<Detection> cases = {
        {"食べる", "食べる", "Ichidan verb", "present", "positive", "plain", "dictionary form", true},
        {"食べた", "食べる", "Ichidan verb", "past", "positive", "plain", "plain past"},
        {"食べない", "食べる", "Ichidan verb", "present", "negative", "plain", "plain negative"},
        {"食べなかった", "食べる", "Ichidan verb", "past", "negative", "plain", "plain past negative"},
        {"食べます", "食べる", "Ichidan verb", "present", "positive", "polite", "polite present"},
        {"食べて", "食べる", "Ichidan verb", "present", "positive", "plain", "te-form"},
        // The voices are in the table, not among the forms compared: the
        // stemmer's own record names those.
        {"食べられる", "食べる", "Ichidan verb", nullptr},
        {"食べさせる", "食べる", "Ichidan verb", nullptr},
        {"書いた", "書く", "Godan verb", "past", "positive", "plain", "plain past"},
        {"分かった", "分かる", "Godan verb", "past", "positive", "plain", "plain past"},
        {"した", "する", "Irregular verb", "past", "positive", "plain", "plain past"},
        {"勉強しない", "勉強する", "Irregular verb", "present", "negative", "plain", "plain negative"},
        {"書きます", "書く", "Godan verb", "present", "positive", "polite", "polite present"},
        {"行って", "行く", "Godan verb", "present", "positive", "plain", "te-form"},
        {"来なかった", "来る", "Irregular verb", "past", "negative", "plain", "plain past negative"},
        {"高い", "高い", "I-adjective", "present", "positive", "plain", "dictionary form", true},
        {"高かった", "高い", "I-adjective", "past", "positive", "plain", "plain past"},
        {"高くない", "高い", "I-adjective", "present", "negative", "plain", "plain negative"},
        {"高くなかった", "高い", "I-adjective", "past", "negative", "plain", "plain past negative"},
        {"高くて", "高い", "I-adjective", "present", "positive", "plain", "te-form"},
        {"高く", "高い", "I-adjective", "present", "positive", "plain", "adverbial"},
        // Not in an i-adjective's table, but compared.
        {"高いです", "高い", "I-adjective", "present", "positive", "polite", "polite present"},
        {"高ければ", "高い", "I-adjective", nullptr},
        {"よかった", "いい", "I-adjective", "past", "positive", "plain", "plain past"},
        {"よく", "いい", "I-adjective", "present", "positive", "plain", "adverbial"},
        {"静か", "静か", "Na-adjective", "present", "positive", "plain", "dictionary form", true},
        {"静かだった", "静か", "Na-adjective", "past", "positive", "plain", "plain past"},
        {"静かではない", "静か", "Na-adjective", "present", "negative", "plain", "plain negative"},
        {"静かです", "静か", "Na-adjective", "present", "positive", "polite", "polite present"},
        {"静かで", "静か", "Na-adjective", "present", "positive", "plain", "te-form"},
        {"静かに", "静か", "Na-adjective", "present", "positive", "plain", "adverbial"},
        {"本", "本", "Noun", nullptr},
        {"とても", "とても", "Adverb", nullptr},
    };
    for (const Detection &c : cases)
    {
        SCOPED_TRACE(std::string(c.surface) + " of " + c.dictionaryForm + " (" + c.pos + ")");
        const std::optional<ConjugationInfo> info =
            analyzer_.conjugationByGeneration(c.surface, c.dictionaryForm, c.pos);
        if (c.tense == nullptr)
        {
            EXPECT_FALSE(info.has_value()) << "named it " << info->form_type;
            continue;
        }
        ASSERT_TRUE(info.has_value());
        EXPECT_EQ(info->tense, c.tense);
        EXPECT_EQ(info->polarity, c.polarity);
        EXPECT_EQ(info->formality, c.formality);
        EXPECT_EQ(info->form_type, c.formType);
        EXPECT_EQ(info->dictionary_form, c.dictionaryFormFlag);
    }
}

TEST_F(ConjugationTables, ClassesComeFromThePartOfSpeech)
{
    namespace CT = Grammar::ConjugationTables;
    const CT::WordClass ichidan = CT::classOf("Ichidan verb");
    EXPECT_TRUE(ichidan.known);
    EXPECT_TRUE(ichidan.conjugates);
    EXPECT_EQ(ichidan.name, "verb");
    EXPECT_EQ(ichidan.records, (std::vector<std::string>{"ichidan"}));
    EXPECT_EQ(ichidan.inflectors, (std::vector<std::string>{"ichidan"}));
    EXPECT_EQ(CT::classOf("Irregular verb").inflectors, (std::vector<std::string>{"irregular", "any"}));
    // A verb of no known class may be named by any record.
    EXPECT_EQ(CT::classOf("Verb").records, (std::vector<std::string>{"ichidan", "godan", "irregular"}));
    EXPECT_EQ(CT::classOf("I-adjective").name, "i_adjective");
    EXPECT_EQ(CT::classOf("Na-adjective").name, "adjective");
    EXPECT_TRUE(CT::classOf("Na-adjective").records.empty());
    // "Adverb" contains "verb"; it is still a word that does not conjugate.
    const CT::WordClass adverb = CT::classOf("Adverb");
    EXPECT_TRUE(adverb.known);
    EXPECT_FALSE(adverb.conjugates);
    EXPECT_EQ(adverb.note, "Adverbs do not conjugate");
    EXPECT_EQ(CT::classOf("Noun").note, "Nouns do not conjugate");
    EXPECT_EQ(CT::classOf("Particle").note, "Particles do not conjugate");
    EXPECT_FALSE(CT::classOf("Prenominal").known);
    EXPECT_FALSE(CT::classOf("").known);
}

TEST_F(ConjugationTables, TheCardNamesTheCombinationOrTheForm)
{
    namespace CT = Grammar::ConjugationTables;
    const auto label = [](const char *tense, const char *polarity, const char *formality, const char *formType)
    {
        const CT::CardLabel l = CT::cardLabel(tense, polarity, formality, formType);
        return l.family + ":" + l.key;
    };
    // The parts in the key's order, whatever the form is called.
    EXPECT_EQ(label("past", "positive", "plain", "plain past"), "combination:past");
    EXPECT_EQ(label("present", "negative", "plain", "plain negative"), "combination:negative");
    EXPECT_EQ(label("present", "positive", "polite", "polite present"), "combination:polite");
    EXPECT_EQ(label("present", "negative", "polite", "polite negative"), "combination:polite_negative");
    EXPECT_EQ(label("past", "positive", "polite", "polite past"), "combination:polite_past");
    EXPECT_EQ(label("past", "negative", "plain", "plain past negative"), "combination:negative_past");
    EXPECT_EQ(label("past", "negative", "polite", "polite past negative"), "combination:polite_negative_past");
    // No part: the form's own name, unless it has none or is only "plain".
    EXPECT_EQ(label("present", "positive", "plain", "te-form"), "form:te-form");
    EXPECT_EQ(label("present", "positive", "plain", "dictionary form"), "form:dictionary form");
    EXPECT_EQ(label("present", "positive", "plain", "plain"), ":");
    EXPECT_EQ(label("present", "positive", "plain", ""), ":");
}
} // namespace
