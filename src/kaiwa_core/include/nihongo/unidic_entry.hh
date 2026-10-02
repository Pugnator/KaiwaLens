/**
 * @file unidic_entry.hh
 * @brief UniDic's rows as values: what the analyser and the UniDic search
 *        hand each other (spec 034: apart from unidic_search.hh, so the
 *        analyser, kaiwa_analyser, does not need the search's database).
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace Search
{
/**
 * @brief Lightweight result structure for UniDic lookups
 *
 * Represents a single entry from the UniDic dictionary with all relevant
 * morphological and lexical information.
 */
struct UniDicEntry
{
    uint32_t id;                  // Database ID
    std::string surface;          // 表層形 (Surface form - word as written)
    std::string lemma;            // 語彙素 (Lexeme - dictionary form)
    std::string lemma_reading;    // 語彙素読み (Lexeme reading in kana)
    std::string pos1;             // 品詞大分類 (Major POS: 動詞, 名詞, etc.)
    std::string pos2;             // 品詞中分類 (Middle POS: 一般, 固有名詞, etc.)
    std::string pos3;             // 品詞小分類 (Small POS classification)
    std::string pos4;             // 品詞細分類 (Fine POS classification)
    std::string conjugation_type; // 活用型 (Conjugation type: 五段-カ行, etc.)
    std::string conjugation_form; // 活用形 (Conjugation form: 終止形, etc.)
    bool found;                   // Indicates if entry exists
};

/**
 * @brief Lightweight morpheme candidate for lattice segmentation.
 *
 * Carries the UniDic word emission @ref cost so callers can build a
 * minimum-cost segmentation lattice. Returned by
 * @ref UniDicSearch::common_prefix_morphemes.
 */
struct UniDicMorpheme
{
    std::string surface;          // 表層形
    std::string lemma;            // 語彙素
    std::string lemma_reading;    // 語彙素読み
    std::string pos1;             // 品詞大分類
    std::string conjugation_type; // 活用型
    std::string conjugation_form; // 活用形
    int32_t cost = 0;             // 単語生起コスト (lower = more likely)
    int32_t left_id = 0;          // 左文脈ID: how the word looks to the word before it
    int32_t right_id = 0;         // 右文脈ID: how it looks to the word after it
};

/**
 * @brief One distinct way a surface can sit in a lattice (spec 033): its
 * length, its two UniDic contexts and the lowest cost among its rows with
 * those contexts. What a lattice that weighs how words join chooses by.
 */
struct UniDicPrefixRow
{
    std::size_t codepoints = 0;
    std::int32_t left_id = 0;
    std::int32_t right_id = 0;
    std::int32_t cost = 0;
};
} // namespace Search
