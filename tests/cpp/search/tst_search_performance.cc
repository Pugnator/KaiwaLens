#include "gtest/gtest.h"
#include "kaiwalens.hpp"
#include "nihongo/unidic_search.hpp"
#include <chrono>
#include <numeric>
#include <algorithm>
#include <cstdio>

namespace
{
  // ── Test vocabulary sets ──────────────────────────────────────────────
  // 50 common kanji words (mixed JLPT levels)
  static const std::vector<std::string> kKanjiWords = {
      "食べる",
      "飲む",
      "行く",
      "来る",
      "見る",
      "聞く",
      "話す",
      "読む",
      "書く",
      "買う",
      "走る",
      "泳ぐ",
      "遊ぶ",
      "学ぶ",
      "教える",
      "思う",
      "知る",
      "使う",
      "待つ",
      "持つ",
      "作る",
      "始める",
      "終わる",
      "住む",
      "働く",
      "休む",
      "立つ",
      "座る",
      "歩く",
      "止まる",
      "開ける",
      "閉める",
      "入る",
      "出る",
      "帰る",
      "起きる",
      "寝る",
      "着る",
      "脱ぐ",
      "洗う",
      "切る",
      "付ける",
      "消す",
      "変わる",
      "決める",
      "送る",
      "届ける",
      "届く",
      "売る",
      "貸す",
  };

  // 50 hiragana readings
  static const std::vector<std::string> kReadings = {
      "たべる",
      "のむ",
      "いく",
      "くる",
      "みる",
      "きく",
      "はなす",
      "よむ",
      "かく",
      "かう",
      "はしる",
      "およぐ",
      "あそぶ",
      "まなぶ",
      "おしえる",
      "おもう",
      "しる",
      "つかう",
      "まつ",
      "もつ",
      "つくる",
      "はじめる",
      "おわる",
      "すむ",
      "はたらく",
      "やすむ",
      "たつ",
      "すわる",
      "あるく",
      "とまる",
      "あける",
      "しめる",
      "はいる",
      "でる",
      "かえる",
      "おきる",
      "ねる",
      "きる",
      "ぬぐ",
      "あらう",
      "くる",
      "つける",
      "けす",
      "かわる",
      "きめる",
      "おくる",
      "とどける",
      "とどく",
      "うる",
      "かす",
  };

  // 50 English glossary terms
  static const std::vector<std::string> kGlossary = {
      "to eat",
      "to drink",
      "to go",
      "to come",
      "to see",
      "to hear",
      "to speak",
      "to read",
      "to write",
      "to buy",
      "to run",
      "to swim",
      "to play",
      "to learn",
      "to teach",
      "to think",
      "to know",
      "to use",
      "to wait",
      "to hold",
      "to make",
      "to begin",
      "to end",
      "to live",
      "to work",
      "to rest",
      "to stand",
      "to sit",
      "to walk",
      "to stop",
      "to open",
      "to close",
      "to enter",
      "to exit",
      "to return",
      "to wake up",
      "to sleep",
      "to wear",
      "water",
      "fire",
      "mountain",
      "river",
      "tree",
      "flower",
      "road",
      "house",
      "school",
      "station",
      "hospital",
      "library",
  };

  // 50 common kanji literals (single characters)
  static const std::vector<std::string> kKanjiLiterals = {
      "人",
      "大",
      "日",
      "中",
      "国",
      "年",
      "出",
      "生",
      "時",
      "上",
      "子",
      "学",
      "本",
      "見",
      "長",
      "分",
      "行",
      "後",
      "前",
      "間",
      "手",
      "入",
      "金",
      "口",
      "車",
      "山",
      "水",
      "木",
      "月",
      "火",
      "花",
      "土",
      "田",
      "白",
      "赤",
      "青",
      "黒",
      "男",
      "女",
      "先",
      "新",
      "古",
      "高",
      "安",
      "近",
      "遠",
      "早",
      "食",
      "飲",
      "書",
  };

  // 50 common words for UniDic surface lookup
  static const std::vector<std::string> kSurfaces = {
      "した",
      "いる",
      "ある",
      "なる",
      "する",
      "できる",
      "いう",
      "もの",
      "こと",
      "ない",
      "ほう",
      "よう",
      "ため",
      "まま",
      "あと",
      "ところ",
      "くれる",
      "もらう",
      "あげる",
      "やる",
      "くださる",
      "おく",
      "しまう",
      "くる",
      "いく",
      "かける",
      "だす",
      "つく",
      "おわる",
      "はじまる",
      "わかる",
      "おもう",
      "かんがえる",
      "しる",
      "きく",
      "みる",
      "みえる",
      "かく",
      "よむ",
      "はなす",
      "いう",
      "たべる",
      "のむ",
      "つくる",
      "あそぶ",
      "はしる",
      "あるく",
      "すわる",
      "たつ",
      "ねる",
  };

