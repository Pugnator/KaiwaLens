/// @file learn_run.cc
/// @brief Dealing a day's new words in clusters, and judging a guess at one.

#include "nihongo/learn_run.hpp"

#include "dict_search.hpp"
#include "nihongo/kotoba_curriculum.hpp"
#include "nihongo/kotoba_jukugo.hpp"
#include "nihongo/unicode_convert.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>
#include <unordered_map>

namespace Kotoba::Learn
{

namespace
{

constexpr int kGlossLimit = 3;
constexpr int kMeaningLimit = 3;
/// Words per cluster. Johnson ch. 7: working memory holds four plus or minus
/// one. A cluster is one chunk, so it must fit in one.
constexpr int kClusterSize = 4;
constexpr int kClusterMin = 2;
/// The loose deal is sized to the pool: if a quarter of what is left to
/// learn is written in kana, a quarter of the day is dealt loose. A fixed
/// share starved them - fifteen kana words in twelve simulated days against
/// five hundred waiting.
constexpr int kLooseMin = 1;
/// Once a kanji is held in this many words the example list stops (Norman:
/// knowledge in the world is a reminder, and reminders are outgrown).
constexpr int kFadeAfter = 4;
constexpr int kHeldInShown = 2;
constexpr std::size_t kSentenceCandidates = 8;
/// Anchors outside the textbooks rank after every anchor inside them.
constexpr int kNotInBooks = 100000;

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
        if (cp == U'・' || cp == U'、' || cp == U'～' || cp == U'〜' || cp == U'/' || cp < 0x80) //-V560
        {
            return true;
        }
    }
    return false;
}

/// "(electric) light" -> "light"; "4th day of the month" untouched. JMdict
/// parentheticals are for lexicographers; at the reveal they are noise
/// (Norman: too much feedback is worse than too little).
std::string dropParenthetical(const std::string &gloss)
{
    std::string out;
    int depth = 0;
    for (const char c : gloss)
    {
        if (c == '(')
        {
            ++depth;
        }
        else if (c == ')')
        {
            depth = std::max(0, depth - 1);
        }
        else if (depth == 0)
        {
            out.push_back(c);
        }
    }
    // collapse the doubled spaces the removal leaves
    std::string tidy;
    for (const char c : out)
    {
        if (c == ' ' && (tidy.empty() || tidy.back() == ' '))
        {
            continue;
        }
        tidy.push_back(c);
    }
    while (!tidy.empty() && tidy.back() == ' ')
    {
        tidy.pop_back();
    }
    return tidy;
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
    // Tatoeba indexes a word under its dictionary spelling. A JLPT row
    // written in kana - ちょっと, あびる - is filed as 一寸, 浴びる; without
    // the entry's kanji forms 92 of the 168 kana-only N5 words looked
    // sentence-less while holding a dozen each.
    card.forms.clear();
    card.forms.push_back(card.word);
    for (const std::string &k : search.jmdict->kanji_by_id(best))
    {
        if (std::find(card.forms.begin(), card.forms.end(), k) == card.forms.end())
        {
            card.forms.push_back(k);
        }
    }
    // Every sense is kept: a guess is judged against all of them. Only the
    // reveal is capped - "bathe" for 浴びる is right even though JMdict
    // lists it fifth.
    card.gloss.clear();
    for (const std::string &g : search.jmdict->gloss_by_id(best))
    {
        const std::string tidy = dropParenthetical(g);
        if (!tidy.empty())
        {
            card.gloss.push_back(tidy);
        }
    }
    return !card.gloss.empty();
}

