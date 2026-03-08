/**
 * @file kotoba_feedback.cc
 * @brief Wordle-style kana feedback algorithm implementation.
 *
 * Two-pass algorithm operating on full-width kana codepoints:
 *   Pass 1: Mark exact positional matches as Correct (green).
 *   Pass 2: For remaining characters, mark those present in the target
 *           as WrongPosition (yellow), consuming one target char per match.
 *   Remainder: Mark as NotInWord (grey).
 */

#include "kotoba_feedback.hpp"
#include "logger/log.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace Kotoba
{

    /** Extract byte value as unsigned integer for UTF-8 arithmetic. */
    static constexpr uint32_t ubyte(char c) noexcept
    {
        return static_cast<unsigned char>(c); // NOSONAR — UTF-8 decoding needs integer arithmetic, not std::byte
    }

    /* ── UTF-8 → codepoint splitting ──
     * Each kana character is 3 bytes in UTF-8 (U+3040–U+30FF range).
     * We split into a vector of uint32_t codepoints for positional comparison.
     */
    static std::vector<uint32_t> utf8ToCodepoints(const std::string &s)
    {
        std::vector<uint32_t> out;
        out.reserve(s.size() / 3 + 1);
        size_t i = 0;
        while (i < s.size())
        {
            uint32_t cp = 0;
            if (auto c = ubyte(s[i]);
                c < 0x80)
            {
                cp = c;
                i += 1;
            }
            else if ((c & 0xE0) == 0xC0)
            {
                cp = (c & 0x1F) << 6;
                if (i + 1 < s.size())
                    cp |= (ubyte(s[i + 1]) & 0x3F);
                i += 2;
            }
            else if ((c & 0xF0) == 0xE0)
            {
                cp = (c & 0x0F) << 12;
                if (i + 1 < s.size())
                    cp |= (ubyte(s[i + 1]) & 0x3F) << 6;
                if (i + 2 < s.size())
                    cp |= (ubyte(s[i + 2]) & 0x3F);
                i += 3;
            }
            else if ((c & 0xF8) == 0xF0)
            {
                cp = (c & 0x07) << 18;
                if (i + 1 < s.size())
                    cp |= (ubyte(s[i + 1]) & 0x3F) << 12;
                if (i + 2 < s.size())
                    cp |= (ubyte(s[i + 2]) & 0x3F) << 6;
                if (i + 3 < s.size())
                    cp |= (ubyte(s[i + 3]) & 0x3F);
                i += 4;
            }
            else
            {
                // Invalid UTF-8 byte — skip
                i += 1;
                continue;
            }
            out.push_back(cp);
        }
        return out;
    }

    std::vector<CharFeedback> computeFeedback(const std::string &guess,
                                              const std::string &target)
    {
        auto guessCp = utf8ToCodepoints(guess);
        auto targetCp = utf8ToCodepoints(target);

        const size_t len = guessCp.size();
        std::vector<CharFeedback> result(len, CharFeedback::NotInWord);

        if (len == 0)
            return result;

        // Track which target positions have been "consumed" by a match
        std::vector<bool> targetUsed(targetCp.size(), false);

        // ── Pass 1: Exact positional matches → Correct (green) ──
        for (size_t i = 0; i < len && i < targetCp.size(); ++i)
        {
            if (guessCp[i] == targetCp[i])
            {
                result[i] = CharFeedback::Correct;
                targetUsed[i] = true;
            }
        }

        // ── Pass 2: Wrong-position matches → WrongPosition (yellow) ──
        // For each non-green guess char, scan target for an unconsumed match.
        for (size_t i = 0; i < len; ++i)
        {
            if (result[i] == CharFeedback::Correct)
                continue;

            for (size_t j = 0; j < targetCp.size(); ++j)
            {
                if (!targetUsed[j] && guessCp[i] == targetCp[j])
                {
                    result[i] = CharFeedback::WrongPosition;
                    targetUsed[j] = true;
                    break;
                }
            }
            // If no match found, remains NotInWord (set by default)
        }

        return result;
    }

} // namespace Kotoba
