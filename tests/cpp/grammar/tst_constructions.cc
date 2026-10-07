/**
 * @file tst_constructions.cc
 * @brief Tests for the grammar construction finder (issue #271).
 *
 * The catalogue and its character-class guards need no dictionary, so most
 * of these run everywhere the embedded Lua runtime runs. The morphology-
 * confirmed patterns (phase 3: bare たら, ている, bare らしい, ながら)
 * validate candidates against JMdict and skip when the corpus is absent —
 * without a dictionary those guards deliberately refuse to match.
 */

#include <gtest/gtest.h>

#include "nihongo/grammar/constructions.hh"
#include "../dict_requirements.hh"

#include <algorithm>
#include <string>
#include <vector>

namespace
{
using Grammar::ConstructionFinder;
using Grammar::ConstructionMatch;

class ConstructionsTest : public ::testing::Test
{
  protected:
    ConstructionFinder finder;

    const ConstructionMatch *findId(const std::vector<ConstructionMatch> &matches, const std::string &id) const
    {
        const auto it =
            std::find_if(matches.begin(), matches.end(), [&id](const ConstructionMatch &m) { return m.id == id; });
        return it == matches.end() ? nullptr : &(*it);
    }
};

TEST_F(ConstructionsTest, RecognizesCoreConstructions)
{
    struct Case
    {
        const char *text;
        const char *expectedId;
        const char *expectedSurface;
    };

    const std::vector<Case> cases = {
        {"行かなければならない", "obligation", "なければならない"},
        {"食べてしまった", "completive", "てしまった"},
        {"読んじゃった", "completive", "じゃった"},
        {"日本に行ったことがある", "experience", "たことがある"},
        {"泳げるようになった", "change-of-state", "ようになった"},
        {"入ってもいいですか", "permission", "てもいいです"},
        {"読んでおいてください", "preparatory", "でおいて"},
        {"雨が降るかもしれない", "conjecture", "かもしれない"},
        {"帰ったほうがいい", "recommendation", "たほうがいい"},
        {"漢字を書くことができる", "ability", "ことができる"},
        {"明日は晴れるでしょう", "conjecture-copula", "でしょう"},
        {"一緒に行きませんか", "invitation", "ませんか"},
        {"朝ご飯を食べずに出かけた", "without-doing", "ずに"},
        {"行くかどうか分からない", "whether", "かどうか"},
        {"買ったばかりだ", "just-did", "たばかり"},
        // N3-N2 additions
        {"行くべきだ", "obligation-soft", "べきだ"},
        {"食べすぎる", "excess", "すぎる"},
        {"忘れがちだ", "tendency", "がちだ"},
        {"寝ているうちに", "during", "うちに"},
        {"行かざるを得ない", "unavoidable", "ざるを得ない"},
    };

    for (const auto &testCase : cases)
    {
        SCOPED_TRACE(testCase.text);
        const auto matches = finder.find(testCase.text);
        const auto *match = findId(matches, testCase.expectedId);
        ASSERT_NE(match, nullptr) << "construction not found";
        EXPECT_EQ(match->surface, testCase.expectedSurface); //-V522
        EXPECT_FALSE(match->name.empty());
        EXPECT_FALSE(match->meaning.empty());
        EXPECT_LT(match->from, match->to);
    }
}

TEST_F(ConstructionsTest, RecognizesN2N1Constructions)
{
    // The N2-N1 block (#271). Each of these is unguessable from its parts,
    // which is the test for belonging in the catalogue at all.
    struct Case
    {
        const char *text;
        const char *expectedId;
    };
    const std::vector<Case> cases = {
        {"やるほかない", "no-choice"},
        {"彼が犯人に違いない", "certainty"},
        {"お答えしかねます", "inability"},
        {"分かり次第です", "immediately-after"},
        {"天候にかかわらず出発する", "regardless-of"},
        {"私にとって大切だ", "from-standpoint"},
        {"事件について話す", "concerning"},
        {"新聞によると雨らしい", "according-to"},
        {"人によって違う", "by-means-of"},
        {"遅れるところだった", "on-the-verge"},
        {"帰ったかと思うと出かけた", "no-sooner"},
        {"やりがいのある仕事", "worth-doing"},
        {"疲れ気味だ", "inclination"},
        {"安い一方で品質が悪い", "while-contrary"},
        {"言うまでもない", "not-worth"},
        {"嬉しくてたまらない", "cannot-help"},
        {"毎日掃除することになっています", "supposed-to"},
        {"食べきれない", "manage-to"},
    };

    for (const auto &testCase : cases)
    {
        SCOPED_TRACE(testCase.text);
        // The vector is held by name on purpose. find() returns by value and
        // findId() returns a pointer INTO it, so
        //     const auto *match = findId(finder.find(text), id);
        // leaves match dangling the moment that statement ends - the
        // assertions below then read a destroyed vector. GCC happened to
        // return the old bytes and the test passed; MSVC reuses the heap and
        // name/meaning came back empty (#381).
        //
        // The comparison-only uses elsewhere in this file are safe: there the
        // temporary outlives the EXPECT_* it is evaluated in.
        const std::vector<ConstructionMatch> matches = finder.find(testCase.text);
        const auto *match = findId(matches, testCase.expectedId);
        ASSERT_NE(match, nullptr) << "construction not found";
        EXPECT_FALSE(match->name.empty()); //-V522
        EXPECT_FALSE(match->meaning.empty());
    }
}

TEST_F(ConstructionsTest, CatalogueEntriesAreWellFormed)
{
    // Cheap guard against a malformed table entry: every construction the
    // finder can emit must carry a name and a meaning, or the word card gets
    // a blank annotation. Driven through find() so it only inspects entries
    // that can actually match.
    const std::vector<std::string> probes = {
        "やるほかない",   "彼が犯人に違いない", "行かなければならない", "食べてしまった",
        "言うまでもない", "嬉しくてたまらない", "新聞によると雨らしい", "毎日することになっています",
    };
    for (const auto &probe : probes)
    {
        SCOPED_TRACE(probe);
        for (const auto &m : finder.find(probe))
        {
            EXPECT_FALSE(m.id.empty());
            EXPECT_FALSE(m.name.empty()) << "no name for id " << m.id;
            EXPECT_FALSE(m.meaning.empty()) << "no meaning for id " << m.id;
            EXPECT_LT(m.from, m.to) << "empty span for id " << m.id;
        }
    }
}

TEST_F(ConstructionsTest, LongestVariantWins)
{
    // なくてもいい contains てもいい; the longer (no-obligation) pattern must
    // win and the shorter (permission) must not also fire on the same span.
    const auto matches = finder.find("行かなくてもいい");
    ASSERT_NE(findId(matches, "no-obligation"), nullptr);
    EXPECT_EQ(findId(matches, "permission"), nullptr);
}

TEST_F(ConstructionsTest, ExperienceBeatsHabitual)
{
    // たことがある (experience) embeds ことがある (habitual); the longer
    // match must win.
    const auto matches = finder.find("見たことがある");
    ASSERT_NE(findId(matches, "experience"), nullptr);
    EXPECT_EQ(findId(matches, "habitual"), nullptr);
}

TEST_F(ConstructionsTest, ReportsCodepointOffsets)
{
    // 行かなければならない: なければならない starts after 行か (2 codepoints).
    const auto matches = finder.find("行かなければならない");
    const auto *match = findId(matches, "obligation");
    ASSERT_NE(match, nullptr);
    EXPECT_EQ(match->from, 2u); //-V522
    EXPECT_EQ(match->to, 10u);
}

TEST_F(ConstructionsTest, MultipleConstructionsInOneSentence)
{
    const auto matches = finder.find("食べてみたが、買ってしまったかもしれない");
    EXPECT_NE(findId(matches, "completive"), nullptr);
    EXPECT_NE(findId(matches, "conjecture"), nullptr);
}

TEST_F(ConstructionsTest, NoFalsePositivesOnPlainText)
{
    EXPECT_TRUE(finder.find("私は学生です").empty());
    EXPECT_TRUE(finder.find("東京は大きい").empty());
    EXPECT_TRUE(finder.find("").empty());
    EXPECT_TRUE(finder.find("hello world").empty());
}

// ── Phase 3: guarded patterns (issue #271) ──────────────────────────────

TEST_F(ConstructionsTest, CharClassGuardsAcceptGrammar)
{
    // Character-class guards only — these run without a dictionary.
    struct Case
    {
        const char *text;
        const char *expectedId;
    };
    const std::vector<Case> cases = {
        {"寝る前に本を読む", "before-doing"}, // dictionary form + 前に
        {"勝つために練習する", "purpose"},    // plain verb + ために
        {"子供のために働く", "purpose"},      // の + ために
        {"高いのに買った", "regardless"},     // plain adjective + のに
        // Hearsay そうだ is confirmed through the dictionary since the
        // review of 2026-10-01: MorphologyConfirmsRealGrammar has it. Here
        // it failed wherever there is no corpus (the first Mac build).
    };
    for (const auto &testCase : cases)
    {
        SCOPED_TRACE(testCase.text);
        EXPECT_NE(findId(finder.find(testCase.text), testCase.expectedId), nullptr);
    }
}

TEST_F(ConstructionsTest, CharClassGuardsRejectLookalikes)
{
    struct Case
    {
        const char *text;
        const char *bannedId;
    };
    const std::vector<Case> cases = {
        {"駅の前に立つ", "before-doing"},       // spatial の前に, not temporal
        {"お前にはわからない", "before-doing"}, // お前 is a pronoun
        {"少しためらう", "purpose"},            // ためらう, ため at word start
        {"彼のには触るな", "regardless"},       // possessive の + に
        {"すばらしい", "evidential"},           // lexical らしい, ば precedes
        {"おいしそうだ", "hearsay"},            // stem + そう is appearance
    };
    for (const auto &testCase : cases)
    {
        SCOPED_TRACE(testCase.text);
        EXPECT_EQ(findId(finder.find(testCase.text), testCase.bannedId), nullptr);
    }
}

// ── ～てからでないと (field report, 2026-09-29) ─────────────────────────

TEST_F(ConstructionsTest, NotUntilAfterWinsOverTeKara)
{
    struct Case
    {
        const char *text;
        const char *surface;
    };
    const std::vector<Case> cases = {
        {"研修を受けてからでなければ、買えない", "てからでなければ"},
        {"店長に確認してからでないと、判断できません", "てからでないと"},
        {"読んでからじゃないと分からない", "でからじゃないと"},
    };
    for (const auto &testCase : cases)
    {
        SCOPED_TRACE(testCase.text);
        const std::vector<ConstructionMatch> matches = finder.find(testCase.text);
        const auto *match = findId(matches, "not-until-after");
        ASSERT_NE(match, nullptr) << "construction not found";
        EXPECT_EQ(match->surface, testCase.surface); //-V522
        EXPECT_EQ(findId(matches, "sequence"), nullptr) << "～てから claimed the longer pattern's text";
    }
    // ～てから alone stays what it was.
    const std::vector<ConstructionMatch> plain = finder.find("ご飯を食べてから出かけます");
    EXPECT_NE(findId(plain, "sequence"), nullptr);
    EXPECT_EQ(findId(plain, "not-until-after"), nullptr);
}

// ── Curriculum coverage (#271 x #353) ───────────────────────────────────

TEST_F(ConstructionsTest, RecognizesCurriculumConstructions)
{
    // The gaps the Manabou! Shokyu 2 pack exposed, closed. Dictionary-free
    // cases only (no guard, or character-class guards); なら needs the
    // lexical guard and lives in its own dict-gated test.
    struct Case
    {
        const char *text;
        const char *expectedId;
    };
    const std::vector<Case> cases = {
        {"雨が降ったので、行きません", "reason"},
        {"静かなので、よく眠れる", "reason"},
        {"国へ帰ろうと思います", "volitional-intent"},
        {"日本の会社に勤めようと思う", "volitional-intent"},
        {"来週から出張する予定です", "plan"},
        {"あの人は人間ではないようです", "seems"},
        {"雨が降るようだ", "seems"},
        {"吸うなという意味です", "meaning-is"},
        {"元気になったということです", "quotative-nominal"},
        {"学校へ行ってきます", "direction-come"},
        {"花を買っていきました", "direction-go"},
        {"これから寒くなっていく", "direction-go"},
        {"早く寝てください", "request"},
        {"先生が本を見てくださいました", "favor-give"},
        {"友だちが手伝ってくれた", "favor-give"},
        {"教授に論文を直していただきました", "favor-receive"},
        {"弟に本を読んでもらった", "favor-receive"},
        {"子どもに絵本を買ってやりました", "favor-do-for"},
        {"妹に貸してあげた", "favor-do-for"},
        {"彼は来るはずがありません", "expectation"},
    };
    for (const auto &testCase : cases)
    {
        SCOPED_TRACE(testCase.text);
        // The vector is held by name on purpose. find() returns by value and
        // findId() returns a pointer INTO it, so
        //     const auto *match = findId(finder.find(text), id);
        // leaves match dangling the moment that statement ends - the
        // assertions below then read a destroyed vector. GCC happened to
        // return the old bytes and the test passed; MSVC reuses the heap and
        // name/meaning came back empty (#381).
        //
        // The comparison-only uses elsewhere in this file are safe: there the
        // temporary outlives the EXPECT_* it is evaluated in.
        const std::vector<ConstructionMatch> matches = finder.find(testCase.text);
        const auto *match = findId(matches, testCase.expectedId);
        ASSERT_NE(match, nullptr) << "construction not found";
        EXPECT_FALSE(match->name.empty()); //-V522
        EXPECT_FALSE(match->meaning.empty());
    }
}

TEST_F(ConstructionsTest, CurriculumGuardsRejectLookalikes)
{
    // Each of these contains the raw surface of a curriculum pattern and
    // must stay silent — a wrong annotation on a real card outranks
    // coverage (the standing rule of this catalogue).
    struct Case
    {
        const char *text;
        const char *bannedId;
    };
    const std::vector<Case> cases = {
        {"それは彼のです", "reason"},                            // explanatory のです
        {"彼のでいい", "reason"},                                // possessive の + で
        {"日本語ができました", "direction-come"},                // できる, not ～てくる
        {"漢字を使うと思います", "volitional-intent"},           // quotative, plain form
        {"予定がある", "plan"},                                  // bare noun 予定
        {"ということわざを知っていますか", "quotative-nominal"}, // という + ことわざ
        {"持ってくれば", "favor-give"},                          // 来る conditional
        {"漢字をならう", "conditional-nara"},                    // 習う, not なら
    };
    for (const auto &testCase : cases)
    {
        SCOPED_TRACE(testCase.text);
        EXPECT_EQ(findId(finder.find(testCase.text), testCase.bannedId), nullptr);
    }
}

TEST_F(ConstructionsTest, NaraConditionalNeedsTheDictionary)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);

    // Accept: plain form + なら, kanji noun + なら.
    EXPECT_NE(findId(finder.find("あなたが行くなら、わたしも行きます"), "conditional-nara"), nullptr);
    EXPECT_NE(findId(finder.find("コーヒー豆なら、ブラジルです"), "conditional-nara"), nullptr);
    // Reject: さようなら is a word (JMdict 左様なら), not a conditional.
    EXPECT_EQ(findId(finder.find("それではさようなら"), "conditional-nara"), nullptr);
}

