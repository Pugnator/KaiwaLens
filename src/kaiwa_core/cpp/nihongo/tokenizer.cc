/**
 * @file tokenizer.cc
 * @brief Maximum Matching tokenizer implementation (pure — no database dependency).
 */

#include "nihongo/tokenizer.hh"
#include "luabind/lua_context.hh"
#include "luabind/lua_facade.hh"

#include "kana_proc.hh"
#include "nihongo/grammar/lemmatizer.hh" // IUniDicSource, MorphCandidate
#include "nihongo/unicode_convert.hh"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace Tokenizer
{
namespace
{
bool isWhitespace(char32_t c)
{
    return c == U' ' || c == U'\t' || c == U'\n' || c == U'\r' || c == U'\u3000';
}

// The particles a match may not swallow at its end: lexicon/particles.lua's
// tokenizer_split, read once. C++ held the list itself until spec 030's
// Phase 8 (GRAMMAR-CPP-SWEEP 2026-09-29, finding 5).
const std::unordered_set<char32_t> &particleSet()
{
    static const std::unordered_set<char32_t> particles = []
    {
        std::unordered_set<char32_t> set;
        LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
        LuaScripting::LuaTableFacade facade("LexiconParticles");
        for (const std::string &particle : facade.callFunction<std::vector<std::string>>("tokenizerSplit"))
        {
            const std::u32string codepoints = UnicodeConvert::detail::utf8ToUtf32(particle);
            if (codepoints.size() == 1)
            {
                set.insert(codepoints.front());
            }
        }
        return set;
    }();
    return particles;
}

bool isParticle(char32_t c)
{
    return particleSet().contains(c);
}

CharClass classify(char32_t c)
{
    if (c >= U'0' && c <= U'9')
    {
        return CharClass::Digit;
    }
    if (KanaProc::isJKanji(c))
    {
        return CharClass::Kanji;
    }
    if (KanaProc::isJHiragana(c))
    {
        return CharClass::Hiragana;
    }
    if (KanaProc::isJKatakana(c))
    {
        return CharClass::Katakana;
    }
    if (KanaProc::isLatin(c))
    {
        return CharClass::Latin;
    }
    if (KanaProc::isJPunctuation(c) || KanaProc::isLatinPunctuation(c))
    {
        return CharClass::Punctuation;
    }
    return CharClass::Other;
}

bool isJapaneseClass(CharClass k)
{
    return k == CharClass::Kanji || k == CharClass::Hiragana || k == CharClass::Katakana;
}

// ── Morph-recheck helpers ──────────────────────────────────────────────

bool isAllHiragana(const std::u32string &cp)
{
    if (cp.empty())
    {
        return false;
    }
    for (char32_t c : cp)
    {
        if (c < 0x3040u || c > 0x309Fu)
        {
            return false;
        }
    }
    return true;
}

/**
 * @brief Mini-DP re-segmenter: same unigram-cost lattice as Lemmatizer::analyze()
 *        applied to a single suspicious span.
 * @param utf8    The surface of the suspicious token.
 * @param cpBase  Its codepoint start offset in the overall text.
 * @param src     UniDic source for commonPrefixes().
 * @return A replacement token list. Size == 1 means no improvement was found.
 */
std::vector<Token> resegmentSpan(const std::string &utf8, std::size_t cpBase, const Grammar::IUniDicSource &src)
{
    const std::u32string cp = UnicodeConvert::detail::utf8ToUtf32(utf8);
    const std::size_t n = cp.size();

    constexpr std::int64_t kUnknownPenalty = 100000;
    constexpr std::int64_t kInf = std::numeric_limits<std::int64_t>::max() / 4;

    std::vector<std::int64_t> best(n + 1, kInf);
    std::vector<std::int32_t> nodeCount(n + 1, 0);
    std::vector<std::size_t> prev(n + 1, 0);
    std::vector<std::string> chosen(n + 1);
    std::vector<bool> chosenUnknown(n + 1, false);
    best[0] = 0;

    for (std::size_t i = 0; i < n; ++i)
    {
        if (best[i] >= kInf)
        {
            continue;
        }

        const std::string remaining = UnicodeConvert::detail::utf32ToUtf8(cp.substr(i));
        const auto cands = src.commonPrefixes(remaining);

        auto relax = [&](std::size_t j, std::int64_t addCost, const std::string &surf, bool unk)
        {
            const std::int64_t c = best[i] + addCost;
            const std::int32_t k = nodeCount[i] + 1;
            if (c < best[j] || (c == best[j] && k < nodeCount[j]))
            {
                best[j] = c;
                nodeCount[j] = k;
                prev[j] = i;
                chosen[j] = surf;
                chosenUnknown[j] = unk;
            }
        };

        for (const Grammar::MorphCandidate &cand : cands)
        {
            const std::size_t clen = UnicodeConvert::detail::utf8ToUtf32(cand.surface).size();
            if (clen > 0 && i + clen <= n)
            {
                relax(i + clen, cand.cost, cand.surface, false);
            }
        }
        // Unknown fallback: one codepoint at high cost.
        relax(i + 1, kUnknownPenalty, UnicodeConvert::detail::utf32ToUtf8(cp.substr(i, 1)), true);
    }

    // Backtrack.
    std::vector<Token> out;
    std::size_t pos = n;
    while (pos > 0)
    {
        const std::size_t p = prev[pos];
        Token tok;
        tok.text = chosen[pos];
        tok.start = cpBase + p;
        tok.end = cpBase + pos;
        tok.known = !chosenUnknown[pos];
        tok.klass = CharClass::Hiragana;
        out.push_back(std::move(tok));
        pos = p;
    }
    std::reverse(out.begin(), out.end());
    return out;
}

/**
 * @brief Post-processing pass: re-split all-hiragana JMDict tokens that
 *        UniDic analyses as multiple morphemes.
 *
 * Max-matching greedily keeps kana-spelled dictionary words whole
 * (したり=指定/・・・, してい=指定) even when they are really inflected verb
 * chains. UniDic is used as the arbiter: only tokens it segments into 2+
 * morphemes are re-split, so fixed kana expressions (ください、よろしく、
 * ありがとう) — which UniDic keeps whole — are left untouched.
 */
void recheckVerbChains(std::vector<Token> &tokens, const Grammar::IUniDicSource &src)
{
    for (std::size_t i = 0; i < tokens.size(); ++i)
    {
        Token &t = tokens[i];
        if (!t.known)
        {
            continue;
        }

        const std::u32string cp = UnicodeConvert::detail::utf8ToUtf32(t.text);
        if (!isAllHiragana(cp))
        {
            continue;
        }
        if (cp.size() < 2)
        {
            continue; // single hiragana is fine
        }

        // UniDic is the arbiter: re-split only when it yields >1 morpheme.
        auto reseg = resegmentSpan(t.text, t.start, src);
        if (reseg.size() <= 1)
        {
            continue; // UniDic keeps it whole — leave as-is
        }

        // Splice reseg in place of the single token.
        tokens.erase(tokens.begin() + static_cast<std::ptrdiff_t>(i));
        tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(i), reseg.begin(), reseg.end());
        // Advance past the newly inserted morphemes.
        i += reseg.size() - 1;
    }
}
} // anonymous namespace

