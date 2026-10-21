#include "watch_words.hh"
#include "kaiwa_snippet.hh"
#include "nihongo/segmenter.hh"
#include "metrics/profiler.hh"
#include "lookup_log.hh"
#include "logger/log.hpp"
namespace KaiwaUI::Watch
{
std::vector<KaiwaUI::Strip::Token> tokenize(const std::string &text)
{
    RECORD_CALL();
    std::vector<KaiwaUI::Strip::Token> out;
    auto search = SnippetProcessor::get().lockSearch();
    if (!search || !search->jmdict)
    {
        return out;
    }

    const auto grammar = Nihongo::watchGrammarMask(text);

    // The words the overlay shows for the same line (Segmenter::words).
    // Until 2026-10-01 the strip ran the tokenizer with no options at all,
    // neither the overlay's words nor the engine's shipping profile.
    for (const Tokenizer::Token &token : Segmenter::words(text, *search))
    {
        if (token.text.empty())
        {
            continue;
        }
        KaiwaUI::Strip::Token st;
        st.surface = token.text;
        st.beginCp = token.start;
        st.endCp = token.end;
        if (token.dict_id.has_value())
        {
            st.entryId = *token.dict_id;
            const auto glosses = search->jmdict->gloss_by_id(st.entryId);
            if (!glosses.empty())
            {
                st.meaning = glosses.front();
            }
            const auto readings = search->jmdict->reading_by_id(st.entryId);
            if (!readings.empty())
            {
                st.reading = readings.front();
            }
            // Keep the spelling that the scanner actually validated. JMdict
            // entries can have several spellings, and its first spelling is not
            // necessarily the one present on screen. For an exact-form token,
            // token.base is empty, so use the surface itself; choosing ついて行く
            // for displayed 付いて行く would make furigana alignment reject it.
            st.dictionaryForm = token.base.empty() ? token.text : token.base;
        }
        st.inlineMeaning = Nihongo::watchInlineMeaning(grammar, st.beginCp, st.endCp, st.meaning);
        out.push_back(std::move(st));
    }
    return out;
}

int32_t distinctDaysOf(const std::string &surface)
{
    static Notes::LookupLog log;
    try
    {
        return log.stats(surface).distinctDays;
    }
    catch (const std::exception &e)
    {
        LOG_DEBUG("Strip: lookup stats for '{}' failed: {}\n", surface, e.what());
        return 0;
    }
}

} // namespace KaiwaUI::Watch
