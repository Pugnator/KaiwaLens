/**
 * @file mecab_tokenizer.cc
 * @brief MeCab-backed tokenizer (#317).
 */

#include "nihongo/mecab_tokenizer.hh"
#include "luabind/lua_context.hh"
#include "luabind/lua_facade.hh"

#include "logger/log.hpp"
#include "nihongo/unicode_convert.hh"

#include <mecab.h>

#include <algorithm>
#include <array>
#include <cstring>

namespace Tokenizer
{
namespace
{
CharClass classify(char32_t cp)
{
    if ((cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0x3400 && cp <= 0x4DBF) || cp == 0x3005)
    {
        return CharClass::Kanji;
    }
    if (cp >= 0x3040 && cp <= 0x309F)
    {
        return CharClass::Hiragana;
    }
    if ((cp >= 0x30A0 && cp <= 0x30FF) || (cp >= 0x31F0 && cp <= 0x31FF) || cp == 0xFF70)
    {
        return CharClass::Katakana;
    }
    if ((cp >= U'A' && cp <= U'Z') || (cp >= U'a' && cp <= U'z') || (cp >= 0xFF21 && cp <= 0xFF3A) ||
        (cp >= 0xFF41 && cp <= 0xFF5A))
    {
        return CharClass::Latin;
    }
    if ((cp >= U'0' && cp <= U'9') || (cp >= 0xFF10 && cp <= 0xFF19))
    {
        return CharClass::Digit;
    }
    if (cp < 0x80 || (cp >= 0x3000 && cp <= 0x303F) || (cp >= 0xFF00 && cp <= 0xFF0F))
    {
        return CharClass::Punctuation;
    }
    return CharClass::Other;
}

bool containsKanjiOrKatakana(std::u32string_view text)
{
    return std::any_of(text.begin(), text.end(),
                       [](char32_t cp)
                       {
                           const CharClass k = classify(cp);
                           return k == CharClass::Kanji || k == CharClass::Katakana;
                       });
}
} // namespace

class MeCabTokenizer::Impl
{
  public:
    Impl(Options options, const ITokenizerDict *dict) : options_(std::move(options)), dict_(dict)
    {
        // MeCab insists on a resource file. None of its settings matter here —
        // the dictionary's own dicrc is loaded from the dicdir regardless —
        // so point it at the null device rather than shipping an empty file.
#ifdef _WIN32
        static constexpr const char *kNullRc = "NUL";
#else
        static constexpr const char *kNullRc = "/dev/null";
#endif
        const std::array<const char *, 5> argv = {"kaiwalens", "-r", kNullRc, "-d", options_.dicdir.c_str()};
        tagger_ = mecab_new(static_cast<int>(argv.size()), const_cast<char **>(argv.data()));
        if (tagger_ == nullptr)
        {
            // In a static build MeCab's TLS error channel never initialises
            // (DllMain does not run), so mecab_strerror may only say
            // "Unknown Error". Append what we actually know.
            const char *why = mecab_strerror(nullptr);
            error_ = std::string("MeCab tagger creation failed: ") + (why != nullptr ? why : "unknown") +
                     " (dicdir: " + options_.dicdir + ")";
            LOG_INFO("MeCabTokenizer: {}\n", error_);
        }
    }

    ~Impl()
    {
        if (tagger_ != nullptr)
        {
            mecab_destroy(tagger_);
        }
    }

    bool ok() const
    {
        return tagger_ != nullptr;
    }

    const std::string &error() const
    {
        return error_;
    }

    std::vector<Token> tokenize(std::string_view utf8) const
    {
        std::vector<Token> out;
        if (tagger_ == nullptr || utf8.empty())
        {
            return out;
        }

        // Length-aware parse: the input view is not NUL-terminated.
        const mecab_node_t *node = mecab_sparse_tonode2(tagger_, utf8.data(), utf8.size());
        if (node == nullptr)
        {
            LOG_DEBUG("MeCabTokenizer: parse failed\n");
            return out;
        }

        // MeCab reports surfaces as pointers into the input buffer. Token
        // offsets are CODEPOINTS (the contract every consumer relies on), so
        // walk the bytes between the previous position and each surface once,
        // counting codepoints as we go — including whitespace MeCab skipped,
        // which is emitted as its own token so concatenation reproduces the
        // input exactly (the corpus scorer depends on that).
        std::size_t bytePos = 0;
        std::size_t cpPos = 0;
        const auto advanceTo = [&](std::size_t targetByte)
        {
            while (bytePos < targetByte && bytePos < utf8.size())
            {
                const auto lead = static_cast<unsigned char>(utf8[bytePos]);
                bytePos += lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
                ++cpPos;
            }
        };

        // POS1 per emitted token, aligned with `out`. Only the merge step
        // reads it, so it stays internal rather than widening Token.
        std::vector<std::string> pos1;

        for (; node != nullptr; node = node->next)
        {
            if (node->stat == MECAB_BOS_NODE || node->stat == MECAB_EOS_NODE)
            {
                continue;
            }

            const auto surfaceByte = static_cast<std::size_t>(node->surface - utf8.data());

            if (surfaceByte > bytePos)
            {
                // Whitespace (or anything else MeCab skipped) between tokens.
                Token gap;
                gap.text.assign(utf8.substr(bytePos, surfaceByte - bytePos));
                gap.start = cpPos;
                advanceTo(surfaceByte);
                gap.end = cpPos;
                gap.klass = CharClass::Punctuation;
                out.push_back(std::move(gap));
                pos1.emplace_back();
            }

            Token token;
            token.text.assign(node->surface, node->length);
            token.start = cpPos;
            advanceTo(surfaceByte + node->length);
            token.end = cpPos;

            const std::u32string u32 = UnicodeConvert::detail::utf8ToUtf32(token.text);
            token.klass = u32.empty() ? CharClass::Other : classify(u32.front());
            if (dict_ != nullptr)
            {
                token.known = dict_->contains(u32);
                if (token.known)
                {
                    token.dict_id = dict_->lookupId(u32);
                }
            }
            out.push_back(std::move(token));

            // First CSV field of the feature string is the coarse POS
            // (名詞, 助詞, 助動詞, …). Unknown-word nodes still carry one.
            const char *feature = node->feature != nullptr ? node->feature : "";
            const char *comma = std::strchr(feature, ',');
            pos1.emplace_back(feature,
                              comma != nullptr ? static_cast<std::size_t>(comma - feature) : std::strlen(feature));
        }

        if (options_.merge_compounds && dict_ != nullptr)
        {
            mergeCompounds(out, pos1);
        }
        return out;
    }