  // ── Helpers ───────────────────────────────────────────────────────────

  struct PerfStats
  {
    double total_ms;
    double avg_ms;
    double median_ms;
    double p95_ms;
    double min_ms;
    double max_ms;
    int count;
  };

  PerfStats computeStats(std::vector<double> &timings)
  {
    PerfStats s{};
    s.count = static_cast<int>(timings.size());
    if (s.count == 0)
      return s;
    std::sort(timings.begin(), timings.end());
    s.total_ms = std::accumulate(timings.begin(), timings.end(), 0.0);
    s.avg_ms = s.total_ms / s.count;
    s.median_ms = timings[s.count / 2];
    s.p95_ms = timings[static_cast<size_t>(s.count * 0.95)];
    s.min_ms = timings.front();
    s.max_ms = timings.back();
    return s;
  }

  void printStats(const char *label, PerfStats &s)
  {
    std::printf("  %-35s  %4d lookups | total %7.1f ms | avg %6.3f ms | "
                "median %6.3f ms | p95 %6.3f ms | min %6.3f ms | max %6.3f ms\n",
                label, s.count, s.total_ms, s.avg_ms, s.median_ms, s.p95_ms,
                s.min_ms, s.max_ms);
  }

  // ── Fixture ───────────────────────────────────────────────────────────

  class DictSearchPerfTest : public ::testing::Test
  {
  protected:
    void SetUp() override
    {
      if (DictManagement::isKanjiEmpty())
        DictManagement::updateKanji(true);
      if (DictManagement::isJmDictEmpty())
        DictManagement::updateJmDict(true);
      if (DictManagement::isJLPTdictEmpty())
        DictManagement::updateJLPTdict();
      if (DictManagement::isTatoebaDictEmpty())
        DictManagement::updateTatoebaDict(true);
      if (DictManagement::isTatoebaAudioEmpty())
        DictManagement::updateTatoebaAudio(true);
      if (DictManagement::isUniDicEmpty())
        DictManagement::updateUniDic(true);
      search = std::make_unique<Search::DictSearch>();

      // Warmup: run a few queries to prime SQLite page cache
      if (search->jmdict)
      {
        (void)search->jmdict->id_by_kanji("食べる");
        (void)search->jmdict->id_by_reading("たべる");
        (void)search->jmdict->id_by_glossary("to eat");
      }
      if (search->kanjidict)
        (void)search->kanjidict->id_by_literal("人");
      if (search->example)
        (void)search->example->examples_for_plain_form("食べる", 1);
      if (search->unidict)
        (void)search->unidict->lookup_first("食べる");
    }

    Search::DictSearch::Ptr search;
  };

  // ── Tests ─────────────────────────────────────────────────────────────

  TEST_F(DictSearchPerfTest, JmDictByKanji)
  {
    ASSERT_NE(search, nullptr);
    std::vector<double> timings;
    timings.reserve(kKanjiWords.size());
    int hits = 0;

    for (const auto &w : kKanjiWords)
    {
      auto t0 = std::chrono::steady_clock::now();
      auto ids = search->jmdict->id_by_kanji(w);
      auto t1 = std::chrono::steady_clock::now();
      timings.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
      if (!ids.empty())
        ++hits;
    }

    auto s = computeStats(timings);
    std::printf("\n[JmDict id_by_kanji — %d/%d hits]\n", hits, s.count);
    printStats("id_by_kanji", s);

    EXPECT_GT(hits, 40) << "Expected most words to be found";
    EXPECT_LT(s.avg_ms, 5.0) << "Average lookup should be under 5 ms";
    EXPECT_LT(s.p95_ms, 10.0) << "p95 lookup should be under 10 ms";
  }

