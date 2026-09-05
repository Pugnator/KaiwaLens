/**
 * @file kotoba_cloze.cc
 * @brief Cloze Review round generation (#368). See kotoba_cloze.hpp.
 */

#include "nihongo/kotoba_cloze.hpp"
#include "nihongo/word_similarity.hpp"

#include <algorithm>
#include <cctype>
#include <numeric>
#include <random>
#include <set>

namespace Kotoba::Cloze
{

namespace
{

constexpr const char kBlankMark[] = "〔？〕"; // 〔？〕

/// Split a JMdict-style gloss string into trimmed, lowercased phrases.
std::set<std::string> glossPhrases(const std::string &gloss)
{
    std::set<std::string> phrases;
    std::string current;
    const auto flush = [&]()
    {
        const auto begin = current.find_first_not_of(' ');
        if (begin != std::string::npos)
        {
            const auto end = current.find_last_not_of(' ');
            phrases.insert(current.substr(begin, end - begin + 1));
        }
        current.clear();
    };
    for (const char ch : gloss)
    {
        if (ch == ';' || ch == ',')
        {
            flush();
        }
        else
        {
            current.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
        }
    }
    flush();
    return phrases;
}

} // namespace

bool glossesOverlap(const std::string &a, const std::string &b)
{
    if (a.empty() || b.empty())
    {
        return false;
    }
    const auto pa = glossPhrases(a);
    for (const auto &phrase : glossPhrases(b))
    {
        if (pa.count(phrase) != 0)
        {
            return true;
        }
    }
    return false;
}

std::vector<Candidate> preferSimilar(const Candidate &target, std::vector<Candidate> candidates, float minScore)
{
    const auto features = [](const Candidate &c)
    { return Nihongo::WordFeatures{0, Nihongo::kanjiOf(c.surface), c.reading, Nihongo::WordKinds{}}; };
    const auto t = features(target);

    std::vector<std::pair<float, std::size_t>> alike;
    for (std::size_t i = 0; i < candidates.size(); ++i)
    {
        const float score = Nihongo::wordSimilarity(t, features(candidates[i]));
        if (score >= minScore)
        {
            alike.emplace_back(score, i);
        }
    }
    std::stable_sort(alike.begin(), alike.end(),
                     [](const std::pair<float, std::size_t> &a, const std::pair<float, std::size_t> &b)
                     { return a.first > b.first; });

    std::vector<Candidate> out;
    out.reserve(candidates.size());
    std::vector<bool> taken(candidates.size(), false);
    for (const auto &[score, i] : alike)
    {
        out.push_back(candidates[i]);
        taken[i] = true;
    }
    for (std::size_t i = 0; i < candidates.size(); ++i)
    {
        if (!taken[i])
        {
            out.push_back(candidates[i]);
        }
    }
    return out;
}

std::optional<Round> buildRound(const std::string &sentence, const std::string &translation, const Candidate &target,
                                const std::vector<std::string> &tokens, const std::vector<Candidate> &candidates,
                                uint32_t tatoebaId, uint32_t seed)
{
    if (sentence.empty() || translation.empty() || target.surface.empty())
    {
        return std::nullopt;
    }

    // The blank is a token, never a substring — and the byte offset comes
    // from the concatenation invariant, so verify it holds first.
    std::size_t offset = 0;
    int blankIndex = -1;
    {
        std::size_t total = 0;
        for (std::size_t i = 0; i < tokens.size(); ++i)
        {
            if (blankIndex < 0 && tokens[i] == target.surface)
            {
                offset = total;
                blankIndex = static_cast<int>(i);
            }
            total += tokens[i].size();
        }
        if (blankIndex < 0 || total != sentence.size() ||
            sentence.compare(offset, target.surface.size(), target.surface) != 0)
        {
            return std::nullopt;
        }
    }

    Round round;
    round.sentence = sentence;
    round.translation = translation;
    round.tatoebaId = tatoebaId;
    round.blanked = sentence.substr(0, offset) + kBlankMark + sentence.substr(offset + target.surface.size());
    round.blankTokenIndex = blankIndex;
    round.tokens.reserve(tokens.size());
    for (const auto &tok : tokens)
    {
        round.tokens.push_back(Token{tok, "", ""});
    }

    // Distractors, in the caller's order. FAIRNESS: nothing that appears in
    // the sentence (it would sit in plain sight beside its own blank — or
    // genuinely fit) and nothing sharing a gloss with the answer (a synonym
    // fills the same blank).
    std::vector<Candidate> picked;
    for (const auto &cand : candidates)
    {
        if (picked.size() == 3)
        {
            break;
        }
        if (cand.surface.empty() || cand.surface == target.surface)
        {
            continue;
        }
        if (std::any_of(picked.begin(), picked.end(), [&](const Candidate &p) { return p.surface == cand.surface; }))
        {
            continue;
        }
        if (sentence.find(cand.surface) != std::string::npos)
        {
            continue;
        }
        if (glossesOverlap(cand.meaning, target.meaning))
        {
            continue;
        }
        picked.push_back(cand);
    }
    if (picked.size() < 3)
    {
        return std::nullopt;
    }

    round.choices.push_back(target);
    round.choices.insert(round.choices.end(), picked.begin(), picked.end());
    std::mt19937 rng(seed);
    std::shuffle(round.choices.begin(), round.choices.end(), rng);
    for (std::size_t i = 0; i < round.choices.size(); ++i)
    {
        if (round.choices[i].surface == target.surface)
        {
            round.correctIndex = static_cast<int>(i);
            break;
        }
    }
    return round;
}

} // namespace Kotoba::Cloze