TEST_F(ConstructionsTest, MorphologyConfirmsRealGrammar)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);

    struct Case
    {
        const char *text;
        const char *expectedId;
    };
    const std::vector<Case> cases = {
        {"食べたら電話して", "conditional-tara"}, // 食べたら -> 食べる
        {"雨が降ったら中止", "conditional-tara"},
        {"東京に住んでいる", "progressive"},
        {"手紙を書いています", "progressive"},
        {"ご飯食べてる", "progressive"},  // contracted てる
        {"明日は雨らしい", "evidential"}, // noun + らしい
        {"来るらしい", "evidential"},     // plain form + らしい
        {"音楽を聞きながら走る", "while-doing"},
        // The review of 2026-10-01 tightened these; the grammar must stay.
        {"明日行くそうだ", "hearsay"}, // confirmed through the hearsay group
        {"明日は雨が降るそうだ", "hearsay"},
        {"あの店は高いそうです", "hearsay"},
        {"本を読んでもいい", "permission"}, // でも after ん is the te-form
        {"ここで泳いでもいいです", "permission"},
        {"本が読んであります", "resultative"},
        {"学生らしくない", "evidential"},
        {"おいしそうなケーキ", "appearance"},
        {"誤解されかねない", "may-well"},
        {"誤解されかねません", "may-well"},
        {"分かりかねます", "inability"},
    };
    for (const auto &testCase : cases)
    {
        SCOPED_TRACE(testCase.text);
        EXPECT_NE(findId(finder.find(testCase.text), testCase.expectedId), nullptr);
    }
}

