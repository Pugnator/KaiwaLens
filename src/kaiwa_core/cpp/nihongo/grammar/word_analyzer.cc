/**
 * @file word_analyzer.cc
 * @brief Implementation of WordAnalyzer class
 */

#include "nihongo/grammar/word_analyzer.hh"
#include "nihongo/grammar/stemmer.hh"
#include "nihongo/grammar/inflector_base.hh"
#include "nihongo/grammar/adjective.hh"
#include "nihongo/grammar/constructions.hh"

#include "dict_search.hh"
#include "kana_proc.hh"
#include "nihongo/unicode_convert.hh"
#include "nihongo/unidic_search.hh"
#include "settings/manager.hh"

#include "logger/log.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <exception>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <optional>

namespace Grammar
{
/**
 * @brief PIMPL implementation class for WordAnalyzer
 *
 * Hides dependencies on Stemmer and AnyInflector from public API.
 * Manages state for analysis operations.
 */
class WordAnalyzer::Impl
{
  public:
    Impl();
    ~Impl();

    WordAnalysisResult analyze(const std::string &word);
    bool isAnalyzing() const;

  private:
    enum class CandidateType
    {
        Ichidan,
        Godan,
        Irregular,
        Generic,
        Original
    };

    struct Candidate
    {
        std::string form;
        CandidateType type = CandidateType::Generic;
        /// The stemmer's own pick among the plain forms (#322). A tiebreak,
        /// not a score: it separates candidates that are otherwise equal.
        bool preferred = false;
    };

    struct ValidationResult
    {
        bool found = false;
        std::string dictionary_form;
        std::string pos;
        std::string source;
        std::string surface;
        std::string lemma;
        int score = 0;
    };

    std::vector<Candidate> collectCandidates(const Grammar::Stemmer &stemmer, const std::string &word) const;
    std::vector<std::string> generateIAdjectiveFallbacks(std::string_view word) const;
    std::vector<std::string> generateNaAdjectiveFallbacks(std::string_view word) const;
    ValidationResult validateCandidate(const Candidate &candidate) const;
    ValidationResult validateSuruCompound(const Candidate &candidate) const;
    int scoreJmdictPos(const Candidate &candidate, const std::string &normalizedPos) const;
    int scoreUniDicEntry(const Candidate &candidate, const Search::UniDicEntry &entry) const;
    std::string sanitizeUniDicLemma(const Candidate &candidate, const Search::UniDicEntry &entry) const;
    bool isLikelySuruConjugation(const std::string &word) const;
    bool isBareSuruForm(const std::string &word) const;
    void normalizeIrregularResults(const std::string &word, WordAnalysisResult &result) const;
    int jmdictPosPriority(std::string_view normalizedPos) const;
    bool isPosCompatible(CandidateType type, const std::string &pos) const;
    std::string normalizePosFromJmdict(const std::string &raw) const;
    std::string normalizePosFromUniDic(const Search::UniDicEntry &entry) const;
    bool containsJapaneseScript(const std::u32string &text) const;
    bool isNonConjugatingPos(const std::string &pos) const;
    std::string noteForNonConjugatingPos(const std::string &pos) const;
    std::string toLowerAscii(const std::string &value) const;
    int scoreCandidate(const Candidate &candidate, const ValidationResult &validation, bool posCompatible) const;
    int baseScoreForType(CandidateType type) const;

    struct FormCandidate
    {
        std::string label;
        std::string value;
        std::string tense;
        std::string polarity;
        std::string formality;
    };

    std::optional<ConjugationInfo> detectConjugation(const std::string &input, const std::string &dictionaryForm,
                                                     const std::string &pos) const;
    BaseInflector::Ptr createInflectorForPos(const std::string &pos, const std::string &dictionaryForm) const;
    std::vector<FormCandidate> buildVerbConjugations(BaseInflector &inflector, const std::string &dictionaryForm) const;
    std::vector<FormCandidate> buildAdjectiveConjugations(BaseInflector &inflector,
                                                          const std::string &dictionaryForm) const;
    std::vector<FormCandidate> buildIAdjectiveFallback(const std::string &dictionaryForm) const;
    std::vector<ConjugationForm> generateConjugationTable(const std::string &dictionaryForm,
                                                          const std::string &pos) const;

    // Extracted helpers for analyze() — reduce cognitive complexity
    void appendNote(WordAnalysisResult &result, std::string_view text) const;
    void applyNonConjugatingResult(WordAnalysisResult &result) const;
    /// Issue #271: name multi-morpheme grammar patterns present in the input
    /// (行かなければならない → obligation) — information no single-token
    /// analysis can produce.
    void annotateConstructions(const std::string &word, WordAnalysisResult &result) const;
    void applyConjugationDetection(const Grammar::Stemmer &stemmer, const std::string &word,
                                   WordAnalysisResult &result) const;

    /// Issue #267: derive the conjugation label from the stemmer's own match
    /// records instead of re-generating a handful of forms. The stemmer
    /// already knows which inflector method produced the validated base
    /// (StemMatch::matches), which covers the full ~30-form inventory.
    std::optional<ConjugationInfo> conjugationFromStemmer(const Grammar::Stemmer &stemmer,
                                                          const std::string &dictionaryForm,
                                                          const std::string &pos) const;

    /// Issue #286: last-resort label from the rule-chain deinflection trace —
    /// covers stacks neither the catalogs nor form generation enumerate,
    /// rendered base-outward like a Yomitan card.
    std::optional<ConjugationInfo> conjugationFromChains(const Grammar::Stemmer &stemmer,
                                                         const std::string &dictionaryForm) const;

    // Extracted helpers for validateCandidate() — reduce cognitive complexity
    ValidationResult validateViaJmdict(const Candidate &candidate) const;
    ValidationResult validateViaUniDic(const Candidate &candidate) const;
    std::string resolveJmdictDictionaryForm(uint32_t id) const;

    struct JmdictScoring
    {
        uint32_t bestId = 0;
        std::string bestPos;
        int bestScore = std::numeric_limits<int>::min();
        int bestPriority = std::numeric_limits<int>::min();
        std::vector<std::string> bestKanjiForms;
        std::vector<std::string> bestReadings;
        uint32_t fallbackId = 0;
        std::string fallbackPos;
        std::vector<std::string> fallbackKanjiForms;
        std::vector<std::string> fallbackReadings;
    };

    void updateJmdictScoring(const Candidate &candidate, uint32_t id, JmdictScoring &scoring) const;
    ValidationResult resolveJmdictEntry(const Candidate &candidate, const JmdictScoring &scoring) const;

    // Extracted helper for generateConjugationTable() — reduce cognitive complexity
    static std::string relabelFormForDisplay(const std::string &label, bool isAdjective);