/// The shortest example that has an English side and is not @p avoid;
/// failing that, the shortest at all. Short because the learner is meeting
/// the word, not reading a paragraph around it.
bool pickSentence(Search::DictSearch &search, Card &card, const std::string &avoid)
{
    if (!search.example)
    {
        return false;
    }
    std::vector<uint32_t> ids;
    for (const std::string &form : card.forms.empty() ? std::vector<std::string>{card.word} : card.forms)
    {
        for (const uint32_t id : search.example->examples_for_plain_form(form, kSentenceCandidates))
        {
            ids.push_back(id);
        }
        if (ids.size() >= kSentenceCandidates)
        {
            break;
        }
    }
    std::string bestAny;
    std::string bestTranslated;
    std::string bestEn;
    for (const uint32_t id : ids)
    {
        const std::string jp = search.example->tatoeba_example(id);
        if (jp.empty() || jp == avoid)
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
        return true;
    }
    if (!bestAny.empty())
    {
        card.sentence = bestAny;
        card.sentenceEn.clear();
        return true;
    }
    return false;
}

std::vector<std::string> kanjiMeanings(Search::DictSearch &search, const std::string &k)
{
    std::vector<std::string> out;
    if (!search.kanjidict)
    {
        return out;
    }
    const uint32_t id = search.kanjidict->id_by_literal(k);
    if (!id)
    {
        return out;
    }
    for (const std::string &m : search.kanjidict->meaning_by_id(id))
    {
        // KANJIDIC's "one radical (no.1)" is a note for lexicographers.
        if (m.find("radical") != std::string::npos)
        {
            continue;
        }
        const std::string tidy = dropParenthetical(m);
        if (!tidy.empty())
        {
            out.push_back(tidy);
        }
        if (static_cast<int>(out.size()) >= kMeaningLimit)
        {
            break;
        }
    }
    return out;
}

void attachParts(Search::DictSearch &search, Card &card)
{
    card.parts.clear();
    for (const std::string &k : kanjiOf(card.word))
    {
        Part p;
        p.kanji = k;
        p.meanings = kanjiMeanings(search, k);
        card.parts.push_back(std::move(p));
    }
}

/// Where the learner's textbooks put a kanji: N5 seq, then N4 after all of
/// N5, then everything else. Lesson and level come along for the offer line.
struct BookPlace
{
    int rank = kNotInBooks;
    int lesson = 0;
    std::string level;
};

const std::unordered_map<std::string, BookPlace> &bookPlaces()
{
    static const std::unordered_map<std::string, BookPlace> places = []
    {
        std::unordered_map<std::string, BookPlace> m;
        const auto &n5 = Curriculum::kanjiN5();
        for (const auto &e : n5.items)
        {
            m[e.literal] = {e.seq, e.lesson, "N5"};
        }
        const int after = static_cast<int>(n5.items.size());
        for (const auto &e : Curriculum::kanjiN4().items)
        {
            if (!m.count(e.literal))
            {
                m[e.literal] = {after + e.seq, e.lesson, "N4"};
            }
        }
        return m;
    }();
    return places;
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
    static const std::set<std::string> kStop = {"a",   "an", "the", "to", "of", "in", "on", "at",
                                                "and", "or", "is",  "be", "as", "by", "for"};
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

std::string join(const std::vector<std::string> &m, const char *sep = ", ")
{
    std::string s;
    for (const auto &x : m)
    {
        if (!s.empty())
        {
            s += sep;
        }
        s += x;
    }
    return s;
}

} // namespace

