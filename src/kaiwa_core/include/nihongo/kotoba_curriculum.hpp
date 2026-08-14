/**
 * @file kotoba_curriculum.hpp
 * @brief Curriculum pack access (#353).
 *
 * The packs in dicts/curriculum (4f6ca5b) are the learner's actual books:
 * 310 kanji with lesson grouping (Nihongo Challenge N5/N4), 749 N4
 * headwords (Shin Kanzen Master goi), 58 grammar patterns with lessons
 * (Manabou! Nihongo Shokyu 2). This module makes them queryable so the
 * games can scope to "what the learner is studying this week" instead of
 * the whole dictionary.
 *
 * The YAML files are embedded at compile time (INCBIN, like the JLPT CSVs
 * in jlpt_dict_compiler) — no runtime file distribution, no missing-file
 * state. Parsing is lazy, once, on first access; accessors return
 * references to immutable statics and are safe from any thread.
 */

#pragma once

#include "kaiwa_api.hpp"

#include <string>
#include <vector>

namespace Kotoba::Curriculum
{

struct KanjiEntry
{
    std::string literal;
    int lesson = 0;
    int seq = 0; ///< Position in the book's own ordering.
    int strokes = 0;
    std::vector<std::string> kun;
    std::vector<std::string> on;
    std::vector<std::string> meanings;
};

struct KanjiPack
{
    std::string source; ///< Book title, for the UI to credit.
    std::string level;  ///< "N5" or "N4".
    std::vector<KanjiEntry> items;
    int maxLesson = 0;
};

struct WordEntry
{
    std::string word;    ///< As printed: markers kept — 安全(な), ～以下.
    std::string base;    ///< Markers stripped: 安全, 以下 — the lookup form.
    std::string reading; ///< From the book's furigana.
};

struct VocabPack
{
    std::string source;
    std::string level;
    std::vector<WordEntry> items;
};

struct GrammarPattern
{
    std::string pattern; ///< As printed, ～/… normalized: ～ので、…
    int lesson = 0;
    int page = 0;     ///< Book page, for the learner's cross-reference.
    std::string note; ///< Occasional clarifier, e.g. "potential form".
};

struct GrammarPack
{
    std::string source;
    std::string level;
    std::vector<GrammarPattern> patterns;
    int minLesson = 0;
    int maxLesson = 0;
};

/// Nihongo Challenge kanji, N5 chart (110) / N4 chart (200).
KAIWA_API const KanjiPack &kanjiN5();
KAIWA_API const KanjiPack &kanjiN4();
/// Shin Kanzen Master N4 goi index (749 headwords).
KAIWA_API const VocabPack &vocabN4();
/// Manabou! Nihongo Shokyu 2 patterns, lessons 21–40 (58).
KAIWA_API const GrammarPack &grammarShokyu2();

/// The lookup form of a printed headword: strips the ～ affix marks and a
/// trailing parenthesized marker — あいさつ(する) → あいさつ, ～以下 → 以下,
/// 安全(な) → 安全. Exposed for tests and for matching player words back
/// to the book.
KAIWA_API std::string stripMarkers(const std::string &word);

} // namespace Kotoba::Curriculum