    // Issue #269: analyzer, stemmer Lua bindings, and the rest of the
    // UI/grammar call chain share one corpus connection.
    Search::DictSearch::Ptr dictSearch_ = Search::DictSearch::sharedInstance();
    ConstructionFinder constructionFinder_;
};

WordAnalyzer::Impl::Impl()
{
    LOG_INFO("WordAnalyzer::Impl initialized");
    const auto dbPath = Settings::getMainDatabasePath();
    Log::get().log(TraceSeverity::debug, "WordAnalyzer::Impl using database '{}'", dbPath);
    if (dictSearch_)
    {
        dictSearch_->preload();
    }
}

WordAnalyzer::Impl::~Impl()
{
    LOG_DEBUG("WordAnalyzer::Impl destroyed");
}

WordAnalysisResult WordAnalyzer::Impl::analyze(
    const std::string &word) // NOSONAR — complexity justified by multi-source dictionary validation logic
{
    LOG_INFO("WordAnalyzer::analyze called with word: {}", word);

    WordAnalysisResult result;
    result.input = word;

    if (word.empty())
    {
        LOG_DEBUG("WordAnalyzer::analyze - empty input word");
        result.dictionary_form.clear();
        result.pos = "Unknown";
        result.note = "Empty input";
        return result;
    }

    bool utf8Valid = false;
    const auto utf32Word = UnicodeConvert::detail::utf8ToUtf32(word, &utf8Valid);
    if (!utf8Valid)
    {
        Log::get().log(TraceSeverity::warning, "WordAnalyzer::analyze - invalid UTF-8 input");
        result.dictionary_form.clear();
        result.pos = "Unknown";
        result.note = "Invalid UTF-8 input";
        return result;
    }

    if (!containsJapaneseScript(utf32Word))
    {
        Log::get().log(TraceSeverity::warning, "WordAnalyzer::analyze - input '{}' missing Japanese characters", word);
        result.dictionary_form = word;
        result.pos = "Unknown";
        result.note = "Unable to determine part of speech; input does not appear to contain Japanese characters";
        return result;
    }

    try
    {
        Grammar::Stemmer stemmer(word);
        const auto candidates = collectCandidates(stemmer, word);

        ValidationResult bestCompatible;
        int bestCompatibleScore = std::numeric_limits<int>::min();
        bool hasCompatible = false;
        ValidationResult bestOverall;
        int bestOverallScore = std::numeric_limits<int>::min();

        // Ranking is lexicographic on (tier, score), not on the score alone (#290).
        //
        // baseScoreForType gives Original 150 and the deinflected types 400-500,
        // so the word *as written* was ranked below speculation about what it
        // might be an inflection of. Measured on the commonest words in the
        // language, 10 of 22 came back wrong: は as "Adverb", に and と as "Godan
        // verb", で as "Ichidan verb" (it had deinflected to 出る), and 開ける —
        // a headword and a textbook ichidan verb — as "Godan verb".
        //
        // If the surface form is itself a dictionary entry, that reading wins
        // outright. No accumulation of bonuses on a speculative deinflection can
        // outvote it: the deinflection is a guess about what the user might have
        // meant, the entry is a fact about what they wrote.
        //
        // Genuinely inflected input is unaffected: 食べた is not an entry, so no
        // Original candidate validates and the deinflected readings compete among
        // themselves exactly as before. Measured after the change: 4 of 22, with
        // inflected forms still 0 of 8 wrong.
        auto candidateTier = [](CandidateType type) { return type == CandidateType::Original ? 1 : 0; };
        int bestCompatibleTier = std::numeric_limits<int>::min();
        int bestOverallTier = std::numeric_limits<int>::min();
        int bestCompatiblePreferred = std::numeric_limits<int>::min();
        int bestOverallPreferred = std::numeric_limits<int>::min();

        // Some surfaces are both a listed entry and an inflection of another
        // word: 食べられる and 見られる are in the dictionary *and* are the
        // passive/potential of 食べる and 見る. Preferring the entry (above) is
        // right for the headword, but on its own it would throw away the
        // inflection — which for a learner is the more useful half.
        //
        // So the best derived reading is kept alongside the winner, and used to
        // recover the conjugation when the entry alone yields nothing beyond
        // "this is a dictionary form".
        ValidationResult bestDerived;
        int bestDerivedScore = std::numeric_limits<int>::min();

        for (const auto &candidate : candidates)
        {
            LOG_DEBUG("WordAnalyzer::analyze - validating candidate '{}' for '{}'", candidate.form, word);
            auto attempt = validateCandidate(candidate);
            if (!attempt.found)
            {
                LOG_DEBUG("WordAnalyzer::analyze - candidate '{}' rejected (not in dictionaries)", candidate.form);
                continue;
            }

            const bool posCompatible = isPosCompatible(candidate.type, attempt.pos);
            const int score = scoreCandidate(candidate, attempt, posCompatible);

            if (posCompatible)
            {
                LOG_INFO("WordAnalyzer::analyze - candidate '{}' validated via {} (compatible)",
                         attempt.dictionary_form, attempt.source);
            }
            else
            {
                LOG_DEBUG("WordAnalyzer::analyze - candidate '{}' validated via {} but POS '{}' incompatible with "
                          "stemmer hint",
                          candidate.form, attempt.source, attempt.pos);
            }

            LOG_DEBUG("WordAnalyzer::analyze - candidate '{}' assigned score {}",
                      attempt.dictionary_form.empty() ? candidate.form : attempt.dictionary_form, score);

            const int tier = candidateTier(candidate.type);

            if (tier == 0 && score > bestDerivedScore)
            {
                bestDerivedScore = score;
                bestDerived = attempt;
            }

            // The stemmer's pick breaks exact ties (#322). 行った validates as
            // both 行く and 行う, same class and therefore same score; without
            // this the winner was whichever the loop happened to see last.
            const int preferred = candidate.preferred ? 1 : 0;

            // >= on the tuple preserves the previous tie behaviour (a later
            // candidate wins an exact tie); only the added keys change which
            // candidate is reachable at all.
            if (std::tie(tier, score, preferred) >= std::tie(bestOverallTier, bestOverallScore, bestOverallPreferred))
            {
                bestOverallTier = tier;
                bestOverallScore = score;
                bestOverallPreferred = preferred;
                bestOverall = attempt;
            }

            if (posCompatible && std::tie(tier, score, preferred) >=
                                     std::tie(bestCompatibleTier, bestCompatibleScore, bestCompatiblePreferred))
            {
                bestCompatibleTier = tier;
                bestCompatibleScore = score;
                bestCompatiblePreferred = preferred;
                bestCompatible = attempt;
                hasCompatible = true;
            }
        }

        const ValidationResult validation = hasCompatible ? bestCompatible : bestOverall;

        if (validation.found)
        {
            result.dictionary_form = validation.dictionary_form.empty() ? word : validation.dictionary_form;
            result.pos = validation.pos.empty() ? "Unknown" : validation.pos;
            result.note = "Validated via " + validation.source;
            result.confidence = 1.0f;

            normalizeIrregularResults(word, result);

            if (isNonConjugatingPos(result.pos))
            {
                applyNonConjugatingResult(result);
            }
            else
            {
                applyConjugationDetection(stemmer, word, result);

                // The winner was the surface form's own entry, and that told us
                // nothing but "it is a dictionary form". If the same surface is
                // also a valid inflection of something else, say so — 食べられる
                // is a listed entry, but a learner meeting it needs 食べる plus
                // "passive/potential", not a note that it is its own headword.
                const bool conjugationUninformative =
                    !result.conjugation.has_value() || result.conjugation->form_type == "dictionary form";

                // Restricted to the auxiliary voice endings on purpose. Those
                // are the surfaces JMdict lists *because* they are formed from
                // another verb (食べられる, 見られる), so the inflection is the
                // real answer. Without the restriction the rule also fires on
                // 開ける, which merely happens to look like the potential of
                // 開く while being a common transitive verb in its own right —
                // reporting it as "potential of 開く" is worse than saying
                // nothing.
                static constexpr std::array kVoiceEndings{"られる", "れる", "させる", "せる"};
                const bool looksLikeVoiceForm =
                    std::any_of(kVoiceEndings.begin(), kVoiceEndings.end(),
                                [&word](const char *ending)
                                {
                                    const std::string suffix(ending);
                                    return word.size() > suffix.size() &&
                                           word.compare(word.size() - suffix.size(), suffix.size(), suffix) == 0;
                                });

                if (conjugationUninformative && looksLikeVoiceForm && bestDerived.found &&
                    !bestDerived.dictionary_form.empty() && bestDerived.dictionary_form != result.dictionary_form)
                {
                    WordAnalysisResult derivedView = result;
                    derivedView.dictionary_form = bestDerived.dictionary_form;
                    derivedView.pos = bestDerived.pos.empty() ? result.pos : bestDerived.pos;
                    applyConjugationDetection(stemmer, word, derivedView);

                    if (derivedView.conjugation.has_value() && derivedView.conjugation->form_type != "dictionary form")
                    {
                        result.conjugation = derivedView.conjugation;
                        result.dictionary_form = derivedView.dictionary_form;
                        result.pos = derivedView.pos;
                        result.conjugation_table = derivedView.conjugation_table;
                    }
                }
            }
        }
        else
        {
            Log::get().log(TraceSeverity::warning,
                           "WordAnalyzer::analyze - no dictionary match for '{}' ({} candidates tried)", word,
                           candidates.size());
            result.dictionary_form = word;
            result.pos = "Unknown";
            result.note = "Unable to determine part of speech (not found in JMdict)";
        }

        // Grammar patterns span morpheme boundaries and therefore apply
        // regardless of whether the word itself validated (a whole chain like
        // 行かなければならない usually does not).
        annotateConstructions(word, result);
    }
    catch (const std::runtime_error &ex) // NOSONAR — most specific type for this context
    {
        LOG_EXCEPTION("WordAnalyzer::analyze", ex);
        result.dictionary_form = word;
        result.pos = "Unknown";
        result.note = "Analysis failed due to internal error";
    }

    LOG_INFO("WordAnalyzer::analyze - result for '{}': pos='{}' dict='{}' conjugation={} table_forms={}", word,
             result.pos, result.dictionary_form,
             result.conjugation.has_value() ? result.conjugation->form_type : "none", result.conjugation_table.size());
    return result;
}

bool WordAnalyzer::Impl::isAnalyzing() const
{
    return false;
}

std::vector<WordAnalyzer::Impl::Candidate> WordAnalyzer::Impl::collectCandidates(const Grammar::Stemmer &stemmer,
                                                                                 const std::string &word) const
{
    std::vector<Candidate> ordered;
    ordered.reserve(24);
    std::unordered_set<std::string, StringHash, std::equal_to<>> seen;

    auto pushCandidate = [&ordered, &seen](const std::string &form, CandidateType type)
    {
        if (form.empty() || !seen.insert(form).second)
        {
            return;
        }
        ordered.emplace_back(form, type);
    };

    if (!word.empty())
    {
        pushCandidate(word, CandidateType::Original);
    }

    // The stemmer's chosen plain form, typed the way the class lists would
    // type it (#322).
    //
    // It used to be pushed here as CandidateType::Generic and logged as
    // "inserted with priority" — which is backwards. Generic scores 250 and
    // Godan 400, and dedup means the FIRST push fixes the type, so naming a
    // form as the best plain form actively DEMOTED it below the same form
    // arriving from a class list. The analyzer therefore preferred whichever
    // reading the stemmer had rejected. Harmless while the stemmer's own pick
    // was the wrong one anyway; it surfaced the moment the stemmer started
    // choosing 行く over 行う.
    const auto bestForm = stemmer.bestPlainForm();
    if (!bestForm.empty())
    {
        const auto classOf = [&stemmer, &bestForm]
        {
            const auto has = [&bestForm](const std::vector<std::string> &forms)
            { return std::find(forms.begin(), forms.end(), bestForm) != forms.end(); };
            if (has(stemmer.irregularPlainForms()))
            {
                return CandidateType::Irregular;
            }
            if (has(stemmer.ichidanPlainForms()))
            {
                return CandidateType::Ichidan;
            }
            if (has(stemmer.godanPlainForms()))
            {
                return CandidateType::Godan;
            }
            return CandidateType::Generic;
        };
        pushCandidate(bestForm, classOf());
    }

    auto pushVector = [&pushCandidate](const std::vector<std::string> &source, CandidateType type)
    {
        for (const auto &entry : source)
        {
            pushCandidate(entry, type);
        }
    };

    pushVector(stemmer.ichidanPlainForms(), CandidateType::Ichidan);
    pushVector(stemmer.godanPlainForms(), CandidateType::Godan);
    pushVector(stemmer.irregularPlainForms(), CandidateType::Irregular);
    pushVector(stemmer.allPlainForms(), CandidateType::Generic);

    for (const auto &fallback : generateIAdjectiveFallbacks(word))
    {
        pushCandidate(fallback, CandidateType::Generic);
    }

    for (const auto &fallback : generateNaAdjectiveFallbacks(word))
    {
        pushCandidate(fallback, CandidateType::Generic);
    }

    if (isLikelySuruConjugation(word))
    {
        pushCandidate("する", CandidateType::Irregular);
    }

    // Mark the stemmer's own pick (#322). Position is deliberately unchanged —
    // the ranking below resolves exact ties in favour of the LATER candidate,
    // so moving a push silently changes outcomes.
    if (!bestForm.empty())
    {
        for (auto &candidate : ordered)
        {
            if (candidate.form == bestForm)
            {
                candidate.preferred = true;
                LOG_DEBUG("WordAnalyzer::collectCandidates - best plain form '{}' marked preferred", bestForm);
                break;
            }
        }
    }

    LOG_DEBUG("WordAnalyzer::collectCandidates - '{}' produced {} unique candidates", word, ordered.size());
    for (const auto &candidate : ordered)
    {
        LOG_DEBUG("  candidate='{}' type={}", candidate.form, static_cast<int>(candidate.type));
    }

    return ordered;
}

std::vector<std::string> WordAnalyzer::Impl::generateIAdjectiveFallbacks(std::string_view word) const
{
    static const std::array<std::pair<std::string_view, std::string_view>, 8> patterns = {
        std::pair<std::string_view, std::string_view>{"くなかった", "い"},
        {"くなくて", "い"},
        {"くない", "い"},
        {"かった", "い"},
        {"くて", "い"},
        {"ければ", "い"},
        {"けれど", "い"},
        {"かろう", "い"}};

    std::vector<std::string> results;
    results.reserve(patterns.size());

    for (const auto &[suffix, replacement] : patterns)
    {
        if (suffix.size() >= word.size())
        {
            continue;
        }

        if (word.size() >= suffix.size() && std::equal(suffix.rbegin(), suffix.rend(), word.rbegin()))
        {
            std::string candidate(word.substr(0, word.size() - suffix.size()));
            candidate.append(replacement);
            if (!candidate.empty())
            {
                results.push_back(std::move(candidate));
            }
        }
    }

    return results;
}

std::vector<std::string> WordAnalyzer::Impl::generateNaAdjectiveFallbacks(std::string_view word) const
{
    static const std::array<std::string_view, 8> suffixes = {"ではなかった", "じゃなかった", "ではない", "じゃない",
                                                             "だった",       "だ",           "です",     "な"};

    std::vector<std::string> results;
    results.reserve(suffixes.size());

    for (const auto &suffix : suffixes)
    {
        if (suffix.size() >= word.size())
        {
            continue;
        }

        if (word.size() >= suffix.size() && std::equal(suffix.rbegin(), suffix.rend(), word.rbegin()))
        {
            std::string candidate(word.substr(0, word.size() - suffix.size()));
            if (!candidate.empty())
            {
                results.push_back(std::move(candidate));
            }
        }
    }

    return results;
}

/// する itself, in one of its common forms - not a word that ends in it.
bool WordAnalyzer::Impl::isBareSuruForm(const std::string &word) const
{
    static const std::array<std::string_view, 8> suruForms = {"する",   "した",       "して",   "します",
                                                              "しない", "しなかった", "しよう", "させる"};
    return std::find(suruForms.begin(), suruForms.end(), word) != suruForms.end();
}

/// Worth offering する as a candidate: する itself, or anything ending in it
/// (勉強する, 愛する). A candidate only - validation and ranking decide.
bool WordAnalyzer::Impl::isLikelySuruConjugation(const std::string &word) const
{
    return !word.empty() && (isBareSuruForm(word) || word.ends_with("する"));
}

int WordAnalyzer::Impl::scoreJmdictPos(const Candidate &candidate, const std::string &normalizedPos) const
{
    if (normalizedPos.empty())
    {
        return 0;
    }

    const auto lowered = toLowerAscii(normalizedPos);
    int score = 0;

    if (lowered.contains("particle"))
    {
        score += 180;
    }
    else if (lowered.contains("adverb"))
    {
        score += 160;
    }
    else if (lowered.contains("verb"))
    {
        score += 140;
    }
    else if (lowered.contains("noun"))
    {
        score += 120;
    }
    else if (lowered.contains("adj"))
    {
        score += 150;
    }

    if (candidate.type == CandidateType::Irregular && lowered.contains("irregular"))
    {
        score += 200;
    }

    if (candidate.type == CandidateType::Ichidan && lowered.contains("ichidan"))
    {
        score += 120;
    }

    if (candidate.type == CandidateType::Godan && lowered.contains("godan"))
    {
        score += 120;
    }

    if (candidate.type == CandidateType::Original && (lowered.contains("particle") || lowered.contains("adverb")))
    {
        score += 60;
    }

    return score;
}

int WordAnalyzer::Impl::jmdictPosPriority(std::string_view normalizedPos) const
{
    if (normalizedPos == "Irregular verb")
    {
        return 6;
    }
    if (normalizedPos == "Godan verb" || normalizedPos == "Ichidan verb")
    {
        return 5;
    }
    if (normalizedPos == "Particle")
    {
        return 5;
    }
    if (normalizedPos == "Na-adjective")
    {
        return 4;
    }
    if (normalizedPos == "Adverb")
    {
        return 4;
    }
    if (normalizedPos == "I-adjective")
    {
        return 3;
    }
    if (normalizedPos == "Noun")
    {
        return 2;
    }
    if (normalizedPos == "Verb")
    {
        return 1;
    }
    return 0;
}

int WordAnalyzer::Impl::scoreUniDicEntry(const Candidate &candidate, const Search::UniDicEntry &entry) const
{
    if (!entry.found)
    {
        return 0;
    }

    int score = 0;

    const auto &pos1 = entry.pos1;
    auto containsPos = [&pos1](const char *needle) { return needle && pos1.contains(needle); };

    if (containsPos("助詞"))
    {
        score += 260;
    }
    else if (containsPos("副詞"))
    {
        score += 200;
    }
    else if (containsPos("形容詞") || containsPos("形状詞"))
    {
        score += 190;
    }
    else if (containsPos("動詞"))
    {
        score += 90;
    }
    else if (containsPos("名詞"))
    {
        score += 120;
    }

    if (candidate.type == CandidateType::Irregular && containsPos("動詞"))
    {
        const auto &conj = entry.conjugation_type;
        if (conj.contains("サ変") || conj.contains("カ変"))
        {
            score += 220;
        }
    }

    if (!entry.lemma.empty() && entry.lemma == candidate.form)
    {
        score += 140;
    }

    if (!entry.surface.empty() && entry.surface == candidate.form)
    {
        score += 100;
    }

    if (!entry.lemma.empty() && !candidate.form.empty() && entry.lemma.contains(candidate.form))
    {
        score += 40;
    }

    if (!entry.surface.empty() && !candidate.form.empty() && entry.surface.contains(candidate.form))
    {
        score += 30;
    }

    return score;
}

std::string WordAnalyzer::Impl::sanitizeUniDicLemma(const Candidate &candidate, const Search::UniDicEntry &entry) const
{
    std::string lemma = entry.lemma;

    if (lemma.empty())
    {
        return candidate.form;
    }

    if (const auto dashPos = lemma.find('-'); dashPos != std::string::npos && dashPos > 0)
    {
        lemma = lemma.substr(0, dashPos);
    }

    auto containsPos = [&entry](const char *needle) { return needle && entry.pos1.contains(needle); };

    if (containsPos("助詞") || containsPos("副詞") || containsPos("感動詞"))
    {
        return candidate.form;
    }

    if (candidate.type == CandidateType::Irregular && (lemma == "スル" || lemma == "する" || lemma == "為る"))
    {
        return "する";
    }

    return lemma;
}

void WordAnalyzer::Impl::normalizeIrregularResults(const std::string &word, WordAnalysisResult &result) const
{
    const auto lowerPos = toLowerAscii(result.pos);
    const bool looksIrregular = lowerPos.contains("irregular");
    // The bare verb only. A word that merely ends in する keeps the lemma it
    // was validated with: 愛する and 関する are JMdict headwords, and
    // turning them into する threw that answer away (GRAMMAR-CPP-SWEEP
    // 2026-09-29, finding 1).
    const bool looksSuruInput = isBareSuruForm(word);
    if (const bool looksSuruDictionary =
            result.dictionary_form == "スル" || result.dictionary_form == "為る" || result.dictionary_form == "する";
        looksSuruInput || looksSuruDictionary)
    {
        LOG_DEBUG("WordAnalyzer::normalizeIrregularResults - normalizing suru irregular for '{}' (dict='{}' pos='{}')",
                  word, result.dictionary_form, result.pos);
        result.pos = "Irregular verb";
        result.dictionary_form = "する";
        return;
    }

    if (!looksIrregular)
    {
        return;
    }

    if (result.dictionary_form == "スル" || result.dictionary_form == "為る")
    {
        LOG_DEBUG("WordAnalyzer::normalizeIrregularResults - normalizing katakana/archaic suru form '{}' to 'する'",
                  result.dictionary_form);
        result.dictionary_form = "する";
    }
}

WordAnalyzer::Impl::ValidationResult WordAnalyzer::Impl::validateCandidate(const Candidate &candidate) const
{
    if (candidate.form.empty() || !dictSearch_)
    {
        return ValidationResult{};
    }

    if (auto jmdictResult = validateViaJmdict(candidate); jmdictResult.found)
    {
        return jmdictResult;
    }

    if (auto unidicResult = validateViaUniDic(candidate); unidicResult.found)
    {
        return unidicResult;
    }

    if (auto compound = validateSuruCompound(candidate); compound.found)
    {
        return compound;
    }

    return ValidationResult{};
}

/// 勉強する: JMdict has no such headword, only 勉強, a noun marked as taking
/// する. Without this the only candidate that validated was する itself, and
/// the analyzer answered する for every サ変 compound (GRAMMAR-CPP-SWEEP
/// 2026-09-29, finding 1).
WordAnalyzer::Impl::ValidationResult WordAnalyzer::Impl::validateSuruCompound(const Candidate &candidate) const
{
    ValidationResult result;
    constexpr std::string_view kSuru = "する";
    if (!dictSearch_->jmdict || !candidate.form.ends_with(kSuru) || candidate.form.size() == kSuru.size())
    {
        return result;
    }
    const std::string stem = candidate.form.substr(0, candidate.form.size() - kSuru.size());
    try
    {
        std::vector<uint32_t> ids = dictSearch_->jmdict->id_by_kanji(stem);
        const auto byReading = dictSearch_->jmdict->id_by_reading(stem);
        ids.insert(ids.end(), byReading.begin(), byReading.end());
        for (const auto id : ids)
        {
            for (const auto &pos : dictSearch_->jmdict->pos_by_id(id))
            {
                // JMdict's words for vs: "noun or participle which takes the
                // aux. verb suru".
                if (toLowerAscii(pos).contains("takes the aux. verb suru"))
                {
                    result.found = true;
                    result.dictionary_form = candidate.form;
                    result.pos = "Irregular verb";
                    result.source = "JMdict (noun + する)";
                    result.surface = candidate.form;
                    result.lemma = candidate.form;
                    return result;
                }
            }
        }
    }
    catch (const std::runtime_error &ex) // NOSONAR — most specific type for this context
    {
        LOG_EXCEPTION("WordAnalyzer::validateSuruCompound", ex);
    }
    return result;
}

bool WordAnalyzer::Impl::isPosCompatible(CandidateType type, const std::string &pos) const
{
    if (pos.empty())
    {
        return false;
    }

    const auto lowered = toLowerAscii(pos);

    switch (type)
    {
        using enum CandidateType;
    case Ichidan:
        return lowered.contains("ichidan");
    case Godan:
        return lowered.contains("godan");
    case Irregular:
        return lowered.contains("irregular") || lowered.contains("suru") || lowered.contains("kuru");
    case Generic:
    case Original:
    default:
        return true;
    }
}

std::string WordAnalyzer::Impl::normalizePosFromJmdict(const std::string &raw) const
{
    if (raw.empty())
    {
        return "Unknown";
    }

    const auto lower = toLowerAscii(raw);

    if (lower.contains("ichidan"))
    {
        return "Ichidan verb";
    }
    if (lower.contains("godan"))
    {
        return "Godan verb";
    }
    if (lower.contains("irregular nu verb"))
    {
        return "Godan verb";
    }
    if (lower.contains("irregular") || lower.contains("suru verb") || lower.contains("kuru verb"))
    {
        return "Irregular verb";
    }
    if (lower.contains("vs-") || lower == "vs" || lower == "vs-i" || lower == "vs-s" || lower == "vs-c")
    {
        return "Irregular verb";
    }
    if (lower.contains("keiyodoshi") || lower.contains("na-adjective") || lower.contains("adjectival nouns") ||
        lower.contains("quasi-adjective") || lower.contains("adj-na"))
    {
        return "Na-adjective";
    }
    if (lower.contains("keiyoushi") || lower.contains("i-adjective") || lower.contains("adj-i"))
    {
        return "I-adjective";
    }
    if (lower.contains("adverb"))
    {
        return "Adverb";
    }
    if (lower == "adv" || lower == "adv-to")
    {
        return "Adverb";
    }
    if (lower.contains("particle"))
    {
        return "Particle";
    }
    if (lower == "prt" || lower == "pt")
    {
        return "Particle";
    }
    if (lower.contains("noun") || lower.contains("counter"))
    {
        return "Noun";
    }
    if (lower == "n" || lower == "n-suf" || lower == "n-pref" || lower == "n-t" || lower == "n-adv" || lower == "pn")
    {
        return "Noun";
    }

    return raw;
}

std::string WordAnalyzer::Impl::normalizePosFromUniDic(const Search::UniDicEntry &entry) const
{
    const auto &pos1 = entry.pos1;
    const auto &conjugationType = entry.conjugation_type;

    auto contains = [](std::string_view value, const char *needle) { return needle && value.contains(needle); };

    if (contains(pos1, "動詞"))
    {
        if (contains(conjugationType, "一段") || contains(conjugationType, "二段"))
        {
            return "Ichidan verb";
        }

        if (contains(conjugationType, "サ変") || contains(conjugationType, "カ変") ||
            contains(conjugationType, "ザ変") || contains(conjugationType, "不変化"))
        {
            return "Irregular verb";
        }

        if (contains(conjugationType, "五段") || contains(conjugationType, "四段") || contains(conjugationType, "子音"))
        {
            return "Godan verb";
        }

        return "Verb";
    }

    if (contains(pos1, "名詞"))
    {
        return "Noun";
    }

    if (contains(pos1, "形容詞"))
    {
        return "I-adjective";
    }

    if (contains(pos1, "形容動詞") || contains(pos1, "形状詞"))
    {
        return "Na-adjective";
    }

    if (contains(pos1, "助詞"))
    {
        return "Particle";
    }

    if (contains(pos1, "副詞"))
    {
        return "Adverb";
    }

    if (contains(pos1, "連体詞"))
    {
        return "Prenominal";
    }

    if (contains(pos1, "感動詞"))
    {
        return "Interjection";
    }

    if (contains(pos1, "助動詞"))
    {
        if (!entry.lemma.empty() && entry.lemma.contains("する"))
        {
            return "Irregular verb";
        }
        return "Auxiliary verb";
    }

    return pos1;
}

std::string WordAnalyzer::Impl::toLowerAscii(const std::string &value) const
{
    std::string lowered;
    lowered.reserve(value.size());
    for (const char raw : value)
    {
        const auto ch = static_cast<unsigned char>(raw);
        lowered.push_back(static_cast<char>(std::tolower(ch)));
    }
    return lowered;
}

int WordAnalyzer::Impl::baseScoreForType(CandidateType type) const
{
    switch (type)
    {
        using enum CandidateType;
    case Irregular:
        return 500;
    case Ichidan:
    case Godan:
        return 400;
    case Generic:
        return 250;
    case Original:
    default:
        return 150;
    }
}

int WordAnalyzer::Impl::scoreCandidate(const Candidate &candidate, const ValidationResult &validation,
                                       bool posCompatible) const
{
    int score = baseScoreForType(candidate.type);

    if (posCompatible)
    {
        score += 200;
    }

    if (validation.source == "JMdict")
    {
        score += 80;
    }

    if (!validation.surface.empty() && validation.surface == candidate.form)
    {
        score += 30;
    }

    if (!validation.lemma.empty())
    {
        if (validation.lemma == validation.dictionary_form || validation.lemma == candidate.form)
        {
            score += 120;
        }
        else
        {
            score -= 120;
        }
    }

    if (const int lengthDiff =
            static_cast<int>(validation.dictionary_form.size()) - static_cast<int>(candidate.form.size());
        std::abs(lengthDiff) >= 2)
    {
        score -= 60;
    }

    score += validation.score;

    return score;
}

std::optional<ConjugationInfo> WordAnalyzer::Impl::detectConjugation(const std::string &input,
                                                                     const std::string &dictionaryForm,
                                                                     const std::string &pos) const
{
    LOG_DEBUG("WordAnalyzer::detectConjugation - input='{}' dictForm='{}' pos='{}'", input, dictionaryForm, pos);
    const auto loweredPos = toLowerAscii(pos);
    auto inflector = createInflectorForPos(pos, dictionaryForm);

    // i-adjectives: the fallback list is richer than the generated set
    // (te-form, adverbial) — consult it first even when a backend exists
    // (issue #262).
    if (loweredPos.contains("i-adjective"))
    {
        const auto fallbackForms = buildIAdjectiveFallback(dictionaryForm);
        for (const auto &entry : fallbackForms)
        {
            if (!entry.value.empty() && entry.value == input)
            {
                LOG_INFO("WordAnalyzer::detectConjugation - matched i-adjective fallback form '{}'", entry.label);
                return ConjugationInfo{entry.tense, entry.polarity, entry.formality, entry.label};
            }
        }
    }

    if (!inflector)
    {
        Log::get().log(TraceSeverity::warning, "WordAnalyzer::detectConjugation - no inflector available for '{}' ({})",
                       dictionaryForm, pos);
        return std::nullopt;
    }

    std::vector<FormCandidate> candidates;

    try
    {
        if (loweredPos.contains("verb"))
        {
            LOG_DEBUG("WordAnalyzer::detectConjugation - building verb conjugations for '{}'", dictionaryForm);
            candidates = buildVerbConjugations(*inflector, dictionaryForm);
        }
        else if (loweredPos.contains("adjective"))
        {
            LOG_DEBUG("WordAnalyzer::detectConjugation - building adjective conjugations for '{}'", dictionaryForm);
            candidates = buildAdjectiveConjugations(*inflector, dictionaryForm);
        }
        else
        {
            LOG_DEBUG("WordAnalyzer::detectConjugation - POS '{}' is not verb or adjective, skipping", pos);
            return std::nullopt;
        }
    }
    catch (const std::runtime_error &ex) // NOSONAR — most specific type for this context
    {
        Log::get().log(TraceSeverity::warning,
                       "WordAnalyzer::detectConjugation - conjugation generation failed for '{}': {}", dictionaryForm,
                       ex.what());
        return std::nullopt;
    }

    LOG_DEBUG("WordAnalyzer::detectConjugation - comparing '{}' against {} generated forms", input, candidates.size());
    for (const auto &entry : candidates)
    {
        if (!entry.value.empty() && entry.value == input)
        {
            LOG_INFO("WordAnalyzer::detectConjugation - matched form '{}' for '{}'", entry.label, input);
            return ConjugationInfo{entry.tense, entry.polarity, entry.formality, entry.label};
        }
    }

    if (!dictionaryForm.empty() && input == dictionaryForm)
    {
        LOG_DEBUG("WordAnalyzer::detectConjugation - input matches dictionary form");
        return ConjugationInfo{"present", "positive", "plain", "dictionary form"};
    }

    return std::nullopt;
}

BaseInflector::Ptr WordAnalyzer::Impl::createInflectorForPos(const std::string &pos,
                                                             const std::string &dictionaryForm) const
{
    LOG_DEBUG("WordAnalyzer::createInflectorForPos - creating inflector for '{}' ({})", dictionaryForm, pos);
    const auto lowered = toLowerAscii(pos);

    try
    {
        if (lowered.contains("verb"))
        {
            Grammar::AnyInflector generator(dictionaryForm);
            auto inflector = generator.createInflector();
            if (inflector)
            {
                inflector->restart();
                LOG_DEBUG("WordAnalyzer::createInflectorForPos - verb inflector created for '{}'", dictionaryForm);
            }
            else
            {
                Log::get().log(TraceSeverity::warning,
                               "WordAnalyzer::createInflectorForPos - AnyInflector returned null for '{}'",
                               dictionaryForm);
            }
            return inflector;
        }

        if (lowered.contains("adjective"))
        {
            auto inflector = std::make_unique<Grammar::AdjectiveInflector>();
            inflector->plainForm(dictionaryForm);
            LOG_DEBUG("WordAnalyzer::createInflectorForPos - adjective inflector created for '{}'", dictionaryForm);
            return inflector;
        }
    }
    catch (const std::runtime_error &ex) // NOSONAR — most specific type for this context
    {
        Log::get().log(TraceSeverity::warning, "WordAnalyzer::createInflectorForPos - failed for '{}' ({}): {}",
                       dictionaryForm, pos, ex.what());
    }

    LOG_DEBUG("WordAnalyzer::createInflectorForPos - no inflector applicable for POS '{}'", pos);
    return nullptr;
}

std::vector<WordAnalyzer::Impl::FormCandidate>
WordAnalyzer::Impl::buildVerbConjugations(BaseInflector &inflector, const std::string &dictionaryForm) const
{
    std::vector<FormCandidate> forms;
    forms.reserve(8);

    auto append = [&forms](const std::string &label, const std::string &value, const std::string &tense,
                           const std::string &polarity, const std::string &formality)
    {
        if (!value.empty())
        {
            forms.emplace_back(label, value, tense, polarity, formality);
        }
    };

    append("dictionary form", dictionaryForm, "present", "positive", "plain");

    append("plain past", inflector.restart().pastPlain().String(), "past", "positive", "plain");
    append("plain negative", inflector.restart().presentNegative().String(), "present", "negative", "plain");
    append("plain past negative", inflector.restart().pastNegative().String(), "past", "negative", "plain");
    append("polite present", inflector.restart().politeForm().String(), "present", "positive", "polite");
    append("te-form", inflector.restart().conjunctive().String(), "present", "positive", "plain");

    return forms;
}

std::vector<WordAnalyzer::Impl::FormCandidate>
WordAnalyzer::Impl::buildAdjectiveConjugations(BaseInflector &inflector, const std::string &dictionaryForm) const
{
    std::vector<FormCandidate> forms;
    forms.reserve(6);

    auto append = [&forms](const std::string &label, const std::string &value, const std::string &tense,
                           const std::string &polarity, const std::string &formality)
    {
        if (!value.empty())
        {
            forms.emplace_back(label, value, tense, polarity, formality);
        }
    };

    append("dictionary form", dictionaryForm, "present", "positive", "plain");
    append("plain past", inflector.restart().pastPlain().String(), "past", "positive", "plain");
    append("plain negative", inflector.restart().presentNegative().String(), "present", "negative", "plain");
    append("plain past negative", inflector.restart().pastNegative().String(), "past", "negative", "plain");
    // Issue #262: with the adjective backend registered, the polite and
    // te-forms are generatable too (na-adjectives: です/でした/で).
    append("polite present", inflector.restart().politeForm().String(), "present", "positive", "polite");
    append("te-form", inflector.restart().conjunctive().String(), "present", "positive", "plain");

    return forms;
}

std::vector<WordAnalyzer::Impl::FormCandidate>
WordAnalyzer::Impl::buildIAdjectiveFallback(const std::string &dictionaryForm) const
{
    std::vector<FormCandidate> forms;
    if (dictionaryForm.empty())
    {
        return forms;
    }

    bool ok = false;
    auto utf32 = UnicodeConvert::detail::utf8ToUtf32(dictionaryForm, &ok);
    if (!ok || utf32.empty())
    {
        return forms;
    }

    std::u32string stem;
    if (dictionaryForm == "いい")
    {
        stem = U"よ";
    }
    else
    {
        stem = utf32;
        stem.pop_back();
    }

    const auto stemUtf8 = UnicodeConvert::detail::utf32ToUtf8(stem);

    auto append = [&forms](const std::string &label, const std::string &value, const std::string &tense,
                           const std::string &polarity, const std::string &formality)
    {
        if (!value.empty())
        {
            forms.emplace_back(label, value, tense, polarity, formality);
        }
    };

    append("dictionary form", dictionaryForm, "present", "positive", "plain");
    append("plain past", stemUtf8 + "かった", "past", "positive", "plain");
    append("plain negative", stemUtf8 + "くない", "present", "negative", "plain");
    append("plain past negative", stemUtf8 + "くなかった", "past", "negative", "plain");
    append("te-form", stemUtf8 + "くて", "present", "positive", "plain");
    append("adverbial", stemUtf8 + "く", "present", "positive", "plain");

    return forms;
}

bool WordAnalyzer::Impl::containsJapaneseScript(const std::u32string &text) const
{
    return std::ranges::any_of(
        text,
        [](char32_t ch) { return KanaProc::isJKanji(ch) || KanaProc::isJHiragana(ch) || KanaProc::isJKatakana(ch); });
}

bool WordAnalyzer::Impl::isNonConjugatingPos(const std::string &pos) const
{
    const auto lowered = toLowerAscii(pos);
    return lowered.contains("noun") || lowered.contains("particle") || lowered.contains("adverb");
}

std::string WordAnalyzer::Impl::noteForNonConjugatingPos(const std::string &pos) const
{
    const auto lowered = toLowerAscii(pos);
    if (lowered.contains("noun"))
    {
        return "Nouns do not conjugate";
    }
    if (lowered.contains("particle"))
    {
        return "Particles do not conjugate";
    }
    if (lowered.contains("adverb"))
    {
        return "Adverbs do not conjugate";
    }
    return std::string();
}

std::vector<ConjugationForm> WordAnalyzer::Impl::generateConjugationTable(const std::string &dictionaryForm,
                                                                          const std::string &pos) const
{
    std::vector<ConjugationForm> table;

    if (isNonConjugatingPos(pos) || dictionaryForm.empty())
    {
        return table;
    }

    try
    {
        std::vector<FormCandidate> candidates;
        const auto loweredPos = toLowerAscii(pos);

        // Try to create an inflector (may fail for some adjectives)
        auto inflector = createInflectorForPos(pos, dictionaryForm);

        if (loweredPos.contains("verb"))
        {
            if (!inflector)
            {
                LOG_DEBUG("WordAnalyzer::generateConjugationTable - no inflector for verb '{}'", dictionaryForm);
                return table;
            }

            // Generate comprehensive verb conjugation table
            candidates = buildVerbConjugations(*inflector, dictionaryForm);

            // Add additional verb forms: potential, passive, causative
            auto append = [&candidates](const std::string &label, const std::string &value)
            {
                if (!value.empty())
                {
                    candidates.emplace_back(label, value, "", "", "");
                }
            };

            append("potential", inflector->restart().potential().String());
            append("passive", inflector->restart().passive().String());
            append("causative", inflector->restart().causative().String());
        }
        else if (loweredPos.contains("adjective") || loweredPos.contains("i-adjective"))
        {
            // Generate adjective conjugation table
            // Always use fallback for i-adjectives as it's more reliable
            if (loweredPos.contains("i-adjective"))
            {
                candidates = buildIAdjectiveFallback(dictionaryForm);
            }
            else if (inflector)
            {
                candidates = buildAdjectiveConjugations(*inflector, dictionaryForm);

                // Add adverbial form (くform)
                auto adverbial = inflector->restart().conjunctive().String();
                if (!adverbial.empty())
                {
                    candidates.emplace_back("adverbial", adverbial, "", "", "");
                }
            }
        }

        // Convert FormCandidate to ConjugationForm
        const bool isAdjective = loweredPos.contains("adjective");

        table.reserve(candidates.size());
        for (const auto &candidate : candidates)
        {
            table.emplace_back(relabelFormForDisplay(candidate.label, isAdjective), candidate.value);
        }

        LOG_DEBUG("WordAnalyzer::generateConjugationTable - generated {} forms for '{}'", table.size(), dictionaryForm);
    }
    catch (const std::runtime_error &ex) // NOSONAR — most specific type for this context
    {
        LOG_EXCEPTION("WordAnalyzer::generateConjugationTable", ex);
    }

    return table;
}

// ── Extracted helpers: analyze() ──────────────────────────────────────────────

void WordAnalyzer::Impl::appendNote(WordAnalysisResult &result, std::string_view text) const
{
    if (text.empty())
    {
        return;
    }
    if (!result.note.empty())
    {
        result.note += "; ";
    }
    result.note += text;
}

void WordAnalyzer::Impl::applyNonConjugatingResult(WordAnalysisResult &result) const
{
    result.conjugation.reset();
    result.conjugation_table.clear();
    appendNote(result, noteForNonConjugatingPos(result.pos));
}

void WordAnalyzer::Impl::annotateConstructions(const std::string &word, WordAnalysisResult &result) const
{
    constexpr std::size_t kMaxAnnotations = 3;

    const auto matches = constructionFinder_.find(word);
    std::size_t added = 0;
    for (const auto &match : matches)
    {
        if (added >= kMaxAnnotations)
        {
            break;
        }
        appendNote(result, "Grammar pattern " + match.name + " — " + match.meaning);
        ++added;
        LOG_DEBUG("WordAnalyzer::annotateConstructions - '{}' contains {} [{}..{})\n", word, match.id, match.from,
                  match.to);
    }
}

std::optional<ConjugationInfo> WordAnalyzer::Impl::conjugationFromStemmer(const Grammar::Stemmer &stemmer,
                                                                          const std::string &dictionaryForm,
                                                                          const std::string &pos) const
{
    // Inflector method name → conjugation description. Mirrors the method
    // inventory of the Lua inflectors (src/kaiwa_core/lua/inflection/):
    // ichidan/godan share names; the irregular table adds gerund*/imperative*.
    struct FormDescription
    {
        const char *tense;
        const char *polarity;
        const char *formality;
        const char *label;
    };
    // The eight tense-grid labels and "te-form" keep the exact legacy strings
    // (spec 001 data-model; asserted by existing tests). Suffix hints appear
    // only on forms that previously produced no label at all.
    static const std::unordered_map<std::string_view, FormDescription> kForms = {
        {"presentSimpleForm", {"present", "positive", "plain", "dictionary form"}},
        {"presentPoliteForm", {"present", "positive", "polite", "polite present"}},
        {"presentSimpleNegativeForm", {"present", "negative", "plain", "plain negative"}},
        {"presentNegativePoliteForm", {"present", "negative", "polite", "polite negative"}},
        {"pastSimpleForm", {"past", "positive", "plain", "plain past"}},
        {"pastPoliteForm", {"past", "positive", "polite", "polite past"}},
        {"pastSimpleNegativeForm", {"past", "negative", "plain", "plain past negative"}},
        {"pastNegativePoliteForm", {"past", "negative", "polite", "polite past negative"}},
        {"conjunctiveForm", {"present", "positive", "plain", "te-form"}},
        {"gerundForm", {"present", "positive", "plain", "te-form"}},
        {"gerundNegativeForm", {"present", "negative", "plain", "negative te-form (～なくて)"}},
        {"formalConjunctiveForm", {"present", "positive", "plain", "conjunctive stem (連用形)"}},
        {"conditionalForm", {"present", "positive", "plain", "conditional (～ば)"}},
        {"imperativeForm", {"present", "positive", "plain", "imperative"}},
        {"imperativeNegativeForm", {"present", "negative", "plain", "negative imperative (～な)"}},
        {"politeImperativeForm", {"present", "positive", "polite", "polite imperative (～なさい)"}},
        {"imperativePoliteForm", {"present", "positive", "polite", "polite imperative (～なさい)"}},
        {"volitionalSuggestiveForm", {"present", "positive", "plain", "volitional (～よう)"}},
        {"potentialForm", {"present", "positive", "plain", "potential (～られる/～える)"}},
        {"passiveForm", {"present", "positive", "plain", "passive (～られる/～れる)"}},
        {"causativeForm", {"present", "positive", "plain", "causative (～させる/～せる)"}},
        {"causativePassiveForm", {"present", "positive", "plain", "causative-passive (～させられる)"}},
        {"desireForm", {"present", "positive", "plain", "desiderative (～たい)"}},
        {"easeOfActionForm", {"present", "positive", "plain", "ease of action (～易い)"}},
        {"difficultyOfActionForm", {"present", "positive", "plain", "difficulty of action (～難い)"}},
        {"excessiveActionForm", {"present", "positive", "plain", "excessive (～過ぎる)"}},
        {"simultaneousActionForm", {"present", "positive", "plain", "simultaneous (～ながら)"}},
        {"presentContinuousForm", {"present", "positive", "plain", "progressive (～ている)"}},
        {"presentContinuousNegativeForm", {"present", "negative", "plain", "negative progressive (～ていない)"}},
        {"presentContinuousPoliteForm", {"present", "positive", "polite", "polite progressive (～ています)"}},
        {"presentContinuousNegativePoliteForm",
         {"present", "negative", "polite", "polite negative progressive (～ていません)"}},
        {"pastContinuousForm", {"past", "positive", "plain", "past progressive (～ていた)"}},
        {"pastContinuousPoliteForm", {"past", "positive", "polite", "polite past progressive (～ていました)"}},
        {"presentContinuousCasualForm", {"present", "positive", "plain", "progressive, contracted (～てる)"}},
        {"presentContinuousPoliteCasualForm",
         {"present", "positive", "polite", "polite progressive, contracted (～てます)"}},
        {"pastContinuousCasualForm", {"past", "positive", "plain", "past progressive, contracted (～てた)"}},
        {"preparednessForm", {"present", "positive", "plain", "preparatory (～ておく)"}},
        {"completedAndRemainsForm", {"present", "positive", "plain", "resultative (～てある)"}},
        {"attemptForm", {"present", "positive", "plain", "attempt (～てみる)"}},
        {"emphatizedCompletedForm", {"present", "positive", "plain", "completive (～てしまう)"}},
        {"accidentalForm", {"present", "positive", "plain", "completive casual (～ちゃう)"}},
        {"pastPresumptiveForm", {"past", "positive", "plain", "presumptive (～たらしい)"}},
    };

    // Use the detail list of the verb class the dictionary validated —
    // fabricated candidates from other classes must not contribute labels.
    // A generic "Verb" POS (class unknown, e.g. UniDic compound entries)
    // searches every list: the base still has to equal the *validated*
    // dictionary form, which is what keeps fabrications out.
    const auto lowered = toLowerAscii(pos);
    std::vector<StemMatch> details;
    if (lowered.contains("ichidan"))
    {
        details = stemmer.ichidanDetails();
    }
    else if (lowered.contains("godan"))
    {
        details = stemmer.godanDetails();
    }
    else if (lowered.contains("irregular"))
    {
        details = stemmer.irregularDetails();
    }
    else if (lowered.contains("verb"))
    {
        details = stemmer.ichidanDetails();
        const auto godan = stemmer.godanDetails();
        const auto irregular = stemmer.irregularDetails();
        details.insert(details.end(), godan.begin(), godan.end());
        details.insert(details.end(), irregular.begin(), irregular.end());
    }
    else
    {
        return std::nullopt; // adjectives etc.: generation path, then chains
    }

    const auto entry = std::find_if(details.begin(), details.end(),
                                    [&dictionaryForm](const StemMatch &match) { return match.base == dictionaryForm; });
    if (entry == details.end())
    {
        return std::nullopt;
    }

    // Map every matched method; ambiguous surfaces (られる = passive and
    // potential) get a joined label rather than a silent coin flip.
    std::optional<ConjugationInfo> info;
    for (const std::string &method : entry->matches)
    {
        const auto it = kForms.find(method);
        if (it == kForms.end())
        {
            continue;
        }
        const FormDescription &description = it->second;
        if (!info)
        {
            info = ConjugationInfo{description.tense, description.polarity, description.formality, description.label};
        }
        else if (info->form_type.find(description.label) == std::string::npos)
        {
            info->form_type += " / ";
            info->form_type += description.label;
        }
    }
    return info;
}

std::optional<ConjugationInfo> WordAnalyzer::Impl::conjugationFromChains(const Grammar::Stemmer &stemmer,
                                                                         const std::string &dictionaryForm) const
{
    const auto chains = stemmer.chainDetails();
    const auto chain = std::find_if(chains.begin(), chains.end(),
                                    [&dictionaryForm](const StemMatch &match) { return match.base == dictionaryForm; });
    if (chain == chains.end() || chain->matches.empty())
    {
        return std::nullopt;
    }

    // Trace is in strip order; render base-outward (向く + ～て + ～ている + ～ます).
    std::string label;
    bool past = false;
    bool negative = false;
    bool polite = false;
    for (auto it = chain->matches.rbegin(); it != chain->matches.rend(); ++it)
    {
        if (!label.empty())
        {
            label += " + ";
        }
        label += *it;
        if (it->find("past") != std::string::npos)
        {
            past = true;
        }
        if (it->find("negative") != std::string::npos)
        {
            negative = true;
        }
        if (it->find("polite") != std::string::npos)
        {
            polite = true;
        }
    }
    return ConjugationInfo{past ? "past" : "present", negative ? "negative" : "positive", polite ? "polite" : "plain",
                           label};
}

void WordAnalyzer::Impl::applyConjugationDetection(const Grammar::Stemmer &stemmer, const std::string &word,
                                                   WordAnalysisResult &result) const
{
    // Issue #267: prefer the stemmer's match record — full form inventory —
    // over re-generating a handful of forms and comparing.
    std::optional<ConjugationInfo> conjugationInfo =
        conjugationFromStemmer(stemmer, result.dictionary_form, result.pos);
    if (!conjugationInfo)
    {
        conjugationInfo = detectConjugation(word, result.dictionary_form, result.pos);
    }
    if (!conjugationInfo)
    {
        // Issue #286: rule-chain trace as the last resort.
        conjugationInfo = conjugationFromChains(stemmer, result.dictionary_form);
    }

    if (conjugationInfo)
    {
        result.conjugation = *conjugationInfo;
    }
    else
    {
        result.conjugation.reset();
        if (!word.empty() && word != result.dictionary_form)
        {
            Log::get().log(TraceSeverity::warning,
                           "WordAnalyzer::analyze - unrecognized conjugation for '{}' (base '{}')", word,
                           result.dictionary_form);
            appendNote(result, "This conjugation form could not be identified");
        }
    }

    // Generate conjugation table for verbs and adjectives
    result.conjugation_table = generateConjugationTable(result.dictionary_form, result.pos);
}

// ── Extracted helpers: validateCandidate() ──────────────────────────────────

std::string WordAnalyzer::Impl::resolveJmdictDictionaryForm(uint32_t id) const
{
    const auto kanjiForms = dictSearch_->jmdict->kanji_by_id(id);
    for (const auto &entry : kanjiForms)
    {
        if (!entry.empty())
        {
            return entry;
        }
    }

    const auto readings = dictSearch_->jmdict->reading_by_id(id);
    for (const auto &entry : readings)
    {
        if (!entry.empty())
        {
            return entry;
        }
    }

    return std::string();
}

void WordAnalyzer::Impl::updateJmdictScoring(const Candidate &candidate, uint32_t id, JmdictScoring &scoring) const
{
    const auto posList = dictSearch_->jmdict->pos_by_id(id);
    if (posList.empty())
    {
        return;
    }

    if (scoring.fallbackId == 0)
    {
        scoring.fallbackId = id;
        scoring.fallbackPos = normalizePosFromJmdict(posList.front());
        scoring.fallbackKanjiForms = dictSearch_->jmdict->kanji_by_id(id);
        scoring.fallbackReadings = dictSearch_->jmdict->reading_by_id(id);
    }

    const auto kanjiForms = dictSearch_->jmdict->kanji_by_id(id);
    const auto readings = dictSearch_->jmdict->reading_by_id(id);
    const bool kanjiMatches = std::find(kanjiForms.begin(), kanjiForms.end(), candidate.form) != kanjiForms.end();
    const bool readingMatches = std::find(readings.begin(), readings.end(), candidate.form) != readings.end();
    const bool surfaceMatches = kanjiMatches || readingMatches;

    for (const auto &rawPos : posList)
    {
        const auto normalizedPos = normalizePosFromJmdict(rawPos);
        int posScore = scoreJmdictPos(candidate, normalizedPos);
        if (surfaceMatches)
        {
            posScore += 90;
        }
        if (readingMatches && candidate.form.size() <= 6)
        {
            posScore += 50;
        }
        const int priority = jmdictPosPriority(normalizedPos);

        if (posScore > scoring.bestScore || (posScore == scoring.bestScore && priority > scoring.bestPriority))
        {
            scoring.bestScore = posScore;
            scoring.bestPriority = priority;
            scoring.bestPos = normalizedPos;
            scoring.bestId = id;
            scoring.bestKanjiForms = kanjiForms;
            scoring.bestReadings = readings;
        }
    }
}

WordAnalyzer::Impl::ValidationResult WordAnalyzer::Impl::resolveJmdictEntry(const Candidate &candidate,
                                                                            const JmdictScoring &scoring) const
{
    ValidationResult result;

    const uint32_t chosenId = scoring.bestId != 0 ? scoring.bestId : scoring.fallbackId;
    if (chosenId == 0)
    {
        return result;
    }

    const auto &chosenPos = !scoring.bestPos.empty() ? scoring.bestPos : scoring.fallbackPos;
    // chosenId is never 0 here, so matching bestId means bestId is set.
    const auto &chosenKanjiForms = chosenId == scoring.bestId ? scoring.bestKanjiForms : scoring.fallbackKanjiForms;
    const auto &chosenReadings = chosenId == scoring.bestId ? scoring.bestReadings : scoring.fallbackReadings;

    auto dictionaryForm = resolveJmdictDictionaryForm(chosenId);
    if (dictionaryForm.empty())
    {
        for (const auto &entry : chosenKanjiForms)
        {
            if (!entry.empty())
            {
                dictionaryForm = entry;
                break;
            }
        }
    }
    if (dictionaryForm.empty())
    {
        for (const auto &entry : chosenReadings)
        {
            if (!entry.empty())
            {
                dictionaryForm = entry;
                break;
            }
        }
    }
    if (dictionaryForm.empty())
    {
        dictionaryForm = candidate.form;
    }

    const auto candidateMatchesKanji =
        std::find(chosenKanjiForms.begin(), chosenKanjiForms.end(), candidate.form) != chosenKanjiForms.end();
    if (const auto candidateMatchesReading =
            std::find(chosenReadings.begin(), chosenReadings.end(), candidate.form) != chosenReadings.end();
        candidateMatchesKanji || candidateMatchesReading)
    {
        dictionaryForm = candidate.form;
    }

    result.found = true;
    result.dictionary_form = dictionaryForm;
    result.pos = chosenPos.empty() ? "Unknown" : chosenPos;
    result.score = scoring.bestScore > 0 ? scoring.bestScore : 0;
    result.source = "JMdict";
    result.surface = candidate.form;
    result.lemma.clear();
    return result;
}

WordAnalyzer::Impl::ValidationResult WordAnalyzer::Impl::validateViaJmdict(const Candidate &candidate) const
{
    ValidationResult result;

    if (!dictSearch_->jmdict)
    {
        return result;
    }

    try
    {
        std::vector<uint32_t> ids;
        ids.reserve(16);
        std::unordered_set<uint32_t> seen;

        const auto pushUnique = [&ids, &seen](const std::vector<uint32_t> &source)
        {
            for (auto id : source)
            {
                if (seen.insert(id).second)
                {
                    ids.push_back(id);
                }
            }
        };

        pushUnique(dictSearch_->jmdict->id_by_kanji(candidate.form));
        pushUnique(dictSearch_->jmdict->id_by_reading(candidate.form));

        if (ids.empty())
        {
            return result;
        }

        JmdictScoring scoring;
        for (auto id : ids)
        {
            updateJmdictScoring(candidate, id, scoring);
        }

        return resolveJmdictEntry(candidate, scoring);
    }
    catch (const std::runtime_error &ex) // NOSONAR — most specific type for this context
    {
        LOG_EXCEPTION("WordAnalyzer::validateCandidate(JMdict)", ex);
    }

    return result;
}

WordAnalyzer::Impl::ValidationResult WordAnalyzer::Impl::validateViaUniDic(const Candidate &candidate) const
{
    ValidationResult result;

    if (!dictSearch_->unidict)
    {
        return result;
    }

    try
    {
        auto entry = dictSearch_->unidict->lookup_first(candidate.form);

        if (!entry.found && !candidate.form.empty())
        {
            auto ids = dictSearch_->unidict->lookup(candidate.form);
            if (!ids.empty())
            {
                entry = dictSearch_->unidict->get_entry(ids.front());
            }
        }

        if (entry.found)
        {
            result.found = true;
            const auto sanitizedLemma = sanitizeUniDicLemma(candidate, entry);
            result.dictionary_form = sanitizedLemma.empty() ? candidate.form : sanitizedLemma;
            result.pos = normalizePosFromUniDic(entry);
            result.source = "UniDic";
            result.surface = entry.surface;
            result.lemma = entry.lemma;
            result.score = scoreUniDicEntry(candidate, entry);
        }
    }
    catch (const std::runtime_error &ex) // NOSONAR — most specific type for this context
    {
        LOG_EXCEPTION("WordAnalyzer::validateCandidate(UniDic)", ex);
    }

    return result;
}

// ── Extracted helper: generateConjugationTable() ────────────────────────────

std::string WordAnalyzer::Impl::relabelFormForDisplay(const std::string &label, bool isAdjective)
{
    if (label == "plain past negative")
    {
        return "past negative";
    }
    if (!isAdjective)
    {
        return label;
    }
    if (label == "dictionary form")
    {
        return "present";
    }
    if (label == "plain past")
    {
        return "past";
    }
    if (label == "plain negative")
    {
        return "negative";
    }
    return label;
}

// WordAnalyzer public interface implementation

WordAnalyzer::WordAnalyzer()
{
    pImpl = std::make_unique<Impl>();
    LOG_DEBUG("WordAnalyzer constructed");
}

WordAnalyzer::~WordAnalyzer()
{
    LOG_DEBUG("WordAnalyzer destroyed");
}

WordAnalyzer::WordAnalyzer(WordAnalyzer &&) noexcept = default;
WordAnalyzer &WordAnalyzer::operator=(WordAnalyzer &&) noexcept = default;

WordAnalysisResult WordAnalyzer::analyze(const std::string &word)
{
    return pImpl->analyze(word);
}

bool WordAnalyzer::isAnalyzing() const
{
    return pImpl->isAnalyzing();
}

} // namespace Grammar
