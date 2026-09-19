/// @file learn_run.cc
/// @brief Dealing a day's new words, and judging a guess at one.

#include "nihongo/learn_run.hpp"

#include "dict_search.hpp"
#include "nihongo/kotoba_jukugo.hpp"
#include "nihongo/unicode_convert.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <sstream>

namespace Kotoba::Learn
{

namespace
{

constexpr int kGlossLimit = 4;
constexpr int kMeaningLimit = 3;
constexpr int kKnownInLimit = 3;
constexpr std::size_t kSentenceCandidates = 6;
/// A kanji may anchor at most this many words of one batch. Without the cap
/// the greedy step hands out 日本, 日曜日, 毎日, 今日, 日記 … and the day is
/// one kanji wearing thirty hats.
constexpr int kPerKanjiCap = 3;
/// Every Nth slot ignores overlap, so kana-only words and kanji nobody
/// holds yet are dealt at all.
constexpr int kFreeSlotEvery = 4;

bool isKanji(char32_t cp)
{
    return cp >= 0x4E00 && cp <= 0x9FFF;
}

std::vector<std::string> kanjiOf(const std::string &word)
{
    std::vector<std::string> out;
    for (const char32_t cp : UnicodeConvert::detail::utf8ToUtf32(word))
    {
        if (isKanji(cp))
        {
            const std::string k = UnicodeConvert::toUTF8(std::u32string(1, cp));
            if (std::find(out.begin(), out.end(), k) == out.end())
            {
                out.push_back(k);
            }
        }
    }
    return out;
}

/// The JLPT lists carry a few rows that are two words, or a word plus its
/// する, joined by punctuation: 見る  観る, お・金持ち, チェック・する. Not
/// dictionary forms; not dealt.
bool isMalformed(const std::string &word)
{
    if (word.empty() || word.find(' ') != std::string::npos)
    {
        return true;
    }
    for (const char32_t cp : UnicodeConvert::detail::utf8ToUtf32(word))
    {
        if (cp == U'・' || cp == U'、' || cp == U'～' || cp == U'〜' || cp == U'/' || cp < 0x80)
        {
            return true;
        }
    }
    return false;
}

/// Resolve a JLPT spelling to a JMdict entry, preferring the entry that is
/// common under this exact spelling. False when JMdict has no such word.
bool resolve(Search::DictSearch &search, Card &card)
{
    std::vector<uint32_t> ids = search.jmdict->id_by_kanji(card.word);
    if (ids.empty())
    {
        ids = search.jmdict->id_by_reading(card.word);
    }
    if (ids.empty())
    {
        return false;
    }
    uint32_t best = ids.front();
    uint32_t bestScore = 0;
    for (const uint32_t id : ids)
    {
        const uint32_t s = search.jmdict->priority_score_by_id(id, card.word);
        if (s > bestScore)
        {
            bestScore = s;
            best = id;
        }
    }
    const auto readings = search.jmdict->reading_by_id(best);
    card.reading = readings.empty() ? card.word : readings.front();
    const auto gloss = search.jmdict->gloss_by_id(best);
    card.gloss.assign(gloss.begin(), gloss.begin() + std::min<std::size_t>(gloss.size(), kGlossLimit));
    return !card.gloss.empty();
}

/// The shortest example that has an English side; failing that, the
/// shortest at all. Short because the learner is meeting the word, not
/// reading a paragraph around it.
void attachSentence(Search::DictSearch &search, Card &card)
{
    if (!search.example)
    {
        return;
    }
    const auto ids = search.example->examples_for_plain_form(card.word, kSentenceCandidates);
    std::string bestAny;
    std::string bestTranslated;
    std::string bestEn;
    for (const uint32_t id : ids)
    {
        const std::string jp = search.example->tatoeba_example(id);
        if (jp.empty())
        {
            continue;
        }
        if (bestAny.empty() || jp.size() < bestAny.size())
        {
            bestAny = jp;
        }
        const auto en = search.example->tatoeba_translation_eng(id);
        if (!en.empty() && (bestTranslated.empty() || jp.size() < bestTranslated.size()))
        {
            bestTranslated = jp;
            bestEn = en.front();
        }
    }
    if (!bestTranslated.empty())
    {
        card.sentence = bestTranslated;
        card.sentenceEn = bestEn;
    }
    else
    {
        card.sentence = bestAny;
    }
}

void attachParts(Search::DictSearch &search, Card &card, const std::map<std::string, std::vector<std::string>> &heldIn)
{
    card.parts.clear();
    for (const std::string &k : kanjiOf(card.word))
    {
        Part p;
        p.kanji = k;
        if (search.kanjidict)
        {
            const uint32_t id = search.kanjidict->id_by_literal(k);
            if (id)
            {
                const auto m = search.kanjidict->meaning_by_id(id);
                p.meanings.assign(m.begin(), m.begin() + std::min<std::size_t>(m.size(), kMeaningLimit));
            }
        }
        if (const auto it = heldIn.find(k); it != heldIn.end())
        {
            const auto &ws = it->second;
            p.knownIn.assign(ws.begin(), ws.begin() + std::min<std::size_t>(ws.size(), kKnownInLimit));
        }
        card.parts.push_back(std::move(p));
    }
}

void hold(std::map<std::string, std::vector<std::string>> &heldIn, const std::string &word)
{
    for (const std::string &k : kanjiOf(word))
    {
        auto &ws = heldIn[k];
        if (std::find(ws.begin(), ws.end(), word) == ws.end())
        {
            ws.push_back(word);
        }
    }
}

std::string lower(std::string s)
{
    for (char &c : s)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::vector<std::string> contentWords(const std::string &text)
{
    // Short on purpose. The transparency measurement in the research phase
    // once stop-listed "above" and dropped two-letter words, and scored 上
    // (above, up) as meaningless. Function words only.
    static const std::set<std::string> kStop = {"a",  "an", "the", "to", "of", "in", "on", "at", "and",
                                                "or", "is", "be",  "as", "by", "for"};
    std::vector<std::string> out;
    std::string cur;
    const auto flush = [&]
    {
        if (!cur.empty() && !kStop.count(cur))
        {
            out.push_back(cur);
        }
        cur.clear();
    };
    for (const char c : lower(text))
    {
        if (std::isalpha(static_cast<unsigned char>(c)))
        {
            cur.push_back(c);
        }
        else
        {
            flush();
        }
    }
    flush();
    return out;
}

bool related(const std::string &a, const std::string &b)
{
    if (a == b)
    {
        return true;
    }
    if (a.size() >= 4 && b.find(a) != std::string::npos)
    {
        return true;
    }
    return b.size() >= 4 && a.find(b) != std::string::npos;
}

std::string joinMeanings(const std::vector<std::string> &m)
{
    std::string s;
    for (const auto &x : m)
    {
        if (!s.empty())
        {
            s += ", ";
        }
        s += x;
    }
    return s;
}

} // namespace

int Card::knownParts() const
{
    return static_cast<int>(std::count_if(parts.begin(), parts.end(), [](const Part &p) { return p.known(); }));
}

bool dealBatch(Search::DictSearch &search, const std::vector<int> &levels, const std::set<std::string> &met,
               int count, uint32_t seed, std::vector<Card> &out, std::string &err)
{
    out.clear();
    if (!search.jmdict || !search.jlpt)
    {
        err = "no JMdict or JLPT data";
        return false;
    }

    // The pool: level by level, shuffled inside a level so the same word is
    // not first every day for every learner, minus what was met.
    struct Candidate
    {
        std::string word;
        int level;
        std::vector<std::string> kanji;
    };
    std::vector<Candidate> pool;
    uint32_t rng = seed ? seed : 1;
    for (const int level : levels)
    {
        std::vector<std::string> words;
        for (const uint32_t id : search.jlpt->get_words(static_cast<uint32_t>(level)))
        {
            const std::string w = search.jlpt->get_word_by_id(id);
            if (!isMalformed(w) && !met.count(w))
            {
                words.push_back(w);
            }
        }
        for (std::size_t i = words.size(); i > 1; --i)
        {
            const std::size_t j = Jukugo::nextRand32(rng) % i;
            std::swap(words[i - 1], words[j]);
        }
        for (auto &w : words)
        {
            pool.push_back({w, level, kanjiOf(w)});
        }
    }
    if (pool.empty())
    {
        err = "nothing left to learn at those levels";
        return false;
    }

    std::map<std::string, std::vector<std::string>> heldIn;
    for (const std::string &w : met)
    {
        hold(heldIn, w);
    }
    std::map<std::string, int> usedInBatch;
    std::vector<bool> taken(pool.size(), false);

    while (static_cast<int>(out.size()) < count)
    {
        const bool freeSlot = (out.size() % kFreeSlotEvery) == kFreeSlotEvery - 1;
        std::size_t pick = pool.size();
        int bestScore = 0;
        for (std::size_t i = 0; i < pool.size(); ++i)
        {
            if (taken[i])
            {
                continue;
            }
            const auto &c = pool[i];
            const bool capped = std::any_of(c.kanji.begin(), c.kanji.end(), [&](const std::string &k)
                                            { return usedInBatch[k] >= kPerKanjiCap; });
            if (capped)
            {
                continue;
            }
            if (freeSlot)
            {
                pick = i;
                break;
            }
            const int score = static_cast<int>(
                std::count_if(c.kanji.begin(), c.kanji.end(), [&](const std::string &k) { return heldIn.count(k); }));
            if (pick == pool.size() || score > bestScore)
            {
                pick = i;
                bestScore = score;
            }
        }
        if (pick == pool.size())
        {
            break; // every remaining word is capped out; the batch is short
        }
        taken[pick] = true;
        Card card;
        card.word = pool[pick].word;
        card.level = pool[pick].level;
        if (!resolve(search, card))
        {
            continue; // in the JLPT list, not in JMdict: nothing to teach
        }
        attachSentence(search, card);
        attachParts(search, card, heldIn);
        for (const auto &k : pool[pick].kanji)
        {
            ++usedInBatch[k];
        }
        hold(heldIn, card.word);
        out.push_back(std::move(card));
    }

    if (out.empty())
    {
        err = "no dealable words at those levels";
        return false;
    }
    return true;
}

bool guessMatches(const std::string &guess, const std::vector<std::string> &gloss)
{
    const auto gw = contentWords(guess);
    if (gw.empty())
    {
        return false;
    }
    const std::string whole = lower(guess);
    for (const std::string &g : gloss)
    {
        if (lower(g) == whole)
        {
            return true;
        }
        for (const std::string &w : contentWords(g))
        {
            for (const std::string &x : gw)
            {
                if (related(x, w))
                {
                    return true;
                }
            }
        }
    }
    return false;
}

std::string renderEncounter(const Card &card)
{
    std::ostringstream os;
    os << "[N" << card.level << "]  ";
    if (card.sentence.empty())
    {
        os << card.word << "   (no example sentence for this one)\n";
    }
    else
    {
        os << card.sentence << "\n";
        os << "      word: " << card.word << "\n";
    }
    for (const Part &p : card.parts)
    {
        os << "      " << p.kanji << "  ";
        if (p.known())
        {
            os << "you hold it from " << joinMeanings(p.knownIn);
        }
        else
        {
            os << "new";
        }
        os << "\n";
    }
    return os.str();
}

std::string renderReveal(const Card &card)
{
    std::ostringstream os;
    os << "      " << card.word << "  " << card.reading << "  = " << joinMeanings(card.gloss) << "\n";
    if (!card.sentenceEn.empty())
    {
        os << "      \"" << card.sentenceEn << "\"\n";
    }
    for (const Part &p : card.parts)
    {
        if (!p.known() && !p.meanings.empty())
        {
            os << "      " << p.kanji << " was new: " << joinMeanings(p.meanings) << "\n";
        }
    }
    return os.str();
}

bool loadMet(const std::string &path, std::set<std::string> &met)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
    {
        return false;
    }
    std::string line;
    bool first = true;
    while (std::getline(in, line))
    {
        if (first && line.rfind("\xEF\xBB\xBF", 0) == 0)
        {
            line.erase(0, 3);
        }
        first = false;
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
        {
            line.pop_back();
        }
        if (!line.empty())
        {
            met.insert(line);
        }
    }
    return true;
}

bool saveMet(const std::string &path, const std::set<std::string> &met)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        return false;
    }
    for (const std::string &w : met)
    {
        out << w << '\n';
    }
    return static_cast<bool>(out);
}

std::vector<DayStats> simulateDays(Search::DictSearch &search, const std::vector<int> &levels, int perDay, int days,
                                   uint32_t seed, std::string &err)
{
    std::vector<DayStats> stats;
    std::set<std::string> met;
    for (int day = 1; day <= days; ++day)
    {
        std::vector<Card> batch;
        if (!dealBatch(search, levels, met, perDay, seed + static_cast<uint32_t>(day), batch, err))
        {
            break;
        }
        DayStats d;
        d.day = day;
        d.cards = static_cast<int>(batch.size());
        for (const Card &c : batch)
        {
            if (c.parts.empty())
            {
                ++d.kanaOnly;
            }
            else if (c.knownParts() > 0)
            {
                ++d.withKnownPart;
            }
            if (!c.sentence.empty())
            {
                ++d.withSentence;
            }
            met.insert(c.word);
        }
        stats.push_back(d);
    }
    return stats;
}

} // namespace Kotoba::Learn