  private:
    /// Rejoin 短単位 morphemes into the words a reader actually looks up.
    ///
    /// Greedy, longest-first: at each token, try the longest concatenation the
    /// dictionary recognises (up to max_merge_morphemes) and take it. Two
    /// guards keep this from doing harm:
    ///   * the merged span must contain kanji or katakana — には and では are
    ///     JMdict entries, and merging bare particle runs erases boundaries
    ///     every gold segmentation wants;
    ///   * only a strictly multi-token merge counts, so this can only remove
    ///     boundaries UniDic over-produced, never invent new ones. UniDic's
    ///     recall on the gold corpus is 1.000, which is exactly why repairing
    ///     by merge is sound.
    void mergeCompounds(std::vector<Token> &tokens, const std::vector<std::string> &pos1) const
    {
        std::vector<Token> merged;
        merged.reserve(tokens.size());

        // A merge may not END on a particle. JMdict lexicalises a number of
        // content-word + particle combinations — 今日は is こんにちは, 何を is
        // an interjection, 続いて an adverb — and merging those erases the
        // particle boundary in ordinary sentences where the words simply
        // happen to be adjacent. 助動詞 stays mergeable on purpose: 本当に is
        // 本当 + auxiliary に, and that merge is the wanted one.
        // The pos1 names come from lexicon/particles.lua (merge_refuses_pos), read
        // once (spec 030, Phase 8).
        static const std::vector<std::string> refused = []
        {
            LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());
            LuaScripting::LuaTableFacade facade("LexiconParticles");
            return facade.callFunction<std::vector<std::string>>("mergeRefusesPos");
        }();
        const auto isParticle = [&pos1](std::size_t index)
        { return index < pos1.size() && std::find(refused.begin(), refused.end(), pos1[index]) != refused.end(); };

        std::size_t i = 0;
        while (i < tokens.size())
        {
            std::size_t bestEnd = i; // exclusive; == i means no merge
            std::u32string accumulated = UnicodeConvert::detail::utf8ToUtf32(tokens[i].text);

            std::u32string probe = accumulated;
            const std::size_t limit = (std::min)(tokens.size(), i + options_.max_merge_morphemes);
            for (std::size_t j = i + 1; j < limit; ++j)
            {
                probe += UnicodeConvert::detail::utf8ToUtf32(tokens[j].text);
                if (!isParticle(j) && containsKanjiOrKatakana(probe) && dict_->contains(probe))
                {
                    bestEnd = j;
                    accumulated = probe;
                }
            }

            if (bestEnd == i)
            {
                merged.push_back(std::move(tokens[i]));
                ++i;
                continue;
            }

            Token combined;
            combined.start = tokens[i].start;
            combined.end = tokens[bestEnd].end;
            for (std::size_t j = i; j <= bestEnd; ++j)
            {
                combined.text += tokens[j].text;
            }
            combined.known = true;
            combined.dict_id = dict_->lookupId(accumulated);
            combined.klass = tokens[i].klass;
            merged.push_back(std::move(combined));
            i = bestEnd + 1;
        }

        tokens = std::move(merged);
    }

    Options options_;
    const ITokenizerDict *dict_;
    mecab_t *tagger_ = nullptr;
    std::string error_;
};

MeCabTokenizer::MeCabTokenizer(Options options, const ITokenizerDict *dict)
    : pimpl_(std::make_unique<Impl>(std::move(options), dict))
{
}

MeCabTokenizer::~MeCabTokenizer() = default;

bool MeCabTokenizer::ok() const
{
    return pimpl_->ok();
}

const std::string &MeCabTokenizer::error() const
{
    return pimpl_->error();
}

std::vector<Token> MeCabTokenizer::tokenize(std::string_view utf8) const
{
    return pimpl_->tokenize(utf8);
}

std::vector<std::string> MeCabTokenizer::words(std::string_view utf8) const
{
    std::vector<std::string> out;
    for (auto &token : pimpl_->tokenize(utf8))
    {
        out.push_back(std::move(token.text));
    }
    return out;
}

} // namespace Tokenizer
