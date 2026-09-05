/**
 * @file kotoba_antonym.cc
 * @brief Reference-cell parser and the Antonym round (spec 021).
 */
#include "nihongo/kotoba_antonym.hpp"

#include <algorithm>
#include <cctype>
#include <random>
#include <unordered_set>

namespace Kotoba::Antonym
{
namespace
{
// "・" (U+30FB, katakana middle dot) as UTF-8 — the separator JMdict uses
// between a referenced word and its sense index.
constexpr const char kSenseDot[] = "\xE3\x83\xBB";

std::string trim(const std::string &s)
{
    std::size_t b = 0;
    std::size_t e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\r' || s[b] == '\t'))
    {
        ++b;
    }
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\r' || s[e - 1] == '\t'))
    {
        --e;
    }
    return s.substr(b, e - b);
}

bool allDigits(const std::string &s)
{
    return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

std::string lower(std::string s)
{
    for (auto &c : s)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

const std::string &glossFor(const Word &w, const std::optional<int> &sense)
{
    static const std::string kEmpty;
    if (w.glosses.empty())
    {
        return kEmpty;
    }
    if (sense && *sense >= 1 && static_cast<std::size_t>(*sense) <= w.glosses.size())
    {
        return w.glosses[static_cast<std::size_t>(*sense - 1)];
    }
    return w.glosses.front();
}

Nihongo::WordFeatures featuresOf(const Word &w)
{
    return Nihongo::WordFeatures{w.entryId, Nihongo::kanjiOf(w.surface), w.reading, w.kinds};
}
} // namespace

std::vector<Ref> parseReferenceCell(const std::string &cell)
{
    std::vector<Ref> out;
    std::size_t start = 0;
    while (start <= cell.size())
    {
        const std::size_t nl = cell.find('\n', start);
        const std::string token = trim(cell.substr(start, nl == std::string::npos ? std::string::npos : nl - start));
        if (!token.empty())
        {
            Ref ref;
            // The LAST middle dot decides: the word itself may contain one
            // (rare, but katakana compounds do), the sense index never does.
            const std::size_t dot = token.rfind(kSenseDot);
            if (dot != std::string::npos)
            {
                const std::string tail = token.substr(dot + sizeof(kSenseDot) - 1);
                if (allDigits(tail))
                {
                    ref.word = token.substr(0, dot);
                    ref.sense = std::stoi(tail);
                }
                else
                {
                    ref.word = token;
                }
            }
            else
            {
                ref.word = token;
            }
            out.push_back(std::move(ref));
        }
        if (nl == std::string::npos)
        {
            break;
        }
        start = nl + 1;
    }
    return out;
}

std::optional<Round> generateRound(const std::vector<Pair> &pool, const std::vector<Word> &candidates, uint32_t seed,
                                   float minScore, float maxScore, const ExclusionFn &exclusion)
{
    if (pool.empty())
    {
        return std::nullopt;
    }
    std::mt19937 rng(seed);

    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const Pair &pair = pool[rng() % pool.size()];
        const Word &prompt = pair.word;
        const Word &answer = pair.antonym;
        if (answer.entryId == 0 || prompt.entryId == 0)
        {
            continue;
        }

        std::unordered_set<uint32_t> banned{prompt.entryId, answer.entryId};
        if (exclusion)
        {
            for (auto id : exclusion(prompt.entryId))
            {
                banned.insert(id);
            }
            for (auto id : exclusion(answer.entryId))
            {
                banned.insert(id);
            }
        }
        // A candidate that carries the answer's shown gloss would itself be
        // right; that is the fairness rule, applied even if the exclusion
        // function forgot it.
        const std::string shownGloss = lower(glossFor(answer, pair.antonymSense));

        std::vector<Nihongo::WordFeatures> fair;
        std::vector<const Word *> byId;
        for (const auto &c : candidates)
        {
            if (banned.contains(c.entryId) || !(c.kinds & answer.kinds).any())
            {
                continue;
            }
            if (!shownGloss.empty() && std::any_of(c.glosses.begin(), c.glosses.end(),
                                                   [&](const std::string &g) { return lower(g) == shownGloss; }))
            {
                continue;
            }
            fair.push_back(featuresOf(c));
            byId.push_back(&c);
        }

        const auto ranked = Nihongo::mostSimilarWords(featuresOf(answer), fair, fair.size(), minScore);
        std::vector<const Word *> picked;
        for (const auto &sw : ranked)
        {
            if (sw.score > maxScore)
            {
                continue;
            }
            auto it = std::find_if(byId.begin(), byId.end(), [&](const Word *w) { return w->entryId == sw.entryId; });
            if (it != byId.end())
            {
                picked.push_back(*it);
            }
            if (picked.size() == 3)
            {
                break;
            }
        }
        if (picked.empty())
        {
            continue; // not a quiz with one option; try another pair
        }

        Round round;
        round.seed = seed;
        round.prompt = prompt.surface;
        round.promptReading = prompt.reading;
        round.promptEntryId = prompt.entryId;
        round.promptGloss = glossFor(prompt, pair.sense);
        round.gloss = glossFor(answer, pair.antonymSense);
        round.choices.push_back(Choice{answer.entryId, answer.surface, answer.reading, round.gloss});
        for (const Word *w : picked)
        {
            round.choices.push_back(Choice{w->entryId, w->surface, w->reading, glossFor(*w, std::nullopt)});
        }
        std::shuffle(round.choices.begin(), round.choices.end(), rng);
        for (std::size_t i = 0; i < round.choices.size(); ++i)
        {
            if (round.choices[i].entryId == answer.entryId)
            {
                round.correctIndex = static_cast<int>(i);
            }
        }
        return round;
    }
    return std::nullopt;
}
} // namespace Kotoba::Antonym
