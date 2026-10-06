/**
 * @file antonym_ref.cc
 * @brief JMdict's reference-cell parser (spec 021, research R2).
 *
 * Came from Kotoba Battle's antonym round when the game left for its own
 * repository (spec 029): the word card's opposites and cross-references read
 * the same cells, so the parser stayed.
 */
#include "nihongo/antonym_ref.hh"

#include <cstdint>
#include <algorithm>
#include <cctype>

namespace Nihongo::Antonym
{
namespace
{
// "・" (U+30FB, katakana middle dot) as UTF-8 — the separator JMdict uses
// between a referenced word and its sense index.
constexpr const char kSenseDot[] = "\xE3\x83\xBB";

std::string trim(const std::string &s)
{
    std::size_t b = 0;
    std::size_t e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\r' || s[b] == '\t'))
    {
        ++b;
    }
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\r' || s[e - 1] == '\t'))
    {
        --e;
    }
    return s.substr(b, e - b);
}

bool allDigits(const std::string &s)
{
    return !s.empty() && std::all_of(s.begin(), s.end(), [](uint8_t c) { return std::isdigit(c) != 0; });
}
} // namespace

std::vector<Ref> parseReferenceCell(const std::string &cell)
{
    std::vector<Ref> out;
    std::size_t start = 0;
    while (start <= cell.size())
    {
        const std::size_t nl = cell.find('\n', start);
        const std::string token = trim(cell.substr(start, nl == std::string::npos ? std::string::npos : nl - start));
        if (!token.empty())
        {
            Ref ref;
            // The LAST middle dot decides: the word itself may contain one
            // (rare, but katakana compounds do), the sense index never does.
            const std::size_t dot = token.rfind(kSenseDot);
            if (dot != std::string::npos)
            {
                const std::string tail = token.substr(dot + sizeof(kSenseDot) - 1);
                if (allDigits(tail))
                {
                    ref.word = token.substr(0, dot);
                    ref.sense = std::stoi(tail);
                }
                else
                {
                    ref.word = token;
                }
            }
            else
            {
                ref.word = token;
            }
            out.push_back(std::move(ref));
        }
        if (nl == std::string::npos)
        {
            break;
        }
        start = nl + 1;
    }
    return out;
}
} // namespace Nihongo::Antonym
