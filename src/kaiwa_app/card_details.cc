/**
 * @file card_details.cc
 * @brief The word card's details, built on the snippet worker.
 */

#include "card_details.hh"

#include "kaiwa_snippet.hh"
#include "word_card_model.hh"

#include "dict_search.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "metrics/sql_trace.hh"
#include "nihongo/grammar/conjugation_tables.hh"
#include "nihongo/grammar/word_analyzer.hh"
#include "nihongo/kanji_similarity.hh"
#include "nihongo/pitch_accent.hh"
#include "nihongo/unidic_search.hh"
#include "settings/manager.hh"

#include <optional>

namespace
{
/// KANJIDIC's facts for the kanji the card shows: those of what was looked
/// up or, for a word looked up in kana, of the one spelling the card shows
/// under it.
std::vector<CardDetails::Kanji> kanjiOf(Search::DictSearch &search, const std::string &snippet, const SnippetInfo &info)
{
    const std::string shownSpelling =
        !info.getWords().front().getKanji().empty() ? info.getWords().front().getKanji().front() : std::string();
    // The look-alike pool (spec 032 T046): read from the corpus once, by
    // whichever of the warm-up and the first card gets here first.
    Nihongo::LookAlikes &lookAlikes = Nihongo::LookAlikes::shared();
    const bool lookAlikesReady = lookAlikes.ensureLoaded(Settings::getMainDatabasePath());

    std::vector<CardDetails::Kanji> rows;
    for (const uint32_t cp : KaiwaUI::cardKanji(snippet, shownSpelling))
    {
        CardDetails::Kanji row;
        row.cp = cp;
        if (search.kanjidict)
        {
            if (const uint32_t id = search.kanjidict->id_by_code_point(cp); id != 0)
            {
                row.strokeCount = search.kanjidict->stroke_number_by_id(id);
                for (const auto &k : search.kanjidict->kun_by_id(id))
                {
                    row.kun += row.kun.empty() ? k : ("  " + k);
                }
                for (const auto &o : search.kanjidict->on_by_id(id))
                {
                    row.on += row.on.empty() ? o : ("  " + o);
                }
                std::size_t shown = 0;
                for (const auto &m : search.kanjidict->meaning_by_id(id))
                {
                    if (shown++ == 5)
                    {
                        break;
                    }
                    row.meanings += row.meanings.empty() ? m : (", " + m);
                }
            }
        }
        if (lookAlikesReady)
        {
            for (const auto &look : lookAlikes.find(cp))
            {
                row.lookAlikes.push_back({look.codepoint, look.literal,
                                          look.onlyInTarget.empty() ? "" : look.onlyInTarget.front(),
                                          look.onlyInThis.empty() ? "" : look.onlyInThis.front()});
            }
        }
        rows.push_back(std::move(row));
    }
    return rows;
}
} // namespace

std::shared_ptr<const CardDetails> buildCardDetails(Search::DictSearch &search, const std::string &snippet,
                                                    const SnippetInfo &info)
{
    RECORD_CALL();
    Kaiwa::Metrics::SqlRequestScope requestMetrics("card-details");
    // The snippet worker's own: nothing else calls these (Lua-locked, #329).
    static Grammar::ConstructionFinder constructionFinder;
    static Grammar::WordAnalyzer analyzer;

    auto details = std::make_shared<CardDetails>();
    const bool hasEntry = info.ok && !info.getWords().empty();
    if (hasEntry)
    {
        const auto &top = info.getWords().front();
        details->dictionaryForm = !top.getKanji().empty()
                                      ? top.getKanji().front()
                                      : (!top.getReadings().empty() ? top.getReadings().front() : "");
        if (!top.getReadings().empty())
        {
            details->dictionaryReading = top.getReadings().front();
        }
        if (!top.getMeanings().empty())
        {
            details->gloss = top.getMeanings().front();
        }
    }
    details->constructions = constructionFinder.find(snippet);

    // ません is inflection, not a catalogue construction; its label comes
    // from the analyzer's own vocabulary ("polite negative").
    std::optional<Grammar::WordAnalysisResult> analyzed;
    if (hasEntry && snippet != details->dictionaryForm)
    {
        try
        {
            const auto &analysis = analyzed.emplace(analyzer.analyze(snippet));
            if (analysis.conjugation)
            {
                const auto &c = *analysis.conjugation;
                // Which grammar goes into the bracket, and in which order, is
                // inflection/conjugation_tables.lua's (AGENTS.md).
                const auto label = Grammar::ConjugationTables::cardLabel(c.tense, c.polarity, c.formality, c.form_type);
                details->inflectionFamily = label.family;
                details->inflectionKey = label.key;
            }
        }
        catch (const std::exception &e)
        {
            // No analysis, no bracket - the header still stands.
            LOG_DEBUG("Word card: no inflection label for {}: {}\n", snippet, e.what());
        }
    }
    if (!hasEntry)
    {
        return details;
    }

    // The conjugation table (spec 032 T055): the stored one of the entry the
    // analysis settled on, or of the card's first entry when the word was
    // looked up as written; the row that is the snippet is marked.
    try
    {
        std::vector<Grammar::ConjugationForm> table;
        std::string method;
        if (analyzed && analyzed->entry_id != 0)
        {
            table = analyzed->conjugation_table;
            details->conjugationEntry = analyzed->entry_id;
            method = analyzed->conjugation ? analyzed->conjugation->method : std::string();
        }
        else
        {
            details->conjugationEntry = info.getWords().front().getId();
            table = analyzer.storedTable(details->conjugationEntry);
        }
        const int32_t marked = Grammar::conjugationHighlight(table, snippet, method);
        for (std::size_t i = 0; i < table.size(); ++i)
        {
            details->conjugation.push_back(
                {table[i].form_label, table[i].conjugation, static_cast<int32_t>(i) == marked});
        }
    }
    catch (const std::exception &e)
    {
        LOG_DEBUG("Word card: no conjugation table for {}: {}\n", snippet, e.what());
        details->conjugation.clear();
    }

    // Pitch accent for the dictionary form (#341), and the two dictionaries'
    // classes (spec 032 T050), compared in Lua.
    if (!details->dictionaryForm.empty())
    {
        std::vector<std::string> jmdictPos;
        std::vector<Grammar::PartsOfSpeech::Morpheme> unidicRows;
        if (search.unidict)
        {
            details->accents = Nihongo::parseAccentTypes(
                search.unidict->accent_type_by_surface(details->dictionaryForm, details->dictionaryReading));
            for (const uint32_t id : search.unidict->lookup(details->dictionaryForm))
            {
                const auto row = search.unidict->get_entry(id);
                if (row.found)
                {
                    unidicRows.push_back({row.pos1, row.conjugation_type, row.conjugation_form, row.lemma});
                }
            }
        }
        if (search.jmdict)
        {
            jmdictPos = search.jmdict->pos_by_id(info.getWords().front().getId());
        }
        details->partsOfSpeech = Grammar::PartsOfSpeech::compare(jmdictPos, unidicRows);
    }

    details->kanji = kanjiOf(search, snippet, info);
    return details;
}
