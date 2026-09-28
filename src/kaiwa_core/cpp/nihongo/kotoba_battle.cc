/**
 * @file kotoba_battle.cc
 * @brief KotobaBattle game engine implementation.
 *
 * Phase 3 MVP: Classic Kana mode with AnkiConnect word pool, JLPT fallback,
 * kana-validated guesses, Wordle-style feedback, round persistence, and
 * profile/scoring updates.
 */

#include <nihongo/kotoba_battle.hpp>
#include "kotoba_feedback.hpp"
#include "kotoba_store.hpp"
#include <nihongo/review_scheduler.hpp>
#include "kotoba_crossword.hpp"
#include <nihongo/kotoba_kanji_duel.hpp>
#include <nihongo/kotoba_kanji_forge.hpp>
#include <nihongo/kotoba_sentence.hpp>
#include <nihongo/kotoba_curriculum.hpp>
#include <nihongo/kotoba_pattern_hunt.hpp>
#include <nihongo/kotoba_gairaigo.hpp>
#include <nihongo/kotoba_antonym.hpp>
#include <nihongo/kotoba_cloze.hpp>
#include <nihongo/kotoba_match_log.hpp>
#include <nihongo/kanji_strokes.hpp>
#include <lookup_log.hpp>
#include <nihongo/tokenizer.hpp>
#include <nihongo/tokenizer_dicts.hpp>
#include <nihongo/tokenizer_factory.hpp>
#include <nihongo/grammar/unidic_lemmatizer_source.hpp>
#include <dicts/dict_mgmt.hpp>
#include <nihongo/unicode_convert.hpp>
#include "logger/log.hpp"

#include <nihongo/anki/ankiconnect_api.h>
#include <kana_proc.hpp>
#include <dict_search.hpp>
#include <settings/manager.hpp>
#include <SQLiteCpp/SQLiteCpp.h>

#include <filesystem>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <deque>
#include <memory>
#include <numeric>
#include <format>
#include <random>
#include <chrono>
#include <ctime>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <string_view>
#include <util/string_hash.hpp>
#include <cstdlib>