TEST_F(ConstructionsTest, MorphologyRefutesLookalikes)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);

    struct Case
    {
        const char *text;
        const char *bannedId;
    };
    const std::vector<Case> cases = {
        {"あたらしい家", "conditional-tara"}, // 新しい contains たら
        {"そのたらこ", "conditional-tara"},   // たらこ is cod roe, not a conditional
        {"勝てるはずだ", "progressive"},      // 勝てる is potential, not てる
        {"家をでた", "progressive"},          // でた is plain past of 出る
        {"かわいらしい人", "evidential"},     // lexicalized らしい adjective
        {"残念ながら", "while-doing"},        // set phrase, its own JMdict entry
        // Ordinary text the patterns took (review, 2026-10-01).
        {"すばらしいです", "evidential"}, // らしいです had no guard
        {"めずらしくない", "evidential"}, // nor らしくない
        {"そうなんだ", "appearance"},     // "is that so"
        {"本当にそうなの", "appearance"},
        {"どうでもいい", "permission"}, // "any way is fine"
        {"何でもいいです", "permission"},
        {"かわいそうだ", "hearsay"},         // an adjective, "pitiful"
        {"軍人であります", "resultative"},   // the formal copula
        {"誤解されかねません", "inability"}, // かねません is "might well"
    };
    for (const auto &testCase : cases)
    {
        SCOPED_TRACE(testCase.text);
        EXPECT_EQ(findId(finder.find(testCase.text), testCase.bannedId), nullptr);
    }
}

TEST_F(ConstructionsTest, TaraDoesNotEatRashii)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);

    // だったらしい is hearsay of the past, not a conditional followed by しい.
    // The たら guard refuses a following し, which frees らしい to match.
    const auto matches = finder.find("学生だったらしい");
    EXPECT_EQ(findId(matches, "conditional-tara"), nullptr);
    EXPECT_NE(findId(matches, "evidential"), nullptr);
}

TEST_F(ConstructionsTest, MinorPatternsSortAfterSubstantiveOnes)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);

    // 寝ているうちに: progressive (rank 1) must sort after the substantive
    // うちに even though it comes first in the text — the analyzer caps how
    // many notes it reports, and ている is the most frequent pattern there is.
    const auto matches = finder.find("寝ているうちに");
    const auto *during = findId(matches, "during");
    const auto *progressive = findId(matches, "progressive");
    ASSERT_NE(during, nullptr);
    ASSERT_NE(progressive, nullptr);
    EXPECT_LT(during - matches.data(), progressive - matches.data()) //-V769
        << "progressive should be ordered after substantive patterns";
}
} // anonymous namespace
