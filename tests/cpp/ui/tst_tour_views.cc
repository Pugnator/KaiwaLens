/**
 * @file tst_tour_views.cc
 * @brief The mock set as the real drawing's input (spec 031 T020): a popup
 *        per page line with its words over the text, the pretend card
 *        carrying the mock word, the pretend reading line.
 */

#include <gtest/gtest.h>

#include "tour/tour_views.hh"

using namespace Tour;

namespace
{
const MockSet &mock()
{
    const MockSet *set = mockSet();
    if (set == nullptr)
    {
        static const MockSet empty;
        ADD_FAILURE() << "the embedded mock set does not load";
        return empty;
    }
    return *set;
}

const MockWord *firstWord(bool (*test)(const MockWord &))
{
    for (const auto &[id, word] : mock().words)
    {
        if (test(word))
        {
            return &word;
        }
    }
    return nullptr;
}
} // namespace

TEST(TourViews, APopupPerTokenOverItsText)
{
    ASSERT_FALSE(mock().page.empty());
    const MockLine &line = mock().page.front();
    const auto model = popupOf(line, {10, 20, 300, 60});
    EXPECT_EQ(model.box.left, 10);
    EXPECT_EQ(model.box.bottom, 60);
    // The words spell the line, in order, every token a word.
    std::string spelled;
    std::size_t words = 0;
    for (const auto &word : model.words)
    {
        spelled += word.text;
        words += word.word ? 1 : 0;
    }
    EXPECT_EQ(spelled, line.text);
    EXPECT_EQ(words, line.tokens.size());
    // A word pointed at names its mock word.
    for (const auto &token : line.tokens)
    {
        EXPECT_EQ(wordIdAt(line, token.surface), token.word);
    }
    EXPECT_TRUE(wordIdAt(line, "not on the page").empty());
}

TEST(TourViews, TheCardViewCarriesTheMockWord)
{
    const MockWord *word = firstWord([](const MockWord &w) { return w.kanjiPage; });
    ASSERT_NE(word, nullptr);
    const auto view = cardViewOf(mock(), word->id, "en", {});
    EXPECT_TRUE(view.hasEntry);
    EXPECT_EQ(view.header.surface, word->surface);
    EXPECT_EQ(view.header.dictionaryReading, word->reading);
    EXPECT_EQ(view.accents, word->accent);
    ASSERT_EQ(view.entries.size(), 1u);
    EXPECT_EQ(view.entries.front().meanings, word->meanings.at("en"));
    EXPECT_EQ(view.entries.front().examples.size(), word->examples.size());
    ASSERT_EQ(view.kanji.size(), kanjiCharacters(word->dictionaryForm).size());
    for (const auto &row : view.kanji)
    {
        ASSERT_NE(row.strokes, nullptr);
        EXPECT_EQ(row.strokes->size(), row.strokeCount) << "the drawn strokes are the mock's";
    }
    // In Russian, the Russian meaning.
    const auto ru = cardViewOf(mock(), word->id, "ru", {});
    EXPECT_EQ(ru.entries.front().meanings, word->meanings.at("ru"));
    // A word the mock does not have makes no card.
    EXPECT_FALSE(cardViewOf(mock(), "no-such-word", "en", {}).hasEntry);
}

TEST(TourViews, AnInflectedWordShowsItsDictionaryForm)
{
    const MockWord *word = firstWord([](const MockWord &w) { return !w.inflection.empty(); });
    ASSERT_NE(word, nullptr);
    const auto view = cardViewOf(mock(), word->id, "en", "polite past");
    EXPECT_EQ(view.header.surface, word->surface);
    EXPECT_EQ(view.header.dictionaryForm, word->dictionaryForm);
    EXPECT_NE(view.header.surface, view.header.dictionaryForm);
    bool labelled = false;
    for (const auto &span : view.header.constructions)
    {
        labelled = labelled || span.label == "polite past";
    }
    EXPECT_TRUE(labelled) << "the inflection is bracketed on the word, as the real card brackets it";

    ASSERT_FALSE(mock().subtitles.empty());
    const auto line = stripLineOf(mock(), mock().subtitles.front());
    EXPECT_EQ(line.text, mock().subtitles.front().text);
    EXPECT_EQ(line.tokens.size(), mock().subtitles.front().tokens.size());
}
