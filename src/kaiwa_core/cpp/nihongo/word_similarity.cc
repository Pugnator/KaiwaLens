/**
 * @file word_similarity.cc
 * @brief Resemblance between two words (spec 021, research R6).
 */
#include "nihongo/word_similarity.hpp"

#include <algorithm>
#include <cctype>
#include <map>

namespace Nihongo
{
namespace
{
std::string lower(std::string s)
{
    for (auto &c : s)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool isIdeograph(uint32_t cp)
{
    return (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0x3400 && cp <= 0x4DBF) || (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0x20000 && cp <= 0x2FA1F);
}

/// Decode one UTF-8 sequence starting at s[i]; advances i. Malformed input
/// yields U+FFFD and advances one byte, so a bad string degrades rather
/// than loops.
uint32_t nextCodepoint(const std::string &s, std::size_t &i)
{
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80)
    {
        ++i;
        return c;
    }
    int extra = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : (c >= 0xC0) ? 1 : 0;
    // The last continuation byte is s[i + extra], so it has to be in range.
    if (extra == 0 || i + extra >= s.size())
    {
        ++i;
        return 0xFFFD;
    }
    uint32_t cp = c & (0x3F >> extra);
    for (int k = 1; k <= extra; ++k)
    {
        if (i + k >= s.size())
        {
            ++i;
            return 0xFFFD;
        }
        cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
    }
    i += static_cast<std::size_t>(extra) + 1;
    return cp;
}

/// First `n` codepoints of a UTF-8 string, as a string; empty when shorter.
std::string headCodepoints(const std::string &s, std::size_t n)
{
    std::size_t i = 0;
    std::size_t count = 0;
    while (i < s.size() && count < n)
    {
        nextCodepoint(s, i);
        ++count;
    }
    return count == n ? s.substr(0, i) : std::string();
}

std::string tailCodepoints(const std::string &s, std::size_t n)
{
    std::vector<std::size_t> starts;
    for (std::size_t i = 0; i < s.size();)
    {
        starts.push_back(i);
        nextCodepoint(s, i);
    }
    if (starts.size() < n)
    {
        return {};
    }
    return s.substr(starts[starts.size() - n]);
}

float readingOverlap(const std::string &a, const std::string &b)
{
    if (a.empty() || b.empty())
    {
        return 0.0f;
    }
    if (a == b)
    {
        return 1.0f;
    }
    const std::string ha = headCodepoints(a, 2);
    const std::string hb = headCodepoints(b, 2);
    if (!ha.empty() && ha == hb)
    {
        return 0.5f;
    }
    const std::string ta = tailCodepoints(a, 2);
    const std::string tb = tailCodepoints(b, 2);
    if (!ta.empty() && ta == tb)
    {
        return 0.5f;
    }
    return 0.0f;
}

float multisetJaccard(const std::vector<uint32_t> &a, const std::vector<uint32_t> &b)
{
    if (a.empty() && b.empty())
    {
        return 0.0f;
    }
    std::map<uint32_t, int> ca;
    std::map<uint32_t, int> cb;
    for (auto cp : a)
    {
        ++ca[cp];
    }
    for (auto cp : b)
    {
        ++cb[cp];
    }
    int inter = 0;
    for (const auto &[cp, n] : ca)
    {
        auto it = cb.find(cp);
        if (it != cb.end())
        {
            inter += std::min(n, it->second);
        }
    }
    const int uni = static_cast<int>(a.size() + b.size()) - inter;
    return uni > 0 ? static_cast<float>(inter) / static_cast<float>(uni) : 0.0f;
}
} // namespace

WordKinds kindsFromPos(const std::vector<std::string> &posStrings)
{
    WordKinds k;
    for (const auto &raw : posStrings)
    {
        const std::string p = lower(raw);
        // Order matters only for readability; a string may set several bits
        // ("noun or verb acting prenominally" is both, and that is correct).
        if (p.find("noun") != std::string::npos)
        {
            k.set(KindNoun);
        }
        if (p.find("verb") != std::string::npos && p.find("adverb") == std::string::npos)
        {
            k.set(KindVerb);
        }
        if (p.find("adjectiv") != std::string::npos)
        {
            k.set(KindAdjective);
        }
        if (p.find("adverb") != std::string::npos)
        {
            k.set(KindAdverb);
        }
        if (p.find("expression") != std::string::npos)
        {
            k.set(KindExpression);
        }
    }
    return k;
}

std::vector<uint32_t> kanjiOf(const std::string &surfaceUtf8)
{
    std::vector<uint32_t> out;
    for (std::size_t i = 0; i < surfaceUtf8.size();)
    {
        const uint32_t cp = nextCodepoint(surfaceUtf8, i);
        if (isIdeograph(cp))
        {
            out.push_back(cp);
        }
    }
    return out;
}

float wordSimilarity(const WordFeatures &a, const WordFeatures &b)
{
    const float jac = multisetJaccard(a.kanji, b.kanji);
    const float ro = readingOverlap(a.reading, b.reading);
    const float kind = (a.kinds & b.kinds).any() ? 1.0f : 0.0f;
    // Identity: same kanji multiset and same reading. Kind is folded in so
    // that a word compared with itself reaches exactly 1.0 only when it has
    // a kind at all; a kind-less word tops out at 0.9, which keeps "same
    // kind" a real signal rather than a free tenth.
    return 0.6f * jac + 0.3f * ro + 0.1f * kind;
}

std::vector<SimilarWord> mostSimilarWords(const WordFeatures &target, const std::vector<WordFeatures> &pool,
                                          std::size_t limit, float minScore)
{
    std::vector<SimilarWord> scored;
    scored.reserve(pool.size());
    for (const auto &cand : pool)
    {
        if (cand.entryId == target.entryId)
        {
            continue;
        }
        const float s = wordSimilarity(target, cand);
        if (s >= minScore)
        {
            scored.push_back({cand.entryId, s});
        }
    }
    std::stable_sort(scored.begin(), scored.end(),
                     [](const SimilarWord &x, const SimilarWord &y) { return x.score > y.score; });
    if (scored.size() > limit)
    {
        scored.resize(limit);
    }
    return scored;
}
} // namespace Nihongo
