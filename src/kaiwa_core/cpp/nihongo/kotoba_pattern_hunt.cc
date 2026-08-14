/**
 * @file kotoba_pattern_hunt.cc
 * @brief Pattern Hunt round generator (#353 phase 2).
 */

#include "nihongo/kotoba_pattern_hunt.hpp"
#include "nihongo/unicode_convert.hpp"

#include <algorithm>
#include <random>
#include <set>

namespace Kotoba::PatternHunt
{
namespace
{

/// The template marks a printed pattern uses around its literal text.
bool isTemplateMark(char32_t cp)
{
    switch (cp)
    {
    case U'～': // the attachment slot
    case U'…': // the continuing clause
    case U'、':
    case U'。':
    case U'／': // alternative separator
    case U'（':
    case U'）':
    case U'(':
    case U')':
    case U'＋':
    case U' ':
    case U'　':
        return true;
    default:
        return false;
    }
}

std::size_t codepointCount(const std::string &utf8)
{
    return UnicodeConvert::detail::utf8ToUtf32(utf8).size();
}

} // namespace

std::string needleFor(const std::string &pattern)
{
    const auto cps = UnicodeConvert::detail::utf8ToUtf32(pattern);

    // A pattern without ～ is a chapter title (可能表現, 復習), not a
    // template — it has no literal presence in any sentence.
    if (std::find(cps.begin(), cps.end(), U'～') == cps.end())
    {
        return std::string();
    }

    std::u32string longest;
    std::u32string current;
    for (const char32_t cp : cps)
    {
        if (isTemplateMark(cp))
        {
            if (current.size() > longest.size())
            {
                longest = current;
            }
            current.clear();
        }
        else
        {
            current += cp;
        }
    }
    if (current.size() > longest.size())
    {
        longest = current;
    }

    if (longest.size() < 2)
    {
        return std::string(); // blanking a lone ば teaches nothing
    }
    return UnicodeConvert::toUTF8(longest);
}

std::optional<Round> buildRound(const std::string &sentence, const std::string &translation,
                                const PatternEntry &entry, const std::vector<PatternEntry> &pool,
                                uint32_t tatoebaId, uint32_t seed)
{
    if (entry.needle.empty() || sentence.empty())
    {
        return std::nullopt;
    }
    const auto needlePos = sentence.find(entry.needle);
    if (needlePos == std::string::npos)
    {
        return std::nullopt;
    }

    Round round;
    round.sentence = sentence;
    round.translation = translation;
    round.patternName = entry.pattern;
    round.lesson = entry.lesson;
    round.page = entry.page;
    round.tatoebaId = tatoebaId;
    round.blanked = sentence.substr(0, needlePos) + "〔？〕" + sentence.substr(needlePos + entry.needle.size());

    // Distractors: same lesson first — the book groups the patterns a
    // learner actually confuses — then the rest of the book. Fairness: a
    // needle already in the sentence can defensibly fill its own blank's
    // neighbourhood, so it is out; duplicate needles count once.
    std::mt19937 rng(seed);
    std::set<std::string> usedNeedles{entry.needle};
    std::vector<const PatternEntry *> sameLesson;
    std::vector<const PatternEntry *> others;
    for (const auto &p : pool)
    {
        if (p.needle.empty() || usedNeedles.count(p.needle) != 0 || p.pattern == entry.pattern)
        {
            continue;
        }
        if (sentence.find(p.needle) != std::string::npos)
        {
            continue; // fairness: it is literally in the sentence
        }
        if (usedNeedles.insert(p.needle).second)
        {
            (p.lesson == entry.lesson ? sameLesson : others).push_back(&p);
        }
    }
    std::shuffle(sameLesson.begin(), sameLesson.end(), rng);
    std::shuffle(others.begin(), others.end(), rng);

    std::vector<const PatternEntry *> distractors;
    for (const auto *p : sameLesson)
    {
        if (distractors.size() == 3)
        {
            break;
        }
        distractors.push_back(p);
    }
    for (const auto *p : others)
    {
        if (distractors.size() == 3)
        {
            break;
        }
        distractors.push_back(p);
    }
    if (distractors.size() < 3)
    {
        return std::nullopt;
    }

    round.choices.push_back(entry.pattern);
    for (const auto *p : distractors)
    {
        round.choices.push_back(p->pattern);
    }
    std::shuffle(round.choices.begin(), round.choices.end(), rng);
    for (std::size_t i = 0; i < round.choices.size(); ++i)
    {
        if (round.choices[i] == entry.pattern)
        {
            round.correctIndex = static_cast<int>(i);
        }
    }
    return round;
}

} // namespace Kotoba::PatternHunt
