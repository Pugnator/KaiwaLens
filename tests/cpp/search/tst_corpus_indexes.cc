/**
 * @file tst_corpus_indexes.cc
 * @brief The corpus answers the queries it is asked through an index.
 *
 * TatoebaIndices is JMdict's words as each Tatoeba sentence uses them: the
 * stored split of a sentence into words (spec 012 A002). Ranking examples
 * by what the learner knows reads a sentence's words by its id, so that
 * lookup must not scan 1.17 million rows (spec 032 T057).
 *
 * Corpus-backed: skips without Tatoeba.
 */

#include <gtest/gtest.h>

#include "../dict_requirements.hh"
#include "dict_search.hh"
#include "settings/manager.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include <memory>
#include <string>

TEST(CorpusIndexes, TatoebaWordsBySentenceIsIndexed)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::Tatoeba);
    // Opening the corpus is what builds a missing index (ensureIndexes).
    {
        const auto search = std::make_unique<Search::DictSearch>();
        ASSERT_NE(search->jmdict, nullptr);
    }
    SQLite::Database db(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
    SQLite::Statement plan(db,
                           "EXPLAIN QUERY PLAN SELECT plain_form, reading FROM TatoebaIndices WHERE TatoebaID = 1;");
    std::string details;
    while (plan.executeStep())
    {
        details += plan.getColumn(3).getString() + "\n";
    }
    EXPECT_NE(details.find("idx_tatoeba_indices_tatoebaid"), std::string::npos) << details;
}
