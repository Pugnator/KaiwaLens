/**
 * @file kotoba_cloze.cc
 * @brief Cloze Review round generation (#368). See kotoba_cloze.hpp.
 */

#include "nihongo/kotoba_cloze.hpp"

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

std::optional<Round> buildRound(const std::string &sentence, const std::string &translation,
                                const Candidate &target, const std::vector<std::string> &tokens,
                                const std::vector<Candidate> &candidates, uint32_t tatoebaId, uint32_t seed)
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
        if (std::any_of(picked.begin(), picked.end(),
                        [&](const Candidate &p) { return p.surface == cand.surface; }))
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
