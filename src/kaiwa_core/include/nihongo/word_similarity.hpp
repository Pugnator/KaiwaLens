/**
 * @file word_similarity.hpp
 * @brief Resemblance between two dictionary WORDS (spec 021, research R6).
 *
 * The word-level analogue of kanji_similarity.hpp. Kanji Duel could offer a
 * plausible wrong answer because it could score how alike two kanji LOOK; the
 * word games had nothing comparable and drew their distractors from the pool
 * at random, so a wrong answer was often eliminable at a glance. This scores
 * how alike two words are to a learner's eye and ear:
 *
 *   0.6 × Jaccard over the kanji the surfaces contain   (学校 / 学生 / 校長)
 *   0.3 × reading overlap: 1.0 identical, 0.5 shared first or last two kana
 *   0.1 × same kind of word (coarse part of speech, R4)
 *
 * Pure functions, no database. The engine builds WordFeatures from the corpus
 * once per level; the game modes rank candidates with mostSimilarWords, then
 * apply the fairness exclusion (a candidate may never itself satisfy the
 * prompt). Brute force on purpose, exactly as mostSimilarKanji: a level pool
 * is a few thousand words and this runs once per pool, never per frame.
 */
#pragma once

#include <bitset>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Nihongo
{
/// Coarse "kind of word" (research R4). Two words are the same kind when
/// their bitsets intersect; a word with no bits set is never a distractor,
/// because "same kind" cannot be established for it.
enum WordKind : std::size_t
{
    KindNoun = 0,
    KindVerb = 1,
    KindAdjective = 2,
    KindAdverb = 3,
    KindExpression = 4,
    KindCount = 5
};
using WordKinds = std::bitset<KindCount>;

/// Map JMdict's verbose POS strings ("noun (common) (futsuumeishi)",
/// "Godan verb with 'ru' ending", ...) onto WordKinds by keyword. Deliberately
/// coarse: transitive vs intransitive, Ichidan vs Godan, are the SAME kind
/// here, or a wrong answer becomes eliminable by grammar rather than meaning.
WordKinds kindsFromPos(const std::vector<std::string> &posStrings);

/// What the score consumes. `kanji` is a multiset of codepoints (品 has 口
/// three times, and that matters); `reading` is kana, UTF-8.
struct WordFeatures
{
    uint32_t entryId = 0;
    std::vector<uint32_t> kanji;
    std::string reading;
    WordKinds kinds;
};

/// Codepoints in `surface` that are CJK ideographs, in order, with repeats.
std::vector<uint32_t> kanjiOf(const std::string &surfaceUtf8);

/// Similarity in [0, 1]. Symmetric; 1 on identity; 0 when neither word has a
/// kanji and the readings share nothing.
float wordSimilarity(const WordFeatures &a, const WordFeatures &b);

struct SimilarWord
{
    uint32_t entryId = 0;
    float score = 0.0f;
};

/// The `limit` most similar words to `target` from `pool`, highest first,
/// excluding the target itself and anything scoring below `minScore`. A list
/// padded with 0.05-score "lookalikes" would teach a resemblance that does not
/// exist, so short lists are returned short.
std::vector<SimilarWord> mostSimilarWords(const WordFeatures &target, const std::vector<WordFeatures> &pool,
                                          std::size_t limit, float minScore = 0.20f);
} // namespace Nihongo