bool dealDay(Search::DictSearch &search, const std::vector<int> &levels, const std::set<std::string> &met, int count,
             uint32_t seed, Day &out, std::string &err)
{
    out = Day{};
    if (!search.jmdict || !search.jlpt)
    {
        err = "no JMdict or JLPT data";
        return false;
    }
    if (count <= 0)
    {
        err = "count must be positive";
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

    // kanji -> pool indices, and what the learner holds (met plus the day
    // so far), for preferring words whose OTHER kanji are already held.
    std::map<std::string, std::vector<std::size_t>> byKanji;
    for (std::size_t i = 0; i < pool.size(); ++i)
    {
        for (const auto &k : pool[i].kanji)
        {
            byKanji[k].push_back(i);
        }
    }
    std::set<std::string> held;
    for (const std::string &w : met)
    {
        for (const auto &k : kanjiOf(w))
        {
            held.insert(k);
        }
    }

    // Anchors: every kanji that could make a cluster, in textbook order,
    // then by how many words it would unlock.
    struct AnchorRank
    {
        std::string kanji;
        int book;
        int unlocks;
    };
    std::vector<AnchorRank> anchors;
    const auto &places = bookPlaces();
    for (const auto &[k, idx] : byKanji)
    {
        if (static_cast<int>(idx.size()) < kClusterMin)
        {
            continue;
        }
        const auto it = places.find(k);
        anchors.push_back({k, it == places.end() ? kNotInBooks : it->second.rank, static_cast<int>(idx.size())});
    }
    std::sort(anchors.begin(), anchors.end(),
              [](const AnchorRank &a, const AnchorRank &b)
              {
                  if (a.book != b.book)
                  {
                      return a.book < b.book;
                  }
                  if (a.unlocks != b.unlocks)
                  {
                      return a.unlocks > b.unlocks;
                  }
                  return a.kanji < b.kanji;
              });

    const int kanaOnly =
        static_cast<int>(std::count_if(pool.begin(), pool.end(), [](const Candidate &c) { return c.kanji.empty(); }));
    const int looseWanted = std::max(kLooseMin, static_cast<int>(std::lround(static_cast<double>(count) * kanaOnly /
                                                                             static_cast<double>(pool.size()))));
    const int clusteredWanted = std::max(0, count - looseWanted);
    std::vector<bool> taken(pool.size(), false);
    int clustered = 0;

    for (const AnchorRank &a : anchors)
    {
        if (clustered >= clusteredWanted)
        {
            break;
        }
        // Candidates for this anchor, best-connected first: a word whose
        // other kanji are held arrives with more of itself already known.
        std::vector<std::size_t> cands;
        for (const std::size_t i : byKanji[a.kanji])
        {
            if (!taken[i])
            {
                cands.push_back(i);
            }
        }
        if (static_cast<int>(cands.size()) < kClusterMin)
        {
            continue;
        }
        const auto connection = [&](std::size_t i)
        {
            int n = 0;
            for (const auto &k : pool[i].kanji)
            {
                if (k != a.kanji && held.count(k))
                {
                    ++n;
                }
            }
            return n;
        };
        std::stable_sort(cands.begin(), cands.end(),
                         [&](std::size_t x, std::size_t y) { return connection(x) > connection(y); });

        Cluster cluster;
        cluster.anchor = a.kanji;
        cluster.anchorMeanings = kanjiMeanings(search, a.kanji);
        if (const auto it = places.find(a.kanji); it != places.end())
        {
            cluster.lesson = it->second.lesson;
            cluster.textbook = it->second.level;
        }
        const int room = std::min(kClusterSize, clusteredWanted - clustered);
        std::vector<std::size_t> used;
        for (const std::size_t i : cands)
        {
            if (static_cast<int>(cluster.cards.size()) >= room)
            {
                break;
            }
            Card card;
            card.word = pool[i].word;
            card.level = pool[i].level;
            if (!resolve(search, card))
            {
                taken[i] = true; // in the JLPT list, not in JMdict: never dealable
                continue;
            }
            pickSentence(search, card, "");
            attachParts(search, card);
            cluster.cards.push_back(std::move(card));
            used.push_back(i);
        }
        if (static_cast<int>(cluster.cards.size()) < kClusterMin)
        {
            continue; // leave the words for another anchor or the loose deal
        }
        for (const std::size_t i : used)
        {
            taken[i] = true;
            for (const auto &k : pool[i].kanji)
            {
                held.insert(k);
            }
        }
        clustered += static_cast<int>(cluster.cards.size());
        out.clusters.push_back(std::move(cluster));
    }

    // The loose deal: whatever the day still needs. Kana-only words first -
    // no cluster will ever take them - then whatever else is left, in pool
    // order.
    const int remaining = count - out.size();
    std::vector<std::size_t> looseOrder;
    for (std::size_t i = 0; i < pool.size(); ++i)
    {
        if (!taken[i] && pool[i].kanji.empty())
        {
            looseOrder.push_back(i);
        }
    }
    for (std::size_t i = 0; i < pool.size(); ++i)
    {
        if (!taken[i] && !pool[i].kanji.empty())
        {
            looseOrder.push_back(i);
        }
    }
    for (const std::size_t i : looseOrder)
    {
        if (static_cast<int>(out.loose.size()) >= remaining)
        {
            break;
        }
        taken[i] = true;
        Card card;
        card.word = pool[i].word;
        card.level = pool[i].level;
        if (!resolve(search, card))
        {
            continue;
        }
        pickSentence(search, card, "");
        attachParts(search, card);
        out.loose.push_back(std::move(card));
    }

    if (out.size() == 0)
    {
        err = "no dealable words at those levels";
        return false;
    }
    return true;
}

void annotate(Card &card, const std::set<std::string> &met)
{
    for (Part &p : card.parts)
    {
        p.heldCount = 0;
        p.heldIn.clear();
        for (const std::string &w : met)
        {
            if (w != card.word && w.find(p.kanji) != std::string::npos)
            {
                ++p.heldCount;
                if (static_cast<int>(p.heldIn.size()) < kHeldInShown)
                {
                    p.heldIn.push_back(w);
                }
            }
        }
        if (p.heldCount >= kFadeAfter)
        {
            p.heldIn.clear();
        }
    }
}

bool otherSentence(Search::DictSearch &search, Card &card)
{
    const std::string before = card.sentence;
    if (before.empty())
    {
        return pickSentence(search, card, "");
    }
    return pickSentence(search, card, before) && card.sentence != before;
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

std::string renderAnchor(const Cluster &cluster)
{
    std::ostringstream os;
    os << cluster.anchor << "  " << join(cluster.anchorMeanings);
    if (cluster.lesson > 0)
    {
        os << "   (textbook " << cluster.textbook << ", lesson " << cluster.lesson << ")";
    }
    os << "   " << cluster.cards.size() << " words";
    return os.str();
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
        if (!p.held())
        {
            os << "new";
        }
        else if (!p.heldIn.empty())
        {
            os << "you hold it from " << join(p.heldIn);
        }
        else
        {
            os << "held (" << p.heldCount << " words)";
        }
        os << "\n";
    }
    return os.str();
}

std::string renderReveal(const Card &card)
{
    std::ostringstream os;
    std::vector<std::string> shown(card.gloss.begin(),
                                   card.gloss.begin() + std::min<std::ptrdiff_t>(std::ssize(card.gloss), kGlossLimit));
    os << "      " << card.word << "  " << card.reading << "  = " << join(shown) << "\n";
    if (!card.sentenceEn.empty())
    {
        os << "      \"" << card.sentenceEn << "\"\n";
    }
    for (const Part &p : card.parts)
    {
        if (!p.held() && !p.meanings.empty())
        {
            os << "      " << p.kanji << " was new: " << join(p.meanings) << "\n";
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
        Day d;
        if (!dealDay(search, levels, met, perDay, seed + static_cast<uint32_t>(day), d, err))
        {
            break;
        }
        DayStats s;
        s.day = day;
        s.clusters = static_cast<int>(d.clusters.size());
        const auto meetCard = [&](Card &c)
        {
            annotate(c, met);
            ++s.cards;
            if (c.parts.empty())
            {
                ++s.kanaOnly;
            }
            else if (c.heldParts() > 0)
            {
                ++s.withHeldPart;
            }
            if (!c.sentence.empty())
            {
                ++s.withSentence;
            }
            met.insert(c.word);
        };
        for (auto &cl : d.clusters)
        {
            if (cl.lesson > 0)
            {
                ++s.textbookAnchors;
            }
            for (auto &c : cl.cards)
            {
                meetCard(c);
            }
        }
        for (auto &c : d.loose)
        {
            meetCard(c);
        }
        stats.push_back(s);
    }
    return stats;
}

} // namespace Kotoba::Learn
