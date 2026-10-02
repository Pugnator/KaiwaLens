/**
 * @file segmenter.cc
 * @brief A line as words, from the scan, with the tokenizer engine behind it.
 */

#include "nihongo/segmenter.hh"

#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "nihongo/grammar/stemmer_base.hh"
#include "nihongo/grammar/unidic_lemmatizer_source.hh"
#include "nihongo/tokenizer_dicts.hh"
#include "nihongo/unicode_convert.hh"
#ifdef KAIWA_HAS_MECAB
#include "nihongo/mecab_tokenizer.hh"
#endif

#include <string>
#include <utility>

namespace Segmenter
{
namespace
{
/// The engine with the UniDic source its morph recheck reads, kept alive
/// together.
class ConfiguredEngine final : public Tokenizer::ITokenizer
{
  public:
    ConfiguredEngine(const Tokenizer::ITokenizerDict &dict, Search::DictSearch &search)
        : morphSource_(search.unidict.get())
    {
        // The shipping profile, corpus-verified (tst_tokenizer_corpus.cc):
        // frequency weighting adds +1.5pt F1 on top of the morph recheck;
        // bidirectional measurably hurts. The recheck needs UniDic data,
        // asked through the memoised probe (#380).
        Tokenizer::Options opts;
        opts.frequency_weighted = true;
        opts.morph_recheck = search.unidict && search.unidict->available();
        inner_ = Tokenizer::makeTokenizer(dict, opts, opts.morph_recheck ? &morphSource_ : nullptr);
    }

    std::vector<Tokenizer::Token> tokenize(std::string_view utf8) const override
    {
        return inner_->tokenize(utf8);
    }

    std::vector<std::string> words(std::string_view utf8) const override
    {
        return inner_->words(utf8);
    }

    const char *engine() const override
    {
        return inner_->engine();
    }

  private:
    Grammar::UniDicLemmatizerSource morphSource_;
    std::unique_ptr<Tokenizer::ITokenizer> inner_;
};
} // namespace

std::unique_ptr<Tokenizer::ITokenizer> engine(const Tokenizer::ITokenizerDict &dict, Search::DictSearch &search)
{
    return std::make_unique<ConfiguredEngine>(dict, search);
}

std::vector<Tokenizer::Token> parts(std::string_view utf8, Search::DictSearch &search)
{
    RECORD_CALL();
    std::vector<Tokenizer::Token> out;
#ifdef KAIWA_HAS_MECAB
    if (utf8.empty() || !search.jmdict)
    {
        return out;
    }
    const std::string dicdir = Tokenizer::mecabDictionaryDir();
    if (dicdir.empty())
    {
        return out;
    }
    // A tagger maps the dictionary in, which is not per-lookup work: one per
    // thread (a tagger is not thread-safe), made again only if the dictionary
    // moved. No JMdict behind it: ids are looked up below, against the
    // caller's search, so the tagger outlives any one DictSearch.
    thread_local std::string taggerFor;
    thread_local std::unique_ptr<Tokenizer::MeCabTokenizer> tagger;
    if (!tagger || taggerFor != dicdir)
    {
        Tokenizer::MeCabTokenizer::Options options;
        options.dicdir = dicdir;
        options.merge_compounds = false;
        tagger = std::make_unique<Tokenizer::MeCabTokenizer>(options);
        taggerFor = dicdir;
    }
    if (!tagger->ok())
    {
        return out;
    }
    out = tagger->tokenize(utf8);
    if (out.size() < 2)
    {
        out.clear();
        return out;
    }
    const Tokenizer::JMDictTokenizerDict dict(search.jmdict.get());
    for (Tokenizer::Token &token : out)
    {
        const std::u32string codepoints = UnicodeConvert::detail::utf8ToUtf32(token.text);
        token.known = dict.contains(codepoints);
        if (token.known)
        {
            token.dict_id = dict.lookupId(codepoints);
        }
    }
#else
    (void)utf8;
    (void)search;
#endif
    return out;
}

std::vector<Tokenizer::Token> words(std::string_view utf8, Search::DictSearch &search)
{
    RECORD_CALL();
    std::vector<Tokenizer::Token> out;
    if (utf8.empty() || !search.jmdict)
    {
        return out;
    }
    const Tokenizer::JMDictTokenizerDict dict(search.jmdict.get());

    const std::vector<Grammar::ScanWord> scanned = Grammar::scanSegments(std::string(utf8));
    if (scanned.empty())
    {
        // The scan could not run (a Lua error, logged where it happened).
        // The line is still shown as words, the engine's.
        LOG_DEBUG("Segmenter: no scan for '{}'; the tokenizer engine's words\n", utf8);
        return engine(dict, search)->tokenize(utf8);
    }

    std::size_t offset = 0;
    out.reserve(scanned.size());
    for (const Grammar::ScanWord &word : scanned)
    {
        const std::u32string codepoints = UnicodeConvert::detail::utf8ToUtf32(word.text);
        Tokenizer::Token token;
        token.text = word.text;
        token.start = offset;
        token.end = offset + codepoints.size();
        token.known = word.known;
        token.klass = codepoints.empty() ? Tokenizer::CharClass::Other : Tokenizer::classifyCodepoint(codepoints[0]);
        if (word.known)
        {
            // The entry is the headword's the scan validated with:
            // 食べたら is 食べる's, 勉強しています 勉強's.
            const std::string &base = word.base.empty() ? word.text : word.base;
            token.dict_id = dict.lookupId(UnicodeConvert::detail::utf8ToUtf32(base));
        }
        offset = token.end;
        out.push_back(std::move(token));
    }
    return out;
}
} // namespace Segmenter