  TEST_F(DictSearchPerfTest, JmDictByReading)
  {
    ASSERT_NE(search, nullptr);
    std::vector<double> timings;
    timings.reserve(kReadings.size());
    int hits = 0;

    for (const auto &r : kReadings)
    {
      auto t0 = std::chrono::steady_clock::now();
      auto ids = search->jmdict->id_by_reading(r);
      auto t1 = std::chrono::steady_clock::now();
      timings.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
      if (!ids.empty())
        ++hits;
    }

    auto s = computeStats(timings);
    std::printf("\n[JmDict id_by_reading — %d/%d hits]\n", hits, s.count);
    printStats("id_by_reading", s);

    EXPECT_GT(hits, 40);
    EXPECT_LT(s.avg_ms, 5.0);
    EXPECT_LT(s.p95_ms, 10.0);
  }

  TEST_F(DictSearchPerfTest, JmDictByGlossary)
  {
    ASSERT_NE(search, nullptr);
    std::vector<double> timings;
    timings.reserve(kGlossary.size());
    int hits = 0;

    for (const auto &g : kGlossary)
    {
      auto t0 = std::chrono::steady_clock::now();
      auto ids = search->jmdict->id_by_glossary(g);
      auto t1 = std::chrono::steady_clock::now();
      timings.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
      if (!ids.empty())
        ++hits;
    }

    auto s = computeStats(timings);
    std::printf("\n[JmDict id_by_glossary — %d/%d hits]\n", hits, s.count);
    printStats("id_by_glossary", s);

    EXPECT_GT(hits, 30);
    EXPECT_LT(s.avg_ms, 5.0);
    EXPECT_LT(s.p95_ms, 10.0);
  }

  TEST_F(DictSearchPerfTest, JmDictDetailLookup)
  {
    // Measure: given an id, fetch reading + gloss + kanji + pos
    ASSERT_NE(search, nullptr);
    auto allIds = search->jmdict->id_by_kanji("食べる");
    ASSERT_FALSE(allIds.empty());

    // Build a set of 50 distinct IDs from various kanji lookups
    std::vector<uint32_t> ids;
    ids.reserve(50);
    for (const auto &w : kKanjiWords)
    {
      auto res = search->jmdict->id_by_kanji(w);
      if (!res.empty())
        ids.push_back(res.front());
      if (ids.size() >= 50)
        break;
    }
    ASSERT_GE(ids.size(), 30u);

    std::vector<double> timings;
    timings.reserve(ids.size());

    for (auto id : ids)
    {
      auto t0 = std::chrono::steady_clock::now();
      auto gloss = search->jmdict->gloss_by_id(id);
      auto reading = search->jmdict->reading_by_id(id);
      auto kanji = search->jmdict->kanji_by_id(id);
      auto pos = search->jmdict->pos_by_id(id);
      (void)gloss;
      (void)reading;
      (void)kanji;
      (void)pos;
      auto t1 = std::chrono::steady_clock::now();
      timings.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }

    auto s = computeStats(timings);
    std::printf("\n[JmDict detail (gloss+reading+kanji+pos) — %d entries]\n", s.count);
    printStats("detail_by_id", s);

    EXPECT_LT(s.avg_ms, 5.0);
    EXPECT_LT(s.p95_ms, 15.0);
  }

  TEST_F(DictSearchPerfTest, KanjiDictLookup)
  {
    ASSERT_NE(search, nullptr);
    std::vector<double> timings;
    timings.reserve(kKanjiLiterals.size());
    int hits = 0;

    for (const auto &lit : kKanjiLiterals)
    {
      auto t0 = std::chrono::steady_clock::now();
      uint32_t id = search->kanjidict->id_by_literal(lit);
      if (id != 0)
      {
        auto stroke = search->kanjidict->stroke_number_by_id(id);
        auto jlpt = search->kanjidict->jlpt_by_id(id);
        auto kun = search->kanjidict->kun_by_id(id);
        auto on = search->kanjidict->on_by_id(id);
        auto meaning = search->kanjidict->meaning_by_id(id);
        (void)stroke;
        (void)jlpt;
        (void)kun;
        (void)on;
        (void)meaning;
        ++hits;
      }
      auto t1 = std::chrono::steady_clock::now();
      timings.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }

    auto s = computeStats(timings);
    std::printf("\n[KanjiDict literal + details — %d/%d hits]\n", hits, s.count);
    printStats("kanji_lookup", s);

    EXPECT_GT(hits, 45);
    EXPECT_LT(s.avg_ms, 5.0);
    EXPECT_LT(s.p95_ms, 15.0);
  }

