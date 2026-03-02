/**
 * @file word_analyzer.cc
 * @brief Implementation of WordAnalyzer class
 */

#include "nihongo/grammar/word_analyzer.hpp"
#include "nihongo/grammar/stemmer.hpp"
#include "nihongo/grammar/inflector_base.hpp"
#include "nihongo/grammar/adjective.hpp"

#include "dict_search.hpp"
#include "kana_proc.hpp"
#include "nihongo/unicode_convert.hpp"
#include "nihongo/unidic_search.hpp"
#include "settings/manager.hpp"

#include "logger/log.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <exception>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>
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
      CandidateType type;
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
    std::vector<std::string> generateIAdjectiveFallbacks(const std::string &word) const;
    std::vector<std::string> generateNaAdjectiveFallbacks(const std::string &word) const;
    ValidationResult validateCandidate(const Candidate &candidate) const;
    int scoreJmdictPos(const Candidate &candidate, const std::string &normalizedPos) const;
    int scoreUniDicEntry(const Candidate &candidate, const Search::UniDicEntry &entry) const;
    std::string sanitizeUniDicLemma(const Candidate &candidate, const Search::UniDicEntry &entry) const;
    bool isLikelySuruConjugation(const std::string &word) const;
    void normalizeIrregularResults(const std::string &word, WordAnalysisResult &result) const;
    int jmdictPosPriority(const std::string &normalizedPos) const;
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

    std::optional<ConjugationInfo> detectConjugation(const std::string &input, const std::string &dictionaryForm, const std::string &pos) const;
    BaseInflector::Ptr createInflectorForPos(const std::string &pos, const std::string &dictionaryForm) const;
    std::vector<FormCandidate> buildVerbConjugations(BaseInflector &inflector, const std::string &dictionaryForm) const;
    std::vector<FormCandidate> buildAdjectiveConjugations(BaseInflector &inflector, const std::string &dictionaryForm) const;
    std::vector<FormCandidate> buildIAdjectiveFallback(const std::string &dictionaryForm) const;
    std::vector<ConjugationForm> generateConjugationTable(const std::string &dictionaryForm, const std::string &pos) const;

    // Extracted helpers for analyze() — reduce cognitive complexity
    void appendNote(WordAnalysisResult &result, const std::string &text) const;
    void applyNonConjugatingResult(WordAnalysisResult &result) const;
    void applyConjugationDetection(const std::string &word, WordAnalysisResult &result) const;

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

    Search::DictSearch::Ptr dictSearch_ = std::make_shared<Search::DictSearch>();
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

  WordAnalysisResult WordAnalyzer::Impl::analyze(const std::string &word)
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
      bool hasOverall = false;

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
          LOG_INFO("WordAnalyzer::analyze - candidate '{}' validated via {} (compatible)", attempt.dictionary_form, attempt.source);
        }
        else
        {
          LOG_DEBUG("WordAnalyzer::analyze - candidate '{}' validated via {} but POS '{}' incompatible with stemmer hint", candidate.form, attempt.source, attempt.pos);
        }

        LOG_DEBUG("WordAnalyzer::analyze - candidate '{}' assigned score {}", attempt.dictionary_form.empty() ? candidate.form : attempt.dictionary_form, score);

        if (score >= bestOverallScore)
        {
          bestOverallScore = score;
          bestOverall = attempt;
          hasOverall = true;
        }

        if (posCompatible && score >= bestCompatibleScore)
        {
          bestCompatibleScore = score;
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
          applyConjugationDetection(word, result);
        }
      }
      else
      {
        Log::get().log(TraceSeverity::warning, "WordAnalyzer::analyze - no dictionary match for '{}' ({} candidates tried)", word, candidates.size());
        result.dictionary_form = word;
        result.pos = "Unknown";
        result.note = "Unable to determine part of speech (not found in JMdict)";
      }
    }
    catch (const std::exception &ex)
    {
      LOG_EXCEPTION("WordAnalyzer::analyze", ex);
      result.dictionary_form = word;
      result.pos = "Unknown";
      result.note = "Analysis failed due to internal error";
    }
    catch (...)
    {
      Log::get().log(TraceSeverity::error, "WordAnalyzer::analyze - unexpected exception");
      result.dictionary_form = word;
      result.pos = "Unknown";
      result.note = "Analysis failed due to unexpected error";
    }

    LOG_INFO("WordAnalyzer::analyze - result for '{}': pos='{}' dict='{}' conjugation={} table_forms={}",
             word, result.pos, result.dictionary_form,
             result.conjugation.has_value() ? result.conjugation->form_type : "none",
             result.conjugation_table.size());
    return result;
  }

  bool WordAnalyzer::Impl::isAnalyzing() const
  {
    return false;
  }

  std::vector<WordAnalyzer::Impl::Candidate> WordAnalyzer::Impl::collectCandidates(const Grammar::Stemmer &stemmer, const std::string &word) const
  {
    std::vector<Candidate> ordered;
    ordered.reserve(24);
    std::unordered_set<std::string> seen;

    auto pushCandidate = [&ordered, &seen](const std::string &form, CandidateType type)
    {
      if (form.empty() || !seen.insert(form).second)
      {
        return;
      }
      ordered.push_back(Candidate{form, type});
    };

    if (!word.empty())
    {
      pushCandidate(word, CandidateType::Original);
    }

    const auto bestForm = stemmer.bestPlainForm();
    if (!bestForm.empty())
    {
      pushCandidate(bestForm, CandidateType::Generic);
      LOG_DEBUG("WordAnalyzer::collectCandidates - best plain form '{}' inserted with priority", bestForm);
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

    LOG_DEBUG("WordAnalyzer::collectCandidates - '{}' produced {} unique candidates", word, ordered.size());
    for (const auto &candidate : ordered)
    {
      LOG_DEBUG("  candidate='{}' type={}", candidate.form, static_cast<int>(candidate.type));
    }

    return ordered;
  }

  std::vector<std::string> WordAnalyzer::Impl::generateIAdjectiveFallbacks(const std::string &word) const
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

    for (const auto &pattern : patterns)
    {
      const auto suffix = pattern.first;
      if (suffix.size() >= word.size())
      {
        continue;
      }

      if (word.size() >= suffix.size() && std::equal(suffix.rbegin(), suffix.rend(), word.rbegin()))
      {
        std::string candidate = word.substr(0, word.size() - suffix.size());
        candidate.append(pattern.second);
        if (!candidate.empty())
        {
          results.push_back(std::move(candidate));
        }
      }
    }

    return results;
  }

  std::vector<std::string> WordAnalyzer::Impl::generateNaAdjectiveFallbacks(const std::string &word) const
  {
    static const std::array<std::string_view, 8> suffixes = {
        "ではなかった",
        "じゃなかった",
        "ではない",
        "じゃない",
        "だった",
        "だ",
        "です",
        "な"};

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
        std::string candidate = word.substr(0, word.size() - suffix.size());
        if (!candidate.empty())
        {
          results.push_back(std::move(candidate));
        }
      }
    }

    return results;
  }

  bool WordAnalyzer::Impl::isLikelySuruConjugation(const std::string &word) const
  {
    if (word.empty())
    {
      return false;
    }

    static const std::array<std::string_view, 8> suruForms = {
        "する", "した", "して", "します", "しない", "しなかった", "しよう", "させる"};

    for (const auto form : suruForms)
    {
      if (word == form)
      {
        return true;
      }
    }

    if (word.size() >= 6)
    {
      static const std::string suffix = "する";
      if (word.size() >= suffix.size() && word.compare(word.size() - suffix.size(), suffix.size(), suffix) == 0)
      {
        return true;
      }
    }

    return false;
  }

  int WordAnalyzer::Impl::scoreJmdictPos(const Candidate &candidate, const std::string &normalizedPos) const
  {
    if (normalizedPos.empty())
    {
      return 0;
    }

    const auto lowered = toLowerAscii(normalizedPos);
    int score = 0;

    if (lowered.find("particle") != std::string::npos)
    {
      score += 180;
    }
    else if (lowered.find("adverb") != std::string::npos)
    {
      score += 160;
    }
    else if (lowered.find("verb") != std::string::npos)
    {
      score += 140;
    }
    else if (lowered.find("noun") != std::string::npos)
    {
      score += 120;
    }
    else if (lowered.find("adj") != std::string::npos)
    {
      score += 150;
    }

    if (candidate.type == CandidateType::Irregular && lowered.find("irregular") != std::string::npos)
    {
      score += 200;
    }

    if (candidate.type == CandidateType::Ichidan && lowered.find("ichidan") != std::string::npos)
    {
      score += 120;
    }

    if (candidate.type == CandidateType::Godan && lowered.find("godan") != std::string::npos)
    {
      score += 120;
    }

    if (candidate.type == CandidateType::Original && (lowered.find("particle") != std::string::npos || lowered.find("adverb") != std::string::npos))
    {
      score += 60;
    }

    return score;
  }

  int WordAnalyzer::Impl::jmdictPosPriority(const std::string &normalizedPos) const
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
    auto containsPos = [&pos1](const char *needle)
    {
      return needle && pos1.find(needle) != std::string::npos;
    };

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
      if (conj.find("サ変") != std::string::npos || conj.find("カ変") != std::string::npos)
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

    if (!entry.lemma.empty() && !candidate.form.empty() && entry.lemma.find(candidate.form) != std::string::npos)
    {
      score += 40;
    }

    if (!entry.surface.empty() && !candidate.form.empty() && entry.surface.find(candidate.form) != std::string::npos)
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

    const auto dashPos = lemma.find('-');
    if (dashPos != std::string::npos && dashPos > 0)
    {
      lemma = lemma.substr(0, dashPos);
    }

    auto containsPos = [&entry](const char *needle)
    {
      return needle && entry.pos1.find(needle) != std::string::npos;
    };

    if (containsPos("助詞") || containsPos("副詞") || containsPos("感動詞"))
    {
      return candidate.form;
    }

    if (candidate.type == CandidateType::Irregular)
    {
      if (lemma == "スル" || lemma == "する" || lemma == "為る")
      {
        return "する";
      }
    }

    return lemma;
  }

  void WordAnalyzer::Impl::normalizeIrregularResults(const std::string &word, WordAnalysisResult &result) const
  {
    const auto lowerPos = toLowerAscii(result.pos);
    const bool looksIrregular = lowerPos.find("irregular") != std::string::npos;
    const bool looksSuruInput = isLikelySuruConjugation(word);
    const bool looksSuruDictionary = result.dictionary_form == "スル" || result.dictionary_form == "為る" || result.dictionary_form == "する";

    if (looksSuruInput || looksSuruDictionary)
    {
      LOG_DEBUG("WordAnalyzer::normalizeIrregularResults - normalizing suru irregular for '{}' (dict='{}' pos='{}')", word, result.dictionary_form, result.pos);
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
      LOG_DEBUG("WordAnalyzer::normalizeIrregularResults - normalizing katakana/archaic suru form '{}' to 'する'", result.dictionary_form);
      result.dictionary_form = "する";
    }
  }

  WordAnalyzer::Impl::ValidationResult WordAnalyzer::Impl::validateCandidate(const Candidate &candidate) const
  {
    if (candidate.form.empty() || !dictSearch_)
    {
      return ValidationResult{};
    }

    auto jmdictResult = validateViaJmdict(candidate);
    if (jmdictResult.found)
    {
      return jmdictResult;
    }

    auto unidicResult = validateViaUniDic(candidate);
    if (unidicResult.found)
    {
      return unidicResult;
    }

    return ValidationResult{};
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
    case CandidateType::Ichidan:
      return lowered.find("ichidan") != std::string::npos;
    case CandidateType::Godan:
      return lowered.find("godan") != std::string::npos;
    case CandidateType::Irregular:
      return lowered.find("irregular") != std::string::npos || lowered.find("suru") != std::string::npos || lowered.find("kuru") != std::string::npos;
    case CandidateType::Generic:
    case CandidateType::Original:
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

    if (lower.find("ichidan") != std::string::npos)
    {
      return "Ichidan verb";
    }
    if (lower.find("godan") != std::string::npos)
    {
      return "Godan verb";
    }
    if (lower.find("irregular nu verb") != std::string::npos)
    {
      return "Godan verb";
    }
    if (lower.find("irregular") != std::string::npos || lower.find("suru verb") != std::string::npos || lower.find("kuru verb") != std::string::npos)
    {
      return "Irregular verb";
    }
    if (lower.find("vs-") != std::string::npos || lower == "vs" || lower == "vs-i" || lower == "vs-s" || lower == "vs-c")
    {
      return "Irregular verb";
    }
    if (lower.find("keiyodoshi") != std::string::npos || lower.find("na-adjective") != std::string::npos || lower.find("adjectival nouns") != std::string::npos || lower.find("quasi-adjective") != std::string::npos || lower.find("adj-na") != std::string::npos)
    {
      return "Na-adjective";
    }
    if (lower.find("keiyoushi") != std::string::npos || lower.find("i-adjective") != std::string::npos || lower.find("adj-i") != std::string::npos)
    {
      return "I-adjective";
    }
    if (lower.find("adverb") != std::string::npos)
    {
      return "Adverb";
    }
    if (lower == "adv" || lower == "adv-to")
    {
      return "Adverb";
    }
    if (lower.find("particle") != std::string::npos)
    {
      return "Particle";
    }
    if (lower == "prt" || lower == "pt")
    {
      return "Particle";
    }
    if (lower.find("noun") != std::string::npos || lower.find("counter") != std::string::npos)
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

    auto contains = [](const std::string &value, const char *needle)
    {
      return needle && value.find(needle) != std::string::npos;
    };

    if (contains(pos1, "動詞"))
    {
      if (contains(conjugationType, "一段") || contains(conjugationType, "二段"))
      {
        return "Ichidan verb";
      }

      if (contains(conjugationType, "サ変") || contains(conjugationType, "カ変") || contains(conjugationType, "ザ変") || contains(conjugationType, "不変化"))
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
      if (!entry.lemma.empty() && entry.lemma.find("する") != std::string::npos)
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
    for (unsigned char ch : value)
    {
      lowered.push_back(static_cast<char>(std::tolower(ch)));
    }
    return lowered;
  }

  int WordAnalyzer::Impl::baseScoreForType(CandidateType type) const
  {
    switch (type)
    {
    case CandidateType::Irregular:
      return 500;
    case CandidateType::Ichidan:
      return 400;
    case CandidateType::Godan:
      return 400;
    case CandidateType::Generic:
      return 250;
    case CandidateType::Original:
    default:
      return 150;
    }
  }

  int WordAnalyzer::Impl::scoreCandidate(const Candidate &candidate, const ValidationResult &validation, bool posCompatible) const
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

    const int lengthDiff = static_cast<int>(validation.dictionary_form.size()) - static_cast<int>(candidate.form.size());
    if (std::abs(lengthDiff) >= 2)
    {
      score -= 60;
    }

    score += validation.score;

    return score;
  }

  std::optional<ConjugationInfo> WordAnalyzer::Impl::detectConjugation(const std::string &input, const std::string &dictionaryForm, const std::string &pos) const
  {
    LOG_DEBUG("WordAnalyzer::detectConjugation - input='{}' dictForm='{}' pos='{}'", input, dictionaryForm, pos);
    const auto loweredPos = toLowerAscii(pos);
    auto inflector = createInflectorForPos(pos, dictionaryForm);

    if (!inflector && loweredPos.find("i-adjective") != std::string::npos)
    {
      LOG_DEBUG("WordAnalyzer::detectConjugation - no inflector, using i-adjective fallback for '{}'", dictionaryForm);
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
      Log::get().log(TraceSeverity::warning, "WordAnalyzer::detectConjugation - no inflector available for '{}' ({})", dictionaryForm, pos);
      return std::nullopt;
    }

    std::vector<FormCandidate> candidates;

    try
    {
      if (loweredPos.find("verb") != std::string::npos)
      {
        LOG_DEBUG("WordAnalyzer::detectConjugation - building verb conjugations for '{}'", dictionaryForm);
        candidates = buildVerbConjugations(*inflector, dictionaryForm);
      }
      else if (loweredPos.find("adjective") != std::string::npos)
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
    catch (const std::exception &ex)
    {
      Log::get().log(TraceSeverity::warning, "WordAnalyzer::detectConjugation - conjugation generation failed for '{}': {}", dictionaryForm, ex.what());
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

  BaseInflector::Ptr WordAnalyzer::Impl::createInflectorForPos(const std::string &pos, const std::string &dictionaryForm) const
  {
    LOG_DEBUG("WordAnalyzer::createInflectorForPos - creating inflector for '{}' ({})", dictionaryForm, pos);
    const auto lowered = toLowerAscii(pos);

    try
    {
      if (lowered.find("verb") != std::string::npos)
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
          Log::get().log(TraceSeverity::warning, "WordAnalyzer::createInflectorForPos - AnyInflector returned null for '{}'", dictionaryForm);
        }
        return inflector;
      }

      if (lowered.find("adjective") != std::string::npos)
      {
        auto inflector = std::make_unique<Grammar::AdjectiveInflector>();
        inflector->plainForm(dictionaryForm);
        LOG_DEBUG("WordAnalyzer::createInflectorForPos - adjective inflector created for '{}'", dictionaryForm);
        return inflector;
      }
    }
    catch (const std::exception &ex)
    {
      Log::get().log(TraceSeverity::warning, "WordAnalyzer::createInflectorForPos - failed for '{}' ({}): {}", dictionaryForm, pos, ex.what());
    }

    LOG_DEBUG("WordAnalyzer::createInflectorForPos - no inflector applicable for POS '{}'", pos);
    return nullptr;
  }

  std::vector<WordAnalyzer::Impl::FormCandidate> WordAnalyzer::Impl::buildVerbConjugations(BaseInflector &inflector, const std::string &dictionaryForm) const
  {
    std::vector<FormCandidate> forms;
    forms.reserve(8);

    auto append = [&forms](const std::string &label, const std::string &value, const std::string &tense, const std::string &polarity, const std::string &formality)
    {
      if (!value.empty())
      {
        forms.push_back(FormCandidate{label, value, tense, polarity, formality});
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

  std::vector<WordAnalyzer::Impl::FormCandidate> WordAnalyzer::Impl::buildAdjectiveConjugations(BaseInflector &inflector, const std::string &dictionaryForm) const
  {
    std::vector<FormCandidate> forms;
    forms.reserve(6);

    auto append = [&forms](const std::string &label, const std::string &value, const std::string &tense, const std::string &polarity, const std::string &formality)
    {
      if (!value.empty())
      {
        forms.push_back(FormCandidate{label, value, tense, polarity, formality});
      }
    };

    append("dictionary form", dictionaryForm, "present", "positive", "plain");
    append("plain past", inflector.restart().pastPlain().String(), "past", "positive", "plain");
    append("plain negative", inflector.restart().presentNegative().String(), "present", "negative", "plain");
    append("plain past negative", inflector.restart().pastNegative().String(), "past", "negative", "plain");

    return forms;
  }

  std::vector<WordAnalyzer::Impl::FormCandidate> WordAnalyzer::Impl::buildIAdjectiveFallback(const std::string &dictionaryForm) const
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

    auto append = [&forms](const std::string &label, const std::string &value, const std::string &tense, const std::string &polarity, const std::string &formality)
    {
      if (!value.empty())
      {
        forms.push_back(FormCandidate{label, value, tense, polarity, formality});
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
    for (char32_t ch : text)
    {
      if (KanaProc::isJKanji(ch) || KanaProc::isJHiragana(ch) || KanaProc::isJKatakana(ch))
      {
        return true;
      }
    }
    return false;
  }

  bool WordAnalyzer::Impl::isNonConjugatingPos(const std::string &pos) const
  {
    const auto lowered = toLowerAscii(pos);
    return lowered.find("noun") != std::string::npos ||
           lowered.find("particle") != std::string::npos ||
           lowered.find("adverb") != std::string::npos;
  }

  std::string WordAnalyzer::Impl::noteForNonConjugatingPos(const std::string &pos) const
  {
    const auto lowered = toLowerAscii(pos);
    if (lowered.find("noun") != std::string::npos)
    {
      return "Nouns do not conjugate";
    }
    if (lowered.find("particle") != std::string::npos)
    {
      return "Particles do not conjugate";
    }
    if (lowered.find("adverb") != std::string::npos)
    {
      return "Adverbs do not conjugate";
    }
    return std::string();
  }

  std::vector<ConjugationForm> WordAnalyzer::Impl::generateConjugationTable(const std::string &dictionaryForm, const std::string &pos) const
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

      if (loweredPos.find("verb") != std::string::npos)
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
            candidates.push_back(FormCandidate{label, value, "", "", ""});
          }
        };

        append("potential", inflector->restart().potential().String());
        append("passive", inflector->restart().passive().String());
        append("causative", inflector->restart().causative().String());
      }
      else if (loweredPos.find("adjective") != std::string::npos || loweredPos.find("i-adjective") != std::string::npos)
      {
        // Generate adjective conjugation table
        // Always use fallback for i-adjectives as it's more reliable
        if (loweredPos.find("i-adjective") != std::string::npos)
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
            candidates.push_back(FormCandidate{"adverbial", adverbial, "", "", ""});
          }
        }
      }

      // Convert FormCandidate to ConjugationForm
      const bool isAdjective = loweredPos.find("adjective") != std::string::npos;

      table.reserve(candidates.size());
      for (const auto &candidate : candidates)
      {
        table.emplace_back(relabelFormForDisplay(candidate.label, isAdjective), candidate.value);
      }

      LOG_DEBUG("WordAnalyzer::generateConjugationTable - generated {} forms for '{}'", table.size(), dictionaryForm);
    }
    catch (const std::exception &ex)
    {
      LOG_EXCEPTION("WordAnalyzer::generateConjugationTable", ex);
    }

    return table;
  }

  // ── Extracted helpers: analyze() ──────────────────────────────────────────────

  void WordAnalyzer::Impl::appendNote(WordAnalysisResult &result, const std::string &text) const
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

  void WordAnalyzer::Impl::applyConjugationDetection(const std::string &word, WordAnalysisResult &result) const
  {
    if (auto conjugationInfo = detectConjugation(word, result.dictionary_form, result.pos))
    {
      result.conjugation = *conjugationInfo;
    }
    else
    {
      result.conjugation.reset();
      if (!word.empty() && word != result.dictionary_form)
      {
        Log::get().log(TraceSeverity::warning, "WordAnalyzer::analyze - unrecognized conjugation for '{}' (base '{}')", word, result.dictionary_form);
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

  WordAnalyzer::Impl::ValidationResult WordAnalyzer::Impl::resolveJmdictEntry(const Candidate &candidate, const JmdictScoring &scoring) const
  {
    ValidationResult result;

    const uint32_t chosenId = scoring.bestId != 0 ? scoring.bestId : scoring.fallbackId;
    if (chosenId == 0)
    {
      return result;
    }

    const auto &chosenPos = !scoring.bestPos.empty() ? scoring.bestPos : scoring.fallbackPos;
    const auto &chosenKanjiForms = (chosenId == scoring.bestId && scoring.bestId != 0) ? scoring.bestKanjiForms : scoring.fallbackKanjiForms;
    const auto &chosenReadings = (chosenId == scoring.bestId && scoring.bestId != 0) ? scoring.bestReadings : scoring.fallbackReadings;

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

    const auto candidateMatchesKanji = std::find(chosenKanjiForms.begin(), chosenKanjiForms.end(), candidate.form) != chosenKanjiForms.end();
    const auto candidateMatchesReading = std::find(chosenReadings.begin(), chosenReadings.end(), candidate.form) != chosenReadings.end();
    if (candidateMatchesKanji || candidateMatchesReading)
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
    catch (const std::exception &ex)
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
    catch (const std::exception &ex)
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
