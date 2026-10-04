/**
 * @file verbs.cc
 * @brief The engine's verbs of kaiwa_cli (spec 038). See verbs.hh.
 */

#include "verbs.hh"

#include "dict_search.hh"
#include "dicts/dict_mgmt.hh"
#include "dicts/engine_tables.hh"
#include "luabind/morph.hh"
#include "nihongo/grammar/constructions.hh"
#include "nihongo/grammar/lemmatizer.hh"
#include "nihongo/grammar/stemmer.hh"
#include "nihongo/grammar/word_analyzer.hh"
#include "nihongo/segmenter.hh"
#include "nihongo/unicode_convert.hh"
#include "settings/manager.hh"

#include "logger/log.hpp"
#include "metrics/profiler.hh"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <map>
#include <ostream>

namespace KaiwaCli
{
namespace
{
const std::vector<Verb> kVerbs = {
    {"split",
     "The words a reader sees, each with its dictionary form",
     "a line",
     "kaiwa_cli split 勉強しています",
     Needs::Tables,
     {}},
    {"analyze",
     "The dictionary's units: lemma, reading, part of speech, conjugation",
     "a line",
     "kaiwa_cli analyze 食べさせられた --readings 8000",
     Needs::Tables,
     {{"readings", "Also the readings within this margin of the cheapest (0: the cheapest only)"}}},
    {"lemma",
     "The dictionary form, the way the books read it",
     "a word",
     "kaiwa_cli lemma 来させる",
     Needs::Tables,
     {}},
    {"explain",
     "Every rule chain the engine finds for a form, and what validates",
     "a word",
     "kaiwa_cli explain したり",
     Needs::Rules,
     {}},
    {"grammar",
     "The grammar patterns in a span, with their meanings",
     "a span",
     "kaiwa_cli grammar 行かなければならない",
     Needs::Rules,
     {}},
    {"conjugate",
     "The word's conjugation table, as the card shows it",
     "a word",
     "kaiwa_cli conjugate 食べる",
     Needs::Tables,
     {}},
    {"lookup",
     "The word's JMdict entries: headwords, readings, parts of speech, senses",
     "a word or reading",
     "kaiwa_cli lookup 食べる --limit 3",
     Needs::Corpus,
     {{"limit", "At most this many entries (default 10)"}}},
    {"examples",
     "Tatoeba sentences using the word, with their English",
     "a word",
     "kaiwa_cli examples 食べる --limit 3",
     Needs::Corpus,
     {{"limit", "At most this many sentences (default 5)"}}},
};

/// The dictionary each verb reads, as the corpus names it, and how to tell
/// it is there. Null: none it cannot do without.
struct Dictionary
{
    const char *name;
    bool (*empty)();
};

const Dictionary *dictionaryOf(std::string_view verb)
{
    static const Dictionary jmdict{"JMDICT", &DictManagement::isJmDictEmpty};
    static const Dictionary unidic{"UNIDIC", &DictManagement::isUniDicEmpty};
    static const Dictionary tatoeba{"TATOEBA", &DictManagement::isTatoebaDictEmpty};
    if (verb == "analyze")
    {
        return &unidic;
    }
    if (verb == "examples")
    {
        return &tatoeba;
    }
    if (verb == "split" || verb == "lemma" || verb == "conjugate" || verb == "lookup")
    {
        return &jmdict;
    }
    return nullptr;
}

/// Whether the corpus has dictionaries to validate with; the rules verbs
/// say "validated" only then.
bool g_withDictionaries = false;

std::size_t codepoints(std::string_view text)
{
    return static_cast<std::size_t>(
        std::count_if(text.begin(), text.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

/// UniDic writes `*` where a field has no value.
bool hasValue(const std::string &field)
{
    return !field.empty() && field != "*";
}

/// A verb option's value: absent when not given; a whole number of at
/// least 0 when it is.
std::optional<std::int64_t> intOption(const Json &options, std::string_view name)
{
    const auto it = options.find(name);
    if (it == options.end())
    {
        return std::nullopt;
    }
    if (!it->is_number_integer() || it->get<std::int64_t>() < 0)
    {
        throw VerbError(ErrorCode::BadOption, std::format("{} takes a whole number of at least 0", name));
    }
    return it->get<std::int64_t>();
}

void checkOptions(const Verb &verb, const Json &options)
{
    if (!options.is_object())
    {
        throw VerbError(ErrorCode::BadOption, "options are an object: {\"name\": value}");
    }
    for (const auto &item : options.items())
    {
        const std::string &key = item.key();
        const bool known = std::any_of(verb.options.begin(), verb.options.end(),
                                       [&key](const VerbOption &option) { return option.name == key; });
        if (!known)
        {
            std::string names;
            for (const auto &option : verb.options)
            {
                names += (names.empty() ? "" : ", ") + std::string(option.name);
            }
            throw VerbError(ErrorCode::BadOption,
                            std::format("{} has no option {}{}", verb.name, key,
                                        names.empty() ? std::string(" (it has none)") : "; it has: " + names));
        }
    }
}

// ── The answers ─────────────────────────────────────────────────────────

Json splitResult(const std::string &text)
{
    Json words = Json::array();
    if (!text.empty())
    {
        for (const auto &token : Segmenter::words(text, *Search::DictSearch::sharedInstance()))
        {
            Json word = {{"text", token.text}, {"start", token.start}, {"end", token.end}};
            if (token.known)
            {
                word["base"] = token.base.empty() ? token.text : token.base;
            }
            word["known"] = token.known;
            words.push_back(std::move(word));
        }
    }
    return {{"words", std::move(words)}};
}

Json unitsOf(const std::vector<Grammar::LemmaResult> &morphemes)
{
    Json units = Json::array();
    std::size_t at = 0;
    for (const auto &m : morphemes)
    {
        const std::size_t length = codepoints(m.surface);
        Json unit = {{"surface", m.surface},
                     {"start", at},
                     {"end", at + length},
                     {"lemma", m.found ? Grammar::BaseStemmer::dictionarySpelling(m.lemma) : m.lemma}};
        if (m.found && hasValue(m.reading))
        {
            unit["reading"] = m.reading;
        }
        unit["pos"] = m.pos;
        if (hasValue(m.conjugation_type))
        {
            unit["conjugation"] = {{"type", m.conjugation_type}, {"form", m.conjugation_form}};
        }
        unit["known"] = m.found;
        units.push_back(std::move(unit));
        at += length;
    }
    return units;
}

Json analyzeResult(const std::string &text, const Json &options)
{
    const auto margin = intOption(options, "readings");
    if (text.empty())
    {
        Json empty = {{"units", Json::array()}};
        if (margin)
        {
            empty["readings"] = Json::array();
        }
        return empty;
    }
    const Grammar::Lemmatizer &lemmatizer = LuaScripting::sharedLemmatizer();
    Json result = {{"units", unitsOf(lemmatizer.analyze(text))}};
    if (margin)
    {
        Json readings = Json::array();
        for (const auto &reading : lemmatizer.readings(text, *margin))
        {
            readings.push_back({{"cost", reading.cost}, {"units", unitsOf(reading.morphemes)}});
        }
        result["readings"] = std::move(readings);
    }
    return result;
}

Json lemmaResult(const std::string &word)
{
    Json result = {{"word", word}};
    if (word.empty())
    {
        result["by_the_book"] = false;
        result["headword"] = false;
        return result;
    }
    const Grammar::Stemmer stemmer(word);
    const std::string book = stemmer.bookLemma();
    if (const std::string lemma = !book.empty() ? book : stemmer.bestPlainForm(); !lemma.empty())
    {
        result["lemma"] = lemma;
    }
    result["by_the_book"] = !book.empty();
    auto &jmdict = *Search::DictSearch::sharedInstance()->jmdict;
    result["headword"] = !jmdict.id_by_kanji(word).empty() || !jmdict.id_by_reading(word).empty();
    return result;
}

Json explainResult(const std::string &word)
{
    Json result = {{"word", word}};
    Json chains = Json::array();
    if (!word.empty())
    {
        const Grammar::Explanation explained = Grammar::Stemmer(word).explainChains();
        if (!explained.best.empty())
        {
            result["best"] = explained.best;
        }
        for (const auto &chain : explained.chains)
        {
            Json out = {{"base", chain.base}, {"rules", chain.ids}, {"classes", chain.classes}};
            if (g_withDictionaries)
            {
                out["validated"] = !chain.validatedAs.empty();
            }
            Json grammar = {{"tense", chain.tense}, {"polarity", chain.polarity}, {"formality", chain.formality}};
            if (!chain.voice.empty())
            {
                grammar["voice"] = chain.voice;
            }
            out["grammar"] = std::move(grammar);
            chains.push_back(std::move(out));
        }
    }
    result["chains"] = std::move(chains);
    return result;
}

Json grammarResult(const std::string &span)
{
    Json patterns = Json::array();
    if (!span.empty())
    {
        const Grammar::ConstructionFinder finder;
        for (const auto &match : finder.find(span))
        {
            patterns.push_back({{"id", match.id},
                                {"name", match.name},
                                {"meaning", match.meaning},
                                {"start", match.from},
                                {"end", match.to},
                                {"matched", match.surface}});
        }
    }
    return {{"patterns", std::move(patterns)}};
}

Json conjugateResult(const std::string &word)
{
    if (word.empty())
    {
        return {{"word", word}, {"class", ""}, {"rows", Json::array()}, {"stored", false}};
    }
    Grammar::WordAnalyzer analyzer;
    const auto analysis = analyzer.analyze(word);
    Json rows = Json::array();
    for (const auto &row : analysis.conjugation_table)
    {
        rows.push_back({{"label", row.form_label}, {"form", row.conjugation}});
    }
    return {{"word", analysis.dictionary_form.empty() ? word : analysis.dictionary_form},
            {"class", analysis.pos},
            {"rows", std::move(rows)},
            {"stored", analysis.entry_id != 0}};
}

Json lookupResult(const std::string &word, const Json &options)
{
    const auto limit = static_cast<std::size_t>(intOption(options, "limit").value_or(10));
    Json entries = Json::array();
    if (word.empty() || limit == 0)
    {
        return {{"entries", std::move(entries)}};
    }
    auto &jmdict = *Search::DictSearch::sharedInstance()->jmdict;
    // As written first, then as read; an entry once.
    std::vector<std::uint32_t> ids = jmdict.id_by_kanji(word);
    for (const std::uint32_t id : jmdict.id_by_reading(word))
    {
        if (std::find(ids.begin(), ids.end(), id) == ids.end())
        {
            ids.push_back(id);
        }
    }
    ids.resize(std::min(ids.size(), limit));
    for (const std::uint32_t id : ids)
    {
        Json senses = Json::array();
        for (const auto &sense : jmdict.senses_by_id(id))
        {
            Json out = {{"glosses", sense.glosses}};
            if (!sense.info.empty())
            {
                out["info"] = sense.info;
            }
            senses.push_back(std::move(out));
        }
        entries.push_back({{"id", id},
                           {"headwords", jmdict.kanji_by_id(id)},
                           {"readings", jmdict.reading_by_id(id)},
                           {"pos", jmdict.pos_by_id(id)},
                           {"senses", std::move(senses)},
                           {"common", jmdict.common_by_id(id)}});
    }
    return {{"entries", std::move(entries)}};
}

Json examplesResult(const std::string &word, const Json &options)
{
    const auto limit = static_cast<std::size_t>(intOption(options, "limit").value_or(5));
    Json examples = Json::array();
    if (word.empty() || limit == 0)
    {
        return {{"examples", std::move(examples)}};
    }
    auto &tatoeba = *Search::DictSearch::sharedInstance()->example;
    // Sentences that use the word in any form, then those that have it as
    // written, as the card finds them.
    std::vector<std::uint32_t> ids = tatoeba.examples_for_plain_form(word, limit);
    if (ids.size() < limit)
    {
        for (const std::uint32_t id : tatoeba.examples_for_inflected_form(word))
        {
            if (std::find(ids.begin(), ids.end(), id) == ids.end())
            {
                ids.push_back(id);
            }
            if (ids.size() == limit)
            {
                break;
            }
        }
    }
    for (const std::uint32_t id : ids)
    {
        Json example = {{"id", id}, {"text", tatoeba.tatoeba_example(id)}};
        if (const auto translations = tatoeba.tatoeba_translations_eng(id); !translations.empty())
        {
            example["translation"] = translations.front().second;
            example["translation_id"] = translations.front().first;
        }
        examples.push_back(std::move(example));
    }
    return {{"examples", std::move(examples)}};
}

const Licence *licenceOf(std::string_view verb)
{
    if (verb == "lookup")
    {
        return &kJmdictLicence;
    }
    if (verb == "examples")
    {
        return &kTatoebaLicence;
    }
    return nullptr;
}

Json resultOf(const Verb &verb, const std::string &text, const Json &options)
{
    if (verb.name == "split")
    {
        return splitResult(text);
    }
    if (verb.name == "analyze")
    {
        return analyzeResult(text, options);
    }
    if (verb.name == "lemma")
    {
        return lemmaResult(text);
    }
    if (verb.name == "explain")
    {
        return explainResult(text);
    }
    if (verb.name == "grammar")
    {
        return grammarResult(text);
    }
    if (verb.name == "conjugate")
    {
        return conjugateResult(text);
    }
    if (verb.name == "lookup")
    {
        return lookupResult(text, options);
    }
    return examplesResult(text, options);
}

// ── For a person ────────────────────────────────────────────────────────

/// How many columns @p text takes on a terminal: two for the wide
/// characters of East Asian scripts, one for the rest.
std::size_t columns(std::string_view text)
{
    std::size_t width = 0;
    for (const char32_t c : UnicodeConvert::detail::utf8ToUtf32(text))
    {
        const bool wide = (c >= 0x1100 && c <= 0x115F) || (c >= 0x2E80 && c <= 0xA4CF) ||
                          (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xF900 && c <= 0xFAFF) ||
                          (c >= 0xFE30 && c <= 0xFE4F) || (c >= 0xFF00 && c <= 0xFF60) ||
                          (c >= 0xFFE0 && c <= 0xFFE6) || (c >= 0x20000 && c <= 0x3FFFD);
        width += wide ? 2 : 1;
    }
    return width;
}

std::string joined(const Json &strings, std::string_view separator)
{
    std::string out;
    for (const auto &s : strings)
    {
        out += (out.empty() ? "" : std::string(separator)) + s.get<std::string>();
    }
    return out;
}

void printUnits(const Json &units, std::ostream &out)
{
    std::vector<std::array<std::string, 5>> rows;
    for (const auto &unit : units)
    {
        rows.push_back({unit["surface"].get<std::string>(), unit["lemma"].get<std::string>(),
                        unit.contains("reading") ? unit["reading"].get<std::string>() : "-",
                        unit["pos"].get<std::string>().empty() ? "-" : unit["pos"].get<std::string>(),
                        unit.contains("conjugation") ? unit["conjugation"]["type"].get<std::string>() + " " +
                                                           unit["conjugation"]["form"].get<std::string>()
                                                     : "-"});
    }
    std::array<std::size_t, 5> width{};
    for (const auto &row : rows)
    {
        for (std::size_t c = 0; c < row.size(); ++c)
        {
            width[c] = std::max(width[c], columns(row[c]));
        }
    }
    for (const auto &row : rows)
    {
        std::string line;
        for (std::size_t c = 0; c < row.size(); ++c)
        {
            line += row[c];
            if (c + 1 < row.size())
            {
                line += std::string(width[c] - columns(row[c]) + 2, ' ');
            }
        }
        out << line << '\n';
    }
}

void printResult(const Verb &verb, const Json &result, std::ostream &out)
{
    if (verb.name == "split")
    {
        for (const auto &word : result["words"])
        {
            out << word["text"].get<std::string>() << '\t'
                << (word.contains("base") ? word["base"].get<std::string>() : "-") << '\n';
        }
    }
    else if (verb.name == "analyze")
    {
        printUnits(result["units"], out);
        if (result.contains("readings"))
        {
            for (const auto &reading : result["readings"])
            {
                std::string surfaces;
                for (const auto &unit : reading["units"])
                {
                    surfaces += (surfaces.empty() ? "" : " | ") + unit["surface"].get<std::string>() + " (" +
                                unit["lemma"].get<std::string>() + ")";
                }
                out << "  cost " << reading["cost"].get<std::int64_t>() << ": " << surfaces << '\n';
            }
        }
    }
    else if (verb.name == "lemma")
    {
        out << (result.contains("lemma") ? result["lemma"].get<std::string>() : "-")
            << (result["by_the_book"].get<bool>() ? " (by the book)"
                : result["headword"].get<bool>()  ? " (headword)"
                                                  : "")
            << '\n';
    }
    else if (verb.name == "explain")
    {
        // As kaiwa_cli --explain has printed it (Stemmer.explainText).
        out << result["word"].get<std::string>() << '\n'
            << "  best plain form: " << (result.contains("best") ? result["best"].get<std::string>() : "(none)")
            << '\n';
        if (result["chains"].empty())
        {
            out << "  no rule chain reaches a dictionary-form state\n";
        }
        for (const auto &chain : result["chains"])
        {
            const auto &grammar = chain["grammar"];
            out << "  " << (chain.value("validated", false) ? "*" : " ") << ' ' << chain["base"].get<std::string>()
                << "  <- " << joined(chain["rules"], " <- ") << "  [" << joined(chain["classes"], ",") << "]  "
                << grammar["tense"].get<std::string>() << ' ' << grammar["polarity"].get<std::string>() << ' '
                << grammar["formality"].get<std::string>() << '\n';
        }
        out << "  * = the dictionary validates it\n";
    }
    else if (verb.name == "grammar")
    {
        for (const auto &pattern : result["patterns"])
        {
            out << pattern["name"].get<std::string>() << " — " << pattern["meaning"].get<std::string>() << " ["
                << pattern["start"].get<std::size_t>() << '-' << pattern["end"].get<std::size_t>() << "]\n";
        }
    }
    else if (verb.name == "conjugate")
    {
        for (const auto &row : result["rows"])
        {
            out << row["label"].get<std::string>() << '\t' << row["form"].get<std::string>() << '\n';
        }
    }
    else if (verb.name == "lookup")
    {
        bool first = true;
        for (const auto &entry : result["entries"])
        {
            if (!first)
            {
                out << '\n';
            }
            first = false;
            const std::string headwords = joined(entry["headwords"], "; ");
            const std::string readings = joined(entry["readings"], "; ");
            out << (headwords.empty() ? readings : headwords + " 【" + readings + "】")
                << (entry["common"].get<bool>() ? "  (common)" : "") << '\n';
            if (!entry["pos"].empty())
            {
                out << "  " << joined(entry["pos"], ", ") << '\n';
            }
            int number = 0;
            for (const auto &sense : entry["senses"])
            {
                out << "  " << ++number << ". " << joined(sense["glosses"], "; ");
                if (sense.contains("info"))
                {
                    out << " (" << joined(sense["info"], "; ") << ')';
                }
                out << '\n';
            }
        }
    }
    else
    {
        for (const auto &example : result["examples"])
        {
            out << example["text"].get<std::string>() << '\n';
            if (example.contains("translation"))
            {
                out << "    " << example["translation"].get<std::string>() << '\n';
            }
        }
    }
}
} // namespace

VerbError::VerbError(ErrorCode code, const std::string &message) : std::runtime_error(message), code_(code)
{
}

const std::vector<Verb> &verbs()
{
    return kVerbs;
}

const Verb *findVerb(std::string_view name)
{
    const auto it = std::find_if(kVerbs.begin(), kVerbs.end(), [name](const Verb &verb) { return verb.name == name; });
    return it == kVerbs.end() ? nullptr : &*it;
}

void prepare(const Verb &verb, const std::string &userDataDir)
{
    RECORD_CALL();
    // Once a process for each verb; serve asks before every request.
    static std::map<std::string_view, std::optional<VerbError>> prepared;
    if (const auto it = prepared.find(verb.name); it != prepared.end())
    {
        if (it->second)
        {
            throw *it->second;
        }
        return;
    }
    auto &slot = prepared[verb.name];
    try
    {
        const std::string path = Settings::getMainDatabasePath();
        std::error_code ec;
        const bool present = path != ":memory:" && std::filesystem::is_regular_file(path, ec);
        if (verb.needs == Needs::Rules)
        {
            if (!present)
            {
                // Nothing to validate with, and nothing created where the
                // corpus is not: the rules alone, on an empty database.
                Settings::setDatabasePathOverrides(":memory:", userDataDir);
            }
            g_withDictionaries = present && !DictManagement::isJmDictEmpty();
            return;
        }
        if (!present)
        {
            throw VerbError(ErrorCode::NoCorpus,
                            std::format("No dictionaries at {}: kaiwa_cli dict fetch-corpus \"{}\" takes the published "
                                        "ones",
                                        path, path));
        }
        if (const Dictionary *dictionary = dictionaryOf(verb.name); dictionary != nullptr && dictionary->empty())
        {
            throw VerbError(ErrorCode::MissingDictionary,
                            std::format("The corpus at {} has no {}: kaiwa_cli dict update --dict {} imports it, or "
                                        "kaiwa_cli dict fetch-corpus takes the published corpus",
                                        path, dictionary->name, dictionary->name));
        }
        const auto &search = Search::DictSearch::sharedInstance();
        if (verb.needs == Needs::Tables && !search->engineRefusal().empty())
        {
            throw VerbError(ErrorCode::CorpusTooOld,
                            DictManagement::EngineTables::refusalMessage(search->engineRefusal()));
        }
        g_withDictionaries = true;
    }
    catch (const VerbError &e)
    {
        slot = e;
        throw;
    }
}

Answered answerOf(const Verb &verb, std::string_view text, const Json &options, const std::optional<Json> &id)
{
    RECORD_CALL();
    try
    {
        checkOptions(verb, options);
        if (!isUtf8(text))
        {
            throw VerbError(ErrorCode::BadText, "The text is not UTF-8");
        }
        return {answer(resultOf(verb, std::string(text), options), id, licenceOf(verb.name)), std::nullopt};
    }
    catch (const VerbError &e)
    {
        return {failure(e.code(), e.what(), id), e.code()};
    }
    catch (const std::exception &e)
    {
        LOG_ERROR("kaiwa_cli {}: {}\n", verb.name, e.what());
        const std::string log = Settings::getStatePath("log.cli.txt");
        return {failure(ErrorCode::Internal, std::format("{} failed; the log says why: {}", verb.name, log), id),
                ErrorCode::Internal};
    }
}

void printReadable(const Verb &verb, const Json &answer, std::ostream &out, std::ostream &err)
{
    if (!answer.value("ok", false))
    {
        err << "kaiwa_cli: " << answer["error"]["message"].get<std::string>() << '\n';
        return;
    }
    printResult(verb, answer["result"], out);
    out.flush();
}

int exitCodeOf(ErrorCode code)
{
    return code == ErrorCode::NoCorpus || code == ErrorCode::CorpusTooOld ? 3 : 1;
}

bool isUtf8(std::string_view text)
{
    std::size_t i = 0;
    while (i < text.size())
    {
        const auto lead = static_cast<unsigned char>(text[i]);
        std::size_t length = 0;
        char32_t cp = 0;
        if (lead < 0x80)
        {
            ++i;
            continue;
        }
        if (lead >= 0xC2 && lead <= 0xDF)
        {
            length = 2;
            cp = lead & 0x1F;
        }
        else if (lead >= 0xE0 && lead <= 0xEF)
        {
            length = 3;
            cp = lead & 0x0F;
        }
        else if (lead >= 0xF0 && lead <= 0xF4)
        {
            length = 4;
            cp = lead & 0x07;
        }
        else
        {
            return false;
        }
        if (i + length > text.size())
        {
            return false;
        }
        for (std::size_t k = 1; k < length; ++k)
        {
            const auto next = static_cast<unsigned char>(text[i + k]);
            if ((next & 0xC0) != 0x80)
            {
                return false;
            }
            cp = (cp << 6) | (next & 0x3F);
        }
        const bool overlong = (length == 3 && cp < 0x800) || (length == 4 && cp < 0x10000);
        if (overlong || (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF)
        {
            return false;
        }
        i += length;
    }
    return true;
}
} // namespace KaiwaCli
