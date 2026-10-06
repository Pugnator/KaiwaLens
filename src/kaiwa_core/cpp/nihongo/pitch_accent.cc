/**
 * @file pitch_accent.cc
 * @brief Implementation of the pitch helpers (#289 §4).
 */

#include "nihongo/pitch_accent.hh"

#include <cstdint>
#include <algorithm>
#include <charconv>

namespace Nihongo
{
namespace
{
/// Decode one UTF-8 sequence at @p pos. Returns its length in bytes.
std::size_t utf8Length(uint8_t lead)
{
    if (lead < 0x80)
    {
        return 1;
    }
    if (lead < 0xE0)
    {
        return 2;
    }
    if (lead < 0xF0)
    {
        return 3;
    }
    return 4;
}

/// Codepoint of the UTF-8 sequence starting at @p s, or 0 if malformed.
char32_t decodeUtf8(std::string_view s, std::size_t pos, std::size_t len)
{
    if (pos + len > s.size())
    {
        return 0;
    }
    const auto byte = [&](std::size_t i) { return static_cast<uint8_t>(s[pos + i]); };
    switch (len)
    {
    case 1:
        return byte(0);
    case 2:
        return static_cast<char32_t>((byte(0) & 0x1F) << 6 | (byte(1) & 0x3F));
    case 3:
        return static_cast<char32_t>((byte(0) & 0x0F) << 12 | (byte(1) & 0x3F) << 6 | (byte(2) & 0x3F));
    default:
        return static_cast<char32_t>((byte(0) & 0x07) << 18 | (byte(1) & 0x3F) << 12 | (byte(2) & 0x3F) << 6 |
                                     (byte(3) & 0x3F));
    }
}

/// Small ya/yu/yo and the small vowels, which attach to the mora before them
/// rather than counting as morae of their own. Both kana scripts, because a
/// reading may arrive in either (UniDic's kana field is katakana).
bool isCombiningSmallKana(char32_t cp)
{
    static constexpr char32_t kSmall[] = {
        // hiragana ぁぃぅぇぉ ゃゅょ ゎ
        U'ぁ',
        U'ぃ',
        U'ぅ',
        U'ぇ',
        U'ぉ',
        U'ゃ',
        U'ゅ',
        U'ょ',
        U'ゎ',
        // katakana ァィゥェォ ャュョ ヮ
        U'ァ',
        U'ィ',
        U'ゥ',
        U'ェ',
        U'ォ',
        U'ャ',
        U'ュ',
        U'ョ',
        U'ヮ',
    };
    return std::find(std::begin(kSmall), std::end(kSmall), cp) != std::end(kSmall);
}
} // namespace

std::vector<std::string> getKanaMorae(std::string_view kana)
{
    std::vector<std::string> morae;
    std::size_t pos = 0;
    while (pos < kana.size())
    {
        const std::size_t len = utf8Length(static_cast<uint8_t>(kana[pos]));
        if (pos + len > kana.size())
        {
            break; // malformed tail; stop rather than read past the end
        }
        const char32_t cp = decodeUtf8(kana, pos, len);

        // A small kana joins the mora before it. With nothing before it — a
        // reading that opens with ゃ is not a word — it stands alone rather
        // than being dropped, so the input can still be rebuilt.
        if (isCombiningSmallKana(cp) && !morae.empty())
        {
            morae.back().append(kana.substr(pos, len));
        }
        else
        {
            morae.emplace_back(kana.substr(pos, len));
        }
        pos += len;
    }
    return morae;
}

std::vector<int32_t> parseAccentTypes(std::string_view aType)
{
    std::vector<int32_t> accents;
    if (aType.empty() || aType == "*")
    {
        return accents;
    }

    std::size_t start = 0;
    while (start <= aType.size())
    {
        const std::size_t comma = aType.find(',', start);
        const std::size_t end = (comma == std::string_view::npos) ? aType.size() : comma;
        const std::string_view field = aType.substr(start, end - start);

        // Only plain digits. UniDic also uses forms like "C1" in the
        // neighbouring aConType column, and a stray one here should be
        // ignored rather than turned into 0, which reads as heiban.
        if (!field.empty() && std::all_of(field.begin(), field.end(), [](char c) { return c >= '0' && c <= '9'; }))
        {
            int32_t value = 0;
            if (std::from_chars(field.data(), field.data() + field.size(), value).ec == std::errc{})
            {
                accents.push_back(value);
            }
        }

        if (comma == std::string_view::npos)
        {
            break;
        }
        start = comma + 1;
    }
    return accents;
}

std::vector<MoraPitch> getMoraPitches(int32_t accentType, std::size_t moraCount)
{
    if (moraCount == 0 || accentType < 0)
    {
        return {};
    }
    // A downstep beyond the word cannot be drawn. Note accentType ==
    // moraCount is legal — that is 尾高, where the drop lands on the particle.
    if (static_cast<std::size_t>(accentType) > moraCount)
    {
        return {};
    }

    std::vector<MoraPitch> pitches(moraCount, MoraPitch::Low);
    if (accentType == 0)
    {
        // 平板: low first mora, high for the rest.
        for (std::size_t i = 1; i < moraCount; ++i)
        {
            pitches[i] = MoraPitch::High;
        }
        return pitches;
    }

    if (accentType == 1)
    {
        // 頭高: only the first mora is high.
        pitches[0] = MoraPitch::High;
        return pitches;
    }

    // 中高 / 尾高: low first, high from the second up to the downstep.
    for (std::size_t i = 1; i < static_cast<std::size_t>(accentType); ++i)
    {
        pitches[i] = MoraPitch::High;
    }
    return pitches;
}

bool isFollowingParticleHigh(int32_t accentType, std::size_t moraCount)
{
    // Only heiban carries the pitch onto what follows. Everything else has
    // dropped by then — including 尾高, which is the whole distinction.
    (void)moraCount;
    return accentType == 0;
}

std::optional<PitchCategory> getPitchCategory(int32_t accentType, std::size_t moraCount)
{
    if (moraCount == 0 || accentType < 0 || static_cast<std::size_t>(accentType) > moraCount)
    {
        return std::nullopt;
    }
    if (accentType == 0)
    {
        return PitchCategory::Heiban;
    }
    if (accentType == 1)
    {
        // A one-mora accented word is 頭高 by convention, not 尾高, even
        // though the downstep is also at the end.
        return PitchCategory::Atamadaka;
    }
    if (static_cast<std::size_t>(accentType) == moraCount)
    {
        return PitchCategory::Odaka;
    }
    return PitchCategory::Nakadaka;
}

const char *pitchCategoryName(PitchCategory category)
{
    switch (category)
    {
    case PitchCategory::Heiban:
        return "heiban";
    case PitchCategory::Atamadaka:
        return "atamadaka";
    case PitchCategory::Nakadaka:
        return "nakadaka";
    case PitchCategory::Odaka:
        return "odaka";
    }
    return "unknown";
}

const char *pitchCategoryJapanese(PitchCategory category)
{
    switch (category)
    {
    case PitchCategory::Heiban:
        return "平板";
    case PitchCategory::Atamadaka:
        return "頭高";
    case PitchCategory::Nakadaka:
        return "中高";
    case PitchCategory::Odaka:
        return "尾高";
    }
    return "";
}

const char *pitchCategoryDescription(PitchCategory category)
{
    // Said in morae and particles, because that is what the reader can hear.
    // The particle is the point for the last two: 平板 and 尾高 are identical
    // across the word itself and differ only in what happens after it.
    switch (category)
    {
    case PitchCategory::Heiban:
        return "Flat: low on the first mora, high for the rest, and a particle after the word stays high.";
    case PitchCategory::Atamadaka:
        return "Head-high: the first mora is high, everything after it is low.";
    case PitchCategory::Nakadaka:
        return "Middle-high: it rises after the first mora and falls again inside the word.";
    case PitchCategory::Odaka:
        return "Tail-high: high to the end of the word, but a particle after it drops.";
    }
    return "";
}

} // namespace Nihongo