  TEST_F(DictSearchPerfTest, TatoebaExamples)
  {
    ASSERT_NE(search, nullptr);
    std::vector<double> timings;
    timings.reserve(kKanjiWords.size());
    int hits = 0;

    for (const auto &w : kKanjiWords)
    {
      auto t0 = std::chrono::steady_clock::now();
      auto exs = search->example->examples_for_plain_form(w, 5);
      auto t1 = std::chrono::steady_clock::now();
      timings.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
      if (!exs.empty())
        ++hits;
    }

    auto s = computeStats(timings);
    std::printf("\n[Tatoeba examples_for_plain_form (limit 5) — %d/%d hits]\n", hits, s.count);
    printStats("tatoeba_examples", s);

    EXPECT_GT(hits, 20);
    EXPECT_LT(s.avg_ms, 30.0);
    EXPECT_LT(s.p95_ms, 80.0);
  }

  TEST_F(DictSearchPerfTest, UniDicSurfaceLookup)
  {
    ASSERT_NE(search, nullptr);
    ASSERT_NE(search->unidict, nullptr);
    std::vector<double> timings;
    timings.reserve(kSurfaces.size());
    int hits = 0;

    for (const auto &w : kSurfaces)
    {
      auto t0 = std::chrono::steady_clock::now();
      auto entry = search->unidict->lookup_first(w);
      auto t1 = std::chrono::steady_clock::now();
      timings.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
      if (entry.found)
        ++hits;
    }

    auto s = computeStats(timings);
    std::printf("\n[UniDic lookup_first — %d/%d hits]\n", hits, s.count);
    printStats("unidict_lookup_first", s);

    EXPECT_GT(hits, 35);
    EXPECT_LT(s.avg_ms, 5.0);
    EXPECT_LT(s.p95_ms, 10.0);
  }

  TEST_F(DictSearchPerfTest, JlptWordRetrieval)
  {
    ASSERT_NE(search, nullptr);
    std::vector<double> timings;

    // Measure retrieval for all 5 JLPT levels
    for (uint32_t level = 1; level <= 5; ++level)
    {
      auto t0 = std::chrono::steady_clock::now();
      auto words = search->jlpt->get_words(level);
      auto t1 = std::chrono::steady_clock::now();
      double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
      timings.push_back(ms);
      std::printf("  JLPT N%u: %zu words in %.1f ms\n", level,
                  words.size(), ms);
      EXPECT_FALSE(words.empty());
    }

    auto s = computeStats(timings);
    std::printf("\n[JLPT get_words — 5 levels]\n");
    printStats("jlpt_get_words", s);

    EXPECT_LT(s.max_ms, 30.0) << "No single level should take over 30 ms";
  }

  TEST_F(DictSearchPerfTest, FullPipelineLookup)
  {
    // Simulates the real snippet-processing lookup pipeline:
    // JmDict kanji → reading + gloss → Tatoeba examples → KanjiDict for each kanji char
    ASSERT_NE(search, nullptr);
    std::vector<double> timings;
    timings.reserve(kKanjiWords.size());

    for (const auto &w : kKanjiWords)
    {
      auto t0 = std::chrono::steady_clock::now();

      // 1. JmDict lookup
      auto ids = search->jmdict->id_by_kanji(w);
      if (!ids.empty())
      {
        uint32_t id = ids.front();
        auto gloss = search->jmdict->gloss_by_id(id);
        auto reading = search->jmdict->reading_by_id(id);
        auto pos = search->jmdict->pos_by_id(id);
        (void)gloss;
        (void)reading;
        (void)pos;

        // 2. Tatoeba examples
        auto exs = search->example->examples_for_plain_form(w, 3);
        (void)exs;

        // 3. KanjiDict for each character
        auto kanjiIds = search->kanjidict->ids_in_string(w);
        for (auto kid : kanjiIds)
        {
          auto meaning = search->kanjidict->meaning_by_id(kid);
          auto kun = search->kanjidict->kun_by_id(kid);
          (void)meaning;
          (void)kun;
        }
      }

      auto t1 = std::chrono::steady_clock::now();
      timings.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }

    auto s = computeStats(timings);
    std::printf("\n[Full pipeline (jmdict+tatoeba+kanji) — %d words]\n", s.count);
    printStats("full_pipeline", s);

    EXPECT_LT(s.avg_ms, 30.0) << "Full pipeline avg should be under 30 ms";
    EXPECT_LT(s.p95_ms, 80.0) << "Full pipeline p95 should be under 80 ms";
    std::printf("  Total wall time for %d words: %.1f ms\n\n", s.count, s.total_ms);
  }
}