MaxMatchTokenizer::MaxMatchTokenizer(const ITokenizerDict &dict, Options opts)
    : dict_(dict), opts_(opts), morphSource_(nullptr)
{
}

MaxMatchTokenizer::MaxMatchTokenizer(const ITokenizerDict &dict, Options opts,
                                     const Grammar::IUniDicSource *morphSource)
    : dict_(dict), opts_(opts), morphSource_(morphSource)
{
}

std::vector<Token> MaxMatchTokenizer::tokenize(std::string_view utf8) const
{
    std::vector<Token> out;
    if (utf8.empty())
    {
        return out;
    }

    const std::u32string cps = UnicodeConvert::detail::utf8ToUtf32(utf8);
    const std::u32string_view v(cps);
    const std::size_t n = v.size();

    auto makeToken = [&](std::size_t s, std::size_t e, bool known) -> Token
    {
        const std::u32string_view sub = v.substr(s, e - s);
        Token t;
        t.text = UnicodeConvert::detail::utf32ToUtf8(std::u32string(sub));
        t.start = s;
        t.end = e;
        t.known = known;
        t.klass = classify(v[s]);
        if (known)
        {
            t.dict_id = dict_.lookupId(sub);
        }
        return t;
    };

    // Forward longest-match over the Japanese span [s, e).
    auto matchForward = [&](std::size_t s, std::size_t e) -> std::vector<Token>
    {
        std::vector<Token> toks;
        std::size_t pos = s;
        while (pos < e)
        {
            const std::size_t maxLen = (std::min)(opts_.max_word_length, e - pos);
            bool matched = false;
            for (std::size_t len = maxLen; len >= 1; --len)
            {
                const std::u32string_view sub = v.substr(pos, len);
                if (dict_.contains(sub))
                {
                    std::size_t emitLen = len;
                    // Particle-aware: prevent a longer match from swallowing a trailing
                    // particle when the prefix is itself a valid word.
                    if (opts_.particle_aware && len >= 2 && isParticle(sub.back()) &&
                        dict_.contains(v.substr(pos, len - 1)))
                    {
                        emitLen = len - 1;
                    }
                    toks.push_back(makeToken(pos, pos + emitLen, true));
                    pos += emitLen;
                    matched = true;
                    break;
                }
            }
            if (!matched)
            {
                toks.push_back(makeToken(pos, pos + 1, false));
                ++pos;
            }
        }
        return toks;
    };

    // Backward longest-match over the Japanese span [s, e).
    auto matchBackward = [&](std::size_t s, std::size_t e) -> std::vector<Token>
    {
        std::vector<Token> toks;
        std::size_t pos = e;
        while (pos > s)
        {
            const std::size_t maxLen = (std::min)(opts_.max_word_length, pos - s);
            bool matched = false;
            for (std::size_t len = maxLen; len >= 1; --len)
            {
                const std::u32string_view sub = v.substr(pos - len, len);
                if (dict_.contains(sub))
                {
                    toks.push_back(makeToken(pos - len, pos, true));
                    pos -= len;
                    matched = true;
                    break;
                }
            }
            if (!matched)
            {
                toks.push_back(makeToken(pos - 1, pos, false));
                --pos;
            }
        }
        std::reverse(toks.begin(), toks.end());
        return toks;
    };

    auto totalFrequency = [&](const std::vector<Token> &toks) -> std::uint64_t
    {
        std::uint64_t sum = 0;
        for (const auto &t : toks)
        {
            if (t.known)
            {
                sum += dict_.frequency(v.substr(t.start, t.end - t.start));
            }
        }
        return sum;
    };

    auto segmentJapanese = [&](std::size_t s, std::size_t e) -> std::vector<Token>
    {
        std::vector<Token> fwd = matchForward(s, e);
        if (!opts_.bidirectional && !opts_.frequency_weighted)
        {
            return fwd;
        }
        std::vector<Token> bwd = matchBackward(s, e);
        if (opts_.frequency_weighted)
        {
            const std::uint64_t ff = totalFrequency(fwd);
            const std::uint64_t fb = totalFrequency(bwd);
            if (ff != fb)
            {
                // Prefer the segmentation whose known words are collectively more common.
                return fb > ff ? bwd : fwd;
            }
        }
        auto score = [](const std::vector<Token> &t)
        {
            std::size_t unk = 0;
            for (const auto &x : t)
            {
                if (!x.known)
                {
                    ++unk;
                }
            }
            return std::pair<std::size_t, std::size_t>(t.size(), unk);
        };
        // Fewer tokens wins; tie-break on fewer unknowns; final tie keeps forward.
        return score(bwd) < score(fwd) ? bwd : fwd;
    };

    std::size_t pos = 0;
    while (pos < n)
    {
        const char32_t c = v[pos];
        if (isWhitespace(c))
        {
            ++pos;
            continue;
        }

        const CharClass k = classify(c);
        if (isJapaneseClass(k))
        {
            std::size_t j = pos;
            while (j < n && !isWhitespace(v[j]) && isJapaneseClass(classify(v[j])))
            {
                ++j;
            }
            std::vector<Token> span = segmentJapanese(pos, j);
            out.insert(out.end(), span.begin(), span.end());
            pos = j;
        }
        else
        {
            // Group a run of the same non-Japanese class into a single token.
            std::size_t j = pos;
            while (j < n && !isWhitespace(v[j]) && classify(v[j]) == k)
            {
                ++j;
            }
            out.push_back(makeToken(pos, j, false));
            pos = j;
        }
    }

    if (opts_.morph_recheck && morphSource_ != nullptr)
    {
        recheckVerbChains(out, *morphSource_);
    }

    return out;
}

std::vector<std::string> MaxMatchTokenizer::words(std::string_view utf8) const
{
    std::vector<std::string> result;
    for (const Token &t : tokenize(utf8))
    {
        result.push_back(t.text);
    }
    return result;
}

CharClass classifyCodepoint(char32_t c)
{
    return classify(c);
}
} // namespace Tokenizer