namespace Kotoba
{

/* ═══════════════════════════ Helpers ════════════════════════════════════ */

/** Extract byte value as unsigned integer for UTF-8 arithmetic. */
static constexpr uint32_t ubyte(char c) noexcept
{
    return static_cast<unsigned char>(c); // NOSONAR — UTF-8 decoding needs integer arithmetic, not std::byte
}

/** Decode a single UTF-8 codepoint starting at position i; advances i. */
static char32_t decodeUtf8Cp(const std::string &s, size_t &i)
{
    auto c = ubyte(s[i]);
    char32_t cp = 0;
    if (c < 0x80)
    {
        cp = c;
        i += 1;
    }
    else if (c < 0xE0)
    {
        cp = (c & 0x1F) << 6 | (ubyte(s[i + 1]) & 0x3F);
        i += 2;
    }
    else if (c < 0xF0)
    {
        cp = (c & 0x0F) << 12 | (ubyte(s[i + 1]) & 0x3F) << 6 | (ubyte(s[i + 2]) & 0x3F);
        i += 3;
    }
    else
    {
        cp = (c & 0x07) << 18 | (ubyte(s[i + 1]) & 0x3F) << 12 | (ubyte(s[i + 2]) & 0x3F) << 6 |
             (ubyte(s[i + 3]) & 0x3F);
        i += 4;
    }
    return cp;
}

/** Count Unicode codepoints in a UTF-8 string. */
static int countUtf8Codepoints(const std::string &s)
{
    int count = 0;
    for (size_t i = 0; i < s.size();)
    {
        if (auto c = ubyte(s[i]); c < 0x80)
        {
            i += 1;
        }
        else if (c < 0xE0)
        {
            i += 2;
        }
        else if (c < 0xF0)
        {
            i += 3;
        }
        else
        {
            i += 4;
        }
        ++count;
    }
    return count;
}

/**
 * Strip common annotation chars from Anki-imported readings.
 * Characters like ～ (wave dash), 〜, ・ (middle dot), spaces, and
 * parenthesised content are notation—not actual kana—and would cause
 * isAllKana() to reject otherwise valid words.
 */
static std::string sanitizeReading(const std::string &s)
{
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();)
    {
        char32_t cp = decodeUtf8Cp(s, i);
        // Skip fullwidth tilde (U+FF5E), wave dash (U+301C),
        // katakana middle dot (U+30FB), ASCII tilde, ASCII space,
        // and fullwidth space (U+3000)
        if (cp == 0xFF5E || cp == 0x301C || cp == 0x30FB || cp == '~' || cp == ' ' || cp == 0x3000)
        {
            continue;
        }
        // Encode back to UTF-8
        if (cp < 0x80)
        {
            out += static_cast<char>(cp);
        }
        else if (cp < 0x800)
        {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000)
        {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else
        {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    return out;
}

/** Check whether every codepoint in a UTF-8 string is hiragana or katakana. */
static bool isAllKana(const std::string &s)
{
    if (s.empty())
    {
        return false;
    }
    for (size_t i = 0; i < s.size();)
    {
        char32_t cp = decodeUtf8Cp(s, i);
        // Accept hiragana, katakana, and prolonged sound mark (ー U+30FC)
        if (!KanaProc::isJHiragana(cp) && !KanaProc::isJKatakana(cp) && cp != 0x30FC)
        {
            return false;
        }
    }
    return true;
}

/**
 * T028: Strip trailing okurigana from a reading to get the stem.
 * Okurigana are the trailing hiragana that accompany a kanji-based word
 * (e.g., たべる → たべ). We detect the boundary by checking if the surface
 * form's last character(s) are kana (i.e., okurigana). The number of kana
 * chars at the end of the surface tells us how many trailing reading chars
 * to strip. Returns the original reading if surface has no trailing kana.
 */
static std::string stripOkurigana(const std::string &reading, const std::string &surface)
{
    if (surface.empty() || reading.empty())
    {
        return reading;
    }

    // Count trailing kana codepoints in the surface
    std::vector<char32_t> surfCps;
    for (size_t i = 0; i < surface.size();)
    {
        surfCps.push_back(decodeUtf8Cp(surface, i));
    }

    int trailingKana = 0;
    for (auto it = surfCps.rbegin(); it != surfCps.rend(); ++it)
    {
        if (KanaProc::isJHiragana(*it) || KanaProc::isJKatakana(*it))
        {
            ++trailingKana;
        }
        else
        {
            break;
        }
    }

    if (trailingKana == 0)
    {
        return reading;
    }

    // Strip that many codepoints from the end of the reading
    std::vector<char32_t> readCps;
    for (size_t i = 0; i < reading.size();)
    {
        readCps.push_back(decodeUtf8Cp(reading, i));
    }

    int stemLen = static_cast<int>(readCps.size()) - trailingKana;
    if (stemLen < 2)
    {
        return reading; // stem too short, keep original
    }

    // Re-encode the first stemLen codepoints to UTF-8
    std::string stem;
    size_t pos = 0;
    for (int k = 0; k < stemLen; ++k)
    {
        auto c = ubyte(reading[pos]);
        std::size_t len = 1;
        if (c >= 0xF0)
        {
            len = 4;
        }
        else if (c >= 0xE0)
        {
            len = 3;
        }
        else if (c >= 0xC0)
        {
            len = 2;
        }
        stem += reading.substr(pos, len);
        pos += len;
    }
    return stem;
}

/** T035: Check if a codepoint is a CJK Unified Ideograph (kanji). */
static bool isKanji(char32_t cp)
{
    return (cp >= 0x4E00 && cp <= 0x9FFF)     // CJK Unified Ideographs
           || (cp >= 0x3400 && cp <= 0x4DBF)  // CJK Extension A
           || (cp >= 0xF900 && cp <= 0xFAFF); // CJK Compatibility Ideographs
}

/** T035: Check if a UTF-8 string contains at least one kanji character. */
static bool hasKanji(const std::string &s)
{
    for (size_t i = 0; i < s.size();)
    {
        char32_t cp = decodeUtf8Cp(s, i);
        if (isKanji(cp))
        {
            return true;
        }
    }
    return false;
}

/**
 * T035: Build a string showing the first `count` kanji characters from surface,
 * with unrevealed characters replaced by ● (black circle). Kana in the surface
 * are always shown (they are not "hidden" since the user already knows the reading).
 */
static std::string buildRevealedKanji(const std::string &surface, int count)
{
    std::string result;
    int kanjiSeen = 0;
    for (size_t i = 0; i < surface.size();)
    {
        size_t start = i;
        char32_t cp = decodeUtf8Cp(surface, i);
        if (isKanji(cp))
        {
            ++kanjiSeen;
            if (kanjiSeen <= count)
            {
                result += surface.substr(start, i - start);
            }
            else
            {
                result += "\u25CF"; // U+25CF BLACK CIRCLE
            }
        }
        else
        {
            // Always show kana / punctuation
            result += surface.substr(start, i - start);
        }
    }
    return result;
}

/** Return today's date as "YYYY-MM-DD". */
static std::string todayString()
{
    auto now = std::chrono::system_clock::now();
    auto tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    return std::format("{:04d}-{:02d}-{:02d}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

/** Does the string contain ANY katakana? Distinct from isAllKatakana:
 *  粉ミルク is a mixed form, and for Gairaigo it is disqualifying — the
 *  native answer must not carry the loanword it is meant to replace. */
static bool containsKatakana(const std::string &s)
{
    for (size_t i = 0; i < s.size();)
    {
        const char32_t cp = decodeUtf8Cp(s, i);
        if (KanaProc::isJKatakana(cp) || cp == 0x30FC)
        {
            return true;
        }
    }
    return false;
}

/** Check whether every codepoint in a UTF-8 string is katakana (or prolonged sound mark). */
static bool isAllKatakana(const std::string &s)
{
    if (s.empty())
    {
        return false;
    }
    for (size_t i = 0; i < s.size();)
    {
        char32_t cp = decodeUtf8Cp(s, i);
        if (!KanaProc::isJKatakana(cp) && cp != 0x30FC)
        {
            return false;
        }
    }
    return true;
}

/** Check if a JMDict POS tag matches the desired PartOfSpeech filter. */
static bool posMatches(std::string_view posTag, PartOfSpeech filter)
{
    using enum PartOfSpeech;
    if (filter == All)
    {
        return true;
    }
    // JMDict POS tags are English short forms like "noun (common) (futsuumeishi)",
    // "verb", "adjective-i", "adverb" etc. We do prefix/substring matching.
    switch (filter)
    {
    case Nouns:
        return posTag.contains("noun");
    case Verbs:
        return posTag.contains("verb") || posTag.contains("Ichidan") || posTag.contains("Godan");
    case Adjectives:
        return posTag.contains("adjective");
    case Adverbs:
        return posTag.contains("adverb");
    default:
        return true;
    }
}

/** Parse "YYYY-MM-DD" into approximate day count for simple date diffs. */
static int parseDateToDays(const std::string &dateStr)
{
    int y = 0;
    int m = 0;
    int d = 0;
    char dash1 = 0;
    char dash2 = 0;
    auto sv = std::string_view(dateStr);
    auto r1 = std::from_chars(sv.data(), sv.data() + sv.size(), y);
    if (r1.ec != std::errc{} || r1.ptr >= sv.data() + sv.size())
    {
        return 0;
    }
    dash1 = *r1.ptr;
    r1.ptr++;
    auto r2 = std::from_chars(r1.ptr, sv.data() + sv.size(), m);
    if (r2.ec != std::errc{} || r2.ptr >= sv.data() + sv.size())
    {
        return 0;
    }
    dash2 = *r2.ptr;
    r2.ptr++;
    if (auto r3 = std::from_chars(r2.ptr, sv.data() + sv.size(), d);
        r3.ec != std::errc{} || dash1 != '-' || dash2 != '-')
    {
        return 0;
    }
    return y * 365 + m * 30 + d;
}

/** Return yesterday's date string "YYYY-MM-DD". */
static std::string yesterdayString()
{
    auto yesterday_t = std::chrono::system_clock::now() - std::chrono::hours(24);
    auto yt = std::chrono::system_clock::to_time_t(yesterday_t);
    std::tm tm_y{};
#ifdef _WIN32
    localtime_s(&tm_y, &yt);
#else
    localtime_r(&yt, &tm_y);
#endif
    return std::format("{:04d}-{:02d}-{:02d}", tm_y.tm_year + 1900, tm_y.tm_mon + 1, tm_y.tm_mday);
}

/** Convert GameMode to its string name. */
static const char *gameModeName(GameMode m)
{
    switch (m)
    {
        using enum GameMode;
    case Classic:
        return "Classic";
    case MeaningClue:
        return "MeaningClue";
    case KanjiReveal:
        return "KanjiReveal";
    case Crossword:
        return "Crossword";
    case KanjiDuel:
        return "KanjiDuel";
    case KanjiForge:
        return "KanjiForge";
    case SentenceBuilder:
        return "SentenceBuilder";
    case PatternHunt:
        return "PatternHunt";
    case Gairaigo:
        return "Gairaigo";
    case Cloze:
        return "Cloze";
    case JukugoDominoes:
        return "JukugoDominoes";
    case KanjiSolitaire:
        return "KanjiSolitaire";
    case ChainPuzzle:
        return "ChainPuzzle";
    case HomophoneDuel:
        return "HomophoneDuel";
    case Antonym:
        return "Antonym";
    }
    return "Unknown";
}

/* ═════════════════════════════ pImpl ════════════════════════════════════ */
static int levelThreshold(int level)
{
    // L1=0, L2=500, L3=1500, L4=3500, L5=7000, LN=7000+3500*(N-5)
    switch (level)
    {
    case 1:
        return 0;
    case 2:
        return 500;
    case 3:
        return 1500;
    case 4:
        return 3500;
    case 5:
        return 7000;
    default:
        return (level > 5) ? 7000 + 3500 * (level - 5) : 0;
    }
}

static int computeLevel(int totalXp)
{
    int lv = 1;
    while (totalXp >= levelThreshold(lv + 1))
    {
        ++lv;
    }
    return lv;
}

struct KotobaBattle::Impl
{
    AcHandle ankiCtx = nullptr;
    GameState state = GameState::Menu;
    GameMode mode = GameMode::Classic;
    /// Bumped on every startRound. Round identity that is not the answer.
    uint64_t roundOrdinal = 0;
    std::vector<GameWord> wordPool;
    GameWord targetWord;
    std::vector<GuessResult> guessHistory;
    int attempt = 0;
    int maxAttempts = 6;
    bool bossRound = false;
    bool dailyRound = false;
    PlayerProfile profile;
    std::vector<Badge> badges;
    std::string lastError;
    std::string meaningClue;
    std::string revealedKanji;
    int revealCount = 0;
    std::string deckFilter;
    std::string jlptFilter;
    int minReviewCount = 0;
    WordSource wordSource = WordSource::Dictionary;
    int lessonFrom = 0; // curriculum lesson scope (#353); 0 = from the start
    int lessonTo = 0;   // 0 = to the end
    PartOfSpeech posFilter = PartOfSpeech::All;
    bool excludeLoanWords = false;
    int wordLenMin = 2;
    int wordLenMax = 8;
    int lastRoundPoints = 0;
    /// HOW the last round ended. Points alone cannot say: a wrong answer
    /// and a give-up both score zero, and a result screen that cannot
    /// tell "you were wrong" from "you asked to see" scolds the curious.
    RoundOutcome lastRoundOutcome = RoundOutcome::InProgress;
    std::atomic<bool> poolDirty{false};   // filters changed, reload on next startRound
    std::atomic<bool> poolLoading{false}; // background pool reload in progress
    std::string wordPoolSource;           // F2: "anki", "jlpt", or "mixed"
    std::unordered_set<std::string, StringHash, std::equal_to<>> usedReadings; // avoid repeating same word
    std::chrono::steady_clock::time_point roundStartTime;
    CrosswordGrid crossword;                     // T048: Active crossword grid
    inline static const std::string emptyCell{}; // Returned for out-of-bounds access

    /** `round` when `roundMode` is the mode being played, else nullptr: the
     *  isXxxMode() test in a form that hands back what it tested, so a
     *  getter reads the round through the very pointer it checked.
     */
    template <typename Round> const Round *roundIfCurrent(GameMode roundMode, const std::optional<Round> &round) const
    {
        return mode == roundMode && round.has_value() ? &*round : nullptr;
    }
    const Kotoba::KanjiDuel::Round *currentDuel() const
    {
        return roundIfCurrent(GameMode::KanjiDuel, duelRound);
    }
    const Kotoba::KanjiForge::Round *currentForge() const
    {
        return roundIfCurrent(GameMode::KanjiForge, forgeRound);
    }
    const Kotoba::Sentence::Round *currentSentence() const
    {
        return roundIfCurrent(GameMode::SentenceBuilder, sentenceRound);
    }
    const Kotoba::Gairaigo::Round *currentGairaigo() const
    {
        return roundIfCurrent(GameMode::Gairaigo, gairaigoRound);
    }
    const Kotoba::HomophoneDuel::Round *currentHomophone() const
    {
        return roundIfCurrent(GameMode::HomophoneDuel, homophoneRound);
    }
    const Kotoba::Antonym::Round *currentAntonym() const
    {
        return roundIfCurrent(GameMode::Antonym, antonymRound);
    }
    const Kotoba::Cloze::Round *currentCloze() const
    {
        return roundIfCurrent(GameMode::Cloze, clozeRound);
    }
    const Kotoba::PatternHunt::Round *currentHunt() const
    {
        return roundIfCurrent(GameMode::PatternHunt, huntRound);
    }

    std::unique_ptr<KotobaStore> store;
    std::unique_ptr<Search::DictSearch> ownedDictSearch;
    Search::DictSearch *dictSearch = nullptr; // borrowed or owned
    std::mt19937 rng{static_cast<unsigned>(std::chrono::steady_clock::now().time_since_epoch().count())};

    /** A draw from `rng` as the 32-bit seed a round is built from. The
     *  engine's 32 bits come in a uint_fast32_t, which is 64 bits wide on
     *  Linux and 32 on Windows; through uint64_t the narrowing is the same
     *  cast on both, rather than one that is useless on Windows. */
    uint32_t nextSeed()
    {
        return static_cast<uint32_t>(std::uint64_t{rng()});
    }

    /** The generator the word pool is shuffled with.
     *
     *  Normally the shared clock-seeded `rng` — a learner should not meet the
     *  same words in the same order every launch. KAIWA_GAME_SEED replaces it
     *  for tests (#379): the pool order decides which word represents each
     *  kanji pair, so without a named pool a named DEAL still cannot be
     *  reproduced. Read on every call, so a test can ask for a pool and
     *  reload, rather than having to win a race with the singleton. */
    std::mt19937 &poolShuffleRng()
    {
        // NOLINTNEXTLINE(concurrency-mt-unsafe) the program never writes its environment
        const char *fixed = std::getenv("KAIWA_GAME_SEED");
        if (fixed == nullptr || fixed[0] == '\0')
        {
            return rng;
        }
        const auto seed = static_cast<unsigned>(std::strtoul(fixed, nullptr, 10));
        seededRng.emplace(seed);
        LOG_INFO("KotobaBattle: word pool shuffled from fixed seed {}\n", seed);
        return *seededRng;
    }
    std::optional<std::mt19937> seededRng; // made only from KAIWA_GAME_SEED

    /* ── Kanji Duel (#350) ── */
    std::vector<Kotoba::KanjiDuel::PoolEntry> kanjiDuelPool;
    std::string kanjiDuelPoolKey; // jlpt filter the pool was built for
    std::optional<Kotoba::KanjiDuel::Round> duelRound;
    int duelChosen = -1;
    int duelPromptSelection = 0;     // 0=mixed, 1=meaning, 2=reading
    std::string kanjiResultReadings; // "kun ... / on ..." for the result card
    std::string kanjiResultMeanings;

    /** The result screen shows the full mini-card for the target — readings
     *  AND meanings, whichever of them was not the prompt included. That is
     *  the teaching moment; the quiz already showed the prompt.
     */
    void fillKanjiResultLines(const Kotoba::KanjiDuel::PoolEntry &entry)
    {
        kanjiResultReadings.clear();
        for (const auto &k : entry.kun)
        {
            kanjiResultReadings += kanjiResultReadings.empty() ? k : ("  " + k);
        }
        if (!entry.on.empty())
        {
            if (!kanjiResultReadings.empty())
            {
                kanjiResultReadings += "   /   ";
            }
            bool first = true;
            for (const auto &o : entry.on)
            {
                kanjiResultReadings += first ? o : ("  " + o);
                first = false;
            }
        }
        kanjiResultMeanings.clear();
        std::size_t shown = 0;
        for (const auto &m : entry.meanings)
        {
            if (shown++ == 4)
            {
                break;
            }
            kanjiResultMeanings += kanjiResultMeanings.empty() ? m : (", " + m);
        }
    }

    /** Cache key for the duel/forge pools: JLPT filter plus curriculum
     *  scope, so changing source or lesson range rebuilds them (#353).
     */
    std::string kanjiPoolKey() const
    {
        return std::format("{}|{}|{}-{}", jlptFilter, wordSource == WordSource::Curriculum ? "cur" : "all", lessonFrom,
                           lessonTo);
    }

    /** Build the duel pool from KANJIDIC x KanjiVG for the current filter.
     *  Runs on the round-start worker thread (startRoundAsync), never the UI
     *  thread: ~300 indexed queries against the corpus.
     */
    bool buildKanjiDuelPool()
    {
        if (dictSearch == nullptr || !dictSearch->kanjidict || !dictSearch->graph)
        {
            return false;
        }

        // KANJIDIC's jlpt column is the OLD 4-level scale. The N-scale filter
        // maps onto it cumulatively — a learner at N4 still plays their N5
        // kanji: N5 -> {4}, N4 -> {3,4}, N3 -> {2,3,4}, N2/N1 -> {1,2,3,4}.
        // (Measured mapping: the N5/N4 curriculum books land 94% in old-4 and
        // old-3 respectively — dicts/curriculum, 4f6ca5b.)
        std::vector<uint32_t> oldLevels;
        if (jlptFilter == "N5")
        {
            oldLevels = {4};
        }
        else if (jlptFilter == "N4" || jlptFilter.empty())
        {
            oldLevels = {3, 4};
        }
        else if (jlptFilter == "N3")
        {
            oldLevels = {2, 3, 4};
        }
        else
        {
            oldLevels = {1, 2, 3, 4};
        }

        kanjiDuelPool.clear();
        for (const uint32_t lvl : oldLevels)
        {
            for (const uint32_t id : dictSearch->kanjidict->ids_by_jlpt(lvl))
            {
                Kotoba::KanjiDuel::PoolEntry entry;
                entry.codepoint = dictSearch->kanjidict->code_point_by_id(id);
                if (entry.codepoint == 0)
                {
                    continue;
                }
                entry.components.codepoint = entry.codepoint;
                entry.components.parts = dictSearch->graph->components_for_code_point(entry.codepoint);
                if (entry.components.parts.empty())
                {
                    // Not decomposed by KanjiVG: unrankable as a target and,
                    // more importantly, possibly undrawable — the stroke
                    // widget silently draws NOTHING for missing codepoints
                    // and a quiz cell that renders blank is a broken round.
                    continue;
                }
                entry.literal = dictSearch->kanjidict->literal_by_id(id);
                entry.components.strokes = dictSearch->kanjidict->stroke_number_by_id(id);
                entry.meanings = dictSearch->kanjidict->meaning_by_id(id);
                entry.kun = dictSearch->kanjidict->kun_by_id(id);
                entry.on = dictSearch->kanjidict->on_by_id(id);
                kanjiDuelPool.push_back(std::move(entry));
            }
        }
        // #353: curriculum scope — only the learner's book may ANSWER; the
        // full pool stays as distractors. The lesson range applies to the
        // lesson-graded pack the JLPT filter selects; on N4 the whole N5
        // chart stays eligible as review (its lessons number separately).
        std::size_t eligibleTargets = kanjiDuelPool.size();
        if (wordSource == WordSource::Curriculum)
        {
            std::map<std::string, int> bookLesson; // literal -> lesson, 0 = always eligible
            if (jlptFilter == "N5")
            {
                for (const auto &e : Kotoba::Curriculum::kanjiN5().items)
                {
                    bookLesson.emplace(e.literal, e.lesson);
                }
            }
            else
            {
                for (const auto &e : Kotoba::Curriculum::kanjiN5().items)
                {
                    bookLesson.emplace(e.literal, 0);
                }
                for (const auto &e : Kotoba::Curriculum::kanjiN4().items)
                {
                    bookLesson.emplace(e.literal, e.lesson);
                }
            }
            eligibleTargets = 0;
            for (auto &entry : kanjiDuelPool)
            {
                const auto it = bookLesson.find(entry.literal);
                entry.targetEligible =
                    it != bookLesson.end() && (it->second == 0 || ((lessonFrom <= 0 || it->second >= lessonFrom) &&
                                                                   (lessonTo <= 0 || it->second <= lessonTo)));
                eligibleTargets += entry.targetEligible ? 1 : 0;
            }
        }
        kanjiDuelPoolKey = kanjiPoolKey();
        LOG_INFO("KanjiDuel: pool built, {} drawable kanji ({} answer-eligible) for key '{}'{}", kanjiDuelPool.size(),
                 eligibleTargets, kanjiDuelPoolKey, "\n");
        return kanjiDuelPool.size() >= 4 && eligibleTargets >= 1;
    }

    /** Start a duel round; sibling of startCrosswordRound. */
    bool startKanjiDuelRound()
    {
        if (kanjiDuelPool.empty() || kanjiDuelPoolKey != kanjiPoolKey())
        {
            if (!buildKanjiDuelPool())
            {
                lastError =
                    wordSource == WordSource::Curriculum
                        ? "No curriculum kanji in this lesson range. Widen the lessons in Word Pool Filters."
                        : "Not enough drawable kanji for a duel. Set a JLPT level (N5-N1) in Word Pool Filters.";
                state = GameState::Menu;
                return false;
            }
        }

        duelChosen = -1;
        maxAttempts = 1; // one choice, one round
        const auto seed = nextSeed();
        std::optional<Kotoba::KanjiDuel::PromptKind> forced;
        if (duelPromptSelection == 1)
        {
            forced = Kotoba::KanjiDuel::PromptKind::Meaning;
        }
        else if (duelPromptSelection == 2)
        {
            forced = Kotoba::KanjiDuel::PromptKind::Reading;
        }
        duelRound = Kotoba::KanjiDuel::generateRound(kanjiDuelPool, seed, Kotoba::KanjiDuel::kNormal, forced);
        if (!duelRound)
        {
            lastError = "Could not build a fair duel round from this pool.";
            state = GameState::Menu;
            return false;
        }

        const auto &round = *duelRound;
        for (const auto &e : kanjiDuelPool)
        {
            if (e.codepoint == round.targetCp)
            {
                fillKanjiResultLines(e);
                break;
            }
        }

        // Synthesized target so buildRoundRecord / scoring / word-performance
        // flow unchanged through completeRound, like every other mode.
        targetWord = GameWord{};
        targetWord.surface = round.targetLiteral;
        targetWord.reading = round.kind == Kotoba::KanjiDuel::PromptKind::Reading ? round.prompt : round.targetLiteral;
        targetWord.meaning = round.kind == Kotoba::KanjiDuel::PromptKind::Meaning ? round.prompt : "";
        targetWord.source = "kanjiduel";
        targetWord.charCount = 1;

        state = GameState::Playing;
        return true;
    }

    /* ── Kanji Forge (#352) ── */
    std::vector<Kotoba::KanjiForge::ForgeEntry> kanjiForgePool;
    std::string kanjiForgePoolKey;
    std::optional<Kotoba::KanjiForge::Round> forgeRound;
    int forgeScreenMode = 0; // 0=pick, 1=place, 2=recall (#352)

    /** Build the Forge pool: the duel pool plus positioned parts, keeping
     *  only kanji with >= 2 placed parts whose every piece is itself
     *  stroke-drawable (a tray piece the widget cannot draw is a broken
     *  round, same reasoning as the duel's decomposition gate). Runs on the
     *  round-start worker thread.
     */
    bool buildKanjiForgePool()
    {
        if (kanjiDuelPool.empty() || kanjiDuelPoolKey != kanjiPoolKey())
        {
            if (!buildKanjiDuelPool())
            {
                return false;
            }
        }
        if (dictSearch == nullptr || !dictSearch->graph)
        {
            return false;
        }

        std::map<std::string, bool> pieceDrawable; // element -> has strokes
        kanjiForgePool.clear();
        for (const auto &base : kanjiDuelPool)
        {
            Kotoba::KanjiForge::ForgeEntry entry;
            entry.base = base;
            for (const auto &pc : dictSearch->graph->placed_components_for_code_point(base.codepoint))
            {
                Kotoba::KanjiForge::PlacedPart part;
                part.element = pc.element;
                part.position = pc.position;
                const auto u32 = UnicodeConvert::detail::utf8ToUtf32(pc.element);
                part.codepoint = u32.empty() ? 0 : static_cast<uint32_t>(u32[0]);
                entry.placed.push_back(std::move(part));
            }
            if (entry.placed.size() < 2)
            {
                continue;
            }
            bool allDrawable = true;
            for (const auto &part : entry.placed)
            {
                auto it = pieceDrawable.find(part.element);
                if (it == pieceDrawable.end())
                {
                    const bool drawable = part.codepoint != 0 &&
                                          !dictSearch->graph->stroke_paths_for_code_point(part.codepoint).d.empty();
                    it = pieceDrawable.emplace(part.element, drawable).first;
                }
                allDrawable = allDrawable && it->second;
            }
            if (allDrawable)
            {
                kanjiForgePool.push_back(std::move(entry));
            }
        }
        kanjiForgePoolKey = kanjiPoolKey();
        std::size_t eligibleTargets = 0;
        for (const auto &e : kanjiForgePool)
        {
            eligibleTargets += e.base.targetEligible ? 1 : 0;
        }
        LOG_INFO("KanjiForge: pool built, {} assemblable kanji ({} answer-eligible) for key '{}'{}",
                 kanjiForgePool.size(), eligibleTargets, kanjiForgePoolKey, "\n");
        return kanjiForgePool.size() >= 4 && eligibleTargets >= 1;
    }

    bool startKanjiForgeRound()
    {
        if (kanjiForgePool.empty() || kanjiForgePoolKey != kanjiPoolKey())
        {
            if (!buildKanjiForgePool())
            {
                lastError = wordSource == WordSource::Curriculum
                                ? "No assemblable curriculum kanji in this lesson range. Widen the lessons."
                                : "Not enough assemblable kanji for the forge. Set a JLPT level (N5-N1).";
                state = GameState::Menu;
                return false;
            }
        }

        maxAttempts = 1;
        const auto seed = nextSeed();
        std::optional<Kotoba::KanjiDuel::PromptKind> forced;
        if (duelPromptSelection == 1)
        {
            forced = Kotoba::KanjiDuel::PromptKind::Meaning;
        }
        else if (duelPromptSelection == 2)
        {
            forced = Kotoba::KanjiDuel::PromptKind::Reading;
        }
        forgeRound = Kotoba::KanjiForge::generateRound(kanjiForgePool, seed, forced);
        if (!forgeRound)
        {
            lastError = "Could not build a fair forge round from this pool.";
            state = GameState::Menu;
            return false;
        }

        const auto &round = *forgeRound;
        for (const auto &e : kanjiForgePool)
        {
            if (e.base.codepoint == round.targetCp)
            {
                fillKanjiResultLines(e.base);
                break;
            }
        }

        targetWord = GameWord{};
        targetWord.surface = round.targetLiteral;
        targetWord.reading = round.kind == Kotoba::KanjiDuel::PromptKind::Reading ? round.prompt : round.targetLiteral;
        targetWord.meaning = round.kind == Kotoba::KanjiDuel::PromptKind::Meaning ? round.prompt : "";
        targetWord.source = "kanjiforge";
        targetWord.charCount = 1;

        state = GameState::Playing;
        return true;
    }

    /* ── 外来語 → 和語 (#364) ── */
    std::vector<Kotoba::Gairaigo::PoolEntry> gairaigoPool;
    std::optional<Kotoba::Gairaigo::Round> gairaigoRound;
    int gairaigoChosen = -1;

    /* ── Sounds the Same: homophones (spec 021, US1) ── */
    std::vector<Kotoba::HomophoneDuel::Group> homophonePool;
    std::string homophonePoolLevel; ///< jlptFilter the pool was built for.
    std::optional<Kotoba::HomophoneDuel::Round> homophoneRound;
    int homophoneChosen = -1;
    std::string homophoneBandName; ///< "normal" or "normal→hard" (degraded) — logged.

    /// The learner's JLPT number from the filter ("N4" → 4); 3 when unset,
    /// which is the middle of the ladder and the honest default for a
    /// band window.
    int learnerLevel() const
    {
        if (jlptFilter.size() == 2 && jlptFilter[0] == 'N' && jlptFilter[1] >= '1' && jlptFilter[1] <= '5')
        {
            return jlptFilter[1] - '0';
        }
        return 3;
    }

    /** Build the homophone groups for the current level (research R1).
     *
     *  Walk the level's JLPT words, take each one's readings, and for every
     *  reading shared by two or more kanji-form entries build one Group.
     *  Groups are keyed by reading so a reading reached from two different
     *  JLPT words is built once. Members carry glosses in sense order, their
     *  own JLPT level and commonness - everything the round needs to rank
     *  rivals and apply the fairness rule without touching the database.
     */
    bool buildHomophonePool()
    {
        homophonePool.clear();
        homophonePoolLevel = jlptFilter;
        if (dictSearch == nullptr || !dictSearch->jmdict || !dictSearch->jlpt)
        {
            return false;
        }
        std::vector<uint32_t> levels;
        const int lvl = learnerLevel();
        if (jlptFilter.empty())
        {
            levels = {5, 4, 3, 2, 1};
        }
        else
        {
            levels = {static_cast<uint32_t>(lvl)};
        }

        std::unordered_set<std::string> seenReadings;
        for (const uint32_t level : levels)
        {
            for (const uint32_t wid : dictSearch->jlpt->get_words(level))
            {
                const std::string surf = dictSearch->jlpt->get_word_by_id(wid);
                if (surf.empty())
                {
                    continue;
                }
                auto entryIds = dictSearch->jmdict->id_by_kanji(surf);
                if (entryIds.empty())
                {
                    entryIds = dictSearch->jmdict->id_by_reading(surf);
                }
                if (entryIds.empty())
                {
                    continue;
                }
                for (const auto &reading : dictSearch->jmdict->reading_by_id(entryIds.front()))
                {
                    if (!seenReadings.insert(reading).second)
                    {
                        continue;
                    }
                    const auto members = dictSearch->jmdict->homophones_by_reading(reading);
                    if (members.size() < 2)
                    {
                        continue;
                    }
                    Kotoba::HomophoneDuel::Group group;
                    group.reading = reading;
                    for (const uint32_t id : members)
                    {
                        const auto forms = dictSearch->jmdict->kanji_by_id(id);
                        if (forms.empty())
                        {
                            continue;
                        }
                        Kotoba::HomophoneDuel::Member m;
                        m.entryId = id;
                        m.surface = forms.front();
                        m.reading = reading;
                        m.glosses = dictSearch->jmdict->gloss_by_id(id);
                        m.level = static_cast<int>(dictSearch->jlpt->level_by_word(m.surface));
                        m.commonness = dictSearch->jmdict->priority_score_by_id(id, m.surface);
                        group.members.push_back(std::move(m));
                    }
                    if (group.members.size() >= 2)
                    {
                        homophonePool.push_back(std::move(group));
                    }
                }
            }
        }
        LOG_INFO("HomophoneDuel: pool built, {} groups for level '{}'\n", homophonePool.size(), jlptFilter);
        return !homophonePool.empty();
    }

    bool startHomophoneRound()
    {
        if ((homophonePool.empty() || homophonePoolLevel != jlptFilter) && !buildHomophonePool())
        {
            lastError = "No same-sound word groups for this level. Is JMdict installed?";
            state = GameState::Menu;
            return false;
        }

        maxAttempts = 1;
        homophoneChosen = -1;
        const int lvl = learnerLevel();
        const uint32_t seed = nextSeed();
        // Normal band first; the simulator showed the hard band is thin, so
        // when the window cannot form the round degrades to Hard and SAYS SO
        // in the log rather than refusing (research R11).
        homophoneBandName = "normal";
        homophoneRound =
            Kotoba::HomophoneDuel::generateRound(homophonePool, seed, Kotoba::HomophoneDuel::Band::Normal, lvl);
        if (!homophoneRound)
        {
            homophoneBandName = "normal->hard";
            homophoneRound =
                Kotoba::HomophoneDuel::generateRound(homophonePool, seed, Kotoba::HomophoneDuel::Band::Hard, lvl);
        }
        if (!homophoneRound)
        {
            lastError = "Could not build a fair round from these groups.";
            state = GameState::Menu;
            return false;
        }

        const auto &round = *homophoneRound;
        const auto &answer = round.choices[static_cast<std::size_t>(round.correctIndex)];
        targetWord = GameWord{};
        targetWord.surface = answer.surface;
        targetWord.reading = round.reading;
        targetWord.meaning = round.gloss;
        targetWord.source = "homophone";
        targetWord.entryId = answer.entryId;
        targetWord.charCount = countUtf8Codepoints(targetWord.reading);

        // Constitution II: the inputs go in the log before the outcome does.
        matchLog().beginMatch("HomophoneDuel", "solo",
                              {{"Level", jlptFilter.empty() ? "all" : jlptFilter},
                               {"Band", homophoneBandName},
                               {"Seed", std::to_string(seed)}});
        LOG_INFO("HomophoneDuel: round started - {} \"{}\" -> {} ({} choices, band {})\n", round.reading, round.gloss,
                 answer.surface, round.choices.size(), homophoneBandName);
        state = GameState::Playing;
        return true;
    }

    /* ── What must never be a wrong answer (spec 021, research R7) ── */

    /** Every entry that must never be offered as a wrong answer next to
     *  `entryId`: entries sharing any English gloss row with it (exact, the
     *  way GLOSS stores them), its recorded synonyms (WordNet, when the
     *  corpus carries the table), and every recorded antonym. The entry
     *  itself is not in the set. One function, so a new mode cannot forget
     *  one of the three - Cloze remembered glosses and forgot antonyms; the
     *  homophone round remembered neither because its rivals are defined by
     *  sound, and that is fine only because it is written down here.
     */
    std::vector<uint32_t> exclusionSetFor(uint32_t entryId)
    {
        std::vector<uint32_t> out;
        if (entryId == 0 || dictSearch == nullptr || !dictSearch->jmdict)
        {
            return out;
        }
        std::unordered_set<uint32_t> seen{entryId};
        const auto add = [&](uint32_t id)
        {
            if (id != 0 && seen.insert(id).second)
            {
                out.push_back(id);
            }
        };
        const auto resolve = [&](const std::string &word)
        {
            auto ids = dictSearch->jmdict->id_by_kanji(word);
            if (ids.empty())
            {
                ids = dictSearch->jmdict->id_by_reading(word);
            }
            for (const auto id : ids)
            {
                add(id);
            }
        };
        for (const auto &gloss : dictSearch->jmdict->gloss_by_id(entryId))
        {
            for (const auto id : dictSearch->jmdict->id_by_glossary(gloss))
            {
                add(id);
            }
        }
        for (const auto &ref : dictSearch->jmdict->antonyms_by_id(entryId))
        {
            resolve(ref.word);
        }
        for (const auto &syn : synonymsOf(entryId))
        {
            resolve(syn);
        }
        return out;
    }

    /** The word's recorded family: WordNet's synonyms for any of its written
     *  forms or its reading, deduplicated, the word itself removed.
     *
     *  Never an answer and never a distractor - #364's assessment stands,
     *  WordNet synsets group by meaning family rather than by
     *  interchangeability (始まる and 開始する are one synset and are not
     *  swappable). Two jobs only: keep the family out of the wrong answers,
     *  and name it on the result screen under "Same family", never "Same
     *  meaning". Empty when the corpus ships without WORDNET_SYN.
     */
    std::vector<std::string> synonymsOf(uint32_t entryId)
    {
        std::vector<std::string> out;
        if (entryId == 0 || dictSearch == nullptr || !dictSearch->synonyms || !dictSearch->jmdict)
        {
            return out;
        }
        std::unordered_set<std::string> seen;
        auto forms = dictSearch->jmdict->kanji_by_id(entryId);
        const auto readings = dictSearch->jmdict->reading_by_id(entryId);
        forms.insert(forms.end(), readings.begin(), readings.end());
        for (const auto &form : forms)
        {
            seen.insert(form);
        }
        for (const auto &form : forms)
        {
            for (const auto &syn : dictSearch->synonyms->synonyms_by_word(form))
            {
                if (!syn.empty() && seen.insert(syn).second)
                {
                    out.push_back(syn);
                }
            }
        }
        return out;
    }

    /// The family of whichever answer the live round has, or empty when the
    /// round is still being played - a family names what the answer means,
    /// so showing it early would hand over the answer.
    std::vector<std::string> sameFamilyOfAnswer()
    {
        if (state == GameState::Playing)
        {
            return {};
        }
        if (mode == GameMode::HomophoneDuel && homophoneRound && homophoneRound->correctIndex >= 0)
        {
            return synonymsOf(homophoneRound->choices[static_cast<std::size_t>(homophoneRound->correctIndex)].entryId);
        }
        if (mode == GameMode::Antonym && antonymRound && antonymRound->correctIndex >= 0)
        {
            return synonymsOf(antonymRound->choices[static_cast<std::size_t>(antonymRound->correctIndex)].entryId);
        }
        return {};
    }

    /* ── Opposites: antonyms (spec 021, US2) ── */
    std::vector<Kotoba::Antonym::Pair> antonymPool;
    std::vector<Kotoba::Antonym::Word> antonymCandidates;
    std::string antonymPoolLevel; ///< jlptFilter the pool was built for.
    /// Prompts from the last few Antonym rounds, newest last. The round used
    /// to be an independent uniform draw over the pool, which repeats at the
    /// birthday rate - about every sqrt(N) rounds - and a player reported it
    /// as the mode's main flaw. Cleared with the pool, since a level change
    /// means a different set of words entirely.
    std::deque<std::uint32_t> recentAntonymPrompts;
    std::optional<Kotoba::Antonym::Round> antonymRound;
    int antonymChosen = -1;
    std::string antonymBandName; ///< "normal", or the degradation path taken - logged.

    /// One Antonym::Word from a JMdict entry, or entryId 0 when the entry
    /// has no written form, no gloss or no part of speech: such a word can
    /// neither be shown nor be judged "same kind", so it takes no part.
    Kotoba::Antonym::Word antonymWordFor(uint32_t id, const std::string &fallbackSurface)
    {
        Kotoba::Antonym::Word w;
        const auto forms = dictSearch->jmdict->kanji_by_id(id);
        const auto readings = dictSearch->jmdict->reading_by_id(id);
        w.surface = !forms.empty() ? forms.front() : !readings.empty() ? readings.front() : fallbackSurface;
        w.reading = readings.empty() ? std::string() : readings.front();
        w.glosses = dictSearch->jmdict->gloss_by_id(id);
        w.kinds = dictSearch->jmdict->kinds_by_id(id);
        if (w.surface.empty() || w.glosses.empty() || w.kinds.none())
        {
            return {};
        }
        w.entryId = id;
        w.level = static_cast<int>(dictSearch->jlpt->level_by_word(w.surface));
        w.commonness = dictSearch->jmdict->priority_score_by_id(id, forms.empty() ? std::string() : forms.front());
        return w;
    }

    /** Build the level's antonym pairs and its candidate words (research R2).
     *
     *  Walk the level's JLPT words. Each becomes a candidate - a possible
     *  wrong answer, with its kind - and each of its recorded `ant`
     *  references is resolved to an entry (kanji form first, then reading)
     *  and paired. The ANSWER may sit outside the level: the reference is
     *  the dictionary's, and only 170 of 1,121 have both sides JLPT-listed;
     *  the PROMPT never does. Pairs are keyed by (word, antonym) so a word
     *  reached twice is paired once.
     */
    bool buildAntonymPool()
    {
        antonymPool.clear();
        antonymCandidates.clear();
        recentAntonymPrompts.clear();
        antonymPoolLevel = jlptFilter;
        if (dictSearch == nullptr || !dictSearch->jmdict || !dictSearch->jlpt)
        {
            return false;
        }
        std::vector<uint32_t> levels;
        if (jlptFilter.empty())
        {
            levels = {5, 4, 3, 2, 1};
        }
        else
        {
            levels = {static_cast<uint32_t>(learnerLevel())};
        }

        std::unordered_set<uint32_t> seenEntries;
        std::unordered_set<uint64_t> seenPairs;
        std::unordered_map<uint32_t, Kotoba::Antonym::Word> wordCache;
        const auto wordFor = [&](uint32_t id, const std::string &fallback) -> const Kotoba::Antonym::Word &
        {
            auto it = wordCache.find(id);
            if (it == wordCache.end())
            {
                it = wordCache.emplace(id, antonymWordFor(id, fallback)).first;
            }
            return it->second;
        };
        for (const uint32_t level : levels)
        {
            for (const uint32_t wid : dictSearch->jlpt->get_words(level))
            {
                const std::string surf = dictSearch->jlpt->get_word_by_id(wid);
                if (surf.empty())
                {
                    continue;
                }
                auto entryIds = dictSearch->jmdict->id_by_kanji(surf);
                if (entryIds.empty())
                {
                    entryIds = dictSearch->jmdict->id_by_reading(surf);
                }
                if (entryIds.empty() || !seenEntries.insert(entryIds.front()).second)
                {
                    continue;
                }
                const uint32_t id = entryIds.front();
                const auto &word = wordFor(id, surf);
                if (word.entryId == 0)
                {
                    continue;
                }
                antonymCandidates.push_back(word);
                for (const auto &ref : dictSearch->jmdict->antonyms_by_id(id))
                {
                    auto antIds = dictSearch->jmdict->id_by_kanji(ref.word);
                    if (antIds.empty())
                    {
                        antIds = dictSearch->jmdict->id_by_reading(ref.word);
                    }
                    if (antIds.empty())
                    {
                        continue;
                    }
                    const uint32_t aid = antIds.front();
                    if (aid == id || !seenPairs.insert((static_cast<uint64_t>(id) << 32) | aid).second)
                    {
                        continue;
                    }
                    const auto &ant = wordFor(aid, ref.word);
                    if (ant.entryId == 0)
                    {
                        continue;
                    }
                    // The sense that recorded this antonym. GLOSS rows now
                    // carry sense_no, so "the Nth sense" is answerable and
                    // the note that used to sit here is settled.
                    //
                    // A pair recorded on a HIDDEN sense is dropped whole. 猫
                    // is the opposite of タチ only in its slang sense; with
                    // that sense filtered, the round would otherwise ask for
                    // the opposite of "cat" and accept タチ.
                    if (ref.sourceSense > 0)
                    {
                        const auto hidden = dictSearch->jmdict->hiddenSenses(id);
                        if (hidden.contains(ref.sourceSense))
                        {
                            continue;
                        }
                    }

                    Kotoba::Antonym::Pair pair;
                    pair.word = word;
                    pair.antonym = ant;
                    pair.sense = std::nullopt;
                    pair.antonymSense = std::nullopt;

                    // Resolved here rather than in the round: the engine owns
                    // the corpus, and a sense can have several glosses, so an
                    // index into Word::glosses would be the wrong shape.
                    if (ref.sourceSense > 0)
                    {
                        const auto senseGlosses = dictSearch->jmdict->gloss_by_sense(id, ref.sourceSense);
                        if (!senseGlosses.empty())
                        {
                            pair.wordGloss = senseGlosses.front();
                        }
                    }
                    if (ref.sense && *ref.sense > 0)
                    {
                        const auto senseGlosses = dictSearch->jmdict->gloss_by_sense(aid, *ref.sense);
                        if (!senseGlosses.empty())
                        {
                            pair.antonymGloss = senseGlosses.front();
                        }
                    }
                    antonymPool.push_back(std::move(pair));
                }
            }
        }
        LOG_INFO("Antonym: pool built, {} pairs, {} candidates for level '{}'\n", antonymPool.size(),
                 antonymCandidates.size(), jlptFilter);
        return !antonymPool.empty();
    }

    bool startAntonymRound()
    {
        if ((antonymPool.empty() || antonymPoolLevel != jlptFilter) && !buildAntonymPool())
        {
            lastError = "No recorded opposites for this level. Is JMdict installed?";
            state = GameState::Menu;
            return false;
        }

        maxAttempts = 1;
        antonymChosen = -1;
        const uint32_t seed = nextSeed();
        const Kotoba::Antonym::ExclusionFn exclusion = [this](uint32_t id) { return exclusionSetFor(id); };

        // R6 bands [H]: normal first, then easy, then the open floor. Rivals
        // that RESEMBLE an opposite are thin at every level (the simulator's
        // hard band held 12-76 pairs in 79,800), so the round degrades and
        // SAYS SO in the log rather than refusing (research R11).
        struct BandTry
        {
            const char *name;
            float lo;
            float hi;
        };
        static constexpr BandTry kBands[] = {
            {"normal", 0.35f, 1.0f}, {"normal->easy", 0.20f, 0.55f}, {"normal->easy->open", 0.0f, 1.0f}};
        // How much history to avoid. A fixed number would make a small pool
        // unplayable - hold back 20 prompts out of 25 pairs and most rounds
        // have nothing left to offer - so it scales with what is available
        // and never exceeds a third of the pool.
        const std::size_t recallDepth = (std::min)(antonymPool.size() / 3, std::size_t{24});
        while (recentAntonymPrompts.size() > recallDepth)
        {
            recentAntonymPrompts.pop_front();
        }
        const std::vector<std::uint32_t> recent(recentAntonymPrompts.begin(), recentAntonymPrompts.end());

        antonymRound.reset();
        for (const auto &band : kBands)
        {
            antonymBandName = band.name;
            antonymRound = Kotoba::Antonym::generateRound(antonymPool, antonymCandidates, seed, band.lo, band.hi,
                                                          exclusion, recent);
            if (antonymRound)
            {
                break;
            }
        }
        if (!antonymRound)
        {
            lastError = "Could not build a fair round from these pairs.";
            state = GameState::Menu;
            return false;
        }

        const auto &round = *antonymRound;
        // Remember what was asked, so the next rounds can steer around it.
        if (round.promptEntryId != 0 && recallDepth > 0)
        {
            recentAntonymPrompts.push_back(round.promptEntryId);
            while (recentAntonymPrompts.size() > recallDepth)
            {
                recentAntonymPrompts.pop_front();
            }
        }

        const auto &answer = round.choices[static_cast<std::size_t>(round.correctIndex)];
        targetWord = GameWord{};
        targetWord.surface = answer.surface;
        targetWord.reading = answer.reading;
        targetWord.meaning = round.gloss;
        targetWord.source = "antonym";
        targetWord.entryId = answer.entryId;
        targetWord.charCount = countUtf8Codepoints(targetWord.reading);

        matchLog().beginMatch("Antonym", "solo",
                              {{"Level", jlptFilter.empty() ? "all" : jlptFilter},
                               {"Band", antonymBandName},
                               {"Seed", std::to_string(seed)}});
        LOG_INFO("Antonym: round started - {} -> {} ({} choices, band {})\n", round.prompt, answer.surface,
                 round.choices.size(), antonymBandName);
        state = GameState::Playing;
        return true;
    }

    /** Pair katakana loanwords with their native equivalents.
     *
     *  JMdict records no such link, so it is derived from the English
     *  glosses — and the rule that carries the whole feature is requiring
     *  TWO shared senses, not one. On one shared gloss "earth" pairs
     *  アース with 地球, the planet, when the word means electrical earth;
     *  on two it finds 接地. Measured against this corpus: one gloss gives
     *  9,854 pairs of unusable quality, two gives ~372 that are right about
     *  nine times in ten.
     *
     *  The other filters are there because most katakana-only entries are
     *  not loanwords at all but mimetics (ウロウロ, ガッカリ), which paired
     *  against natives like 蚛蝰に塩.
     *
     *  Its own read-only connection, like the CLI's batch tools: this is a
     *  handful of full-table scans over JMdict, not a lookup, and it runs
     *  once per process on the round-start worker thread.
     */
    bool buildGairaigoPool()
    {
        if (dictSearch == nullptr || !dictSearch->jmdict)
        {
            return false;
        }

        try
        {
            SQLite::Database db(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);

            // "Common" is a boolean here; the finer score is only needed to
            // break ties between candidate natives, and comes from the
            // JMDICT accessor below.
            std::set<uint32_t> common;
            for (const char *sql : {"SELECT entry_id FROM KanjiElement WHERE ke_pri IS NOT NULL AND ke_pri != '';",
                                    "SELECT entry_id FROM ReadElement WHERE re_pri IS NOT NULL AND re_pri != '';"})
            {
                SQLite::Statement q(db, sql);
                while (q.executeStep())
                {
                    common.insert(static_cast<uint32_t>(q.getColumn(0).getInt()));
                }
            }

            const auto lower = [](std::string s)
            {
                std::transform(s.begin(), s.end(), s.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return s;
            };

            std::set<uint32_t> nouns;
            {
                SQLite::Statement q(db, "SELECT entry_id, pos FROM POS;");
                while (q.executeStep())
                {
                    if (lower(q.getColumn(1).getString()).find("noun") != std::string::npos)
                    {
                        nouns.insert(static_cast<uint32_t>(q.getColumn(0).getInt()));
                    }
                }
            }

            std::set<uint32_t> mimetic;
            {
                SQLite::Statement q(db, "SELECT entry_id, misc FROM MISC;");
                while (q.executeStep())
                {
                    const std::string m = lower(q.getColumn(1).getString());
                    if (m.find("onomatop") != std::string::npos || m.find("mimet") != std::string::npos)
                    {
                        mimetic.insert(static_cast<uint32_t>(q.getColumn(0).getInt()));
                    }
                }
            }

            std::map<uint32_t, std::string> kanjiOf;
            {
                SQLite::Statement q(db, "SELECT entry_id, keb FROM KanjiElement;");
                while (q.executeStep())
                {
                    kanjiOf.emplace(static_cast<uint32_t>(q.getColumn(0).getInt()), q.getColumn(1).getString());
                }
            }
            std::map<uint32_t, std::string> readingOf;
            {
                SQLite::Statement q(db, "SELECT entry_id, reb FROM ReadElement;");
                while (q.executeStep())
                {
                    readingOf.emplace(static_cast<uint32_t>(q.getColumn(0).getInt()), q.getColumn(1).getString());
                }
            }

            const auto usable = [&](uint32_t id) { return nouns.count(id) != 0 && common.count(id) != 0; };

            // GLOSS is ~1.4M rows; keep only what can take part.
            std::map<uint32_t, std::set<std::string>> senses;
            // JMdict lists glosses in SENSE ORDER, most central first, and a
            // std::set throws that away by sorting alphabetically. That is
            // how ミルク came to be clued as "baby milk": it sorts before
            // "milk" (field report). The set stays for set_intersection;
            // this vector remembers what the dictionary actually said.
            std::map<uint32_t, std::vector<std::string>> senseOrder;
            {
                // ORDER BY ID is the whole fix for "ミルク means baby milk".
                // JMdict lists senses most-central-first and the importer
                // preserved that in ID - but this table's natural row order
                // is not insertion order (milk is ID 103985 and comes back
                // FIFTH), so an unordered read invents a different primary
                // sense for every entry.
                SQLite::Statement q(db, "SELECT entry_id, gloss FROM GLOSS WHERE g_lang='eng' ORDER BY ID;");
                while (q.executeStep())
                {
                    const auto id = static_cast<uint32_t>(q.getColumn(0).getInt());
                    if (!usable(id))
                    {
                        continue;
                    }
                    std::string g = lower(q.getColumn(1).getString());
                    if (!g.empty())
                    {
                        if (senses[id].insert(g).second)
                        {
                            senseOrder[id].push_back(std::move(g));
                        }
                    }
                }
            }

            std::map<uint32_t, std::pair<std::string, bool>> loanSource;
            {
                SQLite::Statement q(db, "SELECT entry_id, ls_lang, ls_wasei FROM SenseElement "
                                        "WHERE (ls_lang IS NOT NULL AND ls_lang != '') "
                                        "OR (ls_wasei IS NOT NULL AND ls_wasei != '');");
                while (q.executeStep())
                {
                    const auto id = static_cast<uint32_t>(q.getColumn(0).getInt());
                    loanSource.emplace(id,
                                       std::make_pair(q.getColumn(1).getString(), !q.getColumn(2).getString().empty()));
                }
            }

            std::map<std::string, std::vector<uint32_t>> nativesBySense;
            for (const auto &[id, keb] : kanjiOf)
            {
                if (usable(id))
                {
                    for (const auto &g : senses[id])
                    {
                        nativesBySense[g].push_back(id);
                    }
                }
            }

            // Frequency only decides between equally-overlapping natives.
            std::map<uint32_t, uint32_t> scoreCache;
            const auto scoreOf = [&](uint32_t id)
            {
                if (const auto it = scoreCache.find(id); it != scoreCache.end())
                {
                    return it->second;
                }
                const uint32_t s = dictSearch->jmdict->priority_score_by_id(id, kanjiOf.count(id) ? kanjiOf[id] : "");
                scoreCache.emplace(id, s);
                return s;
            };

            gairaigoPool.clear();
            for (const auto &[id, reb] : readingOf)
            {
                if (kanjiOf.count(id) != 0 || mimetic.count(id) != 0 || !usable(id) || !isAllKatakana(reb))
                {
                    continue;
                }
                const auto &mine = senses[id];
                if (mine.size() < 2)
                {
                    continue; // cannot reach the two-sense bar at all
                }

                uint32_t best = 0;
                std::size_t bestOverlap = 0;
                std::set<uint32_t> considered;
                for (const auto &g : mine)
                {
                    const auto found = nativesBySense.find(g);
                    if (found == nativesBySense.end())
                    {
                        continue;
                    }
                    for (const uint32_t nid : found->second)
                    {
                        if (!considered.insert(nid).second)
                        {
                            continue;
                        }
                        std::vector<std::string> shared;
                        std::set_intersection(mine.begin(), mine.end(), senses[nid].begin(), senses[nid].end(),
                                              std::back_inserter(shared));
                        if (shared.size() > bestOverlap ||
                            (shared.size() == bestOverlap && best != 0 && scoreOf(nid) > scoreOf(best)))
                        {
                            best = nid;
                            bestOverlap = shared.size();
                        }
                    }
                }
                // Agreement on the MAIN sense, not on a count of narrow
                // ones. The old bar was "two or more shared glosses", which
                // rewards overlap in the specialised tail: ミルク and 人工乳
                // share "baby milk" and "infant formula" and score 2, while
                // 乳 - the word a learner actually wants - shares only
                // "milk" and was rejected. Requiring the loanword's primary
                // sense is both stricter about meaning and kinder to the
                // obvious answer, and it subsumes what the count was for
                // (アース pairs with 地球 or 接地 by which sense leads, not
                // by how many senses coincide).
                const auto &order = senseOrder[id];
                if (best == 0 || order.empty() || senses[best].count(order.front()) == 0)
                {
                    continue;
                }

                // The answer to "say it in Japanese" must not itself be a
                // loanword. Without this, ミルク pairs with 粉ミルク - the
                // prompt is literally inside its own answer - because that
                // entry shares three narrow glosses (baby milk, formula,
                // infant formula) while 乳 shares only one. 8.7% of JMdict
                // kanji forms contain katakana, so this is a wide net, not
                // one odd entry (field report).
                if (containsKatakana(kanjiOf[best]))
                {
                    continue;
                }

                Kotoba::Gairaigo::PoolEntry entry;
                entry.katakana = reb;
                entry.native = kanjiOf[best];
                entry.nativeReading = readingOf.count(best) != 0 ? readingOf[best] : std::string();
                // Spec 021 US3: what the resemblance ranking sees. Every
                // pool word is a noun by construction (`usable`), so the
                // kind is set here rather than queried per entry.
                entry.nativeFeatures.entryId = best;
                entry.nativeFeatures.kanji = Nihongo::kanjiOf(entry.native);
                entry.nativeFeatures.reading = entry.nativeReading;
                entry.nativeFeatures.kinds.set(Nihongo::KindNoun);
                std::set_intersection(mine.begin(), mine.end(), senses[best].begin(), senses[best].end(),
                                      std::back_inserter(entry.sharedGlosses));
                // Present them in the dictionary's order, so the clue the
                // shell shows first is the central sense.
                std::stable_sort(entry.sharedGlosses.begin(), entry.sharedGlosses.end(),
                                 [&order](const std::string &a, const std::string &b)
                                 {
                                     const auto ia = std::find(order.begin(), order.end(), a);
                                     const auto ib = std::find(order.begin(), order.end(), b);
                                     return ia < ib;
                                 });
                if (const auto ls = loanSource.find(id); ls != loanSource.end())
                {
                    entry.sourceLanguage = ls->second.first;
                    entry.wasei = ls->second.second;
                }
                gairaigoPool.push_back(std::move(entry));
            }
        }
        catch (const SQLite::Exception &e)
        {
            LOG_EXCEPTION("Gairaigo pool", e);
            return false;
        }

        LOG_INFO("Gairaigo: pool built, {} loanword/native pairs\n", gairaigoPool.size());
        return gairaigoPool.size() >= 4;
    }

    bool startGairaigoRound()
    {
        if (gairaigoPool.empty() && !buildGairaigoPool())
        {
            lastError = "Could not pair loanwords with native words. Is JMdict installed?";
            state = GameState::Menu;
            return false;
        }

        maxAttempts = 1;
        gairaigoChosen = -1;
        gairaigoRound = Kotoba::Gairaigo::generateRound(gairaigoPool, nextSeed());
        if (!gairaigoRound)
        {
            lastError = "Could not build a fair round from this pool.";
            state = GameState::Menu;
            return false;
        }

        const auto &answer = gairaigoRound->choices[static_cast<std::size_t>(gairaigoRound->correctIndex)];
        targetWord = GameWord{};
        targetWord.surface = answer.native;
        targetWord.reading = answer.reading;
        targetWord.meaning = gairaigoRound->gloss;
        targetWord.source = "gairaigo";
        targetWord.charCount = countUtf8Codepoints(targetWord.reading);

        LOG_INFO("Gairaigo: round started — {} -> {}\n", gairaigoRound->prompt, targetWord.surface);
        state = GameState::Playing;
        return true;
    }

    /* ── Jukugo Dominoes (prototype) ── */
    std::optional<Kotoba::Jukugo::Rules> jukugoRules;
    Kotoba::Jukugo::Match jukugoMatch;
    /// The score sheet (see kotoba_match_log.hpp): one file per app run,
    /// so a playtest produces evidence instead of impressions.
    std::optional<Kotoba::Jukugo::MatchLog> jukugoLog;
    /// How much of the chain the log has already seen. The chain is the
    /// engine's own record of every word BOTH sides played, so replaying
    /// its tail after each call logs the CPU without a second code path.
    std::size_t jukugoLoggedChain = 0;

    Kotoba::Jukugo::MatchLog &matchLog()
    {
        if (!jukugoLog.has_value())
        {
            // Beside the corpus, not inside it: <app>/matchlog/.
            std::filesystem::path dir = std::filesystem::path(Settings::getMainDatabasePath()).parent_path();
            if (dir.has_parent_path())
            {
                dir = dir.parent_path();
            }
            jukugoLog.emplace((dir / "matchlog").string());
        }
        return *jukugoLog;
    }

    /// Write every chain entry the log has not seen yet.
    void logJukugoChain()
    {
        for (; jukugoLoggedChain < jukugoMatch.chain.size(); ++jukugoLoggedChain)
        {
            matchLog().word(jukugoMatch, jukugoMatch.chain[jukugoLoggedChain]);
        }
    }
    /// ✨NEW is "first time this app run" for the prototype; persisting
    /// discoveries through the store is a decision for after the playtest.
    std::set<std::string> jukugoDiscovered;
    std::string jukugoPoolKey;
    /// The seed the cached rules were dealt from, so a caller naming a
    /// DIFFERENT deal gets that deal and not the cached one (#379).
    uint32_t jukugoSeed = 0;

    /** Build the compound graph and the readings the defense quizzes with,
     *  then deal a match. The graph comes from the CURRENT word pool, so
     *  the JLPT/source filters shape the game like every other mode. */
    /** The compound graph and the readings the defense quizzes with —
     *  shared by Jukugo Dominoes and Kanji Solitaire (D23): one world,
     *  two games in it. */
    void buildCompoundData(Kotoba::Jukugo::Graph &graphOut,
                           std::map<std::string, Kotoba::Jukugo::KanjiReadings> &readingsOut)
    {
        {
            std::vector<Kotoba::Jukugo::PoolWord> words;
            words.reserve(wordPool.size());
            for (const auto &w : wordPool)
            {
                words.push_back({w.surface, w.reading, w.meaning, w.jlptLevel});
            }
            Kotoba::Jukugo::Graph graph = Kotoba::Jukugo::buildGraph(words);

            // Readings for every kanji the graph knows — the defense needs
            // both real answers and plausible distractors from this world.
            std::map<std::string, Kotoba::Jukugo::KanjiReadings> readings;
            const auto harvest = [&](const std::string &literal)
            {
                if (readings.contains(literal) || dictSearch == nullptr || !dictSearch->kanjidict)
                {
                    return;
                }
                const auto cps = UnicodeConvert::detail::utf8ToUtf32(literal);
                if (cps.size() != 1)
                {
                    return;
                }
                const uint32_t id = dictSearch->kanjidict->id_by_literal(cps[0]);
                if (id == 0)
                {
                    return;
                }
                Kotoba::Jukugo::KanjiReadings r;
                r.meanings = dictSearch->kanjidict->meaning_by_id(id);
                r.strokes = static_cast<int>(dictSearch->kanjidict->stroke_number_by_id(id));
                r.on = dictSearch->kanjidict->on_by_id(id);
                for (std::string kun : dictSearch->kanjidict->kun_by_id(id))
                {
                    // い.きる → い: the stem is what a compound would use;
                    // KANJIDIC's affix dashes are notation, not kana.
                    if (const auto dot = kun.find('.'); dot != std::string::npos)
                    {
                        kun.resize(dot);
                    }
                    std::erase(kun, '-');
                    if (!kun.empty())
                    {
                        r.kun.push_back(std::move(kun));
                    }
                }
                // Two of each, deduplicated. 生 raw is
                // セイ・ショウ・い・い・い・う・うま・う・うまれ・う・お・は
                // — twelve entries, half of them repeats, because
                // い.きる / い.かす / い.ける all collapse to い once the
                // okurigana is stripped. A card face has to be readable
                // at a glance; the exhaustive list belongs to a
                // dictionary, not a playing card.
                const auto firstFew = [](std::vector<std::string> &list, std::size_t keep)
                {
                    std::vector<std::string> unique;
                    for (auto &item : list)
                    {
                        if (unique.size() == keep)
                        {
                            break;
                        }
                        if (std::find(unique.begin(), unique.end(), item) == unique.end())
                        {
                            unique.push_back(std::move(item));
                        }
                    }
                    list = std::move(unique);
                };
                firstFew(r.on, 2);
                firstFew(r.kun, 2);
                // The card's parts (D17): what Crack and Cut break it
                // into. Only parts that ARE kanji can become cards — a
                // radical-block glyph like the left-hand ⺅ can never form
                // a jukugo and would be a trap in the hand. A kanji part
                // with no partners in this world is still kept: that risk
                // is the crack gamble. The radical flag is Cut's answer
                // key (same source as the Victory Seal's).
                for (const auto &pc : dictSearch->graph->placed_components_for_code_point(cps[0]))
                {
                    const auto pcps = UnicodeConvert::detail::utf8ToUtf32(pc.element);
                    const bool isKanjiCp = pcps.size() == 1 && ((pcps[0] >= 0x3400 && pcps[0] <= 0x9FFF) ||
                                                                (pcps[0] >= 0xF900 && pcps[0] <= 0xFAFF));
                    const bool seen = std::any_of(r.parts.begin(), r.parts.end(),
                                                  [&](const auto &p) { return p.element == pc.element; });
                    if (isKanjiCp && !seen && pc.element != literal)
                    {
                        r.parts.push_back({pc.element, pc.radical});
                    }
                }
                // Cut's answer key (D17a): every radical-marked group
                // as its own acceptable answer, classical first — from
                // the stroke-group table the game corpus ships (or the
                // raw SVG where a full corpus still has it).
                for (const auto &answer : dictSearch->graph->radical_stroke_answers_for_code_point(cps[0]))
                {
                    r.radicals.push_back({answer.element, answer.strokes});
                }
                readings.emplace(literal, std::move(r));
            };
            for (const auto &[kanji, outs] : graph.rightOf)
            {
                harvest(kanji);
            }
            for (const auto &[kanji, ins] : graph.leftOf)
            {
                harvest(kanji);
            }
            // A cracked part joins the hand as a card of its own, so it
            // needs a face of its own (collected first: harvesting while
            // iterating would grow the map under the loop).
            std::vector<std::string> partLiterals;
            for (const auto &[literal, face] : readings)
            {
                for (const auto &part : face.parts)
                {
                    partLiterals.push_back(part.element);
                }
            }
            for (const auto &literal : partLiterals)
            {
                harvest(literal);
            }
            graphOut = std::move(graph);
            readingsOut = std::move(readings);
        }
    }

    bool startJukugoRound()
    {
        // The clock, unless something asks for a specific deal.
        //
        // KAIWA_JUKUGO_SEED exists for tests (#379). A match dealt from the
        // clock cannot be reproduced, so when the bridge test that plays a
        // match to its end failed intermittently there was nothing to re-run:
        // the deal that defeated it was gone. A test that cannot name its
        // input can only report that something went wrong, which is how that
        // failure stayed unidentified for a day.
        //
        // Read BEFORE the cache is consulted. The rules are kept per word
        // pool, so a caller asking for a named deal after any earlier deal
        // had already built them would otherwise be handed the cached
        // stranger - which is why the test passed alone and failed in the
        // full suite, where an earlier test had dealt from the clock first.
        std::optional<uint32_t> requestedSeed;
        // NOLINTNEXTLINE(concurrency-mt-unsafe) the program never writes its environment
        if (const char *fixed = std::getenv("KAIWA_JUKUGO_SEED"); fixed != nullptr && fixed[0] != '\0')
        {
            requestedSeed = static_cast<uint32_t>(std::strtoul(fixed, nullptr, 10));
        }
        const bool wantsAnotherDeal = requestedSeed.has_value() && *requestedSeed != jukugoSeed;

        if (jukugoPoolKey != kanjiPoolKey() || !jukugoRules.has_value() || wantsAnotherDeal)
        {
            Kotoba::Jukugo::Graph graph;
            std::map<std::string, Kotoba::Jukugo::KanjiReadings> readings;
            buildCompoundData(graph, readings);
            const auto seed = requestedSeed.value_or(
                static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
            if (requestedSeed)
            {
                LOG_INFO("Jukugo: dealing from fixed seed {}\n", seed);
            }
            jukugoRules.emplace(std::move(graph), std::move(readings), seed);
            jukugoSeed = seed;
            jukugoPoolKey = kanjiPoolKey();
            LOG_INFO("Jukugo: graph built, {} words for key '{}'\n", jukugoRules->graph().words.size(), jukugoPoolKey);
        }

        if (!jukugoRules->deal(jukugoMatch))
        {
            lastError = "Not enough two-kanji compounds in this word pool for a match. "
                        "Widen the JLPT filter.";
            state = GameState::Menu;
            return false;
        }
        targetWord = GameWord{};
        state = GameState::Playing;
        jukugoLoggedChain = 0;
        // The tactic is part of the record: win rates mean nothing if
        // the log cannot say WHICH Tanuki they were scored against.
        matchLog().beginMatch(jukugoMatch, "JukugoDominoes",
                              jukugoMatch.tactic == Kotoba::Jukugo::Match::CpuTactic::Cruel ? "Tanuki (cruel)"
                                                                                            : "Tanuki (steady)");
        return true;
    }

    /** A finished match becomes a round record like every other mode's. */
    void completeJukugoIfOver()
    {
        if (!jukugoMatch.over || state != GameState::Playing)
        {
            return;
        }
        logJukugoChain();
        matchLog().endMatch(jukugoMatch);
        for (const auto &word : jukugoMatch.chain)
        {
            if (word.byPlayer)
            {
                targetWord = GameWord{};
                targetWord.surface = word.surface;
                targetWord.reading = word.reading;
                targetWord.meaning = word.meaning;
                break;
            }
        }
        completeRound(jukugoMatch.playerWon ? RoundOutcome::Win : RoundOutcome::Loss);
    }

    /* ── The Chain Puzzle (D24) ── */
    std::optional<Kotoba::ChainPuzzle::Rules> puzzleRules;
    Kotoba::ChainPuzzle::Puzzle puzzle;
    std::set<std::string> puzzleDiscovered;
    std::string puzzlePoolKey;
    std::size_t puzzleLoggedChain = 0;
    /// The ramp, owned by the shell: length and decoys for the NEXT deal.
    int puzzleLength = 5;
    int puzzleDecoys = 0;

    void logPuzzleChain()
    {
        for (; puzzleLoggedChain < puzzle.chain.size(); ++puzzleLoggedChain)
        {
            const auto &link = puzzle.chain[puzzleLoggedChain];
            matchLog().ply(std::format("P {} ({}){} m{}/{}", link.surface, link.reading, link.discovered ? "*" : "",
                                       puzzle.moves, puzzle.required));
        }
    }

    bool startChainPuzzleRound()
    {
        if (puzzlePoolKey != kanjiPoolKey() || !puzzleRules.has_value())
        {
            Kotoba::Jukugo::Graph graph;
            std::map<std::string, Kotoba::Jukugo::KanjiReadings> readings;
            buildCompoundData(graph, readings);
            const auto seed = static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
            puzzleRules.emplace(std::move(graph), seed);
            puzzlePoolKey = kanjiPoolKey();
            LOG_INFO("ChainPuzzle: graph built, {} words for key '{}'\n", puzzleRules->graph().words.size(),
                     puzzlePoolKey);
        }

        // Shorten on failure rather than refusing: a thin pool should
        // still hand over a real puzzle, just a smaller one.
        bool made = false;
        for (int length = puzzleLength; length >= 3 && !made; --length)
        {
            made = puzzleRules->generate(puzzle, length, puzzleDecoys, 4);
        }
        if (!made)
        {
            lastError = "Not enough connected compounds in this word pool for a puzzle. "
                        "Widen the JLPT filter.";
            state = GameState::Menu;
            return false;
        }
        targetWord = GameWord{};
        state = GameState::Playing;
        puzzleLoggedChain = 0;
        std::string tray;
        for (const auto &tile : puzzle.tray)
        {
            tray += tile.kanji;
        }
        matchLog().beginMatch("ChainPuzzle", "solo",
                              {{"Start", puzzle.start},
                               {"Tray", tray},
                               {"Length", std::to_string(puzzle.required)},
                               {"Par", std::to_string(puzzle.required)}});
        return true;
    }

    void completeChainPuzzleIfSolved()
    {
        if (!puzzle.solved || state != GameState::Playing)
        {
            return;
        }
        logPuzzleChain();
        matchLog().closeMatch({{"Result", "solved"},
                               {"Moves", std::to_string(puzzle.moves)},
                               {"Mistakes", std::to_string(puzzle.mistakes)}});
        if (!puzzle.chain.empty())
        {
            targetWord = GameWord{};
            targetWord.surface = puzzle.chain.front().surface;
            targetWord.reading = puzzle.chain.front().reading;
            targetWord.meaning = puzzle.chain.front().meaning;
        }
        completeRound(RoundOutcome::Win);
    }

    /* ── Kanji Solitaire (D21+D22) ── */
    std::optional<Kotoba::Solitaire::Rules> solitaireRules;
    Kotoba::Solitaire::Match solitaireMatch;
    std::set<std::string> solitaireDiscovered;
    std::string solitairePoolKey;
    std::size_t solitaireLoggedChain = 0;

    std::string solitaireTrailer() const
    {
        return std::format(" c{:.2f} h{} y{} s{}", solitaireMatch.confidence, solitaireMatch.hand.size(),
                           solitaireMatch.deck.size(), solitaireMatch.swaps);
    }

    /// Write chain entries the log has not seen. Solo plays are 'S', the
    /// on-ramp made visible in the record.
    void logSolitaireChain()
    {
        for (; solitaireLoggedChain < solitaireMatch.chain.size(); ++solitaireLoggedChain)
        {
            const auto &word = solitaireMatch.chain[solitaireLoggedChain];
            const bool solo = UnicodeConvert::detail::utf8ToUtf32(word.surface).size() == 1;
            matchLog().ply(std::format("{} {} ({}) +{}{}{}", solo ? "S" : "P", word.surface, word.reading, word.points,
                                       word.discovered ? "*" : "", solitaireTrailer()));
        }
    }

    bool startSolitaireRound()
    {
        if (solitairePoolKey != kanjiPoolKey() || !solitaireRules.has_value())
        {
            Kotoba::Jukugo::Graph graph;
            std::map<std::string, Kotoba::Jukugo::KanjiReadings> readings;
            buildCompoundData(graph, readings);

            // The on-ramp (D21): every world kanji that is ITSELF a word
            // at some JLPT level may be played alone. Reading shown
            // kun-first — the standalone word's natural voice. [H]
            std::map<std::string, Kotoba::Jukugo::PoolWord> solo;
            if (dictSearch != nullptr && dictSearch->jlpt)
            {
                const auto addSolo = [&](const std::string &kanji)
                {
                    if (solo.contains(kanji))
                    {
                        return;
                    }
                    const uint32_t level = dictSearch->jlpt->level_by_word(kanji);
                    if (level == 0)
                    {
                        return;
                    }
                    Kotoba::Jukugo::PoolWord w;
                    w.surface = kanji;
                    w.jlpt = "N" + std::to_string(level);
                    if (const auto it = readings.find(kanji); it != readings.end())
                    {
                        const auto &r = it->second;
                        w.reading = !r.kun.empty() ? r.kun.front() : (!r.on.empty() ? r.on.front() : "");
                        w.meaning = r.meanings.empty() ? "" : r.meanings.front();
                    }
                    solo.emplace(kanji, std::move(w));
                };
                for (const auto &[kanji, outs] : graph.rightOf)
                {
                    addSolo(kanji);
                }
                for (const auto &[kanji, ins] : graph.leftOf)
                {
                    addSolo(kanji);
                }
            }

            const auto seed = static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
            const std::size_t soloCount = solo.size();
            solitaireRules.emplace(std::move(graph), std::move(readings), std::move(solo), seed);
            solitairePoolKey = kanjiPoolKey();
            LOG_INFO("Solitaire: rules built, {} words, {} solo kanji for key '{}'\n",
                     solitaireRules->graph().words.size(), soloCount, solitairePoolKey);
        }

        if (!solitaireRules->deal(solitaireMatch))
        {
            lastError = "Not enough two-kanji compounds in this word pool for a match. "
                        "Widen the JLPT filter.";
            state = GameState::Menu;
            return false;
        }
        targetWord = GameWord{};
        state = GameState::Playing;
        solitaireLoggedChain = 0;
        std::string hand;
        for (const auto &tile : solitaireMatch.hand)
        {
            hand += (hand.empty() ? "" : " ") + tile.a + "|" + tile.b;
        }
        matchLog().beginMatch("KanjiSolitaire", "solo",
                              {{"Oya", solitaireMatch.table},
                               {"Hand", hand},
                               {"Yama", std::to_string(solitaireMatch.deck.size()) + " tiles"}});
        return true;
    }

    void completeSolitaireIfOver()
    {
        if (!solitaireMatch.over || state != GameState::Playing)
        {
            return;
        }
        logSolitaireChain();
        matchLog().closeMatch({{"Result", solitaireMatch.won ? "1-0" : "0-1"},
                               {"Score", std::to_string(solitaireMatch.score)},
                               {"Outcome", solitaireMatch.outcome},
                               {"Solo", std::to_string(solitaireMatch.soloPlays)}});
        if (!solitaireMatch.chain.empty())
        {
            const auto &word = solitaireMatch.chain.front();
            targetWord = GameWord{};
            targetWord.surface = word.surface;
            targetWord.reading = word.reading;
            targetWord.meaning = word.meaning;
        }
        completeRound(solitaireMatch.won ? RoundOutcome::Win : RoundOutcome::Loss);
    }

    /* ── Cloze Review (#368) ── */
    std::optional<Kotoba::Cloze::Round> clozeRound;
    int clozeChosen = -1;
    /// Provenance of the round's target: how often the player looked it up
    /// (0 when the round fell back to the plain word pool) and the line it
    /// was last met in — the result screen's "you met this here" payoff.
    int clozeLookupCount = 0;
    std::string clozeLookupContext;
    std::unique_ptr<Notes::LookupLog> reviewLog; ///< Lazy; round-start worker only.

    /** Resolve a logged word to a display candidate via JMdict. The log
     *  stores surfaces, not entry ids, so the written-form priority score
     *  picks the entry (the とき→時-not-斎 rule); the first reading and the
     *  leading glosses come along for the result card.
     */
    std::optional<Kotoba::Cloze::Candidate> resolveClozeWord(const std::string &word) const
    {
        auto ids = dictSearch->jmdict->id_by_kanji(word);
        if (ids.empty())
        {
            ids = dictSearch->jmdict->id_by_reading(word);
        }
        if (ids.empty())
        {
            return std::nullopt;
        }
        uint32_t best = ids.front();
        uint32_t bestScore = 0;
        for (const uint32_t id : ids)
        {
            const uint32_t s = dictSearch->jmdict->priority_score_by_id(id, word);
            if (s > bestScore)
            {
                best = id;
                bestScore = s;
            }
        }
        Kotoba::Cloze::Candidate cand;
        cand.surface = word;
        const auto reads = dictSearch->jmdict->reading_by_id(best);
        cand.reading = reads.empty() ? word : reads.front();
        std::string meaning;
        for (const auto &g : dictSearch->jmdict->gloss_by_id(best))
        {
            if (!meaning.empty())
            {
                meaning += "; ";
            }
            meaning += g;
            if (meaning.size() > 120)
            {
                break;
            }
        }
        if (meaning.empty())
        {
            return std::nullopt; // no gloss — no fairness check and no result card
        }
        cand.meaning = std::move(meaning);
        return cand;
    }

    /** Start a Cloze Review round (#368): pick a word from the forget queue
     *  (words looked up twice or more), find a translated Tatoeba sentence
     *  containing it as a whole token, blank it, and let word-pool words
     *  compete for the blank. Falls back to plain pool words so the mode
     *  has rounds before the log has history. Runs on the round-start
     *  worker thread — this samples and tokenizes like the Sentence
     *  Builder.
     */
    bool startClozeRound()
    {
        if (dictSearch == nullptr || !dictSearch->example || !dictSearch->jmdict)
        {
            lastError = "Cloze Review needs the dictionary and Tatoeba corpus.";
            state = GameState::Menu;
            return false;
        }

        maxAttempts = 1;
        clozeChosen = -1;
        clozeRound.reset();
        clozeLookupCount = 0;
        clozeLookupContext.clear();

        // Same tokenizer rig as the Sentence Builder (#138).
        Tokenizer::JMDictTokenizerDict tokDict(dictSearch->jmdict.get());
        Tokenizer::Options opts;
        opts.morph_recheck = dictSearch->unidict && !DictManagement::isUniDicEmpty();
        Grammar::UniDicLemmatizerSource morphSrc(dictSearch->unidict.get());
        const auto tk = Tokenizer::makeTokenizer(tokDict, opts, opts.morph_recheck ? &morphSrc : nullptr);

        // Distractor supply: the player's own word pool, shuffled without
        // bias. buildRound rejects the unfair ones, so give it plenty to
        // reject from.
        std::vector<Kotoba::Cloze::Candidate> distractors;
        {
            std::vector<std::size_t> order(wordPool.size());
            std::iota(order.begin(), order.end(), std::size_t{0});
            std::shuffle(order.begin(), order.end(), rng);
            for (const std::size_t i : order)
            {
                const GameWord &w = wordPool[i];
                const std::string &surface = w.surface.empty() ? w.reading : w.surface;
                if (surface.empty())
                {
                    continue;
                }
                distractors.push_back({surface, w.reading, w.meaning});
                if (distractors.size() >= 48)
                {
                    break;
                }
            }
        }
        if (distractors.size() < 3)
        {
            lastError = "Not enough words in the pool for distractors.";
            state = GameState::Menu;
            return false;
        }

        // Targets: the forget queue first — words looked up twice or more,
        // shuffled so the queue's head is not drilled forever — then pool
        // words, so the mode has rounds before the log has history.
        struct ClozeTarget
        {
            Kotoba::Cloze::Candidate cand;
            int lookups = 0;
            std::string context;
        };
        std::vector<ClozeTarget> targets;
        if (!reviewLog)
        {
            reviewLog = std::make_unique<Notes::LookupLog>();
        }
        {
            auto hot = reviewLog->mostLookedUp(60);
            std::erase_if(hot, [](const Notes::FrequentLookup &f) { return f.count < 2; });
            std::shuffle(hot.begin(), hot.end(), rng);
            if (hot.size() > 10)
            {
                hot.resize(10);
            }
            for (const auto &f : hot)
            {
                if (auto cand = resolveClozeWord(f.word))
                {
                    targets.push_back({std::move(*cand), f.count, reviewLog->stats(f.word).lastContext});
                }
            }
        }
        const std::size_t fromLog = targets.size();
        for (const auto &d : distractors) // already shuffled pool words
        {
            if (targets.size() >= fromLog + 10)
            {
                break;
            }
            if (!d.meaning.empty())
            {
                targets.push_back({d, 0, ""});
            }
        }

        std::size_t scanned = 0;
        for (const auto &target : targets)
        {
            auto ids = dictSearch->example->examples_for_plain_form(target.cand.surface, 60);
            // Spec 021 US3: wrong answers that resemble the target first.
            // buildRound consumes the list in order and still rejects the
            // unfair ones, so this changes what is offered, never what is
            // allowed.
            const auto lookalikesFirst = Kotoba::Cloze::preferSimilar(target.cand, distractors);
            std::shuffle(ids.begin(), ids.end(), rng);
            std::size_t tried = 0;
            for (const uint32_t id : ids)
            {
                if (tried >= 10)
                {
                    break; // this word has no usable sentence today; next word
                }
                const std::string sentence = dictSearch->example->tatoeba_example(id);
                // Cheap literal pre-check: the indices list inflected
                // occurrences too, and those can never blank the plain form.
                if (sentence.empty() || sentence.find(target.cand.surface) == std::string::npos)
                {
                    continue;
                }
                if (countUtf8Codepoints(sentence) > 48)
                {
                    continue; // a flashcard, not a wall of text
                }
                ++tried;
                ++scanned;
                const auto eng = dictSearch->example->tatoeba_translation_eng(id);
                if (eng.empty())
                {
                    continue;
                }
                const auto tokens = tk->tokenize(sentence);
                std::vector<std::string> texts;
                texts.reserve(tokens.size());
                for (const auto &tok : tokens)
                {
                    texts.push_back(tok.text);
                }
                auto round = Kotoba::Cloze::buildRound(sentence, eng.front(), target.cand, texts, lookalikesFirst, id,
                                                       nextSeed());
                if (!round)
                {
                    continue;
                }
                clozeRound = std::move(round);
                clozeLookupCount = target.lookups;
                clozeLookupContext = target.context;

                // Hover info for the rest of the sentence: the words around
                // the blank can be as unknown as the blanked one. The
                // tokenizer already matched each token to its entry, so the
                // info is exact — and it is resolved here on the worker, so
                // a hover costs nothing and the UI thread never touches the
                // database.
                for (std::size_t i = 0; i < tokens.size() && i < clozeRound->tokens.size(); ++i)
                {
                    if (!tokens[i].dict_id)
                    {
                        continue;
                    }
                    auto &info = clozeRound->tokens[i];
                    const uint32_t entryId = *tokens[i].dict_id;
                    const auto reads = dictSearch->jmdict->reading_by_id(entryId);
                    if (!reads.empty() && reads.front() != info.text)
                    {
                        info.reading = reads.front();
                    }
                    for (const auto &g : dictSearch->jmdict->gloss_by_id(entryId))
                    {
                        if (!info.meaning.empty())
                        {
                            info.meaning += "; ";
                        }
                        info.meaning += g;
                        if (info.meaning.size() > 100)
                        {
                            break;
                        }
                    }
                }

                targetWord = GameWord{};
                targetWord.surface = target.cand.surface;
                targetWord.reading = target.cand.reading;
                targetWord.meaning = target.cand.meaning;
                targetWord.source = "cloze";
                targetWord.charCount = countUtf8Codepoints(targetWord.reading);

                LOG_INFO("Cloze: round started — '{}' ({} lookups), tatoeba id {} ({} scanned)\n", target.cand.surface,
                         target.lookups, id, scanned);
                state = GameState::Playing;
                return true;
            }
        }

        LOG_INFO("Cloze: no round from {} sentences scanned ({} log words)\n", scanned, fromLog);
        lastError = "No cloze sentence came up. Try again — the review queue grows with every lookup.";
        state = GameState::Menu;
        return false;
    }

    /* ── Pattern Hunt (#353 phase 2) ── */
    std::optional<Kotoba::PatternHunt::Round> huntRound;
    int huntChosen = -1;
    std::vector<Kotoba::PatternHunt::PatternEntry> huntPool; // usable templates, built once

    /* ── Composed generator (#353): allowed-kanji window ── */
    std::set<char32_t> curriculumKanjiAllowed;
    std::string curriculumKanjiKey;

    /** #353's composed-generator predicate: every kanji in @p sentence is
     *  one the curriculum has taught. Same selection rule as the duel
     *  targets — the range applies to the pack the JLPT filter picks, and
     *  on N4 the whole N5 chart counts as review. Cached on the pool key.
     */
    bool sentenceKanjiWithinCurriculum(const std::string &sentence)
    {
        if (curriculumKanjiKey != kanjiPoolKey())
        {
            curriculumKanjiAllowed.clear();
            const auto addPack = [&](const Kotoba::Curriculum::KanjiPack &pack, bool applyRange)
            {
                for (const auto &e : pack.items)
                {
                    if (applyRange &&
                        ((lessonFrom > 0 && e.lesson < lessonFrom) || (lessonTo > 0 && e.lesson > lessonTo)))
                    {
                        continue;
                    }
                    const auto u32 = UnicodeConvert::detail::utf8ToUtf32(e.literal);
                    if (!u32.empty())
                    {
                        curriculumKanjiAllowed.insert(u32[0]);
                    }
                }
            };
            if (jlptFilter == "N5")
            {
                addPack(Kotoba::Curriculum::kanjiN5(), true);
            }
            else
            {
                addPack(Kotoba::Curriculum::kanjiN5(), false);
                addPack(Kotoba::Curriculum::kanjiN4(), true);
            }
            curriculumKanjiKey = kanjiPoolKey();
        }
        for (const char32_t cp : UnicodeConvert::detail::utf8ToUtf32(sentence))
        {
            if (cp >= 0x4E00 && cp <= 0x9FFF && curriculumKanjiAllowed.count(cp) == 0)
            {
                return false;
            }
        }
        return true;
    }

    /** Start a Pattern Hunt round: pick a template (lesson-scoped when the
     *  range matches the grammar book's 21-40 numbering — the kanji charts
     *  number 1-20, so a kanji-range setting simply does not constrain
     *  grammar), find a translated sentence containing its needle, cloze it.
     *  Runs on the round-start worker thread: LIKE scans and per-id fetches.
     */
    bool startPatternHuntRound()
    {
        if (dictSearch == nullptr || !dictSearch->example)
        {
            lastError = "Pattern Hunt needs the Tatoeba corpus.";
            state = GameState::Menu;
            return false;
        }
        if (huntPool.empty())
        {
            for (const auto &p : Kotoba::Curriculum::grammarShokyu2().patterns)
            {
                const auto needle = Kotoba::PatternHunt::needleFor(p.pattern);
                if (!needle.empty())
                {
                    huntPool.push_back(Kotoba::PatternHunt::PatternEntry{p.pattern, needle, p.lesson, p.page});
                }
            }
            LOG_INFO("PatternHunt: {} of {} book patterns are cloze-usable\n", huntPool.size(),
                     Kotoba::Curriculum::grammarShokyu2().patterns.size());
        }

        std::vector<std::size_t> targets;
        for (std::size_t i = 0; i < huntPool.size(); ++i)
        {
            const int l = huntPool[i].lesson;
            if ((lessonFrom <= 0 || l >= lessonFrom) && (lessonTo <= 0 || l <= lessonTo))
            {
                targets.push_back(i);
            }
        }
        if (targets.empty())
        {
            for (std::size_t i = 0; i < huntPool.size(); ++i)
            {
                targets.push_back(i);
            }
        }
        if (targets.empty())
        {
            lastError = "No usable grammar patterns in the pack.";
            state = GameState::Menu;
            return false;
        }

        maxAttempts = 1;
        huntChosen = -1;
        for (int draw = 0; draw < 8; ++draw)
        {
            const auto &entry = huntPool[targets[rng() % targets.size()]];
            for (const uint32_t id : dictSearch->example->examples_containing(entry.needle, 40))
            {
                const std::string sentence = dictSearch->example->tatoeba_example(id);
                if (sentence.empty())
                {
                    continue;
                }
                // Display bound: the cloze must fit a card, and a three-line
                // monster drowns the pattern it is supposed to spotlight.
                const auto cpCount = UnicodeConvert::detail::utf8ToUtf32(sentence).size();
                if (cpCount < 8 || cpCount > 42)
                {
                    continue;
                }
                if (wordSource == WordSource::Curriculum && !sentenceKanjiWithinCurriculum(sentence))
                {
                    continue; // composed generator: only taught kanji
                }
                const auto eng = dictSearch->example->tatoeba_translation_eng(id);
                if (eng.empty())
                {
                    continue;
                }
                auto round = Kotoba::PatternHunt::buildRound(sentence, eng.front(), entry, huntPool, id, nextSeed());
                if (!round)
                {
                    continue;
                }
                huntRound = std::move(round);

                // Synthesized target so scoring/persistence flow unchanged.
                targetWord = GameWord{};
                targetWord.surface = huntRound->sentence;
                targetWord.reading = huntRound->sentence;
                targetWord.meaning = huntRound->translation;
                targetWord.source = "patternhunt";
                targetWord.charCount = static_cast<int>(cpCount);

                LOG_INFO("PatternHunt: round started — pattern '{}' (lesson {}), tatoeba id {}\n",
                         huntRound->patternName, huntRound->lesson, huntRound->tatoebaId);
                state = GameState::Playing;
                return true;
            }
        }

        lastError = wordSource == WordSource::Curriculum
                        ? "No pattern sentence fit the curriculum kanji window. Widen the lessons or try again."
                        : "No sentence with a book pattern came up. Try again.";
        state = GameState::Menu;
        return false;
    }

    /* ── Sentence Builder (#351) ── */
    std::optional<Kotoba::Sentence::Round> sentenceRound;

    /// How many random translated sentences one round start scans before
    /// giving up. Tokenizing this many short sentences costs tens of
    /// milliseconds on the round-start worker thread.
    static constexpr std::size_t kSentenceSampleSize = 200;
    /// Of the recognizable words, this share must be JLPT-listed at the
    /// floor or easier for the sentence to qualify (kaiwacli --known-ratio).
    static constexpr float kSentenceKnownRatio = 0.75f;

    /// Curriculum-known lookup set (#353): goi base forms and readings.
    /// Lazy; the embedded packs are immutable, so never invalidated.
    std::unordered_set<std::string, StringHash, std::equal_to<>> curriculumKnown;

    bool tokenInCurriculum(const std::string &text)
    {
        if (curriculumKnown.empty())
        {
            for (const auto &w : Kotoba::Curriculum::vocabN4().items)
            {
                if (!w.base.empty())
                {
                    curriculumKnown.insert(w.base);
                }
                if (!w.reading.empty())
                {
                    curriculumKnown.insert(w.reading);
                }
            }
        }
        return curriculumKnown.contains(text);
    }

    /** #353: the curriculum variant of the known gate — a token counts as
     *  known when the book teaches it (goi index, surface or lemma, base
     *  form or reading) or it is N5 material, which the book assumes as
     *  review. Same ratio and lemma fallback as the JLPT gate below.
     */
    bool sentenceIsInCurriculum(const std::vector<Tokenizer::Token> &tokens)
    {
        std::size_t words = 0;
        std::size_t known = 0;
        for (const auto &tok : tokens)
        {
            if (!tok.known)
            {
                continue;
            }
            ++words;
            bool ok = tokenInCurriculum(tok.text) || dictSearch->jlpt->level_by_word(tok.text) == 5;
            if (!ok && dictSearch->unidict)
            {
                const auto entry = dictSearch->unidict->lookup_first(tok.text);
                if (entry.found && !entry.lemma.empty() && entry.lemma != tok.text)
                {
                    ok = tokenInCurriculum(entry.lemma) || dictSearch->jlpt->level_by_word(entry.lemma) == 5;
                }
            }
            known += ok ? 1 : 0;
        }
        return words != 0 && static_cast<float>(known) >= kSentenceKnownRatio * static_cast<float>(words);
    }

    /** The #138 known-ratio gate with the lemma fix: a token counts as known
     *  when its surface OR its UniDic dictionary form is JLPT-listed at the
     *  floor or an easier level (level numbers grow easier: N5=5). Surface-
     *  only lookup marked every inflected verb unknown — 食べた is not in
     *  the JLPT table, 食べる is.
     */
    bool sentenceIsAtLevel(const std::vector<Tokenizer::Token> &tokens, uint32_t floorLevel) const
    {
        std::size_t words = 0;
        std::size_t known = 0;
        for (const auto &tok : tokens)
        {
            if (!tok.known)
            {
                continue; // punctuation, numbers, OOV noise
            }
            ++words;
            uint32_t level = dictSearch->jlpt->level_by_word(tok.text);
            if (level == 0 && dictSearch->unidict)
            {
                const auto entry = dictSearch->unidict->lookup_first(tok.text);
                if (entry.found && !entry.lemma.empty() && entry.lemma != tok.text)
                {
                    level = dictSearch->jlpt->level_by_word(entry.lemma);
                }
            }
            if (level >= floorLevel)
            {
                ++known;
            }
        }
        return words != 0 && static_cast<float>(known) >= kSentenceKnownRatio * static_cast<float>(words);
    }

    /** Start a Sentence Builder round: sample translated Tatoeba sentences,
     *  keep the first one that tokenizes into a puzzle-sized tile set at the
     *  player's level. Runs on the round-start worker thread — sampling and
     *  tokenizing are far too slow for the UI thread.
     */
    bool startSentenceRound()
    {
        if (dictSearch == nullptr || !dictSearch->example || !dictSearch->jmdict || !dictSearch->jlpt)
        {
            lastError = "Sentence Builder needs the dictionary corpus.";
            state = GameState::Menu;
            return false;
        }

        maxAttempts = 1;

        // "N5".."N1" -> 5..1; anything else disables the known-ratio gate.
        uint32_t floorLevel = 0;
        if (jlptFilter.size() == 2 && jlptFilter[0] == 'N' && jlptFilter[1] >= '1' && jlptFilter[1] <= '5')
        {
            floorLevel = static_cast<uint32_t>(jlptFilter[1] - '0');
        }

        // Same tokenizer rig as kaiwacli --find-sentences (#138): JMDict for
        // segmentation, UniDic morphology when installed.
        Tokenizer::JMDictTokenizerDict tokDict(dictSearch->jmdict.get());
        Tokenizer::Options opts;
        opts.morph_recheck = dictSearch->unidict && !DictManagement::isUniDicEmpty();
        Grammar::UniDicLemmatizerSource morphSrc(dictSearch->unidict.get());
        const auto tk = Tokenizer::makeTokenizer(tokDict, opts, opts.morph_recheck ? &morphSrc : nullptr);

        std::size_t scanned = 0;
        for (const uint32_t id : dictSearch->example->random_translated_examples(kSentenceSampleSize))
        {
            const std::string sentence = dictSearch->example->tatoeba_example(id);
            if (sentence.empty())
            {
                continue;
            }
            ++scanned;
            const auto tokens = tk->tokenize(sentence);
            // Tile-count gate before the per-token JLPT work; +2 leaves room
            // for trailing punctuation tokens buildRound strips.
            if (tokens.size() < Kotoba::Sentence::kMinTiles || tokens.size() > Kotoba::Sentence::kMaxTiles + 2)
            {
                continue;
            }
            if (wordSource == WordSource::Curriculum)
            {
                // The composed generator (#353): vocabulary from the goi
                // list AND every kanji already taught by the charts.
                if (!sentenceIsInCurriculum(tokens) || !sentenceKanjiWithinCurriculum(sentence))
                {
                    continue;
                }
            }
            else if (floorLevel != 0 && !sentenceIsAtLevel(tokens, floorLevel))
            {
                continue;
            }
            const auto eng = dictSearch->example->tatoeba_translation_eng(id);
            if (eng.empty())
            {
                continue;
            }
            std::vector<std::string> texts;
            texts.reserve(tokens.size());
            for (const auto &tok : tokens)
            {
                texts.push_back(tok.text);
            }
            auto round = Kotoba::Sentence::buildRound(sentence, eng.front(), texts, id, nextSeed());
            if (!round)
            {
                continue;
            }
            sentenceRound = std::move(round);

            // Synthesized target so buildRoundRecord / scoring / persistence
            // flow unchanged through completeRound, like every other mode.
            targetWord = GameWord{};
            targetWord.surface = sentenceRound->sentence;
            targetWord.reading = sentenceRound->sentence;
            targetWord.meaning = sentenceRound->translation;
            targetWord.source = "sentence";
            targetWord.charCount = static_cast<int>(sentenceRound->tiles.size());

            LOG_INFO("SentenceBuilder: round started, {} tiles, tatoeba id {} ({} scanned)\n",
                     sentenceRound->tiles.size(), sentenceRound->tatoebaId, scanned);
            state = GameState::Playing;
            return true;
        }

        LOG_INFO("SentenceBuilder: no round from {} scanned (floor N{})\n", scanned, floorLevel);
        lastError = wordSource == WordSource::Curriculum
                        ? "No sentence within the curriculum came up. Try again — or it may be too strict a book."
                    : floorLevel != 0 ? "No sentence at this level came up. Try again or relax the JLPT filter."
                                      : "Could not pick a sentence. Is the Tatoeba corpus installed?";
        state = GameState::Menu;
        return false;
    }

    /* ── Internal helpers ── */

    /** Build a GameRound record from current state. */
    GameRound buildRoundRecord(RoundOutcome outcome) const
    {
        GameRound round{};
        round.mode = gameModeName(mode);
        round.targetReading = targetWord.reading;
        round.targetSurface = targetWord.surface;
        round.targetMeaning = targetWord.meaning;

        std::string json = "[";
        for (size_t i = 0; i < guessHistory.size(); ++i)
        {
            if (i > 0)
            {
                json += ',';
            }
            json += '"' + guessHistory[i].guess + '"';
        }
        json += ']';
        round.guessesJson = json;

        if (outcome == RoundOutcome::Win)
        {
            round.outcome = "win";
        }
        else if (outcome == RoundOutcome::Loss)
        {
            round.outcome = "loss";
        }
        else
        {
            round.outcome = "abandoned";
        }
        round.attemptsUsed = attempt;
        round.maxAttempts = maxAttempts;
        round.hintsUsed = revealCount;
        round.isBoss = bossRound;
        round.isDaily = dailyRound;
        if (dailyRound)
        {
            round.dailyDate = todayString();
        }

        auto elapsed = std::chrono::steady_clock::now() - roundStartTime;
        round.timeElapsedMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
        return round;
    }

    /** T030: Full scoring formula. */
    int computeRoundScore(const GameRound &round) const
    {
        int base_points = bossRound ? 200 : 100;
        int attempt_bonus = maxAttempts + 1 - attempt;
        double hint_mult = (round.hintsUsed == 0) ? 1.5 : 1.0;
        double streak_mult = (std::min)(1.0 + profile.currentStreak * 0.1, 3.0);
        int speed_bonus = (round.timeElapsedMs < 30000) ? 50 : 0;

        int score = static_cast<int>(base_points * attempt_bonus * hint_mult * streak_mult) + speed_bonus;

        if (dailyRound)
        {
            score = static_cast<int>(score * 1.5);
        }

        LOG_INFO("KotobaBattle: score = {} (base={}, att_bonus={}, "
                 "hint={:.1f}, streak={:.1f}, speed={}{})\n",
                 score, base_points, attempt_bonus, hint_mult, streak_mult, speed_bonus,
                 dailyRound ? ", daily 1.5x" : "");
        return score;
    }

    /** T031: Update profile stats after round. */
    void updateProfileAfterRound(RoundOutcome outcome, int points)
    {
        profile.totalGames++;
        if (outcome == RoundOutcome::Win)
        {
            profile.totalWins++;
            profile.currentStreak++;
            if (profile.currentStreak > profile.bestStreak)
            {
                profile.bestStreak = profile.currentStreak;
            }
            profile.totalXp += points;
            profile.level = computeLevel(profile.totalXp);
        }
        else
        {
            profile.totalLosses++;
            profile.currentStreak = 0;
        }
    }

    /** T040: Update daily streak on daily round completion. */
    void updateDailyStreak()
    {
        std::string today = todayString();
        bool consecutive = (!profile.lastDailyDate.empty() && profile.lastDailyDate == yesterdayString());

        profile.dailyStreak = consecutive ? profile.dailyStreak + 1 : 1;
        if (profile.dailyStreak > profile.bestDailyStreak)
        {
            profile.bestDailyStreak = profile.dailyStreak;
        }
        profile.lastDailyDate = today;
        LOG_INFO("KotobaBattle: daily streak = {} (best = {})\n", profile.dailyStreak, profile.bestDailyStreak);
    }

    /**
     * @brief T044: the word's new weight_boost, evolved from its old one.
     *
     * Two things were wrong here and both are fixed (§3.2). The weight used to
     * restart from 1.0 on every round, so the history it read was spent
     * re-deriving one coarse x2 / x0.5 verdict and the value never accumulated
     * across rounds. And it fetched the ENTIRE performance table to find a
     * single word - which, because getWeightedWords(0) asked SQLite for
     * LIMIT 0, actually fetched nothing at all, leaving the whole calculation
     * dead. It now reads the one row it needs and moves that row's weight.
     *
     * Moving rather than recomputing means a word that keeps being failed
     * keeps climbing instead of resting at 2.0, and a word answered correctly
     * for months decays toward the floor instead of sitting at 0.5 forever.
     * The clamp is what stops either end running away.
     */
    float computeNewWordWeight(int correct, int failed) const
    {
        if (!store)
        {
            return failed > 0 ? 1.5f : 1.0f;
        }

        const auto wp = store->getWordPerformance(targetWord.entryId, targetWord.reading);
        // A word never seen before has no row, and a default-constructed
        // WordPerformance carries weightBoost 1.0 - the right starting point.
        float weight = wp.weightBoost;

        const int newFailed = wp.timesFailed + failed;
        const int newCorrect = wp.timesCorrect + correct;

        if (failed > 0)
        {
            weight *= 1.6f;
        }
        else if (correct > 0)
        {
            weight *= 0.8f;
        }

        // The two standing verdicts from the original heuristic, kept because
        // they encode something the per-round move does not: a word that is
        // failed repeatedly deserves a floor, and one answered right three
        // times for every failure deserves to fall faster.
        if (newFailed >= 3)
        {
            weight = (std::max)(weight, 2.0f);
        }
        if (newCorrect >= 3 && newFailed > 0 && newCorrect >= 3 * newFailed)
        {
            weight *= 0.5f;
        }
        if (failed > 0 && weight < 1.5f)
        {
            weight = 1.5f;
        }

        return std::clamp(weight, 0.1f, 10.0f);
    }

    /** T022+T030+T031+T032+T033: Persist round, update profile and word performance. */
    void completeRound(RoundOutcome outcome)
    {
        state = GameState::RoundResult;
        lastRoundPoints = 0;
        lastRoundOutcome = outcome;

        if (!store)
        {
            return;
        }

        auto round = buildRoundRecord(outcome);
        if (outcome == RoundOutcome::Win)
        {
            round.pointsEarned = computeRoundScore(round);
            lastRoundPoints = round.pointsEarned;
        }
        store->insertRound(round);

        updateProfileAfterRound(outcome, round.pointsEarned);
        if (dailyRound)
        {
            updateDailyStreak();
        }
        store->saveProfile(profile);

        int correct = (outcome == RoundOutcome::Win) ? 1 : 0;
        int failed = (outcome == RoundOutcome::Loss) ? 1 : 0;
        float newWeight = computeNewWordWeight(correct, failed);
        store->upsertWordPerformance(targetWord.entryId, targetWord.reading, targetWord.surface, correct, failed,
                                     static_cast<float>(attempt), newWeight);

        recordReview(outcome, round.hintsUsed);
    }

    /// Both live in the Kotoba namespace so they can be tested; see
    /// kotoba_battle.hpp. These forwarders keep the call sites here short.
    static Review::Tier tierOf(GameMode m)
    {
        return reviewTierOf(m);
    }
    static Review::Grade gradeOf(RoundOutcome outcome, int attemptsUsed, int hintsUsed)
    {
        return reviewGradeOf(outcome, attemptsUsed, hintsUsed);
    }

    /**
     * @brief Record what this round says about the target word (§7).
     *
     * Two things happen, and only one of them is scheduling. The review is
     * LOGGED whatever else follows, because the retention curve that judges
     * the scheduler has to start accumulating before anyone trusts it. The
     * state is then advanced so the queue exists when selection is ready to
     * read it.
     *
     * A word with no entryId is skipped rather than stored under 0: an
     * Anki-sourced word has no dictionary identity (see GameWord), and
     * lumping all of them into one row is the exact failure review_state was
     * keyed on the entry id to avoid.
     */
    void recordReview(RoundOutcome outcome, int hintsUsed)
    {
        if (targetWord.entryId == 0)
        {
            return;
        }

        const auto now = std::int64_t{std::time(nullptr)};
        const Review::Tier tier = tierOf(mode);
        const Review::Grade grade = gradeOf(outcome, attempt, hintsUsed);

        auto existing = store->loadReviewState(targetWord.entryId);
        KotobaStore::ReviewRow row;
        if (existing)
        {
            row = *existing;
        }
        else
        {
            // First time this word has been scheduled. Open from what the
            // lookup log already knows about it rather than from a constant
            // (§5.2) - the learner has usually met it while reading, and how
            // hard it proved then beats a default of 2.5.
            row.entryId = targetWord.entryId;
            row.surface = targetWord.surface;
            row.reading = targetWord.reading;
            row.state = Review::seedFromLookups(lookupHistoryFor(targetWord.surface));
        }

        KotobaStore::ReviewEvent event;
        event.entryId = row.entryId;
        event.reviewedAtUnix = now;
        event.mode = gameModeName(mode);
        event.tier = tier;
        event.grade = grade;
        event.intervalDaysTested = row.state.intervalDays;
        event.easeBefore = row.state.ease;
        store->logReview(event);

        row.state = Review::review(row.state, grade, tier);
        row.lastReviewedUnix = now;
        row.dueUnix = now + static_cast<std::int64_t>(row.state.intervalDays * 86400.0);
        row.graduated = Review::isGraduated(row.state);
        store->saveReviewState(row);
    }

    /// What the lookup log knows about a word before its first review. Empty
    /// when the log is unavailable, which seeds the default - the same answer
    /// a deck tool would give.
    Review::LookupHistory lookupHistoryFor(const std::string &surface)
    {
        Review::LookupHistory history;
        if (surface.empty())
        {
            return history;
        }
        try
        {
            if (!reviewLog)
            {
                reviewLog = std::make_unique<Notes::LookupLog>();
            }
            const auto stats = reviewLog->stats(surface);
            history.count = stats.count;
            history.distinctDays = stats.distinctDays;
        }
        catch (const std::exception &e)
        {
            LOG_DEBUG("KotobaBattle: lookup history unavailable for seeding: {}\n", e.what());
        }
        return history;
    }

    /* ── startRound helpers ── */

    /** Initialize crossword round. Returns false on failure. */
    bool startCrosswordRound()
    {
        if (wordPool.size() < 8)
        {
            lastError = "Need at least 8 words for crossword. "
                        "Add more vocabulary or lower filters.";
            state = GameState::Menu;
            return false;
        }

        std::vector<GameWord> freshPool;
        freshPool.reserve(wordPool.size());
        for (const auto &w : wordPool)
        {
            if (!usedReadings.contains(w.reading))
            {
                freshPool.push_back(w);
            }
        }

        if (freshPool.size() < 8)
        {
            LOG_INFO("KotobaBattle: crossword used-words reset "
                     "({} fresh < 8, pool={})\n",
                     freshPool.size(), wordPool.size());
            usedReadings.clear();
            freshPool = wordPool;
        }
        else
        {
            LOG_INFO("KotobaBattle: crossword fresh pool {}/{} "
                     "({} already used)\n",
                     freshPool.size(), wordPool.size(), usedReadings.size());
        }

        int gw = 5;
        int gh = 5;
        if (freshPool.size() < 15)
        {
            gw = 4;
            gh = 4;
        }
        else if (freshPool.size() > 30)
        {
            gw = 6;
            gh = 6;
        }
        int target = (std::min)(8, static_cast<int>(freshPool.size()) / 2);
        if (target < 4)
        {
            target = 4;
        }

        crossword = generateGrid(freshPool, gw, gh, target, 1000);
        if (crossword.placements.empty())
        {
            lastError = "Could not generate crossword from current pool. "
                        "Try adding more words.";
            state = GameState::Menu;
            return false;
        }

        for (const auto &pl : crossword.placements)
        {
            usedReadings.insert(pl.word.reading);
        }

        targetWord = crossword.placements[0].word;
        meaningClue = targetWord.meaning;
        maxAttempts = 99;
        state = GameState::Playing;

        LOG_INFO("KotobaBattle: crossword started -- {}x{}, {} words "
                 "[{}/{} used]\n",
                 gw, gh, crossword.placements.size(), usedReadings.size(), wordPool.size());
        for (size_t pi = 0; pi < crossword.placements.size(); ++pi)
        {
            const auto &pl = crossword.placements[pi];
            LOG_INFO("KotobaBattle: crossword[{}] reading='{}' surface='{}' "
                     "meaning='{}' jlpt={} row={} col={} dir={}\n",
                     pi, pl.word.reading, pl.word.surface, pl.word.meaning, pl.word.jlptLevel, pl.row, pl.col,
                     pl.dir == Direction::Horizontal ? "H" : "V");
        }
        return true;
    }

    /** Build filtered candidate word list for startRound. */
    std::vector<GameWord *> buildCandidates(GameMode m)
    {
        std::vector<GameWord *> candidates;
        for (auto &w : wordPool)
        {
            if (m == GameMode::MeaningClue && w.meaning.empty())
            {
                continue;
            }
            candidates.push_back(&w);
        }

        if (!usedReadings.empty())
        {
            std::vector<GameWord *> fresh;
            for (auto *w : candidates)
            {
                if (!usedReadings.contains(w->reading))
                {
                    fresh.push_back(w);
                }
            }
            if (fresh.empty())
            {
                usedReadings.clear();
                LOG_INFO("KotobaBattle: used-words set cleared (pool exhausted)\n");
            }
            else
            {
                LOG_INFO("KotobaBattle: fresh pool {}/{} ({} already used)\n", fresh.size(), candidates.size(),
                         usedReadings.size());
                candidates = std::move(fresh);
            }
        }

        if (m == GameMode::KanjiReveal)
        {
            std::vector<GameWord *> kanjiCands;
            for (auto *w : candidates)
            {
                if (hasKanji(w->surface))
                {
                    kanjiCands.push_back(w);
                }
            }
            if (!kanjiCands.empty())
            {
                candidates = std::move(kanjiCands);
            }
        }

        return candidates;
    }

    /**
     * @brief The performance table indexed the way words are actually
     *        identified: by entry id, with the reading only as a fallback.
     *
     * Two maps rather than one because there are genuinely two kinds of row.
     * A row with an entry id is about one word. A row with entry id 0 is
     * either an Anki word with no dictionary identity or a leftover from
     * before schema 5, and for those the reading is the only handle there is.
     * Looking up by reading alone - which is what this used to do - gave 急,
     * 球, 給, 旧 and 九 one shared history.
     */
    struct PerfIndex
    {
        std::unordered_map<std::uint32_t, WordPerformance> byEntry;
        std::unordered_map<std::string, WordPerformance, StringHash, std::equal_to<>> byReading;

        const WordPerformance *find(const GameWord &word) const
        {
            if (word.entryId != 0)
            {
                if (auto it = byEntry.find(word.entryId); it != byEntry.end())
                {
                    return &it->second;
                }
            }
            if (auto it = byReading.find(word.reading); it != byReading.end())
            {
                return &it->second;
            }
            return nullptr;
        }
    };

    /**
     * @brief What the scheduler says about each word, ready for selection.
     *
     * The multiplier is the entire connection between the SM-2 state written
     * after every round and the word the next round actually asks about.
     * Without it the schedule is a table nobody reads.
     *
     * Both directions matter. A due word is pulled forward, harder the longer
     * it has been waiting, because an overdue word is the one at real risk of
     * being lost. A word scheduled into the future is pushed DOWN, which is
     * the half a weighted draw could never express: word_performance can rank
     * words by how badly they have gone, but it has no way to say "not yet",
     * and asking a word the day after it was answered correctly is how a
     * review system wastes the learner's time.
     *
     * Suppression is deliberately partial rather than a hard exclusion. The
     * game has to stay playable when nothing is due and a filter has already
     * cut the pool down - a round that refuses to start is worse than a round
     * that asks slightly early.
     */
    struct ScheduleIndex
    {
        std::unordered_map<std::uint32_t, std::int64_t> dueAt; ///< non-graduated only
        std::int64_t now = 0;

        /// Multiplier for `word`, 1.0 when the scheduler has no opinion.
        double multiplier(const GameWord &word) const
        {
            if (word.entryId == 0)
            {
                return 1.0; // no dictionary identity, so never scheduled
            }
            const auto it = dueAt.find(word.entryId);
            if (it == dueAt.end())
            {
                return 1.0; // never reviewed, or graduated out of the queue
            }

            const double daysLate = static_cast<double>(now - it->second) / 86400.0;
            if (daysLate < 0.0)
            {
                // Scheduled, not yet due. Approaching its date lifts it back
                // toward neutral so a word does not go from invisible to
                // urgent overnight.
                const double daysEarly = -daysLate;
                return std::clamp(0.9 - daysEarly * 0.05, 0.25, 0.9);
            }
            // Due. 3x on the day, rising to 6x about three weeks overdue.
            return std::clamp(3.0 + daysLate * 0.15, 3.0, 6.0);
        }
    };

    /** Compute adaptive weight for a single candidate word. */
    double computeCandidateWeight(const GameWord &word, const PerfIndex &perfMap, const ScheduleIndex &schedule) const
    {
        double w = schedule.multiplier(word);
        if (const WordPerformance *perf = perfMap.find(word))
        {
            const auto &wp = *perf;
            if (wp.timesFailed >= 3)
            {
                w *= 2.0;
            }
            if (!wp.lastShown.empty())
            {
                int diff = parseDateToDays(todayString()) - parseDateToDays(wp.lastShown);
                if (diff > 14)
                {
                    w *= 1.5;
                }
            }
            if (wp.timesCorrect >= 3 && wp.timesFailed > 0 && wp.timesCorrect >= 3 * wp.timesFailed)
            {
                w *= 0.5;
            }
        }
        else
        {
            w *= 1.2; // never-seen word boost
        }

        // T043: Difficulty scaling for high-performing players
        if (float winRate = (profile.totalGames > 0)
                                ? static_cast<float>(profile.totalWins) / static_cast<float>(profile.totalGames)
                                : 0.0f;
            profile.currentStreak >= 10 || winRate > 0.8f)
        {
            if (word.charCount >= 4)
            {
                w *= 1.5;
            }
            if (word.jlptLevel == "N1" || word.jlptLevel == "N2")
            {
                w *= 1.3;
            }
        }

        return (std::max)(w, 0.1);
    }

    /** Select target word using boss selection or adaptive weighting. */
    void selectTargetWord(std::vector<GameWord *> &candidates)
    {
        if (bossRound && candidates.size() > 1)
        {
            std::sort(candidates.begin(), candidates.end(),
                      [](const GameWord *a, const GameWord *b) { return a->charCount > b->charCount; });
            size_t topN = (std::max)(size_t{1}, candidates.size() / 4);
            std::uniform_int_distribution<size_t> bossDist(0, topN - 1);
            targetWord = *candidates[bossDist(rng)];
            return;
        }

        PerfIndex perfMap;
        if (store)
        {
            // The whole table, deliberately: every candidate needs its row, so
            // this is one query rather than one per candidate. It is also the
            // call that returned nothing at all until getWeightedWords stopped
            // asking SQLite for LIMIT 0.
            auto perfs = store->getWeightedWords(0);
            for (auto &wp : perfs)
            {
                if (wp.entryId != 0)
                {
                    perfMap.byEntry[wp.entryId] = std::move(wp);
                }
                else
                {
                    perfMap.byReading[wp.reading] = std::move(wp);
                }
            }
        }

        // The schedule, both halves of it (docs/REPETITION-DESIGN.md §8 step 5).
        // Due words are pulled forward and words scheduled into the future are
        // held back; see ScheduleIndex for why the second half is the point.
        ScheduleIndex schedule;
        schedule.now = std::int64_t{std::time(nullptr)};
        if (store)
        {
            for (const auto &entry : store->reviewSchedule())
            {
                if (!entry.graduated)
                {
                    schedule.dueAt[entry.entryId] = entry.dueUnix;
                }
            }
        }

        std::vector<double> weights(candidates.size());
        int dueCount = 0;
        for (size_t i = 0; i < candidates.size(); ++i)
        {
            weights[i] = computeCandidateWeight(*candidates[i], perfMap, schedule);
            if (const auto it = schedule.dueAt.find(candidates[i]->entryId);
                it != schedule.dueAt.end() && it->second <= schedule.now)
            {
                ++dueCount;
            }
        }

        std::discrete_distribution<size_t> dist(weights.begin(), weights.end());
        size_t chosenIdx = dist(rng);
        targetWord = *candidates[chosenIdx];
        LOG_INFO("KotobaBattle: weighted selection -- chose index {} (weight={:.2f}) "
                 "from {} candidates, {} of them due for review\n",
                 chosenIdx, weights[chosenIdx], candidates.size(), dueCount);
    }

    /* ── submitGuess helpers ── */

    /** Resolve effective target and length for the current mode. */
    struct EffectiveTarget
    {
        std::string target;
        int length = 0;
        std::string error;
    };

    EffectiveTarget resolveEffectiveTarget(std::string_view /*normalized*/, int guessLen) const
    {
        std::string effectiveTarget = targetWord.reading;
        int effectiveLen = targetWord.charCount;

        if (mode != GameMode::MeaningClue)
        {
            if (guessLen != effectiveLen)
            {
                return {{}, 0, std::format("Guess must be {} characters.", effectiveLen)};
            }
            return {effectiveTarget, effectiveLen, {}};
        }

        std::string stem = stripOkurigana(targetWord.reading, targetWord.surface);
        int stemLen = countUtf8Codepoints(stem);

        if (guessLen == stemLen && stem != targetWord.reading)
        {
            return {stem, stemLen, {}};
        }
        if (guessLen == effectiveLen)
        {
            return {effectiveTarget, effectiveLen, {}};
        }

        std::string err = stem != targetWord.reading
                              ? std::format("Guess must be {} or {} characters.", effectiveLen, stemLen)
                              : std::format("Guess must be {} characters.", effectiveLen);
        return {{}, 0, err};
    }

    /** Check if a normalized reading exists in the word pool or dictionary. */
    bool isWordInPool(const std::string &normalized) const
    {
        for (const auto &w : wordPool)
        {
            if (w.reading == normalized)
            {
                return true;
            }
        }
        if (dictSearch && dictSearch->jmdict)
        {
            auto ids = dictSearch->jmdict->id_by_reading(normalized);
            if (!ids.empty())
            {
                return true;
            }
        }
        return false;
    }

    /* ── reloadWordPool helpers ── */

    /** Convert an AcStudyItem into a GameWord. */
    static GameWord convertAnkiItem(const AcStudyItem &item)
    {
        GameWord gw;
        gw.surface = item.surface ? item.surface : "";
        gw.reading = item.reading ? item.reading : "";
        gw.meaning = item.meaning ? item.meaning : "";
        gw.exampleJa = item.example_ja ? item.example_ja : "";
        gw.exampleEn = item.example_en ? item.example_en : "";
        gw.jlptLevel = item.jlpt_level ? item.jlpt_level : "";
        gw.source = "anki";
        gw.sourceId = item.anki_note_id;

        if (!gw.reading.empty())
        {
            gw.reading = sanitizeReading(gw.reading);
            gw.reading = KanaProc::katakanaToHiragana(gw.reading);
        }

        gw.charCount = countUtf8Codepoints(gw.reading);
        return gw;
    }

    /** Load words from AnkiConnect into wordPool. */
    void loadAnkiPool()
    {
        if (!ankiCtx)
        {
            return;
        }

        AcSessionConfig cfg{};
        cfg.seed = 0;
        cfg.limit = 0;
        cfg.deck_filter = deckFilter.empty() ? nullptr : deckFilter.c_str();
        cfg.tag_filter = nullptr;

        LOG_INFO("KotobaBattle: querying Anki items \u2014 deck_filter={}\n",
                 cfg.deck_filter ? cfg.deck_filter : "(all)");

        int totalAll = ac_get_item_count(ankiCtx, nullptr);
        int totalDeck = cfg.deck_filter ? ac_get_item_count(ankiCtx, cfg.deck_filter) : totalAll;
        LOG_INFO("KotobaBattle: DB has {} total items, {} matching deck filter\n", totalAll, totalDeck);

        int count = 0;
        if (AcStudyItem *items = ac_get_session_items(ankiCtx, &cfg, &count); items && count > 0)
        {
            for (int i = 0; i < count; ++i)
            {
                wordPool.push_back(convertAnkiItem(items[i]));
            }
            ac_free_items(items, count);
        }
        LOG_INFO("KotobaBattle: {} words from AnkiConnect\n", wordPool.size());

        if (wordPool.empty() && totalAll > 0 && cfg.deck_filter)
        {
            logAnkiDiagnostic();
        }
    }

    /** Diagnostic: log sample deck names when pool is unexpectedly empty. */
    void logAnkiDiagnostic()
    {
        AcSessionConfig cfgAll{};
        cfgAll.seed = 1;
        cfgAll.limit = 5;
        cfgAll.deck_filter = nullptr;
        cfgAll.tag_filter = nullptr;
        int sampleCount = 0;
        AcStudyItem *sample = ac_get_session_items(ankiCtx, &cfgAll, &sampleCount);
        if (sample && sampleCount > 0)
        {
            for (int i = 0; i < sampleCount; ++i)
            {
                LOG_INFO("KotobaBattle: DB sample[{}] deck=\"{}\" surface=\"{}\"\n", i,
                         sample[i].deck ? sample[i].deck : "<null>", sample[i].surface ? sample[i].surface : "<null>");
            }
            ac_free_items(sample, sampleCount);
        }
    }

    /** Load a single JLPT word with JMDict details into wordPool. */
    void loadJlptWord(uint32_t wid, uint32_t lvl, bool hasPosFilter, const std::unordered_set<uint32_t> &posAllowedIds)
    {
        std::string surf = dictSearch->jlpt->get_word_by_id(wid);
        if (surf.empty())
        {
            return;
        }

        auto entryIds = dictSearch->jmdict->id_by_kanji(surf);
        if (entryIds.empty())
        {
            entryIds = dictSearch->jmdict->id_by_reading(surf);
        }

        std::string reb;
        std::string glos;
        uint32_t chosenEid = 0; // the entry the word was built from (spec 021)
        for (auto eid : entryIds)
        {
            if (hasPosFilter && !posAllowedIds.contains(eid))
            {
                continue;
            }
            auto readings = dictSearch->jmdict->reading_by_id(eid);
            auto glosses = dictSearch->jmdict->gloss_by_id(eid);
            if (!readings.empty())
            {
                reb = readings.front();
            }
            if (!glosses.empty())
            {
                glos = glosses.front();
            }
            chosenEid = eid;
            break;
        }

        if (excludeLoanWords && ((!reb.empty() && isAllKatakana(reb)) || isAllKatakana(surf)))
        {
            return;
        }

        GameWord gw;
        gw.surface = surf;
        gw.source = "jlpt";
        gw.sourceId = static_cast<int64_t>(wid);
        gw.jlptLevel = std::format("N{}", lvl);
        gw.reading = reb.empty() ? KanaProc::katakanaToHiragana(surf) : KanaProc::katakanaToHiragana(reb);
        gw.meaning = glos;
        gw.charCount = countUtf8Codepoints(gw.reading);
        // Identity for the relationship games (spec 021): which entry this
        // word IS, taken from the entry the loop above settled on, never
        // re-derived from the surface. `kinds` is deliberately NOT filled
        // here: one POS query per pool word pushed first boot past the UI
        // suite's 9 s menu wait, and only the two relationship modes need it
        // - they resolve kinds for their own candidates when they build them.
        gw.entryId = chosenEid;
        wordPool.push_back(std::move(gw));
    }

    /** Build POS whitelist from JMDict. */
    std::unordered_set<uint32_t> buildPosWhitelist() const
    {
        std::unordered_set<uint32_t> posAllowedIds;
        auto allPosValues = dictSearch->jmdict->all_possible_pos_values();
        for (const auto &tag : allPosValues)
        {
            if (!posMatches(tag, posFilter))
            {
                continue;
            }
            auto ids = dictSearch->jmdict->id_by_pos(tag);
            for (auto id : ids)
            {
                posAllowedIds.insert(id);
            }
        }
        LOG_INFO("KotobaBattle: POS filter matched {} entry IDs\n", posAllowedIds.size());
        return posAllowedIds;
    }

    /** Load words from Dictionary (JLPT+JMDict) into wordPool. */
    void loadDictionaryPool()
    {
        if (!dictSearch || !dictSearch->jlpt || !dictSearch->jmdict)
        {
            return;
        }

        uint32_t level = 0;
        if (jlptFilter.size() >= 2 && jlptFilter[0] == 'N')
        {
            int parsed = jlptFilter[1] - '0';
            if (parsed >= 1 && parsed <= 5)
            {
                level = static_cast<uint32_t>(parsed);
            }
        }

        bool hasPosFilter = (posFilter != PartOfSpeech::All);
        std::unordered_set<uint32_t> posAllowedIds;
        if (hasPosFilter)
        {
            posAllowedIds = buildPosWhitelist();
        }

        struct JlptEntry
        {
            uint32_t wid;
            uint32_t level;
        };
        std::vector<JlptEntry> allIds;

        std::vector<uint32_t> levels;
        if (level > 0)
        {
            levels.push_back(level);
        }
        else
        {
            for (uint32_t lv = 1; lv <= 5; ++lv)
            {
                levels.push_back(lv);
            }
        }

        for (uint32_t lv : levels)
        {
            auto wordIds = dictSearch->jlpt->get_words(lv);
            for (uint32_t wid : wordIds)
            {
                allIds.push_back({wid, lv});
            }
        }

        // The pool order is not cosmetic: buildGraph keeps the FIRST pool
        // word for a kanji pair, so this shuffle decides which words the
        // compound games are played with. Clock-seeded, it also made every
        // Jukugo deal irreproducible even when the deal itself was seeded —
        // which is why naming the deal alone did not stop the bridge test
        // from flaking (#379).
        std::shuffle(allIds.begin(), allIds.end(), poolShuffleRng());
        LOG_INFO("KotobaBattle: {} JLPT IDs collected, loading all\n", allIds.size());

        for (const auto &entry : allIds)
        {
            loadJlptWord(entry.wid, entry.level, hasPosFilter, posAllowedIds);
        }

        LOG_INFO("KotobaBattle: {} words from Dictionary (JLPT+JMDict)\n", wordPool.size());
    }

    /** Load the curriculum goi pack (#353) into wordPool: the book's
     *  headwords (markers stripped) with the printed furigana as the
     *  answer reading and a JMDict gloss as the clue. The goi index has no
     *  lesson grouping, so the whole book is the pool — the lesson range
     *  scopes the KANJI games, not this one.
     */
    void loadCurriculumPool()
    {
        const auto &pack = Kotoba::Curriculum::vocabN4();
        for (std::size_t i = 0; i < pack.items.size(); ++i)
        {
            const auto &w = pack.items[i];
            if (w.base.empty())
            {
                continue;
            }
            if (excludeLoanWords && (isAllKatakana(w.base) || (!w.reading.empty() && isAllKatakana(w.reading))))
            {
                continue;
            }

            GameWord gw;
            gw.surface = w.base;
            gw.reading = KanaProc::katakanaToHiragana(w.reading.empty() ? w.base : w.reading);
            gw.jlptLevel = "N4";
            gw.source = "curriculum";
            gw.sourceId = static_cast<int64_t>(i);
            if (dictSearch && dictSearch->jmdict)
            {
                auto entryIds = dictSearch->jmdict->id_by_kanji(w.base);
                if (entryIds.empty())
                {
                    entryIds = dictSearch->jmdict->id_by_reading(w.base);
                }
                if (!entryIds.empty())
                {
                    auto glosses = dictSearch->jmdict->gloss_by_id(entryIds.front());
                    if (!glosses.empty())
                    {
                        gw.meaning = glosses.front();
                    }
                }
            }
            gw.charCount = countUtf8Codepoints(gw.reading);
            wordPool.push_back(std::move(gw));
        }
        LOG_INFO("KotobaBattle: {} words from curriculum pack '{}'\n", wordPool.size(), pack.source);
    }

    /** Apply length, kana, dedup, and JLPT filters to wordPool. */
    /**
     * @brief Put every DUE word back in the pool, level filter or not.
     *
     * The pool is built from one JLPT level and then filtered, all before
     * selection runs - so the scheduler could only ever reorder words the
     * filter had already allowed. A word that went overdue while the learner
     * was working at a different level simply never came up again, which is
     * the one failure a review system exists to prevent.
     *
     * Only words the scheduler actually knows about are admitted, so this
     * cannot smuggle in arbitrary vocabulary: something has to have been
     * played once for it to be here at all. ReviewRow already carries the
     * surface and reading, so no extra query is needed.
     */
    void admitDueWords()
    {
        if (!store)
        {
            return;
        }
        const auto now = std::int64_t{std::time(nullptr)};
        const auto due = store->dueForReview(now, 0);
        if (due.empty())
        {
            return;
        }

        std::unordered_set<std::uint32_t> present;
        std::unordered_set<std::string, StringHash, std::equal_to<>> presentReadings;
        for (const auto &w : wordPool)
        {
            if (w.entryId != 0)
            {
                present.insert(w.entryId);
            }
            presentReadings.insert(w.reading);
        }

        int added = 0;
        for (const auto &row : due)
        {
            if (row.entryId == 0 || row.reading.empty() || present.contains(row.entryId))
            {
                continue;
            }
            // The reading is the pool's own identity key (filterPool
            // de-duplicates on it), so a clash would produce two words the
            // rest of the engine cannot tell apart.
            if (!presentReadings.insert(row.reading).second)
            {
                continue;
            }
            if (dictSearch != nullptr && dictSearch->jmdict && dictSearch->jmdict->allSensesHidden(row.entryId))
            {
                continue;
            }

            GameWord gw;
            gw.surface = row.surface.empty() ? row.reading : row.surface;
            gw.reading = row.reading;
            gw.source = "due";
            gw.entryId = row.entryId;
            gw.charCount = countUtf8Codepoints(gw.reading);
            if (dictSearch != nullptr && dictSearch->jmdict)
            {
                const auto glosses = dictSearch->jmdict->gloss_by_id(row.entryId);
                if (!glosses.empty())
                {
                    gw.meaning = glosses.front();
                }
            }
            wordPool.push_back(std::move(gw));
            ++added;
        }
        if (added > 0)
        {
            LOG_INFO("KotobaBattle: {} due word(s) admitted from outside the level filter\n", added);
        }
    }

    void filterPool()
    {
        size_t preFilterCount = wordPool.size();

        wordPool.erase(std::remove_if(wordPool.begin(), wordPool.end(), [this](const GameWord &w)
                                      { return w.charCount < wordLenMin || w.charCount > wordLenMax; }),
                       wordPool.end());

        wordPool.erase(
            std::remove_if(wordPool.begin(), wordPool.end(), [](const GameWord &w) { return !isAllKana(w.reading); }),
            wordPool.end());

        {
            std::unordered_set<std::string, StringHash, std::equal_to<>> seen;
            wordPool.erase(std::remove_if(wordPool.begin(), wordPool.end(),
                                          [&seen](const GameWord &w)
                                          {
                                              auto [_, inserted] = seen.insert(w.reading);
                                              return !inserted;
                                          }),
                           wordPool.end());
        }

        if (!jlptFilter.empty() && wordSource == WordSource::Anki)
        {
            wordPool.erase(std::remove_if(wordPool.begin(), wordPool.end(), [this](const GameWord &w)
                                          { return !w.jlptLevel.empty() && w.jlptLevel != jlptFilter; }),
                           wordPool.end());
        }

        // Words whose every sense the settings hide. gloss_by_id falls back
        // to the unfiltered list rather than show a word with no meaning -
        // right for a dictionary, wrong here, because a game can simply
        // choose another word instead of displaying the sense that was
        // filtered. Only entries with a dictionary identity can be judged.
        if (dictSearch != nullptr && dictSearch->jmdict)
        {
            const size_t beforeSenses = wordPool.size();
            wordPool.erase(std::remove_if(wordPool.begin(), wordPool.end(), [this](const GameWord &w)
                                          { return w.entryId != 0 && dictSearch->jmdict->allSensesHidden(w.entryId); }),
                           wordPool.end());
            if (beforeSenses != wordPool.size())
            {
                LOG_INFO("KotobaBattle: {} word(s) dropped - every sense hidden by "
                         "dictionary.senses.hide\n",
                         beforeSenses - wordPool.size());
            }
        }

        LOG_INFO("KotobaBattle: filter \u2014 {} \u2192 {} words\n", preFilterCount, wordPool.size());

        // Log pool composition by character count
        std::unordered_map<int, int> ccHist;
        for (const auto &w : wordPool)
        {
            ccHist[w.charCount]++;
        }
        std::string hist;
        for (const auto &[cc, n] : ccHist)
        {
            if (!hist.empty())
            {
                hist += ", ";
            }
            hist += std::format("{}ch={}", cc, n);
        }
        LOG_INFO("KotobaBattle: pool breakdown: {}\n", hist);
    }

    /** Determine word pool source string and reset used-words tracker. */
    void updatePoolMetadata()
    {
        usedReadings.clear();

        bool hasAnki = false;
        bool hasDict = false;
        for (const auto &w : wordPool)
        {
            if (w.source == "anki")
            {
                hasAnki = true;
            }
            if (w.source == "jlpt")
            {
                hasDict = true;
            }
        }

        if (hasAnki && hasDict)
        {
            wordPoolSource = "mixed";
        }
        else if (hasAnki)
        {
            wordPoolSource = "anki";
        }
        else if (hasDict)
        {
            wordPoolSource = "dictionary";
        }
        else
        {
            wordPoolSource = "empty";
        }
    }
};

/** Format feedback array as comma-separated OK/WP/NO string for logging. */
static std::string formatFeedbackLog(const std::vector<CharFeedback> &feedback)
{
    std::string fb;
    for (auto f : feedback)
    {
        if (!fb.empty())
        {
            fb += ',';
        }
        if (f == CharFeedback::Correct)
        {
            fb += "OK";
        }
        else if (f == CharFeedback::WrongPosition)
        {
            fb += "WP";
        }
        else if (f == CharFeedback::NotInWord)
        {
            fb += "NO";
        }
        else
        {
            fb += "??";
        }
    }
    return fb;
}

/* ══════════════════════════ Lifecycle ═══════════════════════════════════ */

KotobaBattle::KotobaBattle() : pImpl(std::make_unique<Impl>())
{
} // NOSONAR — Impl is incomplete in header; in-class init not possible
KotobaBattle::~KotobaBattle() = default;

KotobaBattle &KotobaBattle::get()
{
    static KotobaBattle instance; // NOSONAR — Meyer's singleton for thread-safe lazy init
    return instance;
}

/* T018 */
bool KotobaBattle::init(AcHandle ankiCtx, Search::DictSearch *sharedDict)
{
    LOG_INFO("KotobaBattle::init()\n");
    pImpl->ankiCtx = ankiCtx;
    pImpl->state = GameState::Menu;

    // Persistence layer
    try
    {
        auto ankiDbPath =
            (std::filesystem::path(Settings::getMainDatabasePath()).parent_path() / "ankiconnect.db3").string();
        LOG_INFO("KotobaBattle: using DB path: {}\n", ankiDbPath);
        pImpl->store = std::make_unique<KotobaStore>(ankiDbPath);
        pImpl->store->migrate();
        pImpl->profile = pImpl->store->loadProfile();
        pImpl->badges = pImpl->store->loadBadges();
        LOG_INFO("KotobaBattle: profile loaded — level {}, XP {}\n", pImpl->profile.level, pImpl->profile.totalXp);
    }
    catch (const std::exception &e) // NOSONAR — multiple exception types (SQLite, filesystem)
    {
        LOG_INFO("KotobaBattle: store init failed: {}\n", e.what());
    }

    // DictSearch: reuse shared instance if provided, else create own
    if (sharedDict)
    {
        pImpl->dictSearch = sharedDict;
        LOG_INFO("KotobaBattle: using shared DictSearch\n");
    }
    else
    {
        try
        {
            pImpl->ownedDictSearch = std::make_unique<Search::DictSearch>();
            pImpl->dictSearch = pImpl->ownedDictSearch.get();
        }
        catch (const std::exception &e) // NOSONAR — multiple exception types possible
        {
            LOG_INFO("KotobaBattle: DictSearch not available ({})\n", e.what());
        }
    }

    // Build initial word pool
    reloadWordPool();
    return true;
}

/* T018 */
void KotobaBattle::shutdown()
{
    LOG_INFO("KotobaBattle::shutdown()\n");
    if (pImpl->store)
    {
        pImpl->store->saveProfile(pImpl->profile);
    }

    pImpl->wordPool.clear();
    pImpl->guessHistory.clear();
    pImpl->ownedDictSearch.reset();
    pImpl->dictSearch = nullptr;
    pImpl->store.reset();
    pImpl->state = GameState::Menu;
}

/* ══════════════════════════ Game Flow ═══════════════════════════════════ */

/* T019 + T020 */
bool KotobaBattle::startRound(GameMode mode)
{
    LOG_INFO("KotobaBattle::startRound()\n");
    // Before anything can fail: a refused round is still a new round as far
    // as a shell's local state is concerned.
    ++pImpl->roundOrdinal;
    pImpl->mode = mode;
    pImpl->guessHistory.clear();
    pImpl->attempt = 0;
    pImpl->maxAttempts = 6;
    pImpl->bossRound = false;
    pImpl->dailyRound = false;
    pImpl->lastError.clear();
    pImpl->lastRoundPoints = 0;
    pImpl->lastRoundOutcome = RoundOutcome::InProgress;
    pImpl->revealCount = 0;
    pImpl->revealedKanji.clear();
    pImpl->roundStartTime = std::chrono::steady_clock::now();

    // T032: Boss word every 5 consecutive wins
    if (pImpl->profile.currentStreak > 0 && pImpl->profile.currentStreak % 5 == 0)
    {
        pImpl->bossRound = true;
        LOG_INFO("KotobaBattle: BOSS ROUND! (streak = {})\n", pImpl->profile.currentStreak);
    }

    // Kanji Duel builds its own pool from KANJIDIC x KanjiVG — the word
    // pool and its emptiness are irrelevant to it, so it branches before
    // both the pool reload and the empty-pool gate.
    if (mode == GameMode::KanjiDuel)
    {
        return pImpl->startKanjiDuelRound();
    }
    if (mode == GameMode::KanjiForge)
    {
        return pImpl->startKanjiForgeRound();
    }
    // Sentence Builder draws from Tatoeba, not the word pool.
    if (mode == GameMode::SentenceBuilder)
    {
        return pImpl->startSentenceRound();
    }
    // Pattern Hunt draws from the grammar pack x Tatoeba.
    if (mode == GameMode::PatternHunt)
    {
        return pImpl->startPatternHuntRound();
    }
    // Gairaigo pairs JMdict entries; no word pool involved.
    if (mode == GameMode::Gairaigo)
    {
        return pImpl->startGairaigoRound();
    }
    // Sounds the Same builds homophone groups straight from JMdict (spec 021).
    if (mode == GameMode::HomophoneDuel)
    {
        return pImpl->startHomophoneRound();
    }
    // Opposites pairs JMdict entries by their recorded antonyms (spec 021).
    if (mode == GameMode::Antonym)
    {
        return pImpl->startAntonymRound();
    }

    // Reload word pool if filters changed since last load
    if (pImpl->poolDirty.load(std::memory_order_relaxed))
    {
        reloadWordPool();
    }

    if (pImpl->wordPool.empty())
    {
        pImpl->lastError = "Word pool is empty. To get started:\n"
                           "  1) Launch AnkiConnect and sync a deck, or\n"
                           "  2) Set a JLPT level (N5-N1) in Word Pool Filters below.";
        pImpl->state = GameState::Menu;
        return false;
    }

    // Cloze Review draws targets from the lookup log and distractors from
    // the word pool — it needs the pool loaded, so it branches after the
    // reload and the empty-pool gate (#368).
    if (mode == GameMode::Cloze)
    {
        return pImpl->startClozeRound();
    }

    // Jukugo Dominoes builds its compound graph from the word pool, so it
    // branches after the reload and the empty-pool gate too.
    if (mode == GameMode::JukugoDominoes)
    {
        return pImpl->startJukugoRound();
    }
    if (mode == GameMode::KanjiSolitaire)
    {
        return pImpl->startSolitaireRound();
    }
    if (mode == GameMode::ChainPuzzle)
    {
        return pImpl->startChainPuzzleRound();
    }

    // T048: Crossword mode — delegate to helper
    if (mode == GameMode::Crossword)
    {
        return pImpl->startCrosswordRound();
    }

    auto candidates = pImpl->buildCandidates(mode);

    if (candidates.empty())
    {
        pImpl->lastError = "No words with meanings available for this mode.";
        pImpl->state = GameState::Menu;
        return false;
    }

    LOG_INFO("KotobaBattle: {} candidates after filtering (mode={}, pool={})\n", candidates.size(), gameModeName(mode),
             pImpl->wordPool.size());

    pImpl->selectTargetWord(candidates);
    pImpl->meaningClue = pImpl->targetWord.meaning;

    // T035: Initialize kanji reveal state — show all kanji masked at start
    if (mode == GameMode::KanjiReveal && hasKanji(pImpl->targetWord.surface))
    {
        pImpl->revealedKanji = buildRevealedKanji(pImpl->targetWord.surface, 0);
    }

    pImpl->state = GameState::Playing;
    pImpl->usedReadings.insert(pImpl->targetWord.reading);
    LOG_INFO("KotobaBattle: round started -- target='{}' surface='{}' "
             "meaning='{}' jlpt={} source={} chars={}{}{} [{}/{}]\n",
             pImpl->targetWord.reading, pImpl->targetWord.surface, pImpl->targetWord.meaning,
             pImpl->targetWord.jlptLevel, pImpl->targetWord.source, pImpl->targetWord.charCount,
             pImpl->bossRound ? " [BOSS]" : "", mode == GameMode::KanjiReveal ? " [KANJI_REVEAL]" : "",
             pImpl->usedReadings.size(), pImpl->wordPool.size());
    return true;
}

/* T021 + T028 */
RoundOutcome KotobaBattle::submitGuess(const std::string &kanaGuess)
{
    LOG_INFO("KotobaBattle::submitGuess: input='{}' target='{}' attempt={}/{}\n", kanaGuess, pImpl->targetWord.reading,
             pImpl->attempt + 1, pImpl->maxAttempts);

    // Normalize katakana -> hiragana
    std::string normalized = KanaProc::katakanaToHiragana(kanaGuess);

    // Validate: must be entirely kana
    if (!isAllKana(normalized))
    {
        pImpl->lastError = "Input must be kana only.";
        return RoundOutcome::InProgress;
    }

    int guessLen = countUtf8Codepoints(normalized);

    // Resolve effective target (handles MeaningClue stem + length validation)
    auto eff = pImpl->resolveEffectiveTarget(normalized, guessLen);
    if (!eff.error.empty())
    {
        pImpl->lastError = eff.error;
        return RoundOutcome::InProgress;
    }

    // Validate that the guessed word is a real Japanese word.
    // Skip validation in Crossword mode (handled separately).
    if (pImpl->mode != GameMode::Crossword && !pImpl->isWordInPool(normalized))
    {
        pImpl->lastError = "Word not found in dictionary.";
        return RoundOutcome::InProgress;
    }

    pImpl->lastError.clear();

    // Compute per-character feedback against the effective target
    auto feedback = computeFeedback(normalized, eff.target);

    bool isCorrect =
        std::all_of(feedback.begin(), feedback.end(), [](CharFeedback f) { return f == CharFeedback::Correct; });

    GuessResult result;
    result.guess = normalized;
    result.feedback = std::move(feedback);
    result.isCorrect = isCorrect;

    pImpl->guessHistory.push_back(std::move(result));
    pImpl->attempt++;

    LOG_INFO("KotobaBattle: guess='{}' correct={} feedback=[{}]\n", normalized, isCorrect ? "yes" : "no",
             formatFeedbackLog(pImpl->guessHistory.back().feedback));

    if (isCorrect)
    {
        pImpl->completeRound(RoundOutcome::Win);
        evaluateBadges(); // T053
        return RoundOutcome::Win;
    }

    if (pImpl->attempt >= pImpl->maxAttempts)
    {
        pImpl->completeRound(RoundOutcome::Loss);
        evaluateBadges(); // T053
        return RoundOutcome::Loss;
    }

    // T035: In Kanji Reveal mode, reveal one more kanji after each wrong guess
    // T036: Only if the surface actually contains kanji characters
    if (pImpl->mode == GameMode::KanjiReveal && hasKanji(pImpl->targetWord.surface))
    {
        pImpl->revealCount++;
        pImpl->revealedKanji = buildRevealedKanji(pImpl->targetWord.surface, pImpl->revealCount);
        LOG_INFO("KotobaBattle: kanji reveal #{} => {}\n", pImpl->revealCount, pImpl->revealedKanji);
    }

    return RoundOutcome::InProgress;
}

void KotobaBattle::skipRound()
{
    LOG_DEBUG("KotobaBattle::skipRound()\n");
    pImpl->completeRound(RoundOutcome::Abandoned);
}

void KotobaBattle::returnToMenu()
{
    LOG_DEBUG("KotobaBattle::returnToMenu()\n");
    pImpl->state = GameState::Menu;
}

bool KotobaBattle::nextRound()
{
    return startRound(pImpl->mode);
}

bool KotobaBattle::startDailyChallenge()
{
    LOG_INFO("KotobaBattle::startDailyChallenge()\n");

    std::string today = todayString();

    // T038: One-per-day gate
    if (pImpl->store && pImpl->store->checkDailyCompleted(today))
    {
        pImpl->lastError = "Daily Challenge already completed today.";
        return false;
    }

    // Reload word pool if filters changed since last load
    if (pImpl->poolDirty.load(std::memory_order_relaxed))
    {
        reloadWordPool();
    }

    if (pImpl->wordPool.empty())
    {
        pImpl->lastError = "Word pool is empty. To get started:\n"
                           "  1) Launch AnkiConnect and sync a deck, or\n"
                           "  2) Set a JLPT level (N5-N1) in Word Pool Filters below.";
        return false;
    }

    // T038: Date-deterministic word selection
    //       seed = year * 10000 + month * 100 + day
    auto now = std::chrono::system_clock::now();
    auto tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    auto dateSeed = static_cast<unsigned>((tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday);
    std::mt19937 dailyRng(dateSeed);
    std::uniform_int_distribution<size_t> dist(0, pImpl->wordPool.size() - 1);
    size_t idx = dist(dailyRng);

    // Set up round state (Classic mode for daily)
    pImpl->mode = GameMode::Classic;
    pImpl->guessHistory.clear();
    pImpl->attempt = 0;
    pImpl->maxAttempts = 6;
    pImpl->bossRound = false;
    pImpl->dailyRound = true;
    pImpl->lastError.clear();
    pImpl->lastRoundPoints = 0;
    pImpl->lastRoundOutcome = RoundOutcome::InProgress;
    pImpl->revealCount = 0;
    pImpl->revealedKanji.clear();
    pImpl->roundStartTime = std::chrono::steady_clock::now();
    pImpl->targetWord = pImpl->wordPool[idx];
    pImpl->meaningClue = pImpl->targetWord.meaning;

    pImpl->state = GameState::Playing;
    LOG_INFO("KotobaBattle: daily challenge started -- target='{}' surface='{}' "
             "meaning='{}' jlpt={} source={} chars={} date={} pool_idx={}\n",
             pImpl->targetWord.reading, pImpl->targetWord.surface, pImpl->targetWord.meaning,
             pImpl->targetWord.jlptLevel, pImpl->targetWord.source, pImpl->targetWord.charCount, today, idx);
    return true;
}

/* ══════════════════════════ State Queries ═══════════════════════════════ */

GameState KotobaBattle::getState() const
{
    return pImpl->state;
}
GameMode KotobaBattle::getMode() const
{
    return pImpl->mode;
}
int KotobaBattle::getTargetLength() const
{
    return pImpl->targetWord.charCount;
}
int KotobaBattle::getAttempt() const
{
    return pImpl->attempt;
}
int KotobaBattle::getMaxAttempts() const
{
    return pImpl->maxAttempts;
}

const std::vector<GuessResult> &KotobaBattle::getGuessHistory() const
{
    return pImpl->guessHistory;
}

const GameWord &KotobaBattle::getTargetWord() const
{
    return pImpl->targetWord;
}

bool KotobaBattle::isBossRound() const
{
    return pImpl->bossRound;
}
bool KotobaBattle::isDailyAvailable() const
{
    if (!pImpl->store)
    {
        return false;
    }
    return !pImpl->store->checkDailyCompleted(todayString());
}

/* ══════════════════════ Scoring & Profile ═══════════════════════════════ */

const PlayerProfile &KotobaBattle::getProfile() const
{
    return pImpl->profile;
}

const std::vector<Badge> &KotobaBattle::getBadges() const
{
    return pImpl->badges;
}

WordPerformance KotobaBattle::getWordStats(const std::string &reading) const
{
    if (!pImpl->store)
    {
        return {};
    }
    // Reading-keyed, and therefore ambiguous once homophones have separate
    // rows (§3.1). Kept as-is because it is exported API; callers with an
    // entry id in hand should not be going through here.
    return pImpl->store->getWordPerformanceByReading(reading);
}

const std::string &KotobaBattle::getLastError() const
{
    return pImpl->lastError;
}

int KotobaBattle::getLastRoundPoints() const
{
    return pImpl->lastRoundPoints;
}

RoundOutcome KotobaBattle::getLastRoundOutcome() const
{
    return pImpl->lastRoundOutcome;
}

const std::string &KotobaBattle::getWordPoolSource() const
{
    return pImpl->wordPoolSource;
}

float KotobaBattle::getVocabCoverage() const
{
    if (pImpl->wordPool.empty() || !pImpl->store)
    {
        return 0.0f;
    }
    // A COUNT, not the whole table read into memory to call size() on it.
    const int seen = pImpl->store->wordPerformanceCount();
    return static_cast<float>(seen) / static_cast<float>(pImpl->wordPool.size()) * 100.0f;
}

int KotobaBattle::getWordPoolSize() const
{
    return static_cast<int>(pImpl->wordPool.size());
}

std::vector<std::string> KotobaBattle::getDailyCompletedDates() const
{
    if (!pImpl->store)
    {
        return {};
    }
    return pImpl->store->getDailyCompletedDates();
}

/* T053: Evaluate badge conditions after a round */
void KotobaBattle::evaluateBadges()
{
    if (!pImpl->store)
    {
        return;
    }

    const auto &p = pImpl->profile;
    auto &b = pImpl->badges;

    auto tryUnlock = [&](const std::string &id, bool condition)
    {
        if (!condition)
        {
            return;
        }
        for (auto &badge : b)
        {
            if (badge.id == id && !badge.unlocked && pImpl->store->unlockBadge(id))
            {
                badge.unlocked = true;
                LOG_INFO("KotobaBattle: badge unlocked — {}\n", badge.name);
            }
        }
    };

    tryUnlock("first_win", p.totalWins >= 1);
    tryUnlock("streak_5", p.currentStreak >= 5);
    tryUnlock("streak_10", p.currentStreak >= 10);
    tryUnlock("pure_recall",
              !pImpl->guessHistory.empty() && pImpl->guessHistory.back().isCorrect && pImpl->revealCount == 0);
    tryUnlock("boss_slayer", pImpl->bossRound && !pImpl->guessHistory.empty() && pImpl->guessHistory.back().isCorrect);
    tryUnlock("daily_7", p.dailyStreak >= 7);

    // speed_demon: won in under 30 seconds
    {
        auto elapsed = std::chrono::steady_clock::now() - pImpl->roundStartTime;
        auto ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
        bool won = !pImpl->guessHistory.empty() && pImpl->guessHistory.back().isCorrect;
        tryUnlock("speed_demon", won && ms < 30000);
    }

    // vocab_100: 100+ unique words encountered
    tryUnlock("vocab_100", pImpl->store->wordPerformanceCount() >= 100);
}

/* ══════════════════════ Meaning Clue Mode ═══════════════════════════════ */

const std::string &KotobaBattle::getMeaningClue() const
{
    return pImpl->meaningClue;
}

/* ══════════════════════ Kanji Reveal Mode ═══════════════════════════════ */

std::string KotobaBattle::getRevealedKanji() const
{
    return pImpl->revealedKanji;
}

int KotobaBattle::getRevealCount() const
{
    return pImpl->revealCount;
}

/* ══════════════════════ Crossword Mode (T048) ══════════════════════════ */

bool KotobaBattle::isCrosswordMode() const
{
    return pImpl->mode == GameMode::Crossword;
}

int KotobaBattle::getCrosswordWidth() const
{
    return pImpl->crossword.width;
}

int KotobaBattle::getCrosswordHeight() const
{
    return pImpl->crossword.height;
}

const std::string &KotobaBattle::getCrosswordCell(int row, int col) const
{
    if (row >= 0 && row < pImpl->crossword.height && col >= 0 && col < pImpl->crossword.width)
    {
        return cellAt(pImpl->crossword.cells, row, col);
    }
    return Impl::emptyCell;
}

const std::string &KotobaBattle::getCrosswordUserInput(int row, int col) const
{
    if (row >= 0 && row < pImpl->crossword.height && col >= 0 && col < pImpl->crossword.width)
    {
        return cellAt(pImpl->crossword.userInput, row, col);
    }
    return Impl::emptyCell;
}

void KotobaBattle::setCrosswordUserInput(int row, int col, std::string_view ch)
{
    if (row >= 0 && row < pImpl->crossword.height && col >= 0 && col < pImpl->crossword.width)
    {
        cellAt(pImpl->crossword.userInput, row, col) = ch;
    }
}

bool KotobaBattle::checkCrosswordComplete()
{
    auto &cw = pImpl->crossword;
    for (int r = 0; r < cw.height; ++r)
    {
        for (int c = 0; c < cw.width; ++c)
        {
            if (!cellAt(cw.cells, r, c).empty() && cellAt(cw.userInput, r, c) != cellAt(cw.cells, r, c))
            {
                return false;
            }
        }
    }
    cw.completed = true;
    pImpl->completeRound(RoundOutcome::Win);
    evaluateBadges();
    return true;
}

int KotobaBattle::getCrosswordPlacementCount() const
{
    return static_cast<int>(pImpl->crossword.placements.size());
}

std::vector<KotobaBattle::CrosswordClue> KotobaBattle::getCrosswordClues() const
{
    std::vector<CrosswordClue> clues;
    int idx = 1;
    for (const auto &p : pImpl->crossword.placements)
    {
        CrosswordClue cc;
        cc.index = idx++;
        cc.direction = (p.dir == Direction::Horizontal) ? "Across" : "Down";
        cc.clue = p.clue;
        cc.row = p.row;
        cc.col = p.col;
        cc.length = p.word.charCount;
        clues.push_back(std::move(cc));
    }
    return clues;
}

/* ══════════════════════ Kanji Duel Mode (#350) ══════════════════════════ */

bool KotobaBattle::isKanjiDuelMode() const
{
    return pImpl->currentDuel() != nullptr;
}

const std::string &KotobaBattle::getKanjiDuelPrompt() const
{
    static const std::string empty;
    return pImpl->duelRound ? pImpl->duelRound->prompt : empty;
}

const char *KotobaBattle::getKanjiDuelPromptKindName() const
{
    if (!pImpl->duelRound)
    {
        return "";
    }
    return pImpl->duelRound->kind == Kotoba::KanjiDuel::PromptKind::Meaning ? "meaning" : "reading";
}

std::vector<uint32_t> KotobaBattle::getKanjiDuelChoices() const
{
    std::vector<uint32_t> cps;
    if (pImpl->duelRound)
    {
        cps.reserve(pImpl->duelRound->choices.size());
        for (const auto &c : pImpl->duelRound->choices)
        {
            cps.push_back(c.codepoint);
        }
    }
    return cps;
}

int KotobaBattle::getKanjiDuelCorrectIndex() const
{
    return pImpl->duelRound ? pImpl->duelRound->correctIndex : -1;
}

int KotobaBattle::getKanjiDuelChosenIndex() const
{
    return pImpl->duelChosen;
}

const std::string &KotobaBattle::getKanjiDuelTargetLiteral() const
{
    static const std::string empty;
    return pImpl->duelRound ? pImpl->duelRound->targetLiteral : empty;
}

void KotobaBattle::setKanjiDuelPromptSelection(int selection)
{
    pImpl->duelPromptSelection = (selection >= 0 && selection <= 2) ? selection : 0;
}

int KotobaBattle::getKanjiDuelPromptSelection() const
{
    return pImpl->duelPromptSelection;
}

const std::string &KotobaBattle::getKanjiResultReadings() const
{
    return pImpl->kanjiResultReadings;
}

const std::string &KotobaBattle::getKanjiResultMeanings() const
{
    return pImpl->kanjiResultMeanings;
}

/* ── Jukugo Dominoes (prototype) ── */

bool KotobaBattle::isJukugoMode() const
{
    return pImpl->mode == GameMode::JukugoDominoes;
}

bool KotobaBattle::isChainPuzzleMode() const
{
    return pImpl->mode == GameMode::ChainPuzzle;
}

const Kotoba::ChainPuzzle::Puzzle *KotobaBattle::getChainPuzzle() const
{
    return isChainPuzzleMode() ? &pImpl->puzzle : nullptr;
}

Kotoba::ChainPuzzle::PlaceResult KotobaBattle::chainPuzzlePlace(int tile)
{
    Kotoba::ChainPuzzle::PlaceResult result;
    if (!isChainPuzzleMode() || !pImpl->puzzleRules || pImpl->state != GameState::Playing)
    {
        return result;
    }
    result = pImpl->puzzleRules->place(pImpl->puzzle, tile, pImpl->puzzleDiscovered);
    if (!result.placed && !result.repeated && tile >= 0 && tile < static_cast<int>(pImpl->puzzle.tray.size()))
    {
        pImpl->matchLog().ply(std::format("! {}+{} not-a-word m{}", pImpl->puzzle.end,
                                          pImpl->puzzle.tray[static_cast<std::size_t>(tile)].kanji,
                                          pImpl->puzzle.moves));
    }
    pImpl->logPuzzleChain();
    pImpl->completeChainPuzzleIfSolved();
    return result;
}

bool KotobaBattle::chainPuzzleUndo()
{
    if (!isChainPuzzleMode() || !pImpl->puzzleRules || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const bool undone = pImpl->puzzleRules->undo(pImpl->puzzle);
    if (undone)
    {
        // The log keeps what was retracted: a solve path is a record of
        // thinking, and thinking includes going back.
        pImpl->matchLog().ply(std::format("U back to {}", pImpl->puzzle.end));
        pImpl->puzzleLoggedChain = pImpl->puzzle.chain.size();
    }
    return undone;
}

void KotobaBattle::chainPuzzleReset()
{
    if (!isChainPuzzleMode() || !pImpl->puzzleRules || pImpl->state != GameState::Playing)
    {
        return;
    }
    pImpl->puzzleRules->reset(pImpl->puzzle);
    pImpl->puzzleLoggedChain = 0;
    pImpl->matchLog().ply("R reset");
}

int KotobaBattle::chainPuzzleHint() const
{
    return isChainPuzzleMode() && pImpl->puzzleRules ? pImpl->puzzleRules->hint(pImpl->puzzle) : -1;
}

int KotobaBattle::chainPuzzleSolutions() const
{
    return isChainPuzzleMode() && pImpl->puzzleRules ? pImpl->puzzleRules->solutionCount(pImpl->puzzle) : 0;
}

void KotobaBattle::setChainPuzzleShape(int length, int decoys)
{
    pImpl->puzzleLength = std::clamp(length, 3, 12);
    pImpl->puzzleDecoys = std::clamp(decoys, 0, 6);
}

bool KotobaBattle::isSolitaireMode() const
{
    return pImpl->mode == GameMode::KanjiSolitaire;
}

const Kotoba::Solitaire::Match *KotobaBattle::getSolitaireMatch() const
{
    return isSolitaireMode() ? &pImpl->solitaireMatch : nullptr;
}

Kotoba::Jukugo::MoveResult KotobaBattle::solitairePlay(int tile, int face, bool leftSide)
{
    Kotoba::Jukugo::MoveResult result;
    if (!isSolitaireMode() || !pImpl->solitaireRules || pImpl->state != GameState::Playing)
    {
        return result;
    }
    result = pImpl->solitaireRules->play(pImpl->solitaireMatch, tile, face,
                                         leftSide ? Kotoba::Jukugo::Side::Left : Kotoba::Jukugo::Side::Right,
                                         pImpl->solitaireDiscovered);
    if (result.defenseOpened && pImpl->solitaireMatch.defense.has_value())
    {
        const auto &d = *pImpl->solitaireMatch.defense;
        pImpl->matchLog().ply(
            std::format("! {}{} not-a-word -> defense{}", d.left, d.right, pImpl->solitaireTrailer()));
    }
    pImpl->logSolitaireChain();
    pImpl->completeSolitaireIfOver();
    return result;
}

Kotoba::Jukugo::MoveResult KotobaBattle::solitairePlaySolo(int tile, int face)
{
    Kotoba::Jukugo::MoveResult result;
    if (!isSolitaireMode() || !pImpl->solitaireRules || pImpl->state != GameState::Playing)
    {
        return result;
    }
    result = pImpl->solitaireRules->playSolo(pImpl->solitaireMatch, tile, face, pImpl->solitaireDiscovered);
    pImpl->logSolitaireChain();
    pImpl->completeSolitaireIfOver();
    return result;
}

bool KotobaBattle::solitaireDefend(int leftPick, int rightPick)
{
    if (!isSolitaireMode() || !pImpl->solitaireRules || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const bool ok = pImpl->solitaireRules->defend(pImpl->solitaireMatch, leftPick, rightPick);
    pImpl->matchLog().ply(std::format(
        "D {}{}{}", ok ? "defended" : "failed",
        pImpl->solitaireMatch.verdictTruth.empty() ? std::string() : (" [" + pImpl->solitaireMatch.verdictTruth + "]"),
        pImpl->solitaireTrailer()));
    return ok;
}

void KotobaBattle::solitaireAcceptPenalty()
{
    if (!isSolitaireMode() || !pImpl->solitaireRules || pImpl->state != GameState::Playing)
    {
        return;
    }
    pImpl->solitaireRules->acceptPenalty(pImpl->solitaireMatch);
    pImpl->matchLog().ply("D folded" + pImpl->solitaireTrailer());
}

void KotobaBattle::solitaireExchange(int tile)
{
    if (!isSolitaireMode() || !pImpl->solitaireRules || pImpl->state != GameState::Playing)
    {
        return;
    }
    const int swapsBefore = pImpl->solitaireMatch.swaps;
    pImpl->solitaireRules->exchange(pImpl->solitaireMatch, tile);
    pImpl->matchLog().ply((pImpl->solitaireMatch.swaps < swapsBefore ? "X swap" : "X pass") +
                          pImpl->solitaireTrailer());
    pImpl->completeSolitaireIfOver();
}

bool KotobaBattle::solitaireHint()
{
    if (!isSolitaireMode() || !pImpl->solitaireRules || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const bool shown = pImpl->solitaireRules->hint(pImpl->solitaireMatch);
    if (shown)
    {
        const auto &m = pImpl->solitaireMatch;
        pImpl->matchLog().ply(std::format("H shows:{}{}", m.hand[static_cast<std::size_t>(m.hintTile)].face(m.hintFace),
                                          pImpl->solitaireTrailer()));
    }
    return shown;
}

bool KotobaBattle::solitaireHasCompound() const
{
    return isSolitaireMode() && pImpl->solitaireRules && pImpl->solitaireRules->hasCompound(pImpl->solitaireMatch);
}

bool KotobaBattle::solitaireHasAnyPlay() const
{
    return isSolitaireMode() && pImpl->solitaireRules && pImpl->solitaireRules->hasAnyPlay(pImpl->solitaireMatch);
}

const Kotoba::Jukugo::KanjiReadings *KotobaBattle::getSolitaireKanjiInfo(const std::string &kanji) const
{
    return pImpl->solitaireRules ? pImpl->solitaireRules->readingsOf(kanji) : nullptr;
}

const Kotoba::Jukugo::PoolWord *KotobaBattle::getSolitaireSoloWord(const std::string &kanji) const
{
    return pImpl->solitaireRules ? pImpl->solitaireRules->soloWordOf(kanji) : nullptr;
}

const Kotoba::Jukugo::Match *KotobaBattle::getJukugoMatch() const
{
    return isJukugoMode() ? &pImpl->jukugoMatch : nullptr;
}

Kotoba::Jukugo::MoveResult KotobaBattle::jukugoPlay(int index, bool leftSide)
{
    Kotoba::Jukugo::MoveResult result;
    if (!isJukugoMode() || !pImpl->jukugoRules || pImpl->state != GameState::Playing)
    {
        return result;
    }
    const std::string card = index >= 0 && index < static_cast<int>(pImpl->jukugoMatch.hand.size())
                                 ? pImpl->jukugoMatch.hand[static_cast<std::size_t>(index)]
                                 : std::string();
    const std::string table = pImpl->jukugoMatch.table;
    result = pImpl->jukugoRules->play(pImpl->jukugoMatch, index,
                                      leftSide ? Kotoba::Jukugo::Side::Left : Kotoba::Jukugo::Side::Right,
                                      pImpl->jukugoDiscovered);
    if (!result.valid && !result.repeated && !card.empty())
    {
        // An attempt that formed no word is the most interesting line in
        // the log: it says what the player BELIEVED.
        pImpl->matchLog().invalid(pImpl->jukugoMatch, leftSide ? card : table, leftSide ? table : card,
                                  result.defenseOpened);
    }
    pImpl->logJukugoChain();
    pImpl->completeJukugoIfOver();
    return result;
}

bool KotobaBattle::jukugoDefend(int leftPick, int rightPick)
{
    if (!isJukugoMode() || !pImpl->jukugoRules || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const bool ok = pImpl->jukugoRules->defend(pImpl->jukugoMatch, leftPick, rightPick, pImpl->jukugoDiscovered);
    pImpl->matchLog().defense(pImpl->jukugoMatch, ok ? "defended" : "failed", pImpl->jukugoMatch.verdictTruth);
    pImpl->logJukugoChain();
    pImpl->completeJukugoIfOver();
    return ok;
}

void KotobaBattle::jukugoAcceptPenalty()
{
    if (!isJukugoMode() || !pImpl->jukugoRules || pImpl->state != GameState::Playing)
    {
        return;
    }
    pImpl->jukugoRules->acceptPenalty(pImpl->jukugoMatch, pImpl->jukugoDiscovered);
    pImpl->matchLog().defense(pImpl->jukugoMatch, "folded", "");
    pImpl->logJukugoChain();
    pImpl->completeJukugoIfOver();
}

void KotobaBattle::jukugoExchange(int index)
{
    if (!isJukugoMode() || !pImpl->jukugoRules || pImpl->state != GameState::Playing)
    {
        return;
    }
    const std::string given = index >= 0 && index < static_cast<int>(pImpl->jukugoMatch.hand.size())
                                  ? pImpl->jukugoMatch.hand[static_cast<std::size_t>(index)]
                                  : std::string("auto");
    pImpl->jukugoRules->exchange(pImpl->jukugoMatch, index, pImpl->jukugoDiscovered);
    pImpl->matchLog().exchanged(pImpl->jukugoMatch, given, true);
    pImpl->logJukugoChain();
    pImpl->completeJukugoIfOver();
}

Kotoba::Jukugo::Rules::BreakResult KotobaBattle::jukugoCrack(int index)
{
    Kotoba::Jukugo::Rules::BreakResult result;
    if (!isJukugoMode() || !pImpl->jukugoRules || pImpl->state != GameState::Playing)
    {
        return result;
    }
    result = pImpl->jukugoRules->crack(pImpl->jukugoMatch, index, pImpl->jukugoDiscovered);
    if (result.happened)
    {
        pImpl->matchLog().broke(pImpl->jukugoMatch, result.wasCut, result.correct, result.broken, result.gained,
                                std::string());
    }
    pImpl->logJukugoChain();
    pImpl->completeJukugoIfOver();
    return result;
}

Kotoba::Jukugo::Rules::BreakResult KotobaBattle::jukugoCut(int index, const std::vector<int> &strokes)
{
    Kotoba::Jukugo::Rules::BreakResult result;
    if (!isJukugoMode() || !pImpl->jukugoRules || pImpl->state != GameState::Playing)
    {
        return result;
    }
    result = pImpl->jukugoRules->cut(pImpl->jukugoMatch, index, strokes, pImpl->jukugoDiscovered);
    if (result.happened)
    {
        // The audit trail (field request: "I cut exactly 土. now we
        // can't check it. save user input too"): what was picked and
        // what would have been accepted, 1-based as KanjiVG numbers
        // strokes. This line is how the unioned-key bug was CAUGHT —
        // and how the next dispute gets settled from the log alone.
        const auto ordinals = [](const std::vector<int> &list)
        {
            std::string out;
            for (const int s : list)
            {
                out += (out.empty() ? "" : ",") + std::to_string(s + 1);
            }
            return out;
        };
        std::string detail = " picked:" + ordinals(result.namedStrokes) + " key:[";
        if (const auto *face = pImpl->jukugoRules->readingsOf(result.broken))
        {
            for (std::size_t i = 0; i < face->radicals.size(); ++i)
            {
                detail += (i > 0 ? " | " : "") + face->radicals[i].element + "=" + ordinals(face->radicals[i].strokes);
            }
        }
        detail += "]";
        pImpl->matchLog().broke(pImpl->jukugoMatch, result.wasCut, result.correct, result.broken, result.gained,
                                detail);
    }
    pImpl->logJukugoChain();
    pImpl->completeJukugoIfOver();
    return result;
}

bool KotobaBattle::jukugoHint()
{
    if (!isJukugoMode() || !pImpl->jukugoRules || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const bool shown = pImpl->jukugoRules->hint(pImpl->jukugoMatch);
    if (shown)
    {
        const int at = pImpl->jukugoMatch.hintCard;
        pImpl->matchLog().hint(pImpl->jukugoMatch, at >= 0 && at < static_cast<int>(pImpl->jukugoMatch.hand.size())
                                                       ? pImpl->jukugoMatch.hand[static_cast<std::size_t>(at)]
                                                       : std::string());
    }
    return shown;
}

bool KotobaBattle::jukugoPlayerHasMove() const
{
    if (!isJukugoMode() || !pImpl->jukugoRules)
    {
        return false;
    }
    return pImpl->jukugoRules->playerHasMove(pImpl->jukugoMatch);
}

std::vector<std::string> KotobaBattle::getJukugoDebugTree() const
{
    if (!isJukugoMode() || !pImpl->jukugoRules)
    {
        return {};
    }
    return pImpl->jukugoRules->possibilityTree(pImpl->jukugoMatch);
}

const Kotoba::Jukugo::KanjiReadings *KotobaBattle::getJukugoKanjiInfo(const std::string &literal) const
{
    if (!isJukugoMode() || !pImpl->jukugoRules)
    {
        return nullptr;
    }
    return pImpl->jukugoRules->readingsOf(literal);
}

/* ── Kanji Forge Mode (#352) ── */

bool KotobaBattle::isKanjiForgeMode() const
{
    return pImpl->currentForge() != nullptr;
}

const std::string &KotobaBattle::getKanjiForgePrompt() const
{
    static const std::string empty;
    return pImpl->forgeRound ? pImpl->forgeRound->prompt : empty;
}

const char *KotobaBattle::getKanjiForgePromptKindName() const
{
    if (!pImpl->forgeRound)
    {
        return "";
    }
    return pImpl->forgeRound->kind == Kotoba::KanjiDuel::PromptKind::Meaning ? "meaning" : "reading";
}

const std::string &KotobaBattle::getKanjiForgeSlotSummary() const
{
    static const std::string empty;
    return pImpl->forgeRound ? pImpl->forgeRound->slotSummary : empty;
}

std::vector<KotobaBattle::ForgePieceView> KotobaBattle::getKanjiForgeTray() const
{
    std::vector<ForgePieceView> tray;
    if (pImpl->forgeRound)
    {
        tray.reserve(pImpl->forgeRound->tray.size());
        for (const auto &piece : pImpl->forgeRound->tray)
        {
            tray.push_back(ForgePieceView{piece.codepoint, piece.element});
        }
    }
    return tray;
}

std::size_t KotobaBattle::getKanjiForgeAnswerSize() const
{
    return pImpl->forgeRound ? pImpl->forgeRound->answerSize : 0;
}

const std::string &KotobaBattle::getKanjiForgeTargetLiteral() const
{
    static const std::string empty;
    return pImpl->forgeRound ? pImpl->forgeRound->targetLiteral : empty;
}

std::vector<int> KotobaBattle::getKanjiForgeAnswerIndices() const
{
    std::vector<int> idx;
    if (pImpl->forgeRound)
    {
        for (std::size_t i = 0; i < pImpl->forgeRound->tray.size(); ++i)
        {
            if (pImpl->forgeRound->tray[i].inAnswer)
            {
                idx.push_back(static_cast<int>(i));
            }
        }
    }
    return idx;
}

void KotobaBattle::setKanjiForgeScreenMode(int mode)
{
    pImpl->forgeScreenMode = (mode >= 0 && mode <= 2) ? mode : 0;
}

int KotobaBattle::getKanjiForgeScreenMode() const
{
    return pImpl->forgeScreenMode;
}

std::vector<std::string> KotobaBattle::getKanjiForgeSlots() const
{
    return pImpl->forgeRound ? pImpl->forgeRound->slots : std::vector<std::string>{};
}

bool KotobaBattle::submitKanjiForgePlacement(const std::vector<int> &slotToTray)
{
    const auto *current = pImpl->currentForge();
    if (current == nullptr || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const auto &round = *current;
    pImpl->attempt = 1;

    const bool correct = Kotoba::KanjiForge::placementIsCorrect(round, slotToTray);
    GuessResult guess;
    for (std::size_t i = 0; i < slotToTray.size(); ++i)
    {
        const int idx = slotToTray[i];
        if (idx >= 0 && idx < static_cast<int>(round.tray.size()))
        {
            if (!guess.guess.empty())
            {
                guess.guess += " ";
            }
            guess.guess += round.tray[static_cast<std::size_t>(idx)].element;
            guess.guess += "@";
            guess.guess += i < round.slots.size() ? round.slots[i] : "?";
        }
    }
    guess.isCorrect = correct;
    pImpl->guessHistory.push_back(std::move(guess));

    pImpl->completeRound(correct ? RoundOutcome::Win : RoundOutcome::Loss);
    evaluateBadges();
    return correct;
}

bool KotobaBattle::submitKanjiForgeSelection(const std::vector<int> &selectedIndices)
{
    const auto *current = pImpl->currentForge();
    if (current == nullptr || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const auto &round = *current;
    pImpl->attempt = 1;

    const bool correct = Kotoba::KanjiForge::selectionIsCorrect(round, selectedIndices);
    GuessResult guess;
    for (const int i : selectedIndices)
    {
        if (i >= 0 && i < static_cast<int>(round.tray.size()))
        {
            guess.guess += round.tray[static_cast<std::size_t>(i)].element;
        }
    }
    guess.isCorrect = correct;
    pImpl->guessHistory.push_back(std::move(guess));

    pImpl->completeRound(correct ? RoundOutcome::Win : RoundOutcome::Loss);
    evaluateBadges();
    return correct;
}

bool KotobaBattle::submitKanjiDuelChoice(int index)
{
    const auto *current = pImpl->currentDuel();
    if (current == nullptr || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const auto &round = *current;
    if (index < 0 || index >= static_cast<int>(round.choices.size()))
    {
        return false;
    }

    pImpl->duelChosen = index;
    pImpl->attempt = 1;

    const bool correct = index == round.correctIndex;
    // The record's guess column carries what was actually picked, so a wrong
    // round says which lookalike fooled the player — that is the datum a
    // review screen wants.
    GuessResult guess;
    guess.guess = round.choices[static_cast<std::size_t>(index)].literal;
    guess.isCorrect = correct;
    pImpl->guessHistory.push_back(std::move(guess));
    pImpl->completeRound(correct ? RoundOutcome::Win : RoundOutcome::Loss);
    evaluateBadges();
    return correct;
}

bool KotobaBattle::isSentenceMode() const
{
    return pImpl->currentSentence() != nullptr;
}

const std::string &KotobaBattle::getSentencePrompt() const
{
    const auto *round = pImpl->currentSentence();
    return round != nullptr ? round->translation : Impl::emptyCell;
}

std::vector<std::string> KotobaBattle::getSentenceTiles() const
{
    const auto *round = pImpl->currentSentence();
    return round != nullptr ? round->tiles : std::vector<std::string>{};
}

std::string KotobaBattle::getSentenceTrailing() const
{
    const auto *round = pImpl->currentSentence();
    return round != nullptr ? round->trailing : std::string{};
}

const std::string &KotobaBattle::getSentenceAnswer() const
{
    const auto *round = pImpl->currentSentence();
    return round != nullptr ? round->sentence : Impl::emptyCell;
}

bool KotobaBattle::submitSentenceOrder(const std::vector<int> &order)
{
    const auto *current = pImpl->currentSentence();
    if (current == nullptr || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const auto &round = *current;
    pImpl->attempt = 1;

    const bool correct = Kotoba::Sentence::arrangementIsCorrect(round, order);
    // The record carries the player's actual arrangement — a wrong round
    // shows exactly which order they believed in.
    GuessResult guess;
    for (const int i : order)
    {
        if (i >= 0 && i < static_cast<int>(round.tiles.size()))
        {
            guess.guess += round.tiles[static_cast<std::size_t>(i)];
        }
    }
    guess.guess += round.trailing;
    guess.isCorrect = correct;
    pImpl->guessHistory.push_back(std::move(guess));

    pImpl->completeRound(correct ? RoundOutcome::Win : RoundOutcome::Loss);
    evaluateBadges();
    return correct;
}

/* ══════════════════════ Configuration ═══════════════════════════════════ */

void KotobaBattle::setWordSource(WordSource src)
{
    pImpl->wordSource = src;
    pImpl->poolDirty.store(true, std::memory_order_relaxed);
}

bool KotobaBattle::isGairaigoMode() const
{
    return pImpl->currentGairaigo() != nullptr;
}

const std::string &KotobaBattle::getGairaigoPrompt() const
{
    const auto *round = pImpl->currentGairaigo();
    return round != nullptr ? round->prompt : Impl::emptyCell;
}

std::vector<std::string> KotobaBattle::getGairaigoChoices() const
{
    std::vector<std::string> out;
    if (const auto *round = pImpl->currentGairaigo(); round != nullptr)
    {
        for (const auto &c : round->choices)
        {
            out.push_back(c.native);
        }
    }
    return out;
}

std::vector<std::string> KotobaBattle::getGairaigoChoiceReadings() const
{
    std::vector<std::string> out;
    if (const auto *round = pImpl->currentGairaigo(); round != nullptr)
    {
        for (const auto &c : round->choices)
        {
            out.push_back(c.reading);
        }
    }
    return out;
}

int KotobaBattle::getGairaigoChosenIndex() const
{
    return pImpl->gairaigoChosen;
}

int KotobaBattle::getGairaigoCorrectIndex() const
{
    const auto *round = pImpl->currentGairaigo();
    return round != nullptr ? round->correctIndex : -1;
}

const std::string &KotobaBattle::getGairaigoGloss() const
{
    const auto *round = pImpl->currentGairaigo();
    return round != nullptr ? round->gloss : Impl::emptyCell;
}

const std::string &KotobaBattle::getGairaigoSourceLanguage() const
{
    const auto *round = pImpl->currentGairaigo();
    return round != nullptr ? round->sourceLanguage : Impl::emptyCell;
}

bool KotobaBattle::getGairaigoWasei() const
{
    const auto *round = pImpl->currentGairaigo();
    return round != nullptr && round->wasei;
}

bool KotobaBattle::submitGairaigoChoice(int index)
{
    const auto *current = pImpl->currentGairaigo();
    if (current == nullptr || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const auto &round = *current;
    if (index < 0 || index >= static_cast<int>(round.choices.size()))
    {
        return false;
    }

    pImpl->gairaigoChosen = index;
    pImpl->attempt = 1;

    const bool correct = index == round.correctIndex;
    GuessResult guess;
    guess.guess = round.choices[static_cast<std::size_t>(index)].native;
    guess.isCorrect = correct;
    pImpl->guessHistory.push_back(std::move(guess));
    pImpl->completeRound(correct ? RoundOutcome::Win : RoundOutcome::Loss);
    evaluateBadges();
    return correct;
}

/* ── Sounds the Same: homophones (spec 021, US1) ── */

bool KotobaBattle::isHomophoneDuelMode() const
{
    return pImpl->currentHomophone() != nullptr;
}

const std::string &KotobaBattle::getHomophonePrompt() const
{
    const auto *round = pImpl->currentHomophone();
    return round != nullptr ? round->reading : Impl::emptyCell;
}

const std::string &KotobaBattle::getHomophoneGloss() const
{
    const auto *round = pImpl->currentHomophone();
    return round != nullptr ? round->gloss : Impl::emptyCell;
}

std::vector<std::string> KotobaBattle::getHomophoneChoices() const
{
    std::vector<std::string> out;
    if (const auto *round = pImpl->currentHomophone(); round != nullptr)
    {
        for (const auto &c : round->choices)
        {
            out.push_back(c.surface);
        }
    }
    return out;
}

std::vector<std::string> KotobaBattle::getHomophoneChoiceGlosses() const
{
    std::vector<std::string> out;
    if (const auto *round = pImpl->currentHomophone(); round != nullptr)
    {
        for (const auto &c : round->choices)
        {
            out.push_back(c.gloss);
        }
    }
    return out;
}

int KotobaBattle::getHomophoneChosenIndex() const
{
    return isHomophoneDuelMode() ? pImpl->homophoneChosen : -1;
}

int KotobaBattle::getHomophoneCorrectIndex() const
{
    const auto *round = pImpl->currentHomophone();
    return round != nullptr ? round->correctIndex : -1;
}

bool KotobaBattle::submitHomophoneChoice(int index)
{
    const auto *current = pImpl->currentHomophone();
    if (current == nullptr || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const auto &round = *current;
    if (index < 0 || index >= static_cast<int>(round.choices.size()))
    {
        return false;
    }

    pImpl->homophoneChosen = index;
    pImpl->attempt = 1;
    const bool correct = index == round.correctIndex;

    // Inputs first, then the outcome: the prompt, every choice in the order
    // shown, the pick. A disputed round ("that one was also right!") is
    // settled by reading `offered=` and applying the fairness rule to it,
    // with no app in the loop (constitution II).
    std::string offered;
    for (const auto &c : round.choices)
    {
        offered += offered.empty() ? c.surface : "|" + c.surface;
    }
    pImpl->matchLog().ply(std::format("H {} gloss=\"{}\" offered=[{}] pick={} {}", round.reading, round.gloss, offered,
                                      index, correct ? "ok" : "miss"));
    pImpl->matchLog().closeMatch({{"Result", correct ? "ok" : "miss"},
                                  {"Answer", round.choices[static_cast<std::size_t>(round.correctIndex)].surface}});

    GuessResult guess;
    guess.guess = round.choices[static_cast<std::size_t>(index)].surface;
    guess.isCorrect = correct;
    pImpl->guessHistory.push_back(std::move(guess));
    pImpl->completeRound(correct ? RoundOutcome::Win : RoundOutcome::Loss);
    evaluateBadges();
    return correct;
}

/* ── Opposites: antonyms (spec 021, US2) ── */

bool KotobaBattle::isAntonymMode() const
{
    return pImpl->currentAntonym() != nullptr;
}

const std::string &KotobaBattle::getAntonymPrompt() const
{
    const auto *round = pImpl->currentAntonym();
    return round != nullptr ? round->prompt : Impl::emptyCell;
}

const std::string &KotobaBattle::getAntonymPromptReading() const
{
    const auto *round = pImpl->currentAntonym();
    return round != nullptr ? round->promptReading : Impl::emptyCell;
}

const std::string &KotobaBattle::getAntonymPromptGloss() const
{
    const auto *round = pImpl->currentAntonym();
    return round != nullptr ? round->promptGloss : Impl::emptyCell;
}

const std::string &KotobaBattle::getAntonymGloss() const
{
    const auto *round = pImpl->currentAntonym();
    return round != nullptr ? round->gloss : Impl::emptyCell;
}

std::vector<std::string> KotobaBattle::getAntonymChoices() const
{
    std::vector<std::string> out;
    if (const auto *round = pImpl->currentAntonym(); round != nullptr)
    {
        for (const auto &c : round->choices)
        {
            out.push_back(c.surface);
        }
    }
    return out;
}

std::vector<std::string> KotobaBattle::getAntonymChoiceReadings() const
{
    std::vector<std::string> out;
    if (const auto *round = pImpl->currentAntonym(); round != nullptr)
    {
        for (const auto &c : round->choices)
        {
            out.push_back(c.reading);
        }
    }
    return out;
}

std::vector<std::string> KotobaBattle::getAntonymChoiceGlosses() const
{
    std::vector<std::string> out;
    if (const auto *round = pImpl->currentAntonym(); round != nullptr)
    {
        for (const auto &c : round->choices)
        {
            out.push_back(c.gloss);
        }
    }
    return out;
}

int KotobaBattle::getAntonymChosenIndex() const
{
    return isAntonymMode() ? pImpl->antonymChosen : -1;
}

int KotobaBattle::getAntonymCorrectIndex() const
{
    const auto *round = pImpl->currentAntonym();
    return round != nullptr ? round->correctIndex : -1;
}

bool KotobaBattle::submitAntonymChoice(int index)
{
    const auto *current = pImpl->currentAntonym();
    if (current == nullptr || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const auto &round = *current;
    if (index < 0 || index >= static_cast<int>(round.choices.size()))
    {
        return false;
    }

    pImpl->antonymChosen = index;
    pImpl->attempt = 1;
    const bool correct = index == round.correctIndex;

    // Inputs first, then the outcome (constitution II, research R10):
    // `A <word> offered=[...] pick=n ok|miss`. "That one is also an
    // opposite!" is settled by reading offered= against the exclusion set.
    std::string offered;
    for (const auto &c : round.choices)
    {
        offered += offered.empty() ? c.surface : "|" + c.surface;
    }
    pImpl->matchLog().ply(
        std::format("A {} offered=[{}] pick={} {}", round.prompt, offered, index, correct ? "ok" : "miss"));
    pImpl->matchLog().closeMatch({{"Result", correct ? "ok" : "miss"},
                                  {"Answer", round.choices[static_cast<std::size_t>(round.correctIndex)].surface}});

    GuessResult guess;
    guess.guess = round.choices[static_cast<std::size_t>(index)].surface;
    guess.isCorrect = correct;
    pImpl->guessHistory.push_back(std::move(guess));
    pImpl->completeRound(correct ? RoundOutcome::Win : RoundOutcome::Loss);
    evaluateBadges();
    return correct;
}

uint64_t KotobaBattle::getRoundId() const
{
    return pImpl->roundOrdinal;
}

std::vector<uint32_t> KotobaBattle::exclusionSetFor(uint32_t entryId) const
{
    return pImpl->exclusionSetFor(entryId);
}

std::vector<std::string> KotobaBattle::getSynonymsOf(uint32_t entryId) const
{
    return pImpl->synonymsOf(entryId);
}

std::vector<std::string> KotobaBattle::getSameFamily() const
{
    return pImpl->sameFamilyOfAnswer();
}

std::string KotobaBattle::getMatchLogPath() const
{
    return pImpl->matchLog().path();
}

std::vector<KotobaBattle::StrokePolyline> KotobaBattle::getKanjiStrokes(std::uint32_t codepoint) const
{
    std::vector<StrokePolyline> out;
    if (pImpl->dictSearch == nullptr || !pImpl->dictSearch->graph)
    {
        return out;
    }

    const auto paths = pImpl->dictSearch->graph->stroke_paths_for_code_point(codepoint);
    // Flattening lives in core so every shell draws the same shape from the
    // same data - the desktop widget uses this exact function (#194).
    for (const auto &stroke : Nihongo::buildKanjiStrokes(paths.d, paths.type))
    {
        StrokePolyline line;
        line.points.reserve(stroke.points.size() * 2);
        for (const auto &pt : stroke.points)
        {
            line.points.push_back(pt.x);
            line.points.push_back(pt.y);
        }
        line.type = stroke.type;
        out.push_back(std::move(line));
    }
    return out;
}

bool KotobaBattle::isClozeMode() const
{
    return pImpl->currentCloze() != nullptr;
}

const std::string &KotobaBattle::getClozeBlanked() const
{
    const auto *round = pImpl->currentCloze();
    return round != nullptr ? round->blanked : Impl::emptyCell;
}

const std::string &KotobaBattle::getClozeTranslation() const
{
    const auto *round = pImpl->currentCloze();
    return round != nullptr ? round->translation : Impl::emptyCell;
}

std::vector<std::string> KotobaBattle::getClozeChoices() const
{
    std::vector<std::string> out;
    if (const auto *round = pImpl->currentCloze(); round != nullptr)
    {
        for (const auto &c : round->choices)
        {
            out.push_back(c.surface);
        }
    }
    return out;
}

std::vector<std::string> KotobaBattle::getClozeChoiceReadings() const
{
    std::vector<std::string> out;
    if (const auto *round = pImpl->currentCloze(); round != nullptr)
    {
        for (const auto &c : round->choices)
        {
            out.push_back(c.reading);
        }
    }
    return out;
}

int KotobaBattle::getClozeChosenIndex() const
{
    return pImpl->clozeChosen;
}

int KotobaBattle::getClozeCorrectIndex() const
{
    const auto *round = pImpl->currentCloze();
    return round != nullptr ? round->correctIndex : -1;
}

const std::string &KotobaBattle::getClozeSentence() const
{
    const auto *round = pImpl->currentCloze();
    return round != nullptr ? round->sentence : Impl::emptyCell;
}

const std::string &KotobaBattle::getClozeWordMeaning() const
{
    const auto *current = pImpl->currentCloze();
    if (current == nullptr)
    {
        return Impl::emptyCell;
    }
    const auto &round = *current;
    return round.choices[static_cast<std::size_t>(round.correctIndex)].meaning;
}

int KotobaBattle::getClozeLookupCount() const
{
    return isClozeMode() ? pImpl->clozeLookupCount : 0;
}

const std::string &KotobaBattle::getClozeLookupContext() const
{
    return isClozeMode() ? pImpl->clozeLookupContext : Impl::emptyCell;
}

std::vector<KotobaBattle::ClozeSentenceToken> KotobaBattle::getClozeSentenceTokens() const
{
    std::vector<ClozeSentenceToken> out;
    if (const auto *round = pImpl->currentCloze(); round != nullptr)
    {
        for (const auto &t : round->tokens)
        {
            out.push_back({t.text, t.reading, t.meaning});
        }
    }
    return out;
}

int KotobaBattle::getClozeBlankIndex() const
{
    const auto *round = pImpl->currentCloze();
    return round != nullptr ? round->blankTokenIndex : -1;
}

bool KotobaBattle::submitClozeChoice(int index)
{
    const auto *current = pImpl->currentCloze();
    if (current == nullptr || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const auto &round = *current;
    if (index < 0 || index >= static_cast<int>(round.choices.size()))
    {
        return false;
    }

    pImpl->clozeChosen = index;
    pImpl->attempt = 1;

    const bool correct = index == round.correctIndex;
    GuessResult guess;
    guess.guess = round.choices[static_cast<std::size_t>(index)].surface;
    guess.isCorrect = correct;
    pImpl->guessHistory.push_back(std::move(guess));
    pImpl->completeRound(correct ? RoundOutcome::Win : RoundOutcome::Loss);
    evaluateBadges();
    return correct;
}

bool KotobaBattle::isPatternHuntMode() const
{
    return pImpl->currentHunt() != nullptr;
}

const std::string &KotobaBattle::getPatternHuntBlanked() const
{
    const auto *round = pImpl->currentHunt();
    return round != nullptr ? round->blanked : Impl::emptyCell;
}

const std::string &KotobaBattle::getPatternHuntTranslation() const
{
    const auto *round = pImpl->currentHunt();
    return round != nullptr ? round->translation : Impl::emptyCell;
}

std::vector<std::string> KotobaBattle::getPatternHuntChoices() const
{
    const auto *round = pImpl->currentHunt();
    return round != nullptr ? round->choices : std::vector<std::string>{};
}

int KotobaBattle::getPatternHuntChosenIndex() const
{
    return pImpl->huntChosen;
}

int KotobaBattle::getPatternHuntCorrectIndex() const
{
    const auto *round = pImpl->currentHunt();
    return round != nullptr ? round->correctIndex : -1;
}

const std::string &KotobaBattle::getPatternHuntSentence() const
{
    const auto *round = pImpl->currentHunt();
    return round != nullptr ? round->sentence : Impl::emptyCell;
}

const std::string &KotobaBattle::getPatternHuntPatternName() const
{
    const auto *round = pImpl->currentHunt();
    return round != nullptr ? round->patternName : Impl::emptyCell;
}

int KotobaBattle::getPatternHuntLesson() const
{
    const auto *round = pImpl->currentHunt();
    return round != nullptr ? round->lesson : 0;
}

int KotobaBattle::getPatternHuntPage() const
{
    const auto *round = pImpl->currentHunt();
    return round != nullptr ? round->page : 0;
}

bool KotobaBattle::submitPatternHuntChoice(int index)
{
    const auto *current = pImpl->currentHunt();
    if (current == nullptr || pImpl->state != GameState::Playing)
    {
        return false;
    }
    const auto &round = *current;
    if (index < 0 || index >= static_cast<int>(round.choices.size()))
    {
        return false;
    }

    pImpl->huntChosen = index;
    pImpl->attempt = 1;

    const bool correct = index == round.correctIndex;
    // The record carries which pattern fooled the player — the datum a
    // review screen wants (same reasoning as the duel).
    GuessResult guess;
    guess.guess = round.choices[static_cast<std::size_t>(index)];
    guess.isCorrect = correct;
    pImpl->guessHistory.push_back(std::move(guess));
    pImpl->completeRound(correct ? RoundOutcome::Win : RoundOutcome::Loss);
    evaluateBadges();
    return correct;
}

void KotobaBattle::setLessonRange(int from, int to)
{
    // Only the kanji-game pools care; they rebuild via kanjiPoolKey().
    // The word pool is untouched, so no poolDirty.
    pImpl->lessonFrom = from;
    pImpl->lessonTo = to;
}

void KotobaBattle::setDeckFilter(std::string_view deck)
{
    pImpl->deckFilter = deck;
    pImpl->poolDirty.store(true, std::memory_order_relaxed);
}

void KotobaBattle::setJlptFilter(std::string_view level)
{
    pImpl->jlptFilter = level;
    pImpl->poolDirty.store(true, std::memory_order_relaxed);
}

void KotobaBattle::setMinReviewCount(int count)
{
    pImpl->minReviewCount = count;
    pImpl->poolDirty.store(true, std::memory_order_relaxed);
}

void KotobaBattle::setPosFilter(PartOfSpeech pos)
{
    pImpl->posFilter = pos;
    pImpl->poolDirty.store(true, std::memory_order_relaxed);
}

void KotobaBattle::setExcludeLoanWords(bool exclude)
{
    pImpl->excludeLoanWords = exclude;
    pImpl->poolDirty.store(true, std::memory_order_relaxed);
}

void KotobaBattle::setWordLengthRange(int minLen, int maxLen)
{
    pImpl->wordLenMin = (std::max)(minLen, 2);
    pImpl->wordLenMax = (std::max)(maxLen, pImpl->wordLenMin);
    pImpl->poolDirty.store(true, std::memory_order_relaxed);
}

WordSource KotobaBattle::getWordSource() const
{
    return pImpl->wordSource;
}

PartOfSpeech KotobaBattle::getPosFilter() const
{
    return pImpl->posFilter;
}

bool KotobaBattle::getExcludeLoanWords() const
{
    return pImpl->excludeLoanWords;
}

int KotobaBattle::getWordLengthMin() const
{
    return pImpl->wordLenMin;
}

int KotobaBattle::getWordLengthMax() const
{
    return pImpl->wordLenMax;
}

bool KotobaBattle::isPoolDirty() const
{
    return pImpl->poolDirty.load(std::memory_order_relaxed);
}

bool KotobaBattle::isPoolLoading() const
{
    return pImpl->poolLoading.load(std::memory_order_relaxed);
}

/* T015 + T016 + T017 + US2 Dictionary Source */
bool KotobaBattle::reloadWordPool()
{
    pImpl->poolLoading.store(true, std::memory_order_relaxed);
    LOG_INFO("KotobaBattle::reloadWordPool() source={}\n", pImpl->wordSource == WordSource::Anki ? "Anki"
                                                           : pImpl->wordSource == WordSource::Curriculum
                                                               ? "Curriculum"
                                                               : "Dictionary");
    auto poolStart = std::chrono::steady_clock::now();
    pImpl->wordPool.clear();

    if (pImpl->wordSource == WordSource::Anki)
    {
        pImpl->loadAnkiPool();
        if (pImpl->wordPool.empty())
        {
            LOG_INFO("KotobaBattle: Anki pool empty — user should sync or switch source\n");
        }
    }

    if (pImpl->wordSource == WordSource::Dictionary)
    {
        pImpl->loadDictionaryPool();
    }

    if (pImpl->wordSource == WordSource::Curriculum)
    {
        pImpl->loadCurriculumPool();
    }

    pImpl->filterPool();
    // After the filter, deliberately: a due word has to survive the level
    // filter it was never in, and it should not then be dropped by it.
    pImpl->admitDueWords();
    pImpl->updatePoolMetadata();

    auto poolEnd = std::chrono::steady_clock::now();
    auto poolMs = std::chrono::duration_cast<std::chrono::milliseconds>(poolEnd - poolStart).count();
    LOG_INFO("KotobaBattle: word pool ready — {} words (source: {}, {}ms)\n", pImpl->wordPool.size(),
             pImpl->wordPoolSource, poolMs);
    pImpl->poolDirty.store(false, std::memory_order_relaxed);
    pImpl->poolLoading.store(false, std::memory_order_relaxed);
    return !pImpl->wordPool.empty();
}

/* -- Review classification (docs/REPETITION-DESIGN.md 5.3) -- */

/// Which kind of recall the mode actually demanded
/// (docs/REPETITION-DESIGN.md §5.3). This is the judgement the whole tier
/// system rests on, so it is written as one table rather than scattered
/// through the modes: picking from four is not producing from nothing,
/// and a mode that moves between tiers should move in one place.
Review::Tier reviewTierOf(GameMode m)
{
    switch (m)
    {
    // Four choices on screen. The answer is present; the task is to
    // recognise it.
    case GameMode::KanjiDuel:
    case GameMode::Gairaigo:
    case GameMode::HomophoneDuel:
    case GameMode::Antonym:
    case GameMode::MeaningClue:
        return Review::Tier::Recognition;

    // The sentence, the grid or the chain is the cue; the word has to be
    // recalled rather than picked, but something is holding the shape of
    // it.
    case GameMode::Cloze:
    case GameMode::PatternHunt:
    case GameMode::Crossword:
    case GameMode::KanjiReveal:
    case GameMode::ChainPuzzle:
        return Review::Tier::CuedRecall;

    // Produced cold: typed kana, assembled kanji, rebuilt sentence, or
    // played from a hand with no prompt naming the answer.
    case GameMode::Classic:
    case GameMode::KanjiForge:
    case GameMode::SentenceBuilder:
    case GameMode::JukugoDominoes:
    case GameMode::KanjiSolitaire:
        return Review::Tier::Production;
    }
    return Review::Tier::Recognition;
}

/// Map a finished round onto SM-2's four answers. The games can observe
/// these four honestly; a six-point self-report they cannot see would be
/// invented precision.
Review::Grade reviewGradeOf(RoundOutcome outcome, int attemptsUsed, int hintsUsed)
{
    if (outcome != RoundOutcome::Win)
    {
        return Review::Grade::Again;
    }
    if (hintsUsed > 0 || attemptsUsed > 2)
    {
        return Review::Grade::Hard;
    }
    return (attemptsUsed <= 1) ? Review::Grade::Easy : Review::Grade::Good;
}

} // namespace Kotoba
