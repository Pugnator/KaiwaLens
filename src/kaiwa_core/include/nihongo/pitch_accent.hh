/**
 * @file pitch_accent.hh
 * @brief Standard Tokyo pitch accent from UniDic's accent type (#289 §4).
 *
 * Japanese pitch is not stress. Every mora is either high or low, the pattern
 * for a word is fixed, and it distinguishes words that are otherwise
 * identical: 箸 HA-shi is a chopstick, 橋 ha-SHI is a bridge, 端 ha-shi is an
 * edge. A learner reading only kana has no way to know which they are looking
 * at, and no dictionary gloss tells them.
 *
 * The data is UniDic's, which we already download and already licence
 * (BSD-3-Clause arm, #292): the aType field, 96.6% populated across 877,728
 * entries, and correct on every minimal pair worth checking. No new source,
 * no new obligation.
 *
 * The accent type is the mora number of the DOWNSTEP — the last high mora,
 * after which the pitch drops:
 *
 *   0  平板    heiban      low, then high to the end, and stays high on a
 *              following particle:  はな‾が   (花が)
 *   1  頭高    atamadaka   first mora high, everything after low:  ハ‾し
 *   n  中高    nakadaka    high from mora 2 to n, then low
 *   n  尾高    odaka       where n == the mora count: high to the end, but a
 *              following particle drops — the only thing separating it from
 *              heiban, and the reason accentedMoraCount matters
 *
 * Morae, not characters: きょ is one mora, not two. Small ゃゅょ attach to the
 * preceding mora; long ー, small っ and moraic ん are each their own.
 */

#pragma once

#include "kaiwa_api.hh"

#include <cstdint>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Nihongo
{

/// Where the pitch sits on one mora.
enum class MoraPitch
{
    Low,
    High,
};

/// The shape of a word's accent, in the terms dictionaries use.
enum class PitchCategory
{
    Heiban,    ///< 平板 — no downstep (accent type 0).
    Atamadaka, ///< 頭高 — downstep after the first mora.
    Nakadaka,  ///< 中高 — downstep inside the word.
    Odaka,     ///< 尾高 — downstep after the last mora; audible on a particle.
};

/**
 * @brief Split kana into morae.
 *
 * A mora is the beat Japanese counts, which is not a character: きょ is one
 * mora and きよ is two. Small ゃゅょ (and the katakana forms) bind to the
 * preceding mora; ー, っ and ん stand alone as morae of their own.
 *
 * @param kana Hiragana or katakana. Anything else is passed through as its
 *        own mora rather than dropped, so the input can always be rebuilt.
 * @return Morae in order; concatenating them returns @p kana exactly.
 */
KAIWA_API std::vector<std::string> getKanaMorae(std::string_view kana);

/**
 * @brief Parse UniDic's aType field.
 *
 * The field is TEXT because it is not always one number: roughly one entry in
 * six carries several accepted accents ("2,3"), and it is "*" where UniDic
 * has none. Naively reading it as an integer corrupts one entry in six, which
 * is exactly what a first pass at this does.
 *
 * @return Every accent given, in order, or empty when there is no data.
 */
KAIWA_API std::vector<int32_t> parseAccentTypes(std::string_view aType);

/**
 * @brief Pitch of each mora for @p accentType over @p moraCount morae.
 *
 * @param accentType Downstep position: 0 for heiban, otherwise the last high
 *        mora, counting from 1.
 * @return One entry per mora. Empty when @p moraCount is 0, or when
 *         @p accentType cannot describe a word of that length — a wrong
 *         contour teaches something false, so it declines instead.
 */
KAIWA_API std::vector<MoraPitch> getMoraPitches(int32_t accentType, std::size_t moraCount);

/**
 * @brief Whether the particle following the word is high.
 *
 * The one thing that separates 平板 from 尾高: both are high to the end of the
 * word, and they differ only in what happens next. 花が is high on the が,
 * 端が drops. Without this the two are indistinguishable on the word alone.
 */
KAIWA_API bool isFollowingParticleHigh(int32_t accentType, std::size_t moraCount);

/// Which of the four named shapes @p accentType is, over @p moraCount morae.
KAIWA_API std::optional<PitchCategory> getPitchCategory(int32_t accentType, std::size_t moraCount);

/// Dictionary-style name: "heiban", "atamadaka", "nakadaka", "odaka".
KAIWA_API const char *pitchCategoryName(PitchCategory category);

/// The same name as Japanese writes it: 平板, 頭高, 中高, 尾高.
KAIWA_API const char *pitchCategoryJapanese(PitchCategory category);

/**
 * @brief What the shape sounds like, in one sentence.
 *
 * "heiban" on a card is a word in a language the reader is still learning,
 * printed next to the thing it was supposed to explain. The name is worth
 * keeping — it is what every other dictionary says — but it has to be able
 * to say what it means when asked (field report, 2026-09-13).
 */
KAIWA_API const char *pitchCategoryDescription(PitchCategory category);

} // namespace Nihongo
