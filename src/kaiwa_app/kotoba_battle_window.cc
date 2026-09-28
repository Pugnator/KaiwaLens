/**
 * @file kotoba_battle_window.cc
 * @brief ImGui rendering layer for ことばバトル.
 *
 * Phase 3 MVP UI: Menu, Loading, Playing (guess grid with feedback colours),
 * and RoundResult screens. Reads all state from KotobaBattle::get().
 */

#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>

#include "kaiwa_app.hpp"
#include "kaiwa/platform/locale.hpp"
#include "kanji_stroke_widget.hpp"
#include "learn_screen.hpp"
#include "nihongo/unicode_convert.hpp"
#include "kaiwa_snippet.hpp"
#include <nihongo/kotoba_battle.hpp>
#include <nihongo/anki/ankiconnect_api.h>
#include "logger/log.hpp"

// ── The game's own colours, named ──────────────────────────────────
//
// Kotoba Battle keeps its dark board rather than the application palette:
// that board is the product's identity, not a theme preference, and
// kaiwaApplyBaselineStyle() hands ImGui back its untouched style before
// this window draws. So these are the game's roles, not KaiwaPalette's.
//
// The VALUES are exactly what was written inline before (UI-COLOR-005,
// NC-8). Nothing here changes a pixel; it gives the colours names so the
// next person can see that two call sites mean the same thing.
//
// Not all 151 literals - these eight are the recurring ones and cover 72
// uses. The rest are one-offs, and five more use these hues at a varying
// alpha and so cannot take a plain constant.
namespace
{
/// a right answer, a won match, a placed tile
constexpr ImVec4 kGameCorrect{0.42f, 0.85f, 0.39f, 1.0f};
/// the same verdict, stated more quietly
constexpr ImVec4 kGameCorrectSoft{0.55f, 0.85f, 0.55f, 1.0f};
/// a wrong answer, a lost match
constexpr ImVec4 kGameWrong{1.0f, 0.4f, 0.4f, 1.0f};
/// one card left, the last chance
constexpr ImVec4 kGameUrgent{1.0f, 0.45f, 0.40f, 1.0f};
/// running low - two cards, a thin pool
constexpr ImVec4 kGameCaution{0.90f, 0.72f, 0.35f, 1.0f};
/// a word met for the first time
constexpr ImVec4 kGameNew{1.0f, 0.85f, 0.35f, 1.0f};
/// as kGameNew, one step bluer - see the note
constexpr ImVec4 kGameNewAlt{1.0f, 0.85f, 0.4f, 1.0f};
/// the near-black behind a raised card
constexpr ImVec4 kGameShadow{0.08f, 0.08f, 0.10f, 1.0f};
/// The letter-feedback palette, Wordle's own values. Named as a set because
/// they only mean anything against each other.
constexpr ImVec4 kFeedbackCorrect{0.42f, 0.67f, 0.39f, 1.0f};       // #6aaa64
constexpr ImVec4 kFeedbackWrongPosition{0.79f, 0.71f, 0.35f, 1.0f}; // #c9b458
constexpr ImVec4 kFeedbackNotInWord{0.47f, 0.49f, 0.49f, 1.0f};     // #787c7e

/// A card the player has picked up.
constexpr ImVec4 kGameCardSelected{0.30f, 0.45f, 0.75f, 1.0f};
/// A card the hint pointed at.
constexpr ImVec4 kGameCardHinted{0.55f, 0.45f, 0.15f, 1.0f};
/// Tried both ways round and refused both times.
constexpr ImVec4 kGameCardExhausted{0.72f, 0.45f, 0.12f, 1.0f};
/// A reading the engine is not sure of.
constexpr ImVec4 kGameLowConfidence{1.0f, 0.55f, 0.35f, 1.0f};

// NOTE kGameNew and kGameNewAlt differ only in the blue channel, 0.35 vs
// 0.4, and mean the same thing. Two values for one role is how a palette
// drifts. Collapsing them would change pixels on a screen whose look is
// signed off, so they are named separately and the duplication is written
// down rather than silently fixed.
} // namespace

using enum AcErrorCode;
using enum AcStatus;

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include <unordered_map>

#include <settings/manager.hpp>

#include "metrics/profiler.hpp"
#include "window_show.hpp"

using namespace Kotoba;

// File-static AnkiConnect context — created once on first render
static AcHandle s_ankiCtx = nullptr;
static std::atomic<bool> s_initialized{false};
static std::atomic<bool> s_initInProgress{false};
static bool s_windowPlaced = false;

void kotobaBattleWindowAlreadyPlaced()
{
    RECORD_CALL();
    s_windowPlaced = true;
}
static bool s_syncDone = false;    // true once full Anki import finished
static bool s_syncing = false;     // true while async import in progress
static int s_syncCount = 0;        // items imported in last sync
static int s_syncAgeMin = -1;      // minutes old the cache was when a launch skipped the sync; -1 = synced now
static bool s_poolRetried = false; // the one-time empty-pool reload after init has been tried
static bool s_decksLoaded = false; // deck name list fetched from local DB
static std::vector<std::string> s_deckNames; // cached deck names
static int s_deckIdx = 0;                    // selected deck index (0 = All)
static std::chrono::steady_clock::time_point s_lastPoolReload;

// File-static flag for Dashboard <-> Menu transitions without engine API
static bool s_showDashboard = false;

// File-static flag: true once saved settings have been applied to the engine
static bool s_settingsApplied = false;

/* ═══════════════════════════ Helpers ════════════════════════════════════ */

/** v[i] for an int index (ImGui state: selections and cursors, -1 = none)
 *  that the caller has checked is in range. */
template <typename Vec> static auto &elementAt(Vec &v, int i)
{
    return v[static_cast<std::size_t>(i)];
}

/** Split a UTF-8 string into individual codepoint substrings. */
static std::vector<std::string> utf8Split(const std::string &s)
{
    RECORD_CALL();
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size();)
    {
        auto c = static_cast<unsigned char>(s[i]);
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
        out.push_back(s.substr(i, len));
        i += len;
    }
    return out;
}

/** Return ImVec4 colour for a CharFeedback value. */
static ImVec4 feedbackColor(CharFeedback fb)
{
    RECORD_CALL();
    switch (fb)
    {
    case CharFeedback::Correct:
        return kFeedbackCorrect; // #6aaa64
    case CharFeedback::WrongPosition:
        return kFeedbackWrongPosition; // #c9b458
    case CharFeedback::NotInWord:
        return kFeedbackNotInWord; // #787c7e
    default:
        return ImVec4(0.22f, 0.22f, 0.24f, 1.0f); // empty
    }
}

/** Draw a vertical colour legend (green / yellow / grey). */
static void drawColourLegend()
{
    RECORD_CALL();
    float sz = ImGui::GetTextLineHeight();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    auto drawSwatch = [&](ImVec4 col, const char *label)
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(p, ImVec2(p.x + sz, p.y + sz), ImGui::ColorConvertFloat4ToU32(col), 3.0f);
        ImGui::Dummy(ImVec2(sz, sz));
        ImGui::SameLine(0.0f, 4.0f);
        ImGui::TextUnformatted(label);
    };
    drawSwatch(feedbackColor(CharFeedback::Correct), "= right place");
    drawSwatch(feedbackColor(CharFeedback::WrongPosition), "= wrong place");
    drawSwatch(feedbackColor(CharFeedback::NotInWord), "= not in word");
}

/* ── FR-019/FR-020: Virtual kana keyboard with Wordle-style highlighting ─ */

/**
 * Build a map from each kana character to its best-known CharFeedback state
 * by scanning the guess history.  Precedence: Correct > WrongPosition > NotInWord.
 */
static std::unordered_map<std::string, CharFeedback> buildKanaFeedbackMap(const std::vector<GuessResult> &history)
{
    RECORD_CALL();
    std::unordered_map<std::string, CharFeedback> m;
    for (auto &g : history)
    {
        auto chars = utf8Split(g.guess);
        for (size_t i = 0; i < chars.size() && i < g.feedback.size(); ++i)
        {
            auto fb = g.feedback[i];
            auto it = m.find(chars[i]);
            if (it == m.end())
            {
                m[chars[i]] = fb;
            }
            else
            {
                // Promote: Correct > WrongPosition > NotInWord
                if (fb == CharFeedback::Correct)
                {
                    it->second = CharFeedback::Correct;
                }
                else if (fb == CharFeedback::WrongPosition && it->second != CharFeedback::Correct)
                {
                    it->second = CharFeedback::WrongPosition;
                }
                // NotInWord doesn't promote over anything
            }
        }
    }
    return m;
}

// File-scope flags: set by the virtual keyboard when dakuten/small
// buttons are pressed.  Crossword mode reads+clears them to modify
// the previously-placed cell (since its buffer is cleared immediately).
/**
 * One pending key from the on-screen keyboard (#363).
 *
 * The modifier buttons cannot always act on the text buffer — a dakuten
 * with nothing typed belongs to the previously placed cell instead — so
 * they hand the intent to whichever screen is drawing. That used to be
 * three loose bools which one mode set and another "read and cleared",
 * where the clear was the only thing stopping a flag leaking into the
 * next mode. With Duel, Forge, Sentence Builder, Pattern Hunt, Gairaigo
 * and Cloze added since, there are far more paths through that state
 * than when it was written.
 *
 * So: one slot, and taking it always empties it. A signal no screen can
 * use is dropped rather than left lying around for a screen it was never
 * meant for.
 */
enum class PendingKey
{
    None,
    Dakuten,
    Small,
    Backspace
};

class KeyboardSignal
{
  public:
    void post(PendingKey key)
    {
        pending_ = key;
    }
    /// True when @p key was pending. Consumed either way.
    bool take(PendingKey key)
    {
        const bool matched = pending_ == key;
        pending_ = PendingKey::None;
        return matched;
    }
    bool empty() const
    {
        return pending_ == PendingKey::None;
    }
    /// Leaving a round or a mode drops anything unconsumed.
    void clear()
    {
        pending_ = PendingKey::None;
    }

  private:
    PendingKey pending_ = PendingKey::None;
};

static KeyboardSignal s_kbdSignal;

/**
 * Cycle the last kana in `buf` through dakuten / handakuten variants.
 * ka→ga, sa→za, ta→da, ha→ba→pa, u→vu, tsu→dzu, etc.
 * `buf` holds `bufSize` bytes. Returns true if a substitution was made.
 */
static bool cycleDakuten(char *buf, size_t bufSize)
{
    RECORD_CALL();
    // Pairs: base → dakuten → (handakuten) → base
    // Each entry is {from_utf8, to_utf8}
    struct Cycle
    {
        const char *from;
        const char *to;
    };
    static const Cycle table[] = {
        // ka-row
        {"\xe3\x81\x8b", "\xe3\x81\x8c"}, // ka→ga
        {"\xe3\x81\x8c", "\xe3\x81\x8b"}, // ga→ka
        {"\xe3\x81\x8d", "\xe3\x81\x8e"}, // ki→gi
        {"\xe3\x81\x8e", "\xe3\x81\x8d"}, // gi→ki
        {"\xe3\x81\x8f", "\xe3\x81\x90"}, // ku→gu
        {"\xe3\x81\x90", "\xe3\x81\x8f"}, // gu→ku
        {"\xe3\x81\x91", "\xe3\x81\x92"}, // ke→ge
        {"\xe3\x81\x92", "\xe3\x81\x91"}, // ge→ke
        {"\xe3\x81\x93", "\xe3\x81\x94"}, // ko→go
        {"\xe3\x81\x94", "\xe3\x81\x93"}, // go→ko
        // sa-row
        {"\xe3\x81\x95", "\xe3\x81\x96"}, // sa→za
        {"\xe3\x81\x96", "\xe3\x81\x95"}, // za→sa
        {"\xe3\x81\x97", "\xe3\x81\x98"}, // shi→ji
        {"\xe3\x81\x98", "\xe3\x81\x97"}, // ji→shi
        {"\xe3\x81\x99", "\xe3\x81\x9a"}, // su→zu
        {"\xe3\x81\x9a", "\xe3\x81\x99"}, // zu→su
        {"\xe3\x81\x9b", "\xe3\x81\x9c"}, // se→ze
        {"\xe3\x81\x9c", "\xe3\x81\x9b"}, // ze→se
        {"\xe3\x81\x9d", "\xe3\x81\x9e"}, // so→zo
        {"\xe3\x81\x9e", "\xe3\x81\x9d"}, // zo→so
        // ta-row
        {"\xe3\x81\x9f", "\xe3\x81\xa0"}, // ta→da
        {"\xe3\x81\xa0", "\xe3\x81\x9f"}, // da→ta
        {"\xe3\x81\xa1", "\xe3\x81\xa2"}, // chi→di
        {"\xe3\x81\xa2", "\xe3\x81\xa1"}, // di→chi
        {"\xe3\x81\xa4", "\xe3\x81\xa5"}, // tsu→dzu
        {"\xe3\x81\xa5", "\xe3\x81\xa4"}, // dzu→tsu
        {"\xe3\x81\xa6", "\xe3\x81\xa7"}, // te→de
        {"\xe3\x81\xa7", "\xe3\x81\xa6"}, // de→te
        {"\xe3\x81\xa8", "\xe3\x81\xa9"}, // to→do
        {"\xe3\x81\xa9", "\xe3\x81\xa8"}, // do→to
        // ha-row (3-way: ha→ba→pa→ha)
        {"\xe3\x81\xaf", "\xe3\x81\xb0"}, // ha→ba
        {"\xe3\x81\xb0", "\xe3\x81\xb1"}, // ba→pa
        {"\xe3\x81\xb1", "\xe3\x81\xaf"}, // pa→ha
        {"\xe3\x81\xb2", "\xe3\x81\xb3"}, // hi→bi
        {"\xe3\x81\xb3", "\xe3\x81\xb4"}, // bi→pi
        {"\xe3\x81\xb4", "\xe3\x81\xb2"}, // pi→hi
        {"\xe3\x81\xb5", "\xe3\x81\xb6"}, // fu→bu
        {"\xe3\x81\xb6", "\xe3\x81\xb7"}, // bu→pu
        {"\xe3\x81\xb7", "\xe3\x81\xb5"}, // pu→fu
        {"\xe3\x81\xb8", "\xe3\x81\xb9"}, // he→be
        {"\xe3\x81\xb9", "\xe3\x81\xba"}, // be→pe
        {"\xe3\x81\xba", "\xe3\x81\xb8"}, // pe→he
        {"\xe3\x81\xbb", "\xe3\x81\xbc"}, // ho→bo
        {"\xe3\x81\xbc", "\xe3\x81\xbd"}, // bo→po
        {"\xe3\x81\xbd", "\xe3\x81\xbb"}, // po→ho
        // u→vu
        {"\xe3\x81\x86", "\xe3\x82\x94"}, // u→vu
        {"\xe3\x82\x94", "\xe3\x81\x86"}, // vu→u
    };

    size_t len = std::strlen(buf);
    if (len == 0)
    {
        return false;
    }

    // Find start of last UTF-8 codepoint
    size_t pos = len;
    while (pos > 0 && (static_cast<unsigned char>(buf[pos - 1]) & 0xC0) == 0x80)
    {
        --pos;
    }
    if (pos > 0)
    {
        --pos;
    }

    const char *lastCp = buf + pos;
    size_t cpLen = len - pos;

    for (auto &cy : table)
    {
        if (std::strlen(cy.from) == cpLen && std::memcmp(lastCp, cy.from, cpLen) == 0)
        {
            buf[pos] = '\0';
            size_t toLen = std::strlen(cy.to);
            if (pos + toLen < bufSize) // room for it and its terminator
            {
                std::memcpy(buf + pos, cy.to, toLen + 1);
            }
            return true;
        }
    }
    return false;
}

/**
 * Cycle the last kana in `buf` between normal and small forms.
 * ya→ゃ, yu→ゅ, yo→ょ, tsu→っ, a→ぁ, i→ぃ, u→ぅ, e→ぇ, o→ぉ, wa→ゎ.
 * `buf` holds `bufSize` bytes. Returns true if a substitution was made.
 */
static bool cycleSmallKana(char *buf, size_t bufSize)
{
    RECORD_CALL();
    struct Cycle
    {
        const char *from;
        const char *to;
    };
    static const Cycle table[] = {
        // Vowels
        {"\xe3\x81\x82", "\xe3\x81\x81"}, // あ→ぁ
        {"\xe3\x81\x81", "\xe3\x81\x82"}, // ぁ→あ
        {"\xe3\x81\x84", "\xe3\x81\x83"}, // い→ぃ
        {"\xe3\x81\x83", "\xe3\x81\x84"}, // ぃ→い
        {"\xe3\x81\x86", "\xe3\x81\x85"}, // う→ぅ
        {"\xe3\x81\x85", "\xe3\x81\x86"}, // ぅ→う
        {"\xe3\x81\x88", "\xe3\x81\x87"}, // え→ぇ
        {"\xe3\x81\x87", "\xe3\x81\x88"}, // ぇ→え
        {"\xe3\x81\x8a", "\xe3\x81\x89"}, // お→ぉ
        {"\xe3\x81\x89", "\xe3\x81\x8a"}, // ぉ→お
        // Ya row
        {"\xe3\x82\x84", "\xe3\x82\x83"}, // や→ゃ
        {"\xe3\x82\x83", "\xe3\x82\x84"}, // ゃ→や
        {"\xe3\x82\x86", "\xe3\x82\x85"}, // ゆ→ゅ
        {"\xe3\x82\x85", "\xe3\x82\x86"}, // ゅ→ゆ
        {"\xe3\x82\x88", "\xe3\x82\x87"}, // よ→ょ
        {"\xe3\x82\x87", "\xe3\x82\x88"}, // ょ→よ
        // Tsu
        {"\xe3\x81\xa4", "\xe3\x81\xa3"}, // つ→っ
        {"\xe3\x81\xa3", "\xe3\x81\xa4"}, // っ→つ
        // Wa
        {"\xe3\x82\x8f", "\xe3\x82\x8e"}, // わ→ゎ
        {"\xe3\x82\x8e", "\xe3\x82\x8f"}, // ゎ→わ
    };

    size_t len = std::strlen(buf);
    if (len == 0)
    {
        return false;
    }

    // Find start of last UTF-8 codepoint
    size_t pos = len;
    while (pos > 0 && (static_cast<unsigned char>(buf[pos - 1]) & 0xC0) == 0x80)
    {
        --pos;
    }
    if (pos > 0)
    {
        --pos;
    }

    const char *lastCp = buf + pos;
    size_t cpLen = len - pos;

    for (auto &cy : table)
    {
        if (std::strlen(cy.from) == cpLen && std::memcmp(lastCp, cy.from, cpLen) == 0)
        {
            buf[pos] = '\0';
            size_t toLen = std::strlen(cy.to);
            if (pos + toLen < bufSize) // room for it and its terminator
            {
                std::memcpy(buf + pos, cy.to, toLen + 1);
            }
            return true;
        }
    }
    return false;
}

/**
 * Draw a virtual hiragana/katakana keyboard.  Each key press appends to `buf`.
 * If `fbMap` is non-null, keys are colour-coded per Wordle feedback.
 */
static void drawVirtualKeyboard(char *buf, size_t bufSize,
                                const std::unordered_map<std::string, CharFeedback> *fbMap = nullptr)
{
    RECORD_CALL();
    static bool s_katakanaMode = false;

    // Hiragana gojuuon layout  (5 cols × 12 rows)
    static const char *hiraRows[] = {
        "\xe3\x81\x82", "\xe3\x81\x84", "\xe3\x81\x86", "\xe3\x81\x88",
        "\xe3\x81\x8a", // a i u e o
        "\xe3\x81\x8b", "\xe3\x81\x8d", "\xe3\x81\x8f", "\xe3\x81\x91",
        "\xe3\x81\x93", // ka ki ku ke ko
        "\xe3\x81\x95", "\xe3\x81\x97", "\xe3\x81\x99", "\xe3\x81\x9b",
        "\xe3\x81\x9d", // sa shi su se so
        "\xe3\x81\x9f", "\xe3\x81\xa1", "\xe3\x81\xa4", "\xe3\x81\xa6",
        "\xe3\x81\xa8", // ta chi tsu te to
        "\xe3\x81\xaa", "\xe3\x81\xab", "\xe3\x81\xac", "\xe3\x81\xad",
        "\xe3\x81\xae", // na ni nu ne no
        "\xe3\x81\xaf", "\xe3\x81\xb2", "\xe3\x81\xb5", "\xe3\x81\xb8",
        "\xe3\x81\xbb", // ha hi fu he ho
        "\xe3\x81\xbe", "\xe3\x81\xbf", "\xe3\x82\x80", "\xe3\x82\x81",
        "\xe3\x82\x82", // ma mi mu me mo
        "\xe3\x82\x84", nullptr,        "\xe3\x82\x86", nullptr,
        "\xe3\x82\x88", // ya _ yu _ yo
        "\xe3\x82\x89", "\xe3\x82\x8a", "\xe3\x82\x8b", "\xe3\x82\x8c",
        "\xe3\x82\x8d", // ra ri ru re ro
        "\xe3\x82\x8f", nullptr,        nullptr,        nullptr,
        "\xe3\x82\x92", // wa _ _ _ wo
        "\xe3\x82\x93", nullptr,        nullptr,        nullptr,
        nullptr, // n
        "\xe3\x82\x83", "\xe3\x82\x85", "\xe3\x82\x87", "\xe3\x81\xa3",
        "\xe3\x83\xbc", // ゃ ゅ ょ っ ー
    };
    // Katakana gojuuon layout
    static const char *kataRows[] = {
        "\xe3\x82\xa2", "\xe3\x82\xa4", "\xe3\x82\xa6", "\xe3\x82\xa8",
        "\xe3\x82\xaa", // ア イ ウ エ オ
        "\xe3\x82\xab", "\xe3\x82\xad", "\xe3\x82\xaf", "\xe3\x82\xb1",
        "\xe3\x82\xb3", // カ キ ク ケ コ
        "\xe3\x82\xb5", "\xe3\x82\xb7", "\xe3\x82\xb9", "\xe3\x82\xbb",
        "\xe3\x82\xbd", // サ シ ス セ ソ
        "\xe3\x82\xbf", "\xe3\x83\x81", "\xe3\x83\x84", "\xe3\x83\x86",
        "\xe3\x83\x88", // タ チ ツ テ ト
        "\xe3\x83\x8a", "\xe3\x83\x8b", "\xe3\x83\x8c", "\xe3\x83\x8d",
        "\xe3\x83\x8e", // ナ ニ ヌ ネ ノ
        "\xe3\x83\x8f", "\xe3\x83\x92", "\xe3\x83\x95", "\xe3\x83\x98",
        "\xe3\x83\x9b", // ハ ヒ フ ヘ ホ
        "\xe3\x83\x9e", "\xe3\x83\x9f", "\xe3\x83\xa0", "\xe3\x83\xa1",
        "\xe3\x83\xa2", // マ ミ ム メ モ
        "\xe3\x83\xa4", nullptr,        "\xe3\x83\xa6", nullptr,
        "\xe3\x83\xa8", // ヤ _ ユ _ ヨ
        "\xe3\x83\xa9", "\xe3\x83\xaa", "\xe3\x83\xab", "\xe3\x83\xac",
        "\xe3\x83\xad", // ラ リ ル レ ロ
        "\xe3\x83\xaf", nullptr,        nullptr,        nullptr,
        "\xe3\x83\xb2", // ワ _ _ _ ヲ
        "\xe3\x83\xb3", nullptr,        nullptr,        nullptr,
        nullptr, // ン
        "\xe3\x83\xa3", "\xe3\x83\xa5", "\xe3\x83\xa7", "\xe3\x83\x83",
        "\xe3\x83\xbc", // ャ ュ ョ ッ ー
    };
    const char **rows = s_katakanaMode ? kataRows : hiraRows;
    static const int kCols = 5;
    static const int kRows = 12;

    const float keyW = 30.0f;
    const float keyH = 28.0f;
    const float gap = 2.0f;

    ImVec4 unusedBg(0.25f, 0.25f, 0.28f, 1.0f);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(1.0f, 1.0f));
    ImGui::SetWindowFontScale(0.45f);
    for (int r = 0; r < kRows; ++r)
    {
        for (int c = 0; c < kCols; ++c)
        {
            const char *kana = rows[r * kCols + c];
            if (!kana)
            {
                // Empty slot — invisible spacer with unique ID
                char spId[16];
                (void)snprintf(spId, sizeof(spId), "##sp%d", r * kCols + c);
                ImGui::InvisibleButton(spId, ImVec2(keyW, keyH));
                if (c + 1 < kCols)
                {
                    ImGui::SameLine(0.0f, gap);
                }
                continue;
            }

            // Determine key colour from feedback map
            ImVec4 bg = unusedBg;
            if (fbMap)
            {
                auto it = fbMap->find(kana);
                if (it != fbMap->end())
                {
                    bg = feedbackColor(it->second);
                }
            }

            ImGui::PushStyleColor(ImGuiCol_Button, bg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(bg.x + 0.12f, bg.y + 0.12f, bg.z + 0.12f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(bg.x + 0.20f, bg.y + 0.20f, bg.z + 0.20f, 1.0f));

            ImGui::PushID(r * kCols + c + 9000);
            if (ImGui::Button(kana, ImVec2(keyW, keyH)))
            {
                // Append kana to buffer if space permits
                size_t curLen = std::strlen(buf);
                size_t kLen = std::strlen(kana);
                if (curLen + kLen + 1 < bufSize)
                {
                    std::memcpy(buf + curLen, kana, kLen + 1);
                }
            }
            ImGui::PopID();
            ImGui::PopStyleColor(3);

            if (c + 1 < kCols)
            {
                ImGui::SameLine(0.0f, gap);
            }
        }
    }
    ImGui::SetWindowFontScale(1.0f);
    ImGui::PopStyleVar(); // FramePadding

    // Modifier + Backspace buttons
    ImGui::Spacing();
    ImGui::SetWindowFontScale(0.45f);
    if (ImGui::Button("\xe3\x82\x9b\xe3\x82\x9c", ImVec2(34, 28))) // ゛゜ dakuten/handakuten
    {
        if (!cycleDakuten(buf, bufSize))
        {
            s_kbdSignal.post(PendingKey::Dakuten); // the previous cell takes it
        }
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("\xe5\xb0\x8f", ImVec2(28, 28))) // 小 small kana toggle
    {
        if (!cycleSmallKana(buf, bufSize))
        {
            s_kbdSignal.post(PendingKey::Small); // the previous cell takes it
        }
    }
    ImGui::SameLine(0.0f, 4.0f);
    // Hiragana / Katakana switch
    const char *kanaLabel = s_katakanaMode ? "\xe3\x81\x82"  // あ (switch to hiragana)
                                           : "\xe3\x82\xa2"; // ア (switch to katakana)
    if (ImGui::Button(kanaLabel, ImVec2(28, 28)))
    {
        s_katakanaMode = !s_katakanaMode;
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("\xe2\x8c\xab Back", ImVec2(70, 28))) // ⌫
    {
        // Remove last UTF-8 codepoint from buf
        size_t len = std::strlen(buf);
        if (len > 0)
        {
            // Walk backwards to find start of last codepoint
            size_t pos = len;
            while (pos > 0 && (static_cast<unsigned char>(buf[pos - 1]) & 0xC0) == 0x80)
            {
                --pos;
            }
            if (pos > 0)
            {
                --pos;
            }
            buf[pos] = '\0';
        }
        else
        {
            s_kbdSignal.post(PendingKey::Backspace);
        }
    }
    ImGui::SameLine(0.0f, 8.0f);
    ImGui::TextDisabled("(%s)", buf[0] ? buf : "empty");
    ImGui::SetWindowFontScale(1.0f);
}

/* ══════════════════════ Screen renderers ════════════════════════════════ */

/* ─────────────────── Owned background work (#F04) ──────────────────────
 *
 * Three things in this file run off the render thread: starting a round,
 * the heavy lazy init, and reloading the word pool. All three reach into
 * the KotobaBattle singleton, and KotobaBattle::shutdown() clears its
 * store, its dictionary connection and its collections without asking
 * whether anyone is still using them.
 *
 * While these were detached there was nobody to ask. Closing the app — or
 * leaving the game — during init or a reload could free the store under a
 * thread still writing through it, which is a use-after-free that only
 * shows up as an occasional crash on exit.
 *
 * So the threads are owned here instead. joinKotobaBackgroundWork() waits
 * for them and the shells call it immediately before shutdown(). Finished
 * threads are reaped whenever a new one starts, so this tracks work that is
 * live rather than everything the session ever ran.
 */
namespace
{
class BackgroundWork
{
  public:
    void run(std::function<void()> fn)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        reapLocked();
        auto done = std::make_shared<std::atomic<bool>>(false);
        workers_.push_back({std::thread(
                                [fn = std::move(fn), done]
                                {
                                    // Flagged from a destructor so an
                                    // escaping exception still marks the
                                    // worker finished rather than leaving
                                    // joinAll() to wait on a corpse.
                                    struct MarkDone
                                    {
                                        std::shared_ptr<std::atomic<bool>> flag;
                                        ~MarkDone()
                                        {
                                            flag->store(true, std::memory_order_release);
                                        }
                                    } marker{done};
                                    // A job that fails is that job's
                                    // failure, logged; it does not end the
                                    // game (owner, 2026-09-28).
                                    try
                                    {
                                        fn();
                                    }
                                    catch (const std::exception &e)
                                    {
                                        LOG_ERROR("KotobaBattle: a background job failed: {}\n", e.what());
                                    }
                                }),
                            done});
    }

    void joinAll()
    {
        std::vector<Worker> pending;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pending.swap(workers_);
        }
        if (!pending.empty())
        {
            LOG_INFO("KotobaBattle: waiting for {} background worker(s)\n", pending.size());
        }
        for (auto &w : pending)
        {
            if (w.thread.joinable())
            {
                w.thread.join();
            }
        }
    }

  private:
    struct Worker
    {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };

    void reapLocked()
    {
        std::erase_if(workers_,
                      [](Worker &w)
                      {
                          if (!w.done->load(std::memory_order_acquire))
                          {
                              return false; // still running — joining would stall the caller
                          }
                          if (w.thread.joinable())
                          {
                              w.thread.join();
                          }
                          return true;
                      });
    }

    std::mutex mutex_;
    std::vector<Worker> workers_;
};

BackgroundWork &backgroundWork()
{
    static BackgroundWork work;
    return work;
}
} // namespace

void joinKotobaBackgroundWork()
{
    RECORD_CALL();
    backgroundWork().joinAll();
    KaiwaUI::Learn::shutdown();
}

// Async startRound: run pool reload + round init in a background thread
// so the UI stays responsive when filters change.
static std::atomic<bool> s_startingRound{false};

static void startRoundAsync(KotobaBattle &game, GameMode mode, bool daily = false)
{
    RECORD_CALL();
    if (s_startingRound.load(std::memory_order_acquire))
    {
        return; // already starting
    }
    s_startingRound.store(true, std::memory_order_release);
    // Whatever the last round left unconsumed dies here, so a dakuten
    // pressed in a crossword can never arrive in a duel (#363).
    s_kbdSignal.clear();
    backgroundWork().run(
        [&game, mode, daily]()
        {
            try
            {
                if (daily)
                {
                    game.startDailyChallenge();
                }
                else
                {
                    game.startRound(mode);
                }
            }
            catch (const std::exception &e)
            {
                // The menu stays; the player can pick again.
                LOG_ERROR("KotobaBattle: the round could not start: {}\n", e.what());
            }
            s_startingRound.store(false, std::memory_order_release);
        });
}

/** T023 + T054: Menu screen — mode selection, profile stats, filter config. */
static void drawMenuScreen(KotobaBattle &game)
{
    RECORD_CALL();
    // Use 0.5× window font scale for the entire menu so that content (title,
    // help text, buttons, filters) fits comfortably in the 720 px window.
    // Without this, Font::Scale 2.0 produces 42 px text that overflows the
    // viewport and pushes buttons beyond the clip rect — ItemAdd() returns
    // false, making them invisible and non-interactive.
    ImGui::SetWindowFontScale(0.5f);

    ImGui::TextUnformatted(
        "\xe3\x81\x93\xe3\x81\xa8\xe3\x81\xb0\xe3\x83\x90\xe3\x83\x88\xe3\x83\xab \xe2\x80\x94 Word Battle");
    ImGui::Separator();
    ImGui::Spacing();

    // Show error if any
    auto &err = game.getLastError();
    if (!err.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kGameWrong);
        ImGui::TextWrapped("%s", err.c_str());
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }

    // F2: Show word pool source notification
    auto &src = game.getWordPoolSource();
    if (src == "jlpt")
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kGameNewAlt);
        ImGui::TextWrapped("Using JLPT fallback words (AnkiConnect unavailable).");
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }
    else if (src == "mixed")
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kGameNewAlt);
        ImGui::TextWrapped("Pool supplemented with JLPT words (Anki deck too small).");
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }

    // Help: show Anki setup instructions when not connected or pool empty
    bool needsAnkiHelp = (src == "jlpt" || game.getWordPoolSize() == 0);
    if (needsAnkiHelp)
    {
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.20f, 0.25f, 0.35f, 1.0f));
        // Only auto-expand when the pool is truly empty (critical path).
        // When JLPT fallback words are loaded the game is playable, so keep
        // the help section collapsed to save vertical space.
        ImGuiTreeNodeFlags helpFlags =
            (game.getWordPoolSize() == 0) ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None;
        if (ImGui::CollapsingHeader("How to connect your Anki decks", helpFlags))
        {
            ImGui::TextWrapped("1. Open Anki Desktop on this PC.\n"
                               "2. Install the AnkiConnect add-on (code 2055492159) via\n"
                               "   Tools > Add-ons > Get Add-ons.\n"
                               "3. Restart Anki so AnkiConnect starts listening.\n"
                               "4. Right-click the KaiwaLens tray icon and open\n"
                               "   \"Anki Deck Browser\" to verify the connection.\n"
                               "5. Come back here — your decks load automatically.");
            ImGui::Spacing();
            ImGui::TextWrapped("Alternatively, expand \"Word Pool Filters\" below and set a\n"
                               "JLPT level to play with built-in vocabulary right away.");
        }
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }

    ImGui::TextWrapped("Choose a game mode to begin.");
    ImGui::Spacing();

    // ── Game mode rules ──
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.18f, 0.22f, 0.30f, 1.0f));
    if (ImGui::CollapsingHeader("How to Play"))
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.85f, 0.85f, 1.0f));
        ImGui::TextWrapped("All modes are Wordle-style: guess the hidden word in kana.\n"
                           "After each guess, tiles change colour:\n"
                           "  Green  = correct character in the right place\n"
                           "  Yellow = correct character, wrong place\n"
                           "  Grey   = character not in the word\n"
                           "You have 6 attempts per round.\n");
        ImGui::Spacing();
        ImGui::BulletText("Classic Kana — guess the reading with no hints.");
        ImGui::BulletText("Meaning Clue — the English meaning is shown as a hint.");
        ImGui::BulletText("Kanji Duel / Forge — pick the kanji among its lookalikes,\n"
                          "or assemble it from its component pieces.");
        ImGui::BulletText("Mini Crossword — fill a small crossword grid using\n"
                          "word clues (meanings). Navigate with arrow keys or click.");
        ImGui::BulletText("Daily Challenge — one special round per day. Builds a\n"
                          "streak when completed on consecutive days.");
        ImGui::PopStyleColor();
    }
    ImGui::PopStyleColor();
    ImGui::Spacing();

    // Disable game mode buttons while a round is starting in background
    bool starting = s_startingRound.load(std::memory_order_acquire);

    // A mode that draws from the word pool cannot deal a round when the
    // pool is empty (#363). It used to let you press anyway: the click
    // spawned a worker that failed and surfaced getLastError() a moment
    // later, so the answer arrived after the question. Disabled says it
    // first — and only for the modes it is true of. Kanji Duel, Forge,
    // Sentence Builder, Pattern Hunt and Gairaigo build their own pools
    // from the corpus and are unaffected by an empty Anki deck.
    const bool poolEmpty = game.getWordPoolSize() == 0 && !game.isPoolLoading();
    const auto beginPoolMode = [&]
    {
        if (poolEmpty)
        {
            ImGui::BeginDisabled();
        }
    };
    const auto endPoolMode = [&]
    {
        if (poolEmpty)
        {
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            {
                ImGui::SetTooltip("Needs a word pool — set a JLPT level or connect Anki below.");
            }
        }
    };
    if (starting)
    {
        ImGui::BeginDisabled();
        float t = static_cast<float>(ImGui::GetTime());
        const char *dots[] = {".", "..", "...", "....", "....."};
        int dotIdx = static_cast<int>(t * 2.0f) % 5;
        ImGui::Text("Preparing round%s", dots[dotIdx]);
    }

    // Thirteen modes in one column had stopped reading as a menu (field:
    // "it's getting a lot"). Grouped by what the player is practising -
    // the axis a learner actually chooses on - with a quiet caption above
    // each group. Captions are not buttons: small, dimmed, and under a
    // hairline, so the seams are visible without competing with the modes.
    const auto groupHeader = [](const char *label)
    {
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.45f);
        ImGui::TextDisabled("%s", label);
        ImGui::SetWindowFontScale(0.5f);
        ImGui::Separator();
    };

    groupHeader("WORDS");
    // The step before every other mode: meeting the word. Deals from the
    // JLPT lists and the textbooks, so no pool gate.
    if (ImGui::Button("Learn New Words", ImVec2(200, 40)))
    {
        KaiwaUI::Learn::open();
    }
    beginPoolMode();
    if (ImGui::Button("Classic Kana", ImVec2(200, 40)))
    {
        LOG_INFO("KotobaBattle: Classic Kana button pressed\n");
        startRoundAsync(game, GameMode::Classic);
    }
    endPoolMode();

    // T029: Meaning Clue mode is now enabled
    beginPoolMode();
    if (ImGui::Button("Meaning Clue", ImVec2(200, 40)))
    {
        startRoundAsync(game, GameMode::MeaningClue);
    }
    endPoolMode();

    // Kanji Reveal retired (#352): masking kanji behind a Wordle loop
    // taught guessing, not kanji — Duel and Forge are its replacement. The
    // engine keeps the mode so recorded rounds keep their name; only the
    // entry point is gone.

    // T049: Mini Crossword mode is now enabled
    beginPoolMode();
    if (ImGui::Button("Mini Crossword", ImVec2(200, 40)))
    {
        startRoundAsync(game, GameMode::Crossword);
    }
    endPoolMode();

    // #368: your own looked-up words, recalled back into real sentences.
    beginPoolMode();
    if (ImGui::Button("Cloze Review", ImVec2(200, 40)))
    {
        startRoundAsync(game, GameMode::Cloze);
    }
    endPoolMode();

    // Spec 021: same sound, different kanji - pick the one the gloss names.
    // Builds its groups straight from JMdict, so no pool gate, like Gairaigo.
    if (ImGui::Button("Sounds the Same", ImVec2(200, 40)))
    {
        startRoundAsync(game, GameMode::HomophoneDuel);
    }

    // Spec 021 US2: the dictionary's recorded opposite, among same-kind
    // lookalikes. JMdict pairs, no pool gate.
    if (ImGui::Button("Opposites", ImVec2(200, 40)))
    {
        startRoundAsync(game, GameMode::Antonym);
    }

    groupHeader("KANJI");
    // #350: pick the kanji among its lookalikes, drawn from strokes.
    if (ImGui::Button("Kanji Duel", ImVec2(200, 40)))
    {
        startRoundAsync(game, GameMode::KanjiDuel);
    }
    {
        // What the duel asks for. Persisted with the other Kotoba filters.
        int sel = game.getKanjiDuelPromptSelection();
        bool changed = false;
        ImGui::SetWindowFontScale(0.45f);
        changed |= ImGui::RadioButton("Mixed", &sel, 0);
        ImGui::SameLine();
        changed |= ImGui::RadioButton("Meaning", &sel, 1);
        ImGui::SameLine();
        changed |= ImGui::RadioButton("Reading", &sel, 2);
        ImGui::SetWindowFontScale(0.5f);
        if (changed)
        {
            game.setKanjiDuelPromptSelection(sel);
            auto kbs = Settings::SettingsManager::get().getKotobaBattleSettings();
            kbs.kanjiDuelPrompt = sel;
            Settings::SettingsManager::get().setKotobaBattleSettings(kbs);
        }
    }

    // #352: assemble the kanji from its component pieces. Honours the same
    // Mixed/Meaning/Reading selection as the duel.
    if (ImGui::Button("Kanji Forge", ImVec2(200, 40)))
    {
        startRoundAsync(game, GameMode::KanjiForge);
    }
    {
        // Pick = choose the pieces; Place = put each piece in its slot;
        // Recall = the kanji flashes first, then is rebuilt from memory.
        int forgeMode = game.getKanjiForgeScreenMode();
        bool forgeChanged = false;
        ImGui::SetWindowFontScale(0.45f);
        forgeChanged |= ImGui::RadioButton("Pick", &forgeMode, 0);
        ImGui::SameLine();
        forgeChanged |= ImGui::RadioButton("Place", &forgeMode, 1);
        ImGui::SameLine();
        forgeChanged |= ImGui::RadioButton("Recall", &forgeMode, 2);
        ImGui::SetWindowFontScale(0.5f);
        if (forgeChanged)
        {
            game.setKanjiForgeScreenMode(forgeMode);
            auto kbs = Settings::SettingsManager::get().getKotobaBattleSettings();
            kbs.kanjiForgePlace = forgeMode;
            Settings::SettingsManager::get().setKotobaBattleSettings(kbs);
        }
    }

    groupHeader("SENTENCES & GRAMMAR");
    // #351: rebuild a Tatoeba sentence from its shuffled tokens.
    if (ImGui::Button("Sentence Builder", ImVec2(200, 40)))
    {
        startRoundAsync(game, GameMode::SentenceBuilder);
    }

    // #353: fill the blanked grammar pattern, choices from the book.
    if (ImGui::Button("Pattern Hunt", ImVec2(200, 40)))
    {
        startRoundAsync(game, GameMode::PatternHunt);
    }

    // #364: the katakana word, said in Japanese.
    if (ImGui::Button("Say It In Japanese", ImVec2(200, 40)))
    {
        startRoundAsync(game, GameMode::Gairaigo);
    }

    groupHeader("COMPOUNDS");
    // Jukugo Dominoes and Kanji Solitaire are retired from the menu
    // (docs/GAME-VIABILITY-REVIEW.md): the D22 audit found the first had
    // "the inside of a game but not the shape of one", and the field
    // verdict on the second - "there is no Klondike design" - is what
    // produced the Chain Puzzle. The engines, screens and rules papers
    // stay as the record of how the puzzle was reached.

    // The Chain Puzzle (D24): every tile face-up, one chain to find.
    // The field's verdict on the solitaire was that a game needs a
    // problem you can SEE — this is that problem.
    beginPoolMode();
    if (ImGui::Button("Chain Puzzle", ImVec2(200, 40)))
    {
        startRoundAsync(game, GameMode::ChainPuzzle);
    }
    endPoolMode();

    if (starting)
    {
        ImGui::EndDisabled();
    }

    // The mode buttons above sit flush; everything below is a
    // different kind of thing, and the separator says so — a bare
    // Spacing() between same-sized buttons read as accidental, not as
    // grouping (#350 feedback).
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // T041: Daily Challenge button
    {
        bool dailyDone = !game.isDailyAvailable();
        if (dailyDone)
        {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button(dailyDone ? "Daily (done)" : "Daily Challenge", ImVec2(200, 40)))
        {
            startRoundAsync(game, GameMode::Classic, true);
        }
        if (dailyDone)
        {
            ImGui::EndDisabled();
        }

        auto &prof2 = game.getProfile();
        if (prof2.dailyStreak > 0)
        {
            ImGui::SameLine();
            ImGui::Text("  Daily streak: %d", prof2.dailyStreak);
        }
    }

    ImGui::Spacing();

    // T034: Dashboard button — same width as everything above; the odd
    // 200x30 was the one differently-sized button in the column.
    if (ImGui::Button("Dashboard", ImVec2(200, 40)))
    {
        s_showDashboard = true;
    }

    ImGui::Spacing();

    // Anki sync status indicator
    if (s_syncing)
    {
        float t = static_cast<float>(ImGui::GetTime());
        const char *dots[] = {".", "..", "...", "....", "....."};
        int di = static_cast<int>(t * 2.0f) % 5;
        ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "Syncing Anki decks%s", dots[di]);
    }
    else if (s_syncDone && s_syncAgeMin >= 0)
    {
        ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.3f, 1.0f), "Anki cards from %d min ago (%d cards)", s_syncAgeMin,
                           s_syncCount);
    }
    else if (s_syncDone)
    {
        ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.3f, 1.0f), "Anki synced (%d cards)", s_syncCount);
    }

    ImGui::Separator();
    ImGui::Spacing();

    // Profile stats
    auto &prof = game.getProfile();
    ImGui::Text("Level: %d  |  XP: %d", prof.level, prof.totalXp);
    ImGui::Text("Streak: %d  |  Best: %d", prof.currentStreak, prof.bestStreak);
    ImGui::Text("Games: %d  |  W: %d  |  L: %d", prof.totalGames, prof.totalWins, prof.totalLosses);

    ImGui::Spacing();

    // T054: Word pool filter configuration
    if (ImGui::CollapsingHeader("Word Pool Filters"))
    {
        // One-time initialisation of static filter variables from saved settings
        static bool s_filtersLoaded = false;
        static int srcIdx = 0;
        static int jlptIdx = 0;
        static int minReview = 0;
        static int dictJlptIdx = 0;
        static int posIdx = 0;
        static bool excludeLoan = false;
        static int wLenMin = 2, wLenMax = 8;
        static int lessonFrom = 0, lessonTo = 0;
        if (!s_filtersLoaded)
        {
            s_filtersLoaded = true;
            auto kbs = Settings::SettingsManager::get().getKotobaBattleSettings();
            srcIdx = (kbs.wordSource == "anki") ? 0 : (kbs.wordSource == "curriculum") ? 2 : 1;
            lessonFrom = kbs.lessonFrom;
            lessonTo = kbs.lessonTo;
            posIdx = kbs.posFilter;
            excludeLoan = kbs.excludeLoanWords;
            wLenMin = kbs.wordLenMin;
            wLenMax = kbs.wordLenMax;
            minReview = kbs.minReviewCount;

            // Map JLPT string to combo index: 0=Any, 1=N5, 2=N4, 3=N3, 4=N2, 5=N1
            auto jlptToIdx = [](const std::string &f) -> int
            {
                if (f == "N5")
                {
                    return 1;
                }
                if (f == "N4")
                {
                    return 2;
                }
                if (f == "N3")
                {
                    return 3;
                }
                if (f == "N2")
                {
                    return 4;
                }
                if (f == "N1")
                {
                    return 5;
                }
                return 0;
            };
            jlptIdx = jlptToIdx(kbs.jlptFilter);
            dictJlptIdx = jlptIdx;

            // Also find the deck in the deck list
            if (!kbs.deckFilter.empty())
            {
                for (int i = 0; i < static_cast<int>(s_deckNames.size()); ++i)
                {
                    if (elementAt(s_deckNames, i) == kbs.deckFilter)
                    {
                        s_deckIdx = i;
                        break;
                    }
                }
            }
        }

        // Helper lambda: read current filter state and persist to config.yml
        auto saveFilters = [&]()
        {
            Settings::KotobaBattleSettings kbs;
            kbs.wordSource = (srcIdx == 0) ? "anki" : (srcIdx == 1) ? "dictionary" : "curriculum";
            kbs.lessonFrom = lessonFrom;
            kbs.lessonTo = lessonTo;
            const char *jlptLabels[] = {"", "N5", "N4", "N3", "N2", "N1"};
            kbs.jlptFilter = (srcIdx == 0) ? jlptLabels[jlptIdx] : jlptLabels[dictJlptIdx];
            kbs.deckFilter = (s_deckIdx > 0 && s_deckIdx < static_cast<int>(s_deckNames.size()))
                                 ? elementAt(s_deckNames, s_deckIdx)
                                 : "";
            kbs.posFilter = posIdx;
            kbs.excludeLoanWords = excludeLoan;
            kbs.wordLenMin = wLenMin;
            kbs.wordLenMax = wLenMax;
            kbs.minReviewCount = minReview;
            Settings::SettingsManager::get().setKotobaBattleSettings(kbs);
        };

        // Word source selector
        const char *srcItems[] = {"Anki", "Dictionary", "Curriculum"};
        ImGui::SetNextItemWidth(140);
        if (ImGui::Combo("Source", &srcIdx, srcItems, 3))
        {
            game.setWordSource(srcIdx == 0   ? Kotoba::WordSource::Anki
                               : srcIdx == 1 ? Kotoba::WordSource::Dictionary
                                             : Kotoba::WordSource::Curriculum);
            saveFilters();
        }

        ImGui::Separator();

        if (srcIdx == 0)
        {
            // ── Anki mode filters ──
            // Deck selector — pre-cached from init; guarded against sync-in-progress
            if (!s_decksLoaded && s_ankiCtx && !s_syncing)
            {
                // Cache first, and on the UI thread that matters: asking
                // Anki here is an HTTP call with a timeout, so when Anki is
                // closed this froze a frame to learn nothing. The local
                // answer is exact for filtering, because the pool is built
                // from the same table.
                char **names = nullptr;
                int n = ac_get_cached_deck_names(s_ankiCtx, &names);
                if (n <= 0)
                {
                    if (names)
                    {
                        ac_free_strings(names, 0);
                        names = nullptr;
                    }
                    n = ac_get_deck_names(s_ankiCtx, &names);
                }
                if (n > 0 && names)
                {
                    s_deckNames.clear();
                    s_deckNames.push_back("All decks");
                    for (int i = 0; i < n; ++i)
                    {
                        if (names[i])
                        {
                            s_deckNames.push_back(names[i]);
                        }
                    }
                    ac_free_strings(names, n);
                }
                s_decksLoaded = true;
            }

            if (!s_deckNames.empty())
            {
                // A deck list fetched again can be shorter than the index.
                if (s_deckIdx < 0 || s_deckIdx >= static_cast<int>(s_deckNames.size()))
                {
                    s_deckIdx = 0;
                }
                ImGui::SetNextItemWidth(280);
                if (ImGui::BeginCombo("Deck", elementAt(s_deckNames, s_deckIdx).c_str()))
                {
                    for (int i = 0; i < static_cast<int>(s_deckNames.size()); ++i)
                    {
                        bool sel = (i == s_deckIdx);
                        if (ImGui::Selectable(elementAt(s_deckNames, i).c_str(), sel))
                        {
                            s_deckIdx = i;
                            game.setDeckFilter(s_deckIdx == 0 ? "" : elementAt(s_deckNames, s_deckIdx));
                            saveFilters();
                        }
                        if (sel)
                        {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    ImGui::EndCombo();
                }
            }
            else
            {
                // Fallback free-text when no decks loaded
                static char deckBuf[128] = "";
                ImGui::SetNextItemWidth(200);
                if (ImGui::InputText("Deck", deckBuf, sizeof(deckBuf), ImGuiInputTextFlags_EnterReturnsTrue))
                {
                    game.setDeckFilter(deckBuf);
                }
            }

            const char *jlptItems[] = {"Any", "N5", "N4", "N3", "N2", "N1"};
            ImGui::SetNextItemWidth(100);
            if (ImGui::Combo("JLPT Level", &jlptIdx, jlptItems, 6))
            {
                game.setJlptFilter(jlptIdx == 0 ? "" : jlptItems[jlptIdx]);
                saveFilters();
            }

            ImGui::SetNextItemWidth(100);
            if (ImGui::InputInt("Min Reviews", &minReview))
            {
                if (minReview < 0)
                {
                    minReview = 0;
                }
                game.setMinReviewCount(minReview);
                saveFilters();
            }
        }
        else if (srcIdx == 1)
        {
            // ── Dictionary mode filters ──
            const char *dictJlptItems[] = {"Any", "N5", "N4", "N3", "N2", "N1"};
            ImGui::SetNextItemWidth(100);
            if (ImGui::Combo("JLPT Level", &dictJlptIdx, dictJlptItems, 6))
            {
                game.setJlptFilter(dictJlptIdx == 0 ? "" : dictJlptItems[dictJlptIdx]);
                saveFilters();
            }

            const char *posItems[] = {"All", "Nouns", "Verbs", "Adjectives", "Adverbs"};
            ImGui::SetNextItemWidth(140);
            if (ImGui::Combo("Part of Speech", &posIdx, posItems, 5))
            {
                game.setPosFilter(static_cast<Kotoba::PartOfSpeech>(posIdx));
                saveFilters();
            }

            if (ImGui::Checkbox("Exclude loan words", &excludeLoan))
            {
                game.setExcludeLoanWords(excludeLoan);
                saveFilters();
            }

            ImGui::SetNextItemWidth(80);
            if (ImGui::InputInt("Min Length", &wLenMin))
            {
                if (wLenMin < 2)
                {
                    wLenMin = 2;
                }
                if (wLenMin > 8)
                {
                    wLenMin = 8;
                }
                if (wLenMax < wLenMin)
                {
                    wLenMax = wLenMin;
                }
                game.setWordLengthRange(wLenMin, wLenMax);
                saveFilters();
            }
            ImGui::SetNextItemWidth(80);
            if (ImGui::InputInt("Max Length", &wLenMax))
            {
                if (wLenMax < wLenMin)
                {
                    wLenMax = wLenMin;
                }
                if (wLenMax > 8)
                {
                    wLenMax = 8;
                }
                game.setWordLengthRange(wLenMin, wLenMax);
                saveFilters();
            }
        }
        else
        {
            // ── Curriculum mode filters (#353) ──
            ImGui::TextDisabled("Nihongo Challenge kanji + Shin Kanzen Master goi");

            const char *curJlptItems[] = {"Any", "N5", "N4"};
            if (dictJlptIdx > 2)
            {
                dictJlptIdx = 0; // N3-N1 have no packs; shared combo index
            }
            ImGui::SetNextItemWidth(100);
            if (ImGui::Combo("JLPT Level", &dictJlptIdx, curJlptItems, 3))
            {
                game.setJlptFilter(dictJlptIdx == 0 ? "" : curJlptItems[dictJlptIdx]);
                saveFilters();
            }

            // Lesson scope for the kanji games' ANSWERS: the N5 chart is
            // lessons 1-11, the N4 chart 1-20 (numbered separately). 0 =
            // open end.
            bool lessonsChanged = false;
            ImGui::SetNextItemWidth(80);
            if (ImGui::InputInt("Lesson from", &lessonFrom))
            {
                lessonFrom = (std::max)(0, lessonFrom);
                lessonsChanged = true;
            }
            ImGui::SetNextItemWidth(80);
            if (ImGui::InputInt("Lesson to", &lessonTo))
            {
                lessonTo = (std::max)(0, lessonTo);
                lessonsChanged = true;
            }
            if (lessonsChanged)
            {
                game.setLessonRange(lessonFrom, lessonTo);
                saveFilters();
            }
            ImGui::TextDisabled("Lessons scope Kanji Duel/Forge answers (0 = all).");
        }

        if (game.isPoolDirty())
        {
            ImGui::Text("Pool: %d words (updates when you start)", game.getWordPoolSize());
        }
        else
        {
            ImGui::Text("Pool: %d words", game.getWordPoolSize());
        }
    }

    ImGui::SetWindowFontScale(1.0f); // restore for other screens
}

/** T026: Loading screen. */
/**
 * The house banner: the tile chain 大→学→生, the name in both scripts,
 * and one honest status line on the board colour.
 *
 * Shared on purpose. It was written for the standalone game's startup —
 * the white default window that used to greet every launch — and the
 * pool load wants exactly the same thing: a wait with the game's face on
 * it rather than bare text over whatever sits behind the window.
 *
 * Draws into the CURRENT window; the caller owns the background.
 */
void drawKotobaBanner(const char *status, float centerY)
{
    RECORD_CALL();
    ImDrawList *draw = ImGui::GetWindowDrawList();
    ImFont *font = ImGui::GetFont();
    const ImVec2 origin = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    const float cx = origin.x + size.x * 0.5f;
    const float cy = origin.y + size.y * centerY;

    const ImVec4 paper(0.969f, 0.953f, 0.918f, 1.0f); // #F7F3EA
    const ImVec4 ink(0.102f, 0.125f, 0.188f, 1.0f);   // #1A2030
    const ImVec4 gold(0.690f, 0.541f, 0.180f, 1.0f);  // #B08A2E
    const ImVec4 muted(0.55f, 0.60f, 0.72f, 1.0f);

    const char *tiles[] = {"\xE5\xA4\xA7", "\xE5\xAD\xA6", "\xE7\x94\x9F"}; // 大 学 生
    constexpr float kTile = 84.0f;
    constexpr float kGap = 34.0f;
    float x = cx - (3.0f * kTile + 2.0f * kGap) * 0.5f;
    const float tileY = cy - kTile * 0.5f;
    for (int i = 0; i < 3; ++i)
    {
        const ImVec2 a(x, tileY);
        const ImVec2 b(x + kTile, tileY + kTile);
        draw->AddRectFilled(ImVec2(a.x, a.y + 3.0f), ImVec2(b.x, b.y + 3.0f),
                            ImGui::GetColorU32(ImVec4(0, 0, 0, 0.35f)), 8.0f);
        draw->AddRectFilled(a, b, ImGui::GetColorU32(paper), 8.0f);
        const float glyph = kTile * 0.72f;
        const ImVec2 sz = font->CalcTextSizeA(glyph, FLT_MAX, 0.0f, tiles[i]);
        draw->AddText(font, glyph, ImVec2(a.x + (kTile - sz.x) * 0.5f, a.y + (kTile - sz.y) * 0.5f),
                      ImGui::GetColorU32(ink), tiles[i]);
        if (i < 2)
        {
            const float ax = b.x + kGap * 0.5f;
            const float ay = a.y + kTile * 0.5f;
            draw->AddTriangleFilled(ImVec2(ax - 7.0f, ay - 8.0f), ImVec2(ax + 7.0f, ay), ImVec2(ax - 7.0f, ay + 8.0f),
                                    ImGui::GetColorU32(gold));
        }
        x += kTile + kGap;
    }

    const char *title = "\xE3\x81\x93\xE3\x81\xA8\xE3\x81\xB0\xE3\x83\x90\xE3\x83\x88\xE3\x83\xAB";
    constexpr float titleSize = 40.0f;
    const ImVec2 titleSz = font->CalcTextSizeA(titleSize, FLT_MAX, 0.0f, title);
    draw->AddText(font, titleSize, ImVec2(cx - titleSz.x * 0.5f, tileY + kTile + 34.0f), ImGui::GetColorU32(paper),
                  title);
    const char *latin = "K O T O B A   B A T T L E";
    constexpr float latinSize = 15.0f;
    const ImVec2 latinSz = font->CalcTextSizeA(latinSize, FLT_MAX, 0.0f, latin);
    draw->AddText(font, latinSize, ImVec2(cx - latinSz.x * 0.5f, tileY + kTile + 84.0f), ImGui::GetColorU32(muted),
                  latin);

    if (status != nullptr && *status != 0)
    {
        // A walking dot, so a slow disk still reads as "working". The
        // line is a MESSAGE, not a footnote — sized to be read across
        // the room, not squinted at (field feedback: "way too small").
        const int walking = static_cast<int>(ImGui::GetTime() * 2.5) % 4;
        std::string line = status;
        line.append(static_cast<std::size_t>(walking), '.');
        constexpr float statusSize = 27.0f;
        const ImVec2 statusSz = font->CalcTextSizeA(statusSize, FLT_MAX, 0.0f, status);
        draw->AddText(font, statusSize, ImVec2(cx - statusSz.x * 0.5f, origin.y + size.y * 0.82f),
                      ImGui::GetColorU32(ImVec4(0.72f, 0.76f, 0.86f, 1.0f)), line.c_str());
    }
}

static void drawLoadingScreen()
{
    RECORD_CALL();
    // The banner owns the wait now: the same face as startup, on the
    // board colour, instead of bare text over whatever is behind us.
    auto &game = KotobaBattle::get();
    const bool pool = game.isPoolLoading() || game.isPoolDirty();
    const ImVec2 origin = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    ImGui::GetWindowDrawList()->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y),
                                              ImGui::GetColorU32(ImVec4(0.149f, 0.180f, 0.259f, 1.0f)));
    drawKotobaBanner(pool ? "Preparing the word pool" : "Dealing a round", 0.40f);
}

/** T024 + T029: Playing screen — guess grid, input row, submit. */
static void drawPlayingScreen(KotobaBattle &game);

/** T049: Crossword playing screen — grid + clues + virtual keyboard. */
static void drawCrosswordScreen(KotobaBattle &game)
{
    RECORD_CALL();
    ImGui::TextUnformatted("Mini Crossword");
    ImGui::Separator();
    ImGui::Spacing();

    int gw = game.getCrosswordWidth();
    int gh = game.getCrosswordHeight();
    if (gw == 0 || gh == 0)
    {
        ImGui::TextWrapped("Crossword generation failed.");
        ImGui::SetWindowFontScale(0.5f);
        if (ImGui::Button("Back to Menu", ImVec2(150, 35)))
        {
            game.returnToMenu();
        }
        ImGui::SetWindowFontScale(1.0f);
        return;
    }

    // ── Crossword selection state ──
    static int s_cwSelClue = -1;     // selected clue index (0-based), -1=none
    static int s_cwCurRow = -1;      // keyboard cursor row
    static int s_cwCurCol = -1;      // keyboard cursor col
    static int s_cwCurStep = 0;      // how far along the selected word
    static char s_cwKbdBuf[16] = ""; // buffer for virtual keyboard

    // Fetch clues once per frame
    auto clues = game.getCrosswordClues();

    // Helper: check if (r,c) belongs to the selected clue
    auto isCellInSelectedClue = [&](int r, int c) -> bool
    {
        if (s_cwSelClue < 0 || s_cwSelClue >= static_cast<int>(clues.size()))
        {
            return false;
        }
        auto &cl = elementAt(clues, s_cwSelClue);
        int dr = (cl.direction == "Down") ? 1 : 0;
        int dc = (cl.direction == "Across") ? 1 : 0;
        for (int k = 0; k < cl.length; ++k)
        {
            if (cl.row + dr * k == r && cl.col + dc * k == c)
            {
                return true;
            }
        }
        return false;
    };

    // Helper: advance cursor to the next empty cell in the selected word
    auto advanceCursor = [&]()
    {
        if (s_cwSelClue < 0 || s_cwSelClue >= static_cast<int>(clues.size()))
        {
            return;
        }
        auto &cl = elementAt(clues, s_cwSelClue);
        int dr = (cl.direction == "Down") ? 1 : 0;
        int dc = (cl.direction == "Across") ? 1 : 0;
        // Move one step forward first
        s_cwCurStep++;
        // Find next empty cell from current step onward
        for (int tries = 0; tries < cl.length; ++tries)
        {
            if (s_cwCurStep >= cl.length)
            {
                s_cwCurStep = 0; // wrap
            }
            int nr = cl.row + dr * s_cwCurStep;
            int nc = cl.col + dc * s_cwCurStep;
            if (game.getCrosswordUserInput(nr, nc).empty())
            {
                s_cwCurRow = nr;
                s_cwCurCol = nc;
                return;
            }
            s_cwCurStep++;
        }
        // All cells filled — stay at end
        s_cwCurRow = -1;
        s_cwCurCol = -1;
    };

    // Helper: select a clue and set cursor to its first empty cell
    auto selectClue = [&](int clueIdx)
    {
        s_cwSelClue = clueIdx;
        s_cwKbdBuf[0] = '\0';
        if (clueIdx < 0 || clueIdx >= static_cast<int>(clues.size()))
        {
            s_cwCurRow = s_cwCurCol = -1;
            return;
        }
        auto &cl = elementAt(clues, clueIdx);
        int dr = (cl.direction == "Down") ? 1 : 0;
        int dc = (cl.direction == "Across") ? 1 : 0;
        // Find first empty cell
        for (int k = 0; k < cl.length; ++k)
        {
            int nr = cl.row + dr * k;
            int nc = cl.col + dc * k;
            if (game.getCrosswordUserInput(nr, nc).empty())
            {
                s_cwCurRow = nr;
                s_cwCurCol = nc;
                s_cwCurStep = k;
                return;
            }
        }
        // All filled — cursor at first cell
        s_cwCurRow = cl.row;
        s_cwCurCol = cl.col;
        s_cwCurStep = 0;
    };

    // ── Two-column layout: game field (left) + keyboard (right) ──
    float kbdWidth = 175.0f;
    float cwAvail = ImGui::GetContentRegionAvail().x;
    float cwLeftW = cwAvail - kbdWidth - 12.0f;
    if (cwLeftW < 200.0f)
    {
        cwLeftW = 200.0f;
    }

    ImGui::BeginChild("##cwField", ImVec2(cwLeftW, -60), ImGuiChildFlags_None);

    // Scale cell size to fit left panel width, with 48px ideal and 28px minimum
    float cellPad = 2.0f;
    float availWidth = ImGui::GetContentRegionAvail().x;
    float idealCell = 48.0f;
    float fitCell = (availWidth - cellPad * static_cast<float>(gw - 1)) / static_cast<float>(gw);
    float cellSize = (std::max)(28.0f, (std::min)(idealCell, fitCell));

    // Highlight colour for selected word cells
    ImVec4 hlBorder(0.35f, 0.65f, 1.0f, 1.0f);  // blue highlight
    ImVec4 cursorBg(0.30f, 0.50f, 0.75f, 1.0f); // active cursor cell

    // Draw the grid
    for (int r = 0; r < gh; ++r)
    {
        for (int c = 0; c < gw; ++c)
        {
            const auto &cell = game.getCrosswordCell(r, c);
            ImGui::PushID(r * gw + c);

            bool inSelected = isCellInSelectedClue(r, c);
            bool isCursor = (r == s_cwCurRow && c == s_cwCurCol);

            if (cell.empty())
            {
                // Blocked cell — dark
                ImGui::PushStyleColor(ImGuiCol_Button, kGameShadow);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kGameShadow);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, kGameShadow);
                ImGui::Button(" ", ImVec2(cellSize, cellSize));
                ImGui::PopStyleColor(3);
            }
            else
            {
                const auto &userIn = game.getCrosswordUserInput(r, c);
                // Determine cell colour
                ImVec4 bg;
                if (isCursor)
                {
                    bg = cursorBg; // active input position
                }
                else if (userIn.empty() && inSelected)
                {
                    bg = ImVec4(0.25f, 0.35f, 0.50f, 1.0f); // highlighted empty
                }
                else if (userIn.empty())
                {
                    bg = ImVec4(0.22f, 0.22f, 0.24f, 1.0f); // normal empty
                }
                else if (userIn == cell)
                {
                    bg = kFeedbackCorrect; // correct (green)
                }
                else
                {
                    bg = ImVec4(0.72f, 0.35f, 0.35f, 1.0f); // incorrect (red)
                }

                // Highlight border for selected word
                if (inSelected)
                {
                    ImGui::PushStyleColor(ImGuiCol_Border, hlBorder);
                    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 2.0f);
                }

                ImGui::PushStyleColor(ImGuiCol_Button, bg);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(bg.x + 0.08f, bg.y + 0.08f, bg.z + 0.08f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(bg.x + 0.15f, bg.y + 0.15f, bg.z + 0.15f, 1.0f));

                const char *label = userIn.empty() ? " " : userIn.c_str();
                if (ImGui::Button(label, ImVec2(cellSize, cellSize)))
                {
                    // Click on a cell: find which clue(s) it belongs to and select it
                    for (int ci = 0; ci < static_cast<int>(clues.size()); ++ci)
                    {
                        auto &cl = elementAt(clues, ci);
                        int dr = (cl.direction == "Down") ? 1 : 0;
                        int dc = (cl.direction == "Across") ? 1 : 0;
                        for (int k = 0; k < cl.length; ++k)
                        {
                            if (cl.row + dr * k == r && cl.col + dc * k == c)
                            {
                                // If already on this clue, try switching to the other direction
                                if (ci == s_cwSelClue)
                                {
                                    // Try to find an alternate clue through this cell
                                    for (int aj = ci + 1; aj < static_cast<int>(clues.size()); ++aj)
                                    {
                                        auto &al = elementAt(clues, aj);
                                        int adr = (al.direction == "Down") ? 1 : 0;
                                        int adc = (al.direction == "Across") ? 1 : 0;
                                        for (int ak = 0; ak < al.length; ++ak)
                                        {
                                            if (al.row + adr * ak == r && al.col + adc * ak == c)
                                            {
                                                selectClue(aj);
                                                s_cwCurRow = r;
                                                s_cwCurCol = c;
                                                s_cwCurStep = ak;
                                                goto done_cell_click;
                                            }
                                        }
                                    }
                                }
                                selectClue(ci);
                                s_cwCurRow = r;
                                s_cwCurCol = c;
                                s_cwCurStep = k;
                                goto done_cell_click;
                            }
                        }
                    }
                done_cell_click:;
                }

                ImGui::PopStyleColor(3);
                if (inSelected)
                {
                    ImGui::PopStyleColor(); // Border
                    ImGui::PopStyleVar();   // FrameBorderSize
                }
            }

            ImGui::PopID();
            if (c + 1 < gw)
            {
                ImGui::SameLine(0.0f, cellPad);
            }
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // ── Check button ──
    ImGui::SetWindowFontScale(0.5f);
    if (ImGui::Button("Check"))
    {
        game.checkCrosswordComplete();
    }
    ImGui::SetWindowFontScale(1.0f);

    ImGui::Spacing();

    // ── Clue panel — clickable ──
    ImGui::TextUnformatted("Clues:");
    for (int ci = 0; ci < static_cast<int>(clues.size()); ++ci)
    {
        auto &cl = elementAt(clues, ci);
        bool selected = (ci == s_cwSelClue);
        if (selected)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.35f, 0.75f, 1.0f, 1.0f));
        }

        char clueLabel[256];
        (void)snprintf(clueLabel, sizeof(clueLabel), "%d %s: %s", cl.index, cl.direction.c_str(), cl.clue.c_str());

        if (ImGui::Selectable(clueLabel, selected))
        {
            selectClue(ci);
        }

        if (selected)
        {
            ImGui::PopStyleColor();
        }
    }

    // Show error
    auto &errMsg = game.getLastError();
    if (!errMsg.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.5f, 0.3f, 1.0f));
        ImGui::TextWrapped("%s", errMsg.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::EndChild();
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::BeginChild("##cwKbd", ImVec2(0, -60), ImGuiChildFlags_None);

    // FR-019: Virtual kana keyboard — input goes to crossword cells
    static int s_cwLastR = -1, s_cwLastC = -1; // last cell we placed into
    drawVirtualKeyboard(s_cwKbdBuf, sizeof(s_cwKbdBuf));

    // If a key was pressed on the keyboard (buffer non-empty), place it
    if (s_cwKbdBuf[0] != '\0' && s_cwCurRow >= 0 && s_cwCurCol >= 0)
    {
        game.setCrosswordUserInput(s_cwCurRow, s_cwCurCol, s_cwKbdBuf);
        s_cwLastR = s_cwCurRow;
        s_cwLastC = s_cwCurCol;
        s_cwKbdBuf[0] = '\0';
        advanceCursor();
    }

    // Dakuten/small pressed on empty buffer → modify the previously placed cell
    if (s_kbdSignal.take(PendingKey::Dakuten) && s_cwLastR >= 0)
    {
        auto prev = game.getCrosswordUserInput(s_cwLastR, s_cwLastC);
        char tmp[16] = {};
        (void)snprintf(tmp, sizeof(tmp), "%s", prev.c_str());
        if (cycleDakuten(tmp, sizeof(tmp)))
        {
            game.setCrosswordUserInput(s_cwLastR, s_cwLastC, tmp);
        }
    }
    if (s_kbdSignal.take(PendingKey::Small) && s_cwLastR >= 0)
    {
        auto prev = game.getCrosswordUserInput(s_cwLastR, s_cwLastC);
        char tmp[16] = {};
        (void)snprintf(tmp, sizeof(tmp), "%s", prev.c_str());
        if (cycleSmallKana(tmp, sizeof(tmp)))
        {
            game.setCrosswordUserInput(s_cwLastR, s_cwLastC, tmp);
        }
    }
    // Backspace: clear current cell (or previous if current is empty) and step back
    if (s_kbdSignal.take(PendingKey::Backspace) && s_cwSelClue >= 0 && s_cwSelClue < static_cast<int>(clues.size()))
    {
        auto &cl = elementAt(clues, s_cwSelClue);
        int dr = (cl.direction == "Down") ? 1 : 0;
        int dc = (cl.direction == "Across") ? 1 : 0;

        // If cursor cell has content, clear it and stay
        if (s_cwCurRow >= 0 && s_cwCurCol >= 0 && !game.getCrosswordUserInput(s_cwCurRow, s_cwCurCol).empty())
        {
            game.setCrosswordUserInput(s_cwCurRow, s_cwCurCol, "");
        }
        else
        {
            // Step cursor back within the word
            if (s_cwCurStep > 0)
            {
                s_cwCurStep--;
            }
            else
            {
                s_cwCurStep = cl.length - 1;
            }
            s_cwCurRow = cl.row + dr * s_cwCurStep;
            s_cwCurCol = cl.col + dc * s_cwCurStep;
            if (!game.getCrosswordUserInput(s_cwCurRow, s_cwCurCol).empty())
            {
                game.setCrosswordUserInput(s_cwCurRow, s_cwCurCol, "");
            }
        }
        s_cwLastR = s_cwCurRow;
        s_cwLastC = s_cwCurCol;
    }

    ImGui::EndChild();

    // ── Bottom control buttons ──
    ImGui::Separator();
    ImGui::SetWindowFontScale(0.5f);
    if (ImGui::Button("Give Up", ImVec2(140, 40)))
    {
        s_cwSelClue = -1;
        s_cwCurRow = s_cwCurCol = -1;
        game.skipRound();
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Stop Game", ImVec2(140, 40)))
    {
        s_cwSelClue = -1;
        s_cwCurRow = s_cwCurCol = -1;
        game.skipRound();
        game.returnToMenu();
    }
    ImGui::SetWindowFontScale(1.0f);
}

/** T024 + T029: Playing screen — guess grid, input row, submit. */
static void drawPlayingScreen(KotobaBattle &game)
{
    RECORD_CALL();
    int maxAttempts = game.getMaxAttempts();
    int targetLen = game.getTargetLength();
    auto &history = game.getGuessHistory();

    // ── Per-cell input state (like crossword) ──
    static std::vector<std::string> s_cells; // one string per slot
    static int s_cursorPos = 0;              // which cell is active
    static char s_kbdBuf[16] = "";           // keyboard bridge buffer

    // Reset cells when target length changes (new round)
    if (static_cast<int>(s_cells.size()) != targetLen)
    {
        s_cells.assign(static_cast<std::size_t>(targetLen), "");
        s_cursorPos = 0;
        s_kbdBuf[0] = '\0';
    }

    // T029: Show meaning clue prominently in Meaning Clue mode
    if (game.getMode() == GameMode::MeaningClue)
    {
        auto &clue = game.getMeaningClue();
        if (!clue.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.82f, 1.0f, 1.0f)); // light blue
            ImGui::TextWrapped("Clue: %s", clue.c_str());
            ImGui::PopStyleColor();
            ImGui::Spacing();
        }
    }

    // T037: Show revealed kanji hint in Kanji Reveal mode
    if (game.getMode() == GameMode::KanjiReveal)
    {
        auto revealed = game.getRevealedKanji();
        if (!revealed.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, kGameNewAlt); // warm yellow
            ImGui::Text("Kanji: %s", revealed.c_str());
            ImGui::PopStyleColor();
            ImGui::Spacing();
        }
        else if (game.getAttempt() == 0)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.6f, 0.6f, 1.0f)); // grey hint
            ImGui::TextUnformatted("Kanji hints will appear after each wrong guess.");
            ImGui::PopStyleColor();
            ImGui::Spacing();
        }
    }

    ImGui::Text("Attempt %d / %d   (%d chars)%s", game.getAttempt() + 1, maxAttempts, targetLen,
                game.isBossRound() ? "  [BOSS]" : "");
    ImGui::Separator();
    ImGui::Spacing();

    // ── Two-column layout: game field (left) + keyboard (right) ──
    float kbdWidth = 175.0f;
    float avail = ImGui::GetContentRegionAvail().x;
    float leftW = avail - kbdWidth - 12.0f;
    if (leftW < 200.0f)
    {
        leftW = 200.0f;
    }

    ImGui::BeginChild("##gameField", ImVec2(leftW, -60), ImGuiChildFlags_None);

    float slotSize = 42.0f;
    float spacing = 4.0f;

    // ── Completed guess rows with feedback colours ──
    for (auto &guess : history)
    {
        auto chars = utf8Split(guess.guess);
        for (size_t c = 0; c < chars.size(); ++c)
        {
            CharFeedback fb = (c < guess.feedback.size()) ? guess.feedback[c] : CharFeedback::Empty;

            ImVec4 bg = feedbackColor(fb);
            ImGui::PushStyleColor(ImGuiCol_Button, bg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, bg);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, bg);

            ImGui::PushID(static_cast<int>(&guess - &history[0]) * 100 + static_cast<int>(c));
            ImGui::Button(chars[c].c_str(), ImVec2(slotSize, slotSize));
            ImGui::PopID();

            ImGui::PopStyleColor(3);

            if (c + 1 < chars.size())
            {
                ImGui::SameLine(0.0f, spacing);
            }
        }
    }

    // ── Current input row — clickable cells (no colour feedback until submit) ──
    {
        ImVec4 emptyBg(0.22f, 0.22f, 0.24f, 1.0f);
        ImVec4 filledBg(0.30f, 0.30f, 0.34f, 1.0f);
        ImVec4 cursorBg(0.30f, 0.50f, 0.75f, 1.0f);
        ImVec4 hlBorder(0.35f, 0.65f, 1.0f, 1.0f);

        for (int c = 0; c < targetLen; ++c)
        {
            bool isCursor = (c == s_cursorPos);
            bool hasCh = !elementAt(s_cells, c).empty();

            ImVec4 bg = isCursor ? cursorBg : (hasCh ? filledBg : emptyBg);

            if (isCursor)
            {
                ImGui::PushStyleColor(ImGuiCol_Border, hlBorder);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 2.0f);
            }

            ImGui::PushStyleColor(ImGuiCol_Button, bg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(bg.x + 0.08f, bg.y + 0.08f, bg.z + 0.08f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(bg.x + 0.15f, bg.y + 0.15f, bg.z + 0.15f, 1.0f));

            const char *label = hasCh ? elementAt(s_cells, c).c_str() : " ";
            ImGui::PushID(5000 + c);
            if (ImGui::Button(label, ImVec2(slotSize, slotSize)))
            {
                s_cursorPos = c;
            }
            ImGui::PopID();

            ImGui::PopStyleColor(3);
            if (isCursor)
            {
                ImGui::PopStyleColor();
                ImGui::PopStyleVar();
            }

            if (c + 1 < targetLen)
            {
                ImGui::SameLine(0.0f, spacing);
            }
        }
    }

    // ── Empty rows for remaining attempts ──
    int filledRows = static_cast<int>(history.size()) + 1; // +1 for input row
    for (int row = filledRows; row < maxAttempts; ++row)
    {
        for (int c = 0; c < targetLen; ++c)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.18f, 0.20f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.18f, 0.18f, 0.20f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.18f, 0.18f, 0.20f, 1.0f));
            ImGui::PushID(row * 100 + c);
            ImGui::Button(" ", ImVec2(slotSize, slotSize));
            ImGui::PopID();
            ImGui::PopStyleColor(3);
            if (c + 1 < targetLen)
            {
                ImGui::SameLine(0.0f, spacing);
            }
        }
    }

    ImGui::Spacing();

    // ── Submit button ──
    ImGui::SetWindowFontScale(0.5f);
    if (ImGui::Button("Submit", ImVec2(100, 35)))
    {
        // Build guess string from cells
        std::string guess;
        for (auto &ch : s_cells)
        {
            guess += ch;
        }
        if (!guess.empty())
        {
            game.submitGuess(guess);
            // If the guess was accepted (attempt incremented or round ended),
            // clear cells for next attempt
            if (game.getLastError().empty() || game.getState() == GameState::RoundResult)
            {
                s_cells.assign(static_cast<std::size_t>(targetLen), "");
                s_cursorPos = 0;
            }
        }
    }
    ImGui::SetWindowFontScale(1.0f);

    // Show validation error inline
    auto &errMsg = game.getLastError();
    if (!errMsg.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.5f, 0.3f, 1.0f));
        ImGui::TextWrapped("%s", errMsg.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    drawColourLegend();

    // ── End left column, start right column for keyboard ──
    ImGui::EndChild();
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::BeginChild("##kbdPanel", ImVec2(0, -60), ImGuiChildFlags_None);

    // FR-019/FR-020: Virtual kana keyboard with Wordle highlighting
    auto fbMap = buildKanaFeedbackMap(game.getGuessHistory());
    drawVirtualKeyboard(s_kbdBuf, sizeof(s_kbdBuf), &fbMap);

    // Key pressed — place into current cell and advance
    if (s_kbdBuf[0] != '\0')
    {
        if (s_cursorPos >= 0 && s_cursorPos < targetLen)
        {
            elementAt(s_cells, s_cursorPos) = s_kbdBuf;
            s_kbdBuf[0] = '\0';
            // Advance to next empty cell
            for (int tries = 0; tries < targetLen; ++tries)
            {
                s_cursorPos++;
                if (s_cursorPos >= targetLen)
                {
                    s_cursorPos = 0;
                }
                if (elementAt(s_cells, s_cursorPos).empty())
                {
                    break;
                }
            }
        }
        else
        {
            s_kbdBuf[0] = '\0';
        }
    }

    // Dakuten on empty buffer → modify the previous cell
    if (s_kbdSignal.take(PendingKey::Dakuten))
    {
        int prev = (s_cursorPos - 1 + targetLen) % targetLen;
        if (!elementAt(s_cells, prev).empty())
        {
            char tmp[16] = {};
            (void)snprintf(tmp, sizeof(tmp), "%s", elementAt(s_cells, prev).c_str());
            if (cycleDakuten(tmp, sizeof(tmp)))
            {
                elementAt(s_cells, prev) = tmp;
            }
        }
    }
    if (s_kbdSignal.take(PendingKey::Small))
    {
        int prev = (s_cursorPos - 1 + targetLen) % targetLen;
        if (!elementAt(s_cells, prev).empty())
        {
            char tmp[16] = {};
            (void)snprintf(tmp, sizeof(tmp), "%s", elementAt(s_cells, prev).c_str());
            if (cycleSmallKana(tmp, sizeof(tmp)))
            {
                elementAt(s_cells, prev) = tmp;
            }
        }
    }
    // Backspace — clear current cell or step back
    if (s_kbdSignal.take(PendingKey::Backspace))
    {
        if (s_cursorPos >= 0 && s_cursorPos < targetLen && !elementAt(s_cells, s_cursorPos).empty())
        {
            elementAt(s_cells, s_cursorPos).clear();
        }
        else
        {
            // Step back
            s_cursorPos = (s_cursorPos - 1 + targetLen) % targetLen;
            elementAt(s_cells, s_cursorPos).clear();
        }
    }

    ImGui::EndChild();

    // ── Bottom control buttons ──
    ImGui::Separator();
    ImGui::SetWindowFontScale(0.5f);
    if (ImGui::Button("Give Up", ImVec2(140, 40)))
    {
        s_cells.clear();
        s_cursorPos = 0;
        s_kbdBuf[0] = '\0'; //-V1048
        game.skipRound();
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Stop Game", ImVec2(140, 40)))
    {
        s_cells.clear();
        s_cursorPos = 0;
        s_kbdBuf[0] = '\0'; //-V1048
        game.skipRound();
        game.returnToMenu();
    }
    ImGui::SetWindowFontScale(1.0f);
}

/** Centre the next @p width -wide item in the window's content region.
 *  The kanji-game screens live in a window far wider than their content;
 *  left-clinging 150px cells in a 900px window read as a layout accident
 *  (#350 feedback), so grids and prompts centre and cells scale.
 */
static void centerNextItem(float width)
{
    RECORD_CALL();
    const float avail = ImGui::GetContentRegionAvail().x;
    if (avail > width)
    {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - width) * 0.5f);
    }
}

/** Cell edge for an n-per-row grid: fill the window, clamped to sane bounds. */
static float kanjiCellSize(int perRow, float gap, float minPx, float maxPx)
{
    RECORD_CALL();
    const float availW = ImGui::GetContentRegionAvail().x;
    const float availH = ImGui::GetContentRegionAvail().y - 140.0f; // header/buttons reserve
    float cell = (availW - gap * static_cast<float>(perRow - 1)) / static_cast<float>(perRow);
    if (availH > 0.0f)
    {
        cell = (std::min)(cell, availH / 2.0f);
    }
    return (std::max)(minPx, (std::min)(cell, maxPx));
}

/** Kanji Forge (#352): pick the component pieces that build the target.
 *  Pieces render from their strokes (showOrder=false) with the character as
 *  a text fallback for anything the widget cannot draw; selection toggles a
 *  frame; Submit validates the multiset (品 needs all three 口).
 */
static std::vector<int> s_forgeSelection;
static std::vector<int> s_forgePlacement; // slot -> tray index, -1 empty
static std::uint64_t s_forgeRoundStamp = 0;
static bool s_recallBuilding = false; // recall (#352): flash seen, tray up

static void drawKanjiForgeScreen(KotobaBattle &game)
{
    RECORD_CALL();
    const auto tray = game.getKanjiForgeTray();
    if (tray.empty())
    {
        ImGui::TextUnformatted("No forge round.");
        return;
    }

    // New round -> clear the selection. The tray identity works as a stamp.
    const auto stamp = game.getRoundId();
    const auto slots = game.getKanjiForgeSlots();
    const int screenMode = game.getKanjiForgeScreenMode();
    const bool placeMode = screenMode == 1;
    if (stamp != s_forgeRoundStamp)
    {
        s_forgeRoundStamp = stamp;
        s_forgeSelection.clear();
        s_forgePlacement.assign(slots.size(), -1);
        s_recallBuilding = false;
    }

    // Recall (#352): flash the whole kanji first — no prompt, no tray —
    // and only then let the build begin. The player decides when they have
    // it; a timer would test stress, not memory.
    if (screenMode == 2 && !s_recallBuilding)
    {
        ImGui::SetWindowFontScale(0.55f);
        centerNextItem(ImGui::CalcTextSize("Memorize the kanji:").x);
        ImGui::TextDisabled("Memorize the kanji:");
        ImGui::SetWindowFontScale(1.0f);
        const float kBig = kanjiCellSize(1, 0.0f, 200.0f, 320.0f);
        const auto targetU32 = UnicodeConvert::detail::utf8ToUtf32(game.getKanjiForgeTargetLiteral());
        if (!targetU32.empty())
        {
            centerNextItem(kBig);
            KaiwaUI::drawKanjiStrokes(static_cast<uint32_t>(targetU32[0]), kBig, /*showOrder=*/false);
        }
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        centerNextItem(200.0f);
        if (ImGui::Button("Got it — build!", ImVec2(200, 44)))
        {
            s_recallBuilding = true;
        }
        ImGui::Spacing();
        centerNextItem(140.0f + 16.0f + 140.0f);
        if (ImGui::Button("Give Up", ImVec2(140, 40)))
        {
            game.skipRound();
        }
        ImGui::SameLine(0.0f, 16.0f);
        if (ImGui::Button("Stop Game", ImVec2(140, 40)))
        {
            game.skipRound();
            game.returnToMenu();
        }
        ImGui::SetWindowFontScale(1.0f);
        return;
    }
    if (placeMode && s_forgePlacement.size() != slots.size())
    {
        s_forgePlacement.assign(slots.size(), -1);
    }

    ImGui::SetWindowFontScale(0.55f);
    if (screenMode == 2)
    {
        // The flash was the prompt; naming the meaning here would turn the
        // memory drill back into a pick round.
        centerNextItem(ImGui::CalcTextSize("Rebuild the kanji you memorized:").x);
        ImGui::TextDisabled("Rebuild the kanji you memorized:");
    }
    else
    {
        centerNextItem(ImGui::CalcTextSize("Build the kanji for this meaning:").x);
        ImGui::TextDisabled("Build the kanji for this %s:", game.getKanjiForgePromptKindName());
        ImGui::SetWindowFontScale(0.9f);
        centerNextItem(ImGui::CalcTextSize(game.getKanjiForgePrompt().c_str()).x);
        ImGui::TextUnformatted(game.getKanjiForgePrompt().c_str());
    }
    ImGui::SetWindowFontScale(0.5f);
    {
        char hint[128];
        (void)std::snprintf(hint, sizeof(hint), "Shape: %s  (%d pieces)", game.getKanjiForgeSlotSummary().c_str(),
                            static_cast<int>(game.getKanjiForgeAnswerSize()));
        centerNextItem(ImGui::CalcTextSize(hint).x);
        ImGui::TextDisabled("%s", hint);
    }
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    constexpr float kGap = 18.0f;
    const float kCell = kanjiCellSize(4, kGap, 90.0f, 170.0f);
    const std::size_t perRow = 4;
    ImDrawList *draw = ImGui::GetWindowDrawList();

    if (placeMode && !slots.empty())
    {
        // The skeleton: one bordered slot per position, labelled underneath.
        // Clicking a filled slot returns its piece to the tray.
        const float kSlot = (std::min)(kCell, 120.0f);
        const auto n = static_cast<float>(slots.size());
        centerNextItem(kSlot * n + kGap * (n - 1.0f));
        for (std::size_t s = 0; s < slots.size(); ++s)
        {
            if (s > 0)
            {
                ImGui::SameLine(0.0f, kGap);
            }
            ImGui::PushID(static_cast<int>(1000 + s));
            ImGui::BeginGroup();
            const ImVec2 corner = ImGui::GetCursorScreenPos();
            const int placed = s_forgePlacement[s];
            const auto tray2 = game.getKanjiForgeTray();
            if (placed >= 0 && placed < static_cast<int>(tray2.size()))
            {
                if (!KaiwaUI::drawKanjiStrokes(tray2[static_cast<std::size_t>(placed)].codepoint, kSlot, false))
                {
                    ImGui::Dummy(ImVec2(kSlot, kSlot));
                }
            }
            else
            {
                ImGui::Dummy(ImVec2(kSlot, kSlot));
            }
            draw->AddRect(corner, ImVec2(corner.x + kSlot, corner.y + kSlot),
                          ImGui::GetColorU32(placed >= 0 ? kGameCorrect : ImVec4(0.5f, 0.5f, 0.55f, 1.0f)), 0.0f, 0,
                          2.0f);
            if (ImGui::IsItemHovered() && placed >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                s_forgePlacement[s] = -1;
            }
            ImGui::SetWindowFontScale(0.45f);
            const float labelW = ImGui::CalcTextSize(slots[s].c_str()).x;
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (kSlot - labelW) * 0.5f);
            ImGui::TextDisabled("%s", slots[s].c_str());
            ImGui::SetWindowFontScale(1.0f);
            ImGui::EndGroup();
            ImGui::PopID();
        }
        ImGui::Spacing();
    }

    for (std::size_t i = 0; i < tray.size(); ++i)
    {
        if (i % perRow != 0)
        {
            ImGui::SameLine(0.0f, kGap);
        }
        else
        {
            const std::size_t inRow = (std::min)(perRow, tray.size() - i);
            centerNextItem(kCell * static_cast<float>(inRow) + kGap * static_cast<float>(inRow - 1));
        }
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 corner = ImGui::GetCursorScreenPos();
        bool drawn = KaiwaUI::drawKanjiStrokes(tray[i].codepoint, kCell, /*showOrder=*/false);
        if (!drawn)
        {
            // Pool filtering keeps this rare; the text fallback keeps it
            // playable rather than blank if it ever happens.
            ImGui::Dummy(ImVec2(kCell, kCell));
            draw->AddText(nullptr, kCell * 0.7f, ImVec2(corner.x + kCell * 0.18f, corner.y + kCell * 0.12f),
                          ImGui::GetColorU32(ImGuiCol_Text), tray[i].element.c_str());
        }

        const bool selected = placeMode
                                  ? std::find(s_forgePlacement.begin(), s_forgePlacement.end(), static_cast<int>(i)) !=
                                        s_forgePlacement.end()
                                  : std::find(s_forgeSelection.begin(), s_forgeSelection.end(), static_cast<int>(i)) !=
                                        s_forgeSelection.end();
        const bool hovered = ImGui::IsItemHovered();
        if (selected)
        {
            draw->AddRect(corner, ImVec2(corner.x + kCell, corner.y + kCell), ImGui::GetColorU32(kGameCorrect), 0.0f, 0,
                          3.0f);
        }
        else if (hovered)
        {
            draw->AddRect(corner, ImVec2(corner.x + kCell, corner.y + kCell),
                          ImGui::GetColorU32(ImGuiCol_ButtonHovered), 0.0f, 0, 2.0f);
        }
        if (hovered)
        {
            // Same loupe as the duel; pieces without strokes already render
            // as text in the cell itself, so no tooltip fallback is needed.
            KaiwaUI::drawKanjiLens(tray[i].codepoint, corner, kCell);
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                if (placeMode)
                {
                    // Into the first empty slot; clicking a placed piece's
                    // slot (above) frees it again.
                    const bool alreadyPlaced = std::find(s_forgePlacement.begin(), s_forgePlacement.end(),
                                                         static_cast<int>(i)) != s_forgePlacement.end();
                    if (!alreadyPlaced)
                    {
                        for (auto &slotIdx : s_forgePlacement)
                        {
                            if (slotIdx < 0)
                            {
                                slotIdx = static_cast<int>(i);
                                break;
                            }
                        }
                    }
                }
                else if (selected)
                {
                    std::erase(s_forgeSelection, static_cast<int>(i));
                }
                else
                {
                    s_forgeSelection.push_back(static_cast<int>(i));
                }
            }
        }
        ImGui::PopID();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::SetWindowFontScale(0.5f);
    bool ready = false;
    if (placeMode)
    {
        const int filled = static_cast<int>(
            std::count_if(s_forgePlacement.begin(), s_forgePlacement.end(), [](int v) { return v >= 0; }));
        ImGui::Text("Placed %d of %d", filled, static_cast<int>(slots.size()));
        ready = !slots.empty() && filled == static_cast<int>(slots.size());
    }
    else
    {
        ImGui::Text("Picked %d of %d", static_cast<int>(s_forgeSelection.size()),
                    static_cast<int>(game.getKanjiForgeAnswerSize()));
        ready = s_forgeSelection.size() == game.getKanjiForgeAnswerSize();
    }
    ImGui::BeginDisabled(!ready);
    if (ImGui::Button("Forge!", ImVec2(140, 40)))
    {
        if (placeMode)
        {
            game.submitKanjiForgePlacement(s_forgePlacement);
            s_forgePlacement.clear();
        }
        else
        {
            game.submitKanjiForgeSelection(s_forgeSelection);
        }
        s_forgeSelection.clear();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Give Up", ImVec2(140, 40)))
    {
        s_forgeSelection.clear();
        game.skipRound();
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Stop Game", ImVec2(140, 40)))
    {
        s_forgeSelection.clear();
        game.skipRound();
        game.returnToMenu();
    }
    ImGui::SetWindowFontScale(1.0f);
}

/** Kanji Duel (#350): a meaning/reading prompt over four stroke-drawn kanji.
 *  The strokes carry no order numbers (showOrder=false) — the glyph is the
 *  question. Hovering any choice re-renders it at 3x in a tooltip; the
 *  stroke cache is size-independent, so the zoom costs one extra draw.
 */
static void drawKanjiDuelScreen(KotobaBattle &game)
{
    RECORD_CALL();
    const auto choices = game.getKanjiDuelChoices();
    if (choices.empty())
    {
        ImGui::TextUnformatted("No duel round.");
        return;
    }

    ImGui::SetWindowFontScale(0.55f);
    centerNextItem(ImGui::CalcTextSize("Which kanji matches this meaning?").x);
    ImGui::TextDisabled("Which kanji matches this %s?", game.getKanjiDuelPromptKindName());
    ImGui::SetWindowFontScale(0.9f);
    centerNextItem(ImGui::CalcTextSize(game.getKanjiDuelPrompt().c_str()).x);
    ImGui::TextUnformatted(game.getKanjiDuelPrompt().c_str());
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    constexpr float kGap = 24.0f;
    const float kCell = kanjiCellSize(2, kGap, 140.0f, 280.0f);
    ImDrawList *draw = ImGui::GetWindowDrawList();

    for (std::size_t i = 0; i < choices.size(); ++i)
    {
        if (i % 2 == 1)
        {
            ImGui::SameLine(0.0f, kGap);
        }
        else
        {
            centerNextItem(kCell * 2.0f + kGap);
        }
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 corner = ImGui::GetCursorScreenPos();
        const bool drawn = KaiwaUI::drawKanjiStrokes(choices[i], kCell, /*showOrder=*/false);
        if (!drawn)
        {
            // The pool filters to KanjiVG-covered kanji, so a miss here is
            // transient (the stroke cache retries while the corpus loads).
            // Show the character as text meanwhile — a readable cell beats
            // both a blank one and a collapsed layout.
            ImGui::Dummy(ImVec2(kCell, kCell));
            const std::string literal = UnicodeConvert::toUTF8(std::u32string(1, static_cast<char32_t>(choices[i])));
            const float glyphSize = kCell * 0.6f;
            const ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(glyphSize, FLT_MAX, 0.0f, literal.c_str());
            draw->AddText(nullptr, glyphSize,
                          ImVec2(corner.x + (kCell - textSize.x) * 0.5f, corner.y + (kCell - textSize.y) * 0.5f),
                          ImGui::GetColorU32(ImGuiCol_Text), literal.c_str());
        }
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
        {
            draw->AddRect(corner, ImVec2(corner.x + kCell, corner.y + kCell),
                          ImGui::GetColorU32(ImGuiCol_ButtonHovered), 0.0f, 0, 2.0f);
            // Magnifier loupe instead of the whole-kanji tooltip: the 3×
            // blow-up covered half the board; the lens magnifies the stroke
            // detail under the cursor and travels with it.
            KaiwaUI::drawKanjiLens(choices[i], corner, kCell);
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                game.submitKanjiDuelChoice(static_cast<int>(i));
            }
        }
        ImGui::PopID();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::SetWindowFontScale(0.5f);
    if (ImGui::Button("Give Up", ImVec2(140, 40)))
    {
        game.skipRound();
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Stop Game", ImVec2(140, 40)))
    {
        game.skipRound();
        game.returnToMenu();
    }
    ImGui::SetWindowFontScale(1.0f);
}

/// JMdict's ISO-639 language codes, spelled out. Only the ones that
/// actually appear on loanwords in the corpus; anything else shows its code
/// rather than a wrong guess.
static std::string languageName(const std::string &code)
{
    RECORD_CALL();
    static const std::map<std::string, const char *> kNames = {
        {"eng", "English"},  {"fre", "French"},     {"ger", "German"},    {"ita", "Italian"},    {"chi", "Chinese"},
        {"lat", "Latin"},    {"por", "Portuguese"}, {"spa", "Spanish"},   {"dut", "Dutch"},      {"rus", "Russian"},
        {"kor", "Korean"},   {"gre", "Greek"},      {"ara", "Arabic"},    {"heb", "Hebrew"},     {"hin", "Hindi"},
        {"tur", "Turkish"},  {"swe", "Swedish"},    {"nor", "Norwegian"}, {"dan", "Danish"},     {"pol", "Polish"},
        {"haw", "Hawaiian"}, {"may", "Malay"},      {"tha", "Thai"},      {"vie", "Vietnamese"},
    };
    const auto it = kNames.find(code);
    return it != kNames.end() ? it->second : code;
}

/** 外来語 → 和語 (#364): a katakana loanword, four native words, one
 *  click. The English meaning is deliberately NOT shown while choosing —
 *  the exercise is knowing the Japanese word, not translating.
 */
/** The cloze sentence as hoverable tokens: the words around the blank can
 *  be as unknown as the blanked one, so every dictionary-matched token
 *  grows a reading/meaning tooltip (a faint underline marks them). While
 *  the round is live the blank keeps its mark and its secret.
 */
static void drawClozeSentenceTokens(KotobaBattle &game, bool revealBlank)
{
    RECORD_CALL();
    const auto tokens = game.getClozeSentenceTokens();
    const int blank = game.getClozeBlankIndex();
    if (tokens.empty())
    {
        const std::string &plain = revealBlank ? game.getClozeSentence() : game.getClozeBlanked();
        ImGui::TextWrapped("%s", plain.c_str());
        return;
    }

    const auto textOf = [&](std::size_t i) -> const char *
    { return (!revealBlank && static_cast<int>(i) == blank) ? "〔？〕" : tokens[i].text.c_str(); };

    // Centre when the whole sentence fits one line, like the plain drawing.
    float total = 0.0f;
    for (std::size_t i = 0; i < tokens.size(); ++i)
    {
        total += ImGui::CalcTextSize(textOf(i)).x;
    }
    if (total <= ImGui::GetContentRegionAvail().x)
    {
        centerNextItem(total);
    }

    const float right = ImGui::GetWindowContentRegionMax().x;
    for (std::size_t i = 0; i < tokens.size(); ++i)
    {
        const char *text = textOf(i);
        if (i != 0)
        {
            ImGui::SameLine(0.0f, 0.0f);
            if (ImGui::GetCursorPosX() + ImGui::CalcTextSize(text).x > right)
            {
                ImGui::NewLine();
            }
        }
        ImGui::TextUnformatted(text);

        const bool masked = !revealBlank && static_cast<int>(i) == blank;
        const bool hasInfo = !masked && (!tokens[i].reading.empty() || !tokens[i].meaning.empty());
        if (!hasInfo)
        {
            continue;
        }
        const ImVec2 mn = ImGui::GetItemRectMin();
        const ImVec2 mx = ImGui::GetItemRectMax();
        ImGui::GetWindowDrawList()->AddLine(ImVec2(mn.x, mx.y - 1.0f), ImVec2(mx.x, mx.y - 1.0f),
                                            ImGui::GetColorU32(ImGuiCol_TextDisabled, 0.35f));
        if (ImGui::IsItemHovered())
        {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 14.0f);
            if (!tokens[i].reading.empty())
            {
                ImGui::TextUnformatted(tokens[i].reading.c_str());
            }
            if (!tokens[i].meaning.empty())
            {
                ImGui::TextDisabled("%s", tokens[i].meaning.c_str());
            }
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
}

/** Cloze Review (#368): a word the player kept looking up, blanked out of
 *  a real Tatoeba sentence; the translation is the clue; pool words compete
 *  for the blank. One click decides, like the duel.
 */
static void drawClozeScreen(KotobaBattle &game)
{
    RECORD_CALL();
    const auto choices = game.getClozeChoices();
    if (choices.empty())
    {
        ImGui::TextUnformatted("No cloze round.");
        return;
    }

    // Centre one-liners, wrap the rest (same treatment as Pattern Hunt).
    const auto sentenceLine = [](const std::string &text)
    {
        const float w = ImGui::CalcTextSize(text.c_str()).x;
        if (w <= ImGui::GetContentRegionAvail().x)
        {
            centerNextItem(w);
            ImGui::TextUnformatted(text.c_str());
        }
        else
        {
            ImGui::TextWrapped("%s", text.c_str());
        }
    };

    ImGui::SetWindowFontScale(0.55f);
    centerNextItem(ImGui::CalcTextSize("Which word fills the blank?").x);
    ImGui::TextDisabled("Which word fills the blank?");
    ImGui::SetWindowFontScale(0.85f);
    drawClozeSentenceTokens(game, false);
    ImGui::SetWindowFontScale(0.55f);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    sentenceLine(game.getClozeTranslation());
    ImGui::PopStyleColor();
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Wide buttons stacked, like the Gairaigo screen — word lengths vary.
    ImGui::SetWindowFontScale(0.8f);
    float buttonW = 300.0f;
    for (const auto &c : choices)
    {
        buttonW = (std::max)(buttonW, ImGui::CalcTextSize(c.c_str()).x + 64.0f);
    }
    buttonW = (std::min)(buttonW, ImGui::GetContentRegionAvail().x);
    for (std::size_t i = 0; i < choices.size(); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        centerNextItem(buttonW);
        if (ImGui::Button(choices[i].c_str(), ImVec2(buttonW, 52)))
        {
            game.submitClozeChoice(static_cast<int>(i));
        }
        ImGui::PopID();
    }
    ImGui::SetWindowFontScale(1.0f);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::SetWindowFontScale(0.5f);
    centerNextItem(140.0f + 16.0f + 140.0f);
    if (ImGui::Button("Give Up", ImVec2(140, 40)))
    {
        game.skipRound();
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Stop Game", ImVec2(140, 40)))
    {
        game.skipRound();
        game.returnToMenu();
    }
    ImGui::SetWindowFontScale(1.0f);
}

/** Sounds the Same (spec 021, US1): a reading and a gloss on top, the words
 *  that share that reading below. One click decides, like the duel. The
 *  rivals are real homophones, so nothing here is a trick question - the
 *  learner is doing exactly what a reader does when they meet きゅう.
 */
static void drawHomophoneScreen(KotobaBattle &game)
{
    RECORD_CALL();
    const auto choices = game.getHomophoneChoices();
    if (choices.empty())
    {
        ImGui::TextUnformatted("No round.");
        return;
    }

    ImGui::SetWindowFontScale(0.55f);
    centerNextItem(ImGui::CalcTextSize("Which word is written this way?").x);
    ImGui::TextDisabled("Which word is written this way?");
    ImGui::SetWindowFontScale(1.6f);
    centerNextItem(ImGui::CalcTextSize(game.getHomophonePrompt().c_str()).x);
    ImGui::TextUnformatted(game.getHomophonePrompt().c_str());
    ImGui::SetWindowFontScale(0.7f);
    centerNextItem(ImGui::CalcTextSize(game.getHomophoneGloss().c_str()).x);
    ImGui::TextUnformatted(game.getHomophoneGloss().c_str());
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Wide buttons stacked, like the Gairaigo screen - word lengths vary.
    ImGui::SetWindowFontScale(0.9f);
    float buttonW = 240.0f;
    for (const auto &c : choices)
    {
        buttonW = (std::max)(buttonW, ImGui::CalcTextSize(c.c_str()).x + 64.0f);
    }
    buttonW = (std::min)(buttonW, ImGui::GetContentRegionAvail().x);
    for (std::size_t i = 0; i < choices.size(); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        centerNextItem(buttonW);
        if (ImGui::Button(choices[i].c_str(), ImVec2(buttonW, 56)))
        {
            game.submitHomophoneChoice(static_cast<int>(i));
        }
        ImGui::PopID();
    }
    ImGui::SetWindowFontScale(1.0f);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::SetWindowFontScale(0.5f);
    centerNextItem(140.0f + 16.0f + 140.0f);
    if (ImGui::Button("Give Up", ImVec2(140, 40)))
    {
        game.skipRound();
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Stop Game", ImVec2(140, 40)))
    {
        game.skipRound();
        game.returnToMenu();
    }
    ImGui::SetWindowFontScale(1.0f);
}

/** "Same family" (spec 021, US4): WordNet's synset for the answer, on the
 *  result screen only. Labelled "Same family" and never "Same meaning" -
 *  a synset groups words by meaning family, and 始まる / 開始する are one
 *  family without being swappable in a sentence. Absent, silently, when the
 *  word has no recorded family or the corpus ships without WordNet.
 */
static void drawSameFamily(KotobaBattle &game)
{
    RECORD_CALL();
    const auto family = game.getSameFamily();
    if (family.empty())
    {
        return;
    }
    std::string row;
    for (const auto &w : family)
    {
        row += row.empty() ? w : "   " + w;
    }
    ImGui::Spacing();
    ImGui::SetWindowFontScale(0.55f);
    centerNextItem(ImGui::CalcTextSize("Same family:").x);
    ImGui::TextDisabled("Same family:");
    centerNextItem(ImGui::CalcTextSize(row.c_str()).x);
    ImGui::TextUnformatted(row.c_str());
}

/** Opposites (spec 021, US2): the word, its reading and the sense meant on
 *  top; below, its recorded opposite among same-kind lookalikes. One click
 *  decides. The prompt's own gloss is shown so the learner knows WHICH
 *  sense is asked about; what the answer means is kept for the result.
 */
static void drawAntonymScreen(KotobaBattle &game)
{
    RECORD_CALL();
    const auto choices = game.getAntonymChoices();
    if (choices.empty())
    {
        ImGui::TextUnformatted("No round.");
        return;
    }

    ImGui::SetWindowFontScale(0.55f);
    centerNextItem(ImGui::CalcTextSize("Which word is its opposite?").x);
    ImGui::TextDisabled("Which word is its opposite?");
    ImGui::SetWindowFontScale(1.6f);
    centerNextItem(ImGui::CalcTextSize(game.getAntonymPrompt().c_str()).x);
    ImGui::TextUnformatted(game.getAntonymPrompt().c_str());
    ImGui::SetWindowFontScale(0.7f);
    if (!game.getAntonymPromptReading().empty())
    {
        centerNextItem(ImGui::CalcTextSize(game.getAntonymPromptReading().c_str()).x);
        ImGui::TextDisabled("%s", game.getAntonymPromptReading().c_str());
    }
    if (!game.getAntonymPromptGloss().empty())
    {
        centerNextItem(ImGui::CalcTextSize(game.getAntonymPromptGloss().c_str()).x);
        ImGui::TextUnformatted(game.getAntonymPromptGloss().c_str());
    }
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::SetWindowFontScale(0.9f);
    float buttonW = 240.0f;
    for (const auto &c : choices)
    {
        buttonW = (std::max)(buttonW, ImGui::CalcTextSize(c.c_str()).x + 64.0f);
    }
    buttonW = (std::min)(buttonW, ImGui::GetContentRegionAvail().x);
    for (std::size_t i = 0; i < choices.size(); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        centerNextItem(buttonW);
        if (ImGui::Button(choices[i].c_str(), ImVec2(buttonW, 56)))
        {
            game.submitAntonymChoice(static_cast<int>(i));
        }
        ImGui::PopID();
    }
    ImGui::SetWindowFontScale(1.0f);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::SetWindowFontScale(0.5f);
    centerNextItem(140.0f + 16.0f + 140.0f);
    if (ImGui::Button("Give Up", ImVec2(140, 40)))
    {
        game.skipRound();
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Stop Game", ImVec2(140, 40)))
    {
        game.skipRound();
        game.returnToMenu();
    }
    ImGui::SetWindowFontScale(1.0f);
}

static void drawGairaigoScreen(KotobaBattle &game)
{
    RECORD_CALL();
    const auto choices = game.getGairaigoChoices();
    const auto readings = game.getGairaigoChoiceReadings();
    if (choices.empty())
    {
        ImGui::TextUnformatted("No round.");
        return;
    }

    ImGui::SetWindowFontScale(0.55f);
    centerNextItem(ImGui::CalcTextSize("Which Japanese word means the same?").x);
    ImGui::TextDisabled("Which Japanese word means the same?");
    ImGui::SetWindowFontScale(1.6f);
    centerNextItem(ImGui::CalcTextSize(game.getGairaigoPrompt().c_str()).x);
    ImGui::TextUnformatted(game.getGairaigoPrompt().c_str());
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Wide buttons stacked: the words vary in length and a grid would make
    // the short ones look like the odd one out.
    ImGui::SetWindowFontScale(0.8f);
    float buttonW = 300.0f;
    for (const auto &c : choices)
    {
        buttonW = (std::max)(buttonW, ImGui::CalcTextSize(c.c_str()).x + 64.0f);
    }
    buttonW = (std::min)(buttonW, ImGui::GetContentRegionAvail().x);
    for (std::size_t i = 0; i < choices.size(); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        centerNextItem(buttonW);
        if (ImGui::Button(choices[i].c_str(), ImVec2(buttonW, 52)))
        {
            game.submitGairaigoChoice(static_cast<int>(i));
        }
        ImGui::PopID();
    }
    ImGui::SetWindowFontScale(1.0f);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::SetWindowFontScale(0.5f);
    centerNextItem(140.0f + 16.0f + 140.0f);
    if (ImGui::Button("Give Up", ImVec2(140, 40)))
    {
        game.skipRound();
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Stop Game", ImVec2(140, 40)))
    {
        game.skipRound();
        game.returnToMenu();
    }
    ImGui::SetWindowFontScale(1.0f);
}

/** Pattern Hunt (#353): the sentence with its grammar pattern blanked, the
 *  translation as context, four book patterns competing for the blank.
 *  One click decides, like the duel.
 */
static void drawPatternHuntScreen(KotobaBattle &game)
{
    RECORD_CALL();
    const auto choices = game.getPatternHuntChoices();
    if (choices.empty())
    {
        ImGui::TextUnformatted("No pattern round.");
        return;
    }

    // Centre one-liners, wrap the rest — sentence widths vary too much for
    // fixed centring (same treatment as the Sentence Builder screens).
    const auto sentenceLine = [](const std::string &text)
    {
        const float w = ImGui::CalcTextSize(text.c_str()).x;
        if (w <= ImGui::GetContentRegionAvail().x)
        {
            centerNextItem(w);
            ImGui::TextUnformatted(text.c_str());
        }
        else
        {
            ImGui::TextWrapped("%s", text.c_str());
        }
    };

    ImGui::SetWindowFontScale(0.55f);
    centerNextItem(ImGui::CalcTextSize("Which pattern fills the blank?").x);
    ImGui::TextDisabled("Which pattern fills the blank?");
    ImGui::SetWindowFontScale(0.85f);
    sentenceLine(game.getPatternHuntBlanked());
    ImGui::SetWindowFontScale(0.55f);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    sentenceLine(game.getPatternHuntTranslation());
    ImGui::PopStyleColor();
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // The four patterns, stacked and centred; the printed template is the
    // label — the learner picks the pattern, not just its needle.
    ImGui::SetWindowFontScale(0.7f);
    float buttonW = 320.0f;
    for (const auto &c : choices)
    {
        buttonW = (std::max)(buttonW, ImGui::CalcTextSize(c.c_str()).x + 48.0f);
    }
    buttonW = (std::min)(buttonW, ImGui::GetContentRegionAvail().x);
    for (std::size_t i = 0; i < choices.size(); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        centerNextItem(buttonW);
        if (ImGui::Button(choices[i].c_str(), ImVec2(buttonW, 44)))
        {
            game.submitPatternHuntChoice(static_cast<int>(i));
        }
        ImGui::PopID();
    }
    ImGui::SetWindowFontScale(1.0f);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::SetWindowFontScale(0.5f);
    centerNextItem(140.0f + 16.0f + 140.0f);
    if (ImGui::Button("Give Up", ImVec2(140, 40)))
    {
        game.skipRound();
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Stop Game", ImVec2(140, 40)))
    {
        game.skipRound();
        game.returnToMenu();
    }
    ImGui::SetWindowFontScale(1.0f);
}

/** Sentence Builder (#351): rebuild a Tatoeba sentence from its shuffled
 *  tokens, prompted by the English translation. Click a bank tile to append
 *  it to the sentence; click an assembled tile to send it back. Trailing
 *  punctuation is shown greyed at the end — never part of the puzzle.
 */
static std::vector<int> s_sentenceOrder;
static std::uint64_t s_sentenceStamp = 0;

static void drawSentenceScreen(KotobaBattle &game)
{
    RECORD_CALL();
    const auto tiles = game.getSentenceTiles();
    if (tiles.empty())
    {
        ImGui::TextUnformatted("No sentence round.");
        return;
    }

    // New round -> reset the arrangement.
    const auto stamp = game.getRoundId();
    if (stamp != s_sentenceStamp)
    {
        s_sentenceStamp = stamp;
        s_sentenceOrder.clear();
    }

    ImGui::SetWindowFontScale(0.55f);
    centerNextItem(ImGui::CalcTextSize("Rebuild the Japanese for:").x);
    ImGui::TextDisabled("Rebuild the Japanese for:");
    ImGui::SetWindowFontScale(0.7f);
    {
        const std::string &prompt = game.getSentencePrompt();
        const float w = ImGui::CalcTextSize(prompt.c_str()).x;
        if (w <= ImGui::GetContentRegionAvail().x)
        {
            centerNextItem(w);
            ImGui::TextUnformatted(prompt.c_str());
        }
        else
        {
            ImGui::TextWrapped("%s", prompt.c_str());
        }
    }
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    const ImGuiStyle &style = ImGui::GetStyle();
    const float rowRight = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    // Emits SameLine unless the next tile would cross the window edge —
    // tiles flow like text and wrap like it too.
    auto flowNext = [&](bool firstInFlow, const char *label)
    {
        if (firstInFlow)
        {
            return;
        }
        const float nextW = ImGui::CalcTextSize(label).x + style.FramePadding.x * 2.0f;
        if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + nextW < rowRight)
        {
            ImGui::SameLine();
        }
    };

    // ── The sentence so far: click a tile to send it back to the bank ──
    ImGui::SetWindowFontScale(0.7f);
    if (s_sentenceOrder.empty())
    {
        ImGui::SetWindowFontScale(0.5f);
        ImGui::TextDisabled("(click the tiles below, in order)");
        ImGui::SetWindowFontScale(0.7f);
    }
    int removeAt = -1;
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.32f, 0.22f, 1.0f));
    for (std::size_t i = 0; i < s_sentenceOrder.size(); ++i)
    {
        const int tileIdx = s_sentenceOrder[i];
        if (tileIdx < 0 || tileIdx >= static_cast<int>(tiles.size()))
        {
            continue;
        }
        const std::string &label = tiles[static_cast<std::size_t>(tileIdx)];
        flowNext(i == 0, label.c_str());
        ImGui::PushID(static_cast<int>(1000 + i));
        if (ImGui::Button(label.c_str()))
        {
            removeAt = static_cast<int>(i);
        }
        ImGui::PopID();
    }
    ImGui::PopStyleColor();
    if (!game.getSentenceTrailing().empty() && !s_sentenceOrder.empty())
    {
        flowNext(false, game.getSentenceTrailing().c_str());
        ImGui::TextDisabled("%s", game.getSentenceTrailing().c_str());
    }
    if (removeAt >= 0)
    {
        s_sentenceOrder.erase(s_sentenceOrder.begin() + removeAt);
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // ── The bank: the tiles not yet placed ──
    std::vector<bool> used(tiles.size(), false);
    for (const int idx : s_sentenceOrder)
    {
        if (idx >= 0 && idx < static_cast<int>(tiles.size()))
        {
            used[static_cast<std::size_t>(idx)] = true;
        }
    }
    bool firstBank = true;
    for (std::size_t i = 0; i < tiles.size(); ++i)
    {
        if (used[i])
        {
            continue;
        }
        flowNext(firstBank, tiles[i].c_str());
        firstBank = false;
        ImGui::PushID(static_cast<int>(2000 + i));
        if (ImGui::Button(tiles[i].c_str()))
        {
            s_sentenceOrder.push_back(static_cast<int>(i));
        }
        ImGui::PopID();
    }
    if (firstBank)
    {
        ImGui::SetWindowFontScale(0.5f);
        ImGui::TextDisabled("(all tiles placed)");
        ImGui::SetWindowFontScale(0.7f);
    }
    ImGui::SetWindowFontScale(1.0f);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::SetWindowFontScale(0.5f);
    {
        char progress[64];
        (void)std::snprintf(progress, sizeof(progress), "Placed %d of %d", static_cast<int>(s_sentenceOrder.size()),
                            static_cast<int>(tiles.size()));
        centerNextItem(ImGui::CalcTextSize(progress).x);
        ImGui::TextDisabled("%s", progress);
    }
    const bool complete = s_sentenceOrder.size() == tiles.size();
    centerNextItem(160.0f + 16.0f + 140.0f + 16.0f + 140.0f);
    if (!complete)
    {
        ImGui::BeginDisabled();
    }
    if (ImGui::Button("Check!", ImVec2(160, 40)))
    {
        game.submitSentenceOrder(s_sentenceOrder);
    }
    if (!complete)
    {
        ImGui::EndDisabled();
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Give Up", ImVec2(140, 40)))
    {
        game.skipRound();
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Stop Game", ImVec2(140, 40)))
    {
        game.skipRound();
        game.returnToMenu();
    }
    ImGui::SetWindowFontScale(1.0f);
}

/** T025: Round result screen — win/loss banner, word details, buttons. */
/**
 * Jukugo Dominoes (PC prototype; docs/jukugo_dominoes_current_game_design.md).
 *
 * One screen holds the whole match: the chain so far, the table kanji
 * drawn from its strokes, the hand as cards, and — when a pair is not a
 * word — the Reading Defense risk dialog. Selection then placement keeps
 * left/right physical (§9): the two placement buttons show the actual
 * candidate pairs, not "left"/"right" labels.
 */
static void drawJukugoScreen(KotobaBattle &game)
{
    RECORD_CALL();
    const auto *match = game.getJukugoMatch();
    if (match == nullptr)
    {
        ImGui::TextUnformatted("No match.");
        return;
    }

    static int s_selected = -1;
    static Kotoba::Jukugo::MoveResult s_last;
    static int s_defLeft = -1, s_defRight = -1;
    static bool s_defenseWasOpen = false;
    static Kotoba::Jukugo::Rules::BreakResult s_break; // last Crack/Cut, announced like a verdict
    static bool s_cutting = false;                     // the Cut part-chooser is open
    if (!match->defense.has_value() && !s_defenseWasOpen)
    {
        s_defLeft = s_defRight = -1;
    }
    // A fresh deal must not inherit the last match's selection, reveal
    // line, or break banner. Freshness is the deal's own signature (no
    // plies of any kind yet); acting on the RISING edge only, so merely
    // selecting a card in an untouched position is not undone.
    const bool fresh = match->chain.empty() && match->score == 0 && match->cpuScore == 0 && match->passes == 0 &&
                       match->triedWords.empty();
    static bool s_wasFresh = false;
    static bool s_wasDead = false;   // for the dead-hand flash edge
    static double s_deadAt = -100.0; // when the position died
    if (fresh && !s_wasFresh)
    {
        s_selected = -1;
        s_last = {};
        s_break = {};
        s_cutting = false;
        s_wasDead = false;
        s_deadAt = -100.0;
    }
    s_wasFresh = fresh;
    // A card can be broken when the dictionary knows its parts.
    const auto breakable = [&](int index)
    {
        if (index < 0 || index >= static_cast<int>(match->hand.size()))
        {
            return false;
        }
        const auto *info = game.getJukugoKanjiInfo(match->hand[static_cast<std::size_t>(index)]);
        return info != nullptr && !info->parts.empty();
    };
    // Cut needs more than parts: at least one radical ANSWER on file
    // (the corpus's stroke-group table) — the quiz has to have an answer
    // before it may be asked.
    const auto cuttable = [&](int index)
    {
        if (index < 0 || index >= static_cast<int>(match->hand.size()))
        {
            return false;
        }
        const auto *info = game.getJukugoKanjiInfo(match->hand[static_cast<std::size_t>(index)]);
        return info != nullptr && !info->parts.empty() && !info->radicals.empty();
    };

    // The position's facts, computed once for the whole frame: the badge
    // states them, the hand and buttons obey them.
    const bool hasMove = game.jukugoPlayerHasMove();
    bool anyBreakable = false;
    for (int i = 0; i < static_cast<int>(match->hand.size()); ++i)
    {
        anyBreakable = anyBreakable || breakable(i);
    }
    // Dead-hand mode strips the board to what is REAL (field feedback:
    // pair buttons in a dead hand "look strange" — the game just said no
    // pair is a word, so offering them is a trap, not a choice). A card
    // must support an actual action to be clickable: exchange keeps
    // every card live while air lasts; without air, only a card that
    // cracks or cuts still is one.
    const auto cardActive = [&](int index) { return hasMove || match->air > 0 || breakable(index); };
    if (s_selected >= 0 && !cardActive(s_selected))
    {
        s_selected = -1; // the hand died under the selection
    }

    // ── Header: the match economy at a glance ──
    ImGui::SetWindowFontScale(0.5f);
    {
        // The going-out fuse (D18): Tanuki's shrinking hand is the
        // threat in this game — since D16 its going out confiscates the
        // stroke weight of everything you still hold. Amber at two,
        // burning at one.
        const int cpuCards = static_cast<int>(match->cpuHand.size());
        const ImVec4 fuse = cpuCards <= 1   ? kGameUrgent
                            : cpuCards == 2 ? kGameCaution
                                            : ImGui::GetStyleColorVec4(ImGuiCol_Text);
        ImGui::PushStyleColor(ImGuiCol_Text, fuse);
        ImGui::Text(cpuCards == 1 ? "Tanuki: LAST CARD" : "Tanuki holds %d cards", cpuCards);
        ImGui::PopStyleColor();
        if (cpuCards <= 2 && ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("If Tanuki goes out, the strokes of your unplayed cards become its points.");
        }
        ImGui::SameLine(0.0f, 16.0f);
        // The yama is the match clock: when it dries, the score decides.
        const int pool = static_cast<int>(match->deck.size());
        ImGui::PushStyleColor(ImGuiCol_Text,
                              pool < 10 ? kGameCaution : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::Text("\xC2\xB7   pool %d", pool);
        ImGui::PopStyleColor();
        if (pool < 10 && ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("The pool is the clock - when it dries, the score decides the match.");
        }
    }
    ImGui::SameLine(0.0f, 40.0f);
    ImGui::Text("You %d : %d CPU", match->score, match->cpuScore);
    ImGui::SameLine(0.0f, 40.0f);
    const bool lowConf = match->confidence < 0.95f;
    ImGui::PushStyleColor(ImGuiCol_Text, lowConf ? kGameLowConfidence : kGameCorrectSoft);
    ImGui::Text("Confidence x%.2f", static_cast<double>(match->confidence));
    ImGui::PopStyleColor();
    ImGui::SameLine(0.0f, 40.0f);
    {
        // The exchange pips — ◆ per exchange left. "Air" is the design
        // log's word for this scarcity (D16); the SCREEN says what a
        // first-time player already knows the meaning of (field:
        // "change air to something more clear for generic user").
        std::string pips = "swaps ";
        for (int i = 0; i < Kotoba::Jukugo::Match::kAir; ++i)
        {
            pips += i < match->air ? "\xE2\x97\x86" : "\xE2\x97\x87";
        }
        ImGui::TextUnformatted(pips.c_str());
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Card swaps left this match. At zero, being stuck costs the turn.");
        }
    }
    if (match->nextRewardHalved)
    {
        ImGui::SameLine(0.0f, 40.0f);
        ImGui::TextDisabled("next word x0.5 (hint)");
    }

    // ── The status badge: the position stated as a FACT in one stable
    //    spot, the explanation on hover (field feedback: "just state the
    //    fact. give explanation if hovered... a separate status badge
    //    that will be changing during the game"). No more paragraph
    //    pushing the layout around. ──
    {
        const char *fact;
        const char *why;
        ImVec4 tone;
        if (match->defense.has_value())
        {
            fact = "Reading defense";
            why = "The pair was not a word. Say how each kanji reads in a compound, or take the penalty.";
            tone = ImVec4(0.85f, 0.50f, 0.45f, 1.0f);
        }
        else if (hasMove)
        {
            fact = "Your move";
            why = "A word is possible - pick a card, then a side.";
            tone = kGameCorrectSoft;
        }
        else if (match->air > 0)
        {
            fact = "Dead hand";
            why = "No pair makes a word. Exchange a card (uses 1 swap), or crack / cut one into its parts.";
            tone = kGameCaution;
        }
        else if (anyBreakable)
        {
            fact = "Dead hand - no swaps";
            why = "No pair and no swaps left. Crack or cut a card - one of its parts becomes a new card.";
            tone = kGameCaution;
        }
        else
        {
            fact = "Dead hand - pass";
            why = "No pair, no swaps, nothing splits. Pass the turn below.";
            tone = kGameCaution;
        }
        ImGui::SameLine();
        const ImVec2 textSize = ImGui::CalcTextSize(fact);
        const float rightEdge = ImGui::GetWindowWidth() - textSize.x - 34.0f;
        if (rightEdge > ImGui::GetCursorPosX())
        {
            ImGui::SetCursorPosX(rightEdge);
        }
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x - 9.0f, at.y - 3.0f),
                                                  ImVec2(at.x + textSize.x + 9.0f, at.y + textSize.y + 3.0f),
                                                  ImGui::GetColorU32(ImVec4(tone.x, tone.y, tone.z, 0.14f)), 7.0f);
        ImGui::GetWindowDrawList()->AddRect(ImVec2(at.x - 9.0f, at.y - 3.0f),
                                            ImVec2(at.x + textSize.x + 9.0f, at.y + textSize.y + 3.0f),
                                            ImGui::GetColorU32(tone), 7.0f, 0, 1.5f);
        ImGui::PushStyleColor(ImGuiCol_Text, tone);
        ImGui::TextUnformatted(fact);
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", why);
        }
    }

    // ── The dead-hand FLASH (field request): the moment the position
    //    dies, say so in the middle of the board — the badge is the
    //    persistent fact, this is the event. Foreground list: on top of
    //    everything, fading out in ~2.4s. ──
    if (!hasMove && !s_wasDead)
    {
        s_deadAt = ImGui::GetTime();
    }
    s_wasDead = !hasMove;
    if (const double deadAge = ImGui::GetTime() - s_deadAt; deadAge < 2.4)
    {
        const float alpha = deadAge > 1.6 ? static_cast<float>((2.4 - deadAge) / 0.8) : 1.0f;
        ImDrawList *fg = ImGui::GetForegroundDrawList();
        ImFont *font = ImGui::GetFont();
        const ImVec2 winPos = ImGui::GetWindowPos();
        const ImVec2 winSize = ImGui::GetWindowSize();
        const float cx = winPos.x + winSize.x * 0.5f;
        const float cy = winPos.y + winSize.y * 0.40f;
        const char *head = "DEAD HAND";
        const char *sub = "exchange, crack, or cut";
        constexpr float headSize = 46.0f;
        constexpr float subSize = 21.0f;
        const ImVec2 headSz = font->CalcTextSizeA(headSize, FLT_MAX, 0.0f, head);
        const ImVec2 subSz = font->CalcTextSizeA(subSize, FLT_MAX, 0.0f, sub);
        const float halfW = (std::max)(headSz.x, subSz.x) * 0.5f + 26.0f;
        fg->AddRectFilled(ImVec2(cx - halfW, cy - 16.0f), ImVec2(cx + halfW, cy + headSz.y + subSz.y + 24.0f),
                          ImGui::GetColorU32(ImVec4(0.102f, 0.125f, 0.188f, 0.85f * alpha)), 10.0f);
        fg->AddText(font, headSize, ImVec2(cx - headSz.x * 0.5f, cy),
                    ImGui::GetColorU32(ImVec4(0.90f, 0.72f, 0.35f, alpha)), head);
        fg->AddText(font, subSize, ImVec2(cx - subSz.x * 0.5f, cy + headSz.y + 6.0f),
                    ImGui::GetColorU32(ImVec4(0.75f, 0.70f, 0.60f, alpha)), sub);
    }

    // ── The chain so far — hover any link for its word (§11) ──
    if (!match->chain.empty())
    {
        ImGui::SetWindowFontScale(0.75f);
        const std::size_t from = match->chain.size() > 8 ? match->chain.size() - 8 : 0;
        for (std::size_t i = from; i < match->chain.size(); ++i)
        {
            const auto &word = match->chain[i];
            if (i > from)
            {
                ImGui::SameLine(0.0f, 6.0f);
                ImGui::TextDisabled("-");
                ImGui::SameLine(0.0f, 6.0f);
            }
            ImGui::PushStyleColor(ImGuiCol_Text,
                                  word.byPlayer ? ImVec4(0.85f, 0.85f, 1.0f, 1.0f) : ImVec4(0.75f, 0.65f, 0.55f, 1.0f));
            ImGui::TextUnformatted(word.surface.c_str());
            ImGui::PopStyleColor();
            // The faint underline is the hover invitation, same idiom as
            // the cloze tokens — without it nobody discovers the tooltip.
            {
                const ImVec2 mn = ImGui::GetItemRectMin();
                const ImVec2 mx = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddLine(ImVec2(mn.x, mx.y - 1.0f), ImVec2(mx.x, mx.y - 1.0f),
                                                    ImGui::GetColorU32(ImGuiCol_TextDisabled, 0.35f));
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(word.reading.c_str());
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 14.0f);
                ImGui::TextUnformatted(word.meaning.c_str());
                ImGui::PopTextWrapPos();
                if (word.byPlayer)
                {
                    ImGui::TextDisabled("+%d - you%s", word.points, word.discovered ? " - NEW" : "");
                }
                else
                {
                    ImGui::TextDisabled("cpu%s", word.discovered ? " - NEW" : "");
                }
                ImGui::EndTooltip();
            }
        }
    }
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Separator();

    // ── The table kanji, stroke-drawn like the duel's ──
    const auto tableCps = UnicodeConvert::detail::utf8ToUtf32(match->table);
    constexpr float kTable = 120.0f;
    centerNextItem(kTable);
    const ImVec2 tableCorner = ImGui::GetCursorScreenPos();
    if (tableCps.size() == 1 && !KaiwaUI::drawKanjiStrokes(static_cast<uint32_t>(tableCps[0]), kTable, false))
    {
        ImGui::Dummy(ImVec2(kTable, kTable));
        ImDrawList *draw = ImGui::GetWindowDrawList();
        const float glyph = kTable * 0.8f;
        const ImVec2 sz = ImGui::GetFont()->CalcTextSizeA(glyph, FLT_MAX, 0.0f, match->table.c_str());
        draw->AddText(nullptr, glyph,
                      ImVec2(tableCorner.x + (kTable - sz.x) * 0.5f, tableCorner.y + (kTable - sz.y) * 0.5f),
                      ImGui::GetColorU32(ImGuiCol_Text), match->table.c_str());
    }
    // The table kanji teaches its face like the hand cards do (field
    // feedback): its readings are half of every compound decision.
    if (ImGui::IsItemHovered())
    {
        if (const auto *info = game.getJukugoKanjiInfo(match->table))
        {
            std::string readings;
            for (const auto &r : info->on)
            {
                readings += readings.empty() ? r : ("\xE3\x83\xBB" + r);
            }
            for (const auto &r : info->kun)
            {
                readings += readings.empty() ? r : ("\xE3\x83\xBB" + r);
            }
            std::string meanings;
            for (const auto &meaning : info->meanings)
            {
                meanings += meanings.empty() ? meaning : (", " + meaning);
            }
            if (!readings.empty() || !meanings.empty())
            {
                ImGui::BeginTooltip();
                if (!readings.empty())
                {
                    ImGui::TextUnformatted(readings.c_str());
                }
                if (!meanings.empty())
                {
                    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 14.0f);
                    ImGui::TextDisabled("%s", meanings.c_str());
                    ImGui::PopTextWrapPos();
                }
                ImGui::EndTooltip();
            }
        }
    }

    // ── The opponent's act, witnessed (D18 slice 1: "I don't feel any
    //    pressure... just a line at the top"). Tanuki's reply and its
    //    stuck exchanges are EVENTS the player watches happen, not
    //    bookkeeping that already happened. Detection is a chain diff —
    //    the engine resolved everything synchronously; the shell makes
    //    the opponent's half legible. ──
    static std::string s_cpuHead, s_cpuSub;
    static double s_cpuAt = -100.0;
    static std::size_t s_seenChain = 0;
    static bool s_seenCpuExchange = false;
    static bool s_wasFreshCpu = false;
    if (fresh && !s_wasFreshCpu)
    {
        s_seenChain = match->chain.size();
        s_cpuAt = -100.0;
        s_seenCpuExchange = false;
    }
    s_wasFreshCpu = fresh;
    if (match->chain.size() != s_seenChain)
    {
        if (match->chain.size() > s_seenChain && !match->chain.empty() && !match->chain.back().byPlayer)
        {
            const auto &word = match->chain.back();
            s_cpuHead = "Tanuki: " + word.surface + " (" + word.reading + ")" + (word.discovered ? "  NEW" : "");
            s_cpuSub = word.meaning;
            s_cpuAt = ImGui::GetTime();
        }
        s_seenChain = match->chain.size();
    }
    if (match->cpuExchanged && !s_seenCpuExchange)
    {
        s_cpuHead = "Tanuki is stuck - it exchanges a card.";
        s_cpuSub.clear();
        s_cpuAt = ImGui::GetTime();
    }
    s_seenCpuExchange = match->cpuExchanged;
    if (const double age = ImGui::GetTime() - s_cpuAt; age < 3.4)
    {
        const float alpha = age > 2.6 ? static_cast<float>((3.4 - age) / 0.8) : 1.0f;
        ImGui::SetWindowFontScale(0.62f);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.92f, 0.62f, 0.45f, alpha));
        centerNextItem(ImGui::CalcTextSize(s_cpuHead.c_str()).x);
        ImGui::TextUnformatted(s_cpuHead.c_str());
        ImGui::PopStyleColor();
        if (!s_cpuSub.empty())
        {
            ImGui::SetWindowFontScale(0.5f);
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.75f, 0.65f, 0.55f, alpha));
            centerNextItem(ImGui::CalcTextSize(s_cpuSub.c_str()).x);
            ImGui::TextUnformatted(s_cpuSub.c_str());
            ImGui::PopStyleColor();
        }
        ImGui::SetWindowFontScale(1.0f);
    }

    // ── The last formed word — the reveal is the reward (§10) ──
    if (s_last.valid)
    {
        ImGui::SetWindowFontScale(0.65f);
        char line[512];
        (void)std::snprintf(line, sizeof(line), "%s  %s  %s  +%d%s", s_last.word.surface.c_str(),
                            s_last.word.reading.c_str(), s_last.word.meaning.c_str(), s_last.word.points,
                            s_last.word.discovered ? "  NEW!" : "");
        centerNextItem(ImGui::CalcTextSize(line).x);
        ImGui::PushStyleColor(ImGuiCol_Text, s_last.word.discovered ? kGameNew : kGameCorrectSoft);
        ImGui::TextUnformatted(line);
        ImGui::PopStyleColor();
        ImGui::SetWindowFontScale(1.0f);
    }
    else if (match->verdict != Kotoba::Jukugo::Match::DefenseVerdict::None)
    {
        // The defense's outcome, announced — a quietly shrinking
        // multiplier read as "nothing happened" in the field.
        using Verdict = Kotoba::Jukugo::Match::DefenseVerdict;
        const char *line = nullptr;
        ImVec4 tint;
        switch (match->verdict)
        {
        case Verdict::Defended:
            line = "DEFENDED - plausible reading, no penalty";
            tint = kGameCorrect;
            break;
        case Verdict::Failed:
            line = "NOT HOW THOSE READ - confidence -0.25";
            tint = kGameUrgent;
            break;
        default:
            line = "Penalty taken - confidence -0.20";
            tint = kGameCaution;
            break;
        }
        ImGui::SetWindowFontScale(0.7f);
        ImGui::PushStyleColor(ImGuiCol_Text, tint);
        centerNextItem(ImGui::CalcTextSize(line).x);
        ImGui::TextUnformatted(line);
        ImGui::PopStyleColor();
        if (!match->verdictTruth.empty())
        {
            // What the lost bet bought: the real readings.
            ImGui::SetWindowFontScale(0.62f);
            centerNextItem(ImGui::CalcTextSize(match->verdictTruth.c_str()).x);
            ImGui::TextUnformatted(match->verdictTruth.c_str());
        }
        ImGui::SetWindowFontScale(1.0f);
    }
    ImGui::Separator();

    // ── Reading Defense: the risk dialog replaces the hand (§13) ──
    if (match->defense.has_value())
    {
        s_defenseWasOpen = true;
        const auto &d = *match->defense;
        ImGui::SetWindowFontScale(0.6f);
        char headline[256];
        (void)std::snprintf(headline, sizeof(headline), "%s%s is not a word.", d.left.c_str(), d.right.c_str());
        centerNextItem(ImGui::CalcTextSize(headline).x);
        ImGui::TextUnformatted(headline);
        const char *ask = "If it were - how would each kanji read in a compound?";
        centerNextItem(ImGui::CalcTextSize(ask).x);
        ImGui::TextDisabled("%s", ask);
        ImGui::Spacing();

        const float colW = 220.0f;
        centerNextItem(colW * 2.0f + 40.0f);
        ImGui::BeginGroup();
        ImGui::SetWindowFontScale(0.9f);
        ImGui::TextUnformatted(d.left.c_str());
        ImGui::SetWindowFontScale(0.55f);
        for (std::size_t i = 0; i < d.leftOptions.size(); ++i)
        {
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::RadioButton(d.leftOptions[i].c_str(), s_defLeft == static_cast<int>(i)))
            {
                s_defLeft = static_cast<int>(i);
            }
            ImGui::PopID();
        }
        ImGui::EndGroup();
        ImGui::SameLine(0.0f, 40.0f);
        ImGui::BeginGroup();
        ImGui::SetWindowFontScale(0.9f);
        ImGui::TextUnformatted(d.right.c_str());
        ImGui::SetWindowFontScale(0.55f);
        for (std::size_t i = 0; i < d.rightOptions.size(); ++i)
        {
            ImGui::PushID(1000 + static_cast<int>(i));
            if (ImGui::RadioButton(d.rightOptions[i].c_str(), s_defRight == static_cast<int>(i)))
            {
                s_defRight = static_cast<int>(i);
            }
            ImGui::PopID();
        }
        ImGui::EndGroup();

        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        centerNextItem(180.0f + 16.0f + 220.0f);
        ImGui::BeginDisabled(s_defLeft < 0 || s_defRight < 0);
        if (ImGui::Button("Defend", ImVec2(180, 40)))
        {
            game.jukugoDefend(s_defLeft, s_defRight); // the verdict banner reads Match
            s_last = {};
            s_defenseWasOpen = false;
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 16.0f);
        if (ImGui::Button("Take the penalty", ImVec2(220, 40)))
        {
            game.jukugoAcceptPenalty();
            s_last = {};
            s_defenseWasOpen = false;
        }
        ImGui::SetWindowFontScale(1.0f);
        return;
    }
    s_defenseWasOpen = false;

    // ── What the last Crack/Cut produced — a MODAL, not a banner (field
    //    feedback: "that should be a popup with OK button. you give
    //    information"). The break's outcome is delivered knowledge — what
    //    was lost, what was gained, what the radical really was — and
    //    information handed to the player must be acknowledged, not
    //    drift by in the margins while the eye is on the hand. ──
    if (s_break.happened && !ImGui::IsPopupOpen("The break"))
    {
        ImGui::OpenPopup("The break");
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("The break", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
    {
        char headline[128];
        ImVec4 tint(0.85f, 0.82f, 0.75f, 1.0f);
        if (!s_break.wasCut)
        {
            (void)std::snprintf(headline, sizeof(headline), "%s cracked.", s_break.broken.c_str());
        }
        else if (s_break.correct)
        {
            (void)std::snprintf(headline, sizeof(headline), "You cut true - that IS the radical of %s.",
                                s_break.broken.c_str());
            tint = kGameCorrectSoft;
        }
        else
        {
            // A missed cut teaches, the way a failed defense does: the
            // real radical is named, so the loss buys knowledge.
            (void)std::snprintf(headline, sizeof(headline), "Not the radical - the radical of %s is %s.",
                                s_break.broken.c_str(), s_break.radicalElement.c_str());
            tint = kGameCaution;
        }
        ImGui::SetWindowFontScale(0.6f);
        ImGui::PushStyleColor(ImGuiCol_Text, tint);
        ImGui::TextUnformatted(headline);
        ImGui::PopStyleColor();

        // The transaction itself, card-sized: what left the hand, what
        // joined it.
        char trade[64];
        (void)std::snprintf(trade, sizeof(trade), "%s \xE2\x86\x92 %s", s_break.broken.c_str(), s_break.gained.c_str());
        ImGui::SetWindowFontScale(1.2f);
        centerNextItem(ImGui::CalcTextSize(trade).x);
        ImGui::TextUnformatted(trade);
        ImGui::SetWindowFontScale(0.5f);
        const char *note = s_break.wasCut && !s_break.correct ? "The kanji shattered; chance picked the part you keep."
                                                              : "The part is now a card in your hand.";
        centerNextItem(ImGui::CalcTextSize(note).x);
        ImGui::TextDisabled("%s", note);

        ImGui::Spacing();
        centerNextItem(120.0f);
        if (ImGui::Button("OK", ImVec2(120, 36)) || ImGui::IsKeyPressed(ImGuiKey_Enter) ||
            ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            s_break = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::SetWindowFontScale(1.0f);
        ImGui::EndPopup();
    }

    // ── The hand ──
    ImGui::SetWindowFontScale(0.5f);
    ImGui::TextDisabled("Your hand - pick a card, then a side:");
    ImGui::SetWindowFontScale(1.1f);
    for (std::size_t i = 0; i < match->hand.size(); ++i)
    {
        if (i > 0)
        {
            ImGui::SameLine(0.0f, 8.0f);
        }
        ImGui::PushID(static_cast<int>(i));
        const bool isSel = s_selected == static_cast<int>(i);
        const bool isHint = match->hintCard == static_cast<int>(i);
        // The card itself carries its history against the CURRENT table
        // (field feedback: a wrongly tried card looked untouched). Both
        // directions proven not-words → the whole card goes orange; one
        // direction burnt → an orange border, because the other side may
        // still be a word.
        const bool leftTried = match->tried(match->hand[i], match->table);
        const bool rightTried = match->tried(match->table, match->hand[i]);
        if (isSel)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, kGameCardSelected);
        }
        else if (leftTried && rightTried)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, kGameCardExhausted);
        }
        else if (isHint)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, kGameCardHinted);
        }
        const bool active = cardActive(static_cast<int>(i));
        ImGui::BeginDisabled(!active);
        if (ImGui::Button(match->hand[i].c_str(), ImVec2(64, 64)))
        {
            s_selected = isSel ? -1 : static_cast<int>(i);
        }
        ImGui::EndDisabled();
        if (isSel || (leftTried && rightTried) || isHint)
        {
            ImGui::PopStyleColor();
        }
        if (!active && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
            ImGui::SetTooltip("Dead card: no parts to crack, no swaps left to exchange it.");
        }
        if ((leftTried || rightTried) && !(leftTried && rightTried))
        {
            const ImVec2 mn = ImGui::GetItemRectMin();
            const ImVec2 mx = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRect(mn, mx, ImGui::GetColorU32(kGameCardExhausted), 4.0f, 0, 2.5f);
        }
        // A breakable card wears an amber inner frame (field request):
        // Crack and Cut are only offers on SOME cards, and which ones must
        // be readable from the hand, not discovered by clicking around.
        // Inset so it coexists with the outer tried-border — a dead card
        // that can still crack is exactly the one to notice.
        if (breakable(static_cast<int>(i)))
        {
            const ImVec2 mn = ImGui::GetItemRectMin();
            const ImVec2 mx = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRect(ImVec2(mn.x + 3.5f, mn.y + 3.5f), ImVec2(mx.x - 3.5f, mx.y - 3.5f),
                                                ImGui::GetColorU32(ImVec4(0.90f, 0.72f, 0.35f, 0.95f)), 3.0f, 0, 2.0f);
        }
        if (ImGui::IsItemHovered())
        {
            // The card's own face is free information (field feedback):
            // the hint economy prices compounds, never your own cards.
            // Compose first, open the tooltip only when there is anything
            // to say — an empty hovering box reads as a glitch.
            std::string readings;
            std::string meanings;
            std::string parts;
            if (const auto *info = game.getJukugoKanjiInfo(match->hand[i]))
            {
                for (const auto &r : info->on)
                {
                    readings += readings.empty() ? r : ("\xE3\x83\xBB" + r);
                }
                for (const auto &r : info->kun)
                {
                    readings += readings.empty() ? r : ("\xE3\x83\xBB" + r);
                }
                for (const auto &meaning : info->meanings)
                {
                    meanings += meanings.empty() ? meaning : (", " + meaning);
                }
                // The parts are free information — the strategic question
                // Cut asks is WHICH of them is the radical, not what they
                // are. Seeing is not knowing (D17).
                for (const auto &part : info->parts)
                {
                    parts += parts.empty() ? part.element : ("\xE3\x83\xBB" + part.element);
                }
            }
            if (!readings.empty() || !meanings.empty() || !parts.empty() || leftTried || rightTried)
            {
                ImGui::BeginTooltip();
                if (!readings.empty())
                {
                    ImGui::TextUnformatted(readings.c_str());
                }
                if (!meanings.empty())
                {
                    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 14.0f);
                    ImGui::TextDisabled("%s", meanings.c_str());
                    ImGui::PopTextWrapPos();
                }
                if (!parts.empty())
                {
                    ImGui::TextDisabled("cracks into: %s", parts.c_str());
                }
                if (leftTried || rightTried)
                {
                    const ImVec4 orange(0.90f, 0.62f, 0.25f, 1.0f);
                    if (leftTried && rightTried)
                    {
                        ImGui::TextColored(orange, "Neither side makes a word with %s.", match->table.c_str());
                    }
                    else if (leftTried)
                    {
                        ImGui::TextColored(orange, "%s%s is not a word; %s%s is untried.", match->hand[i].c_str(),
                                           match->table.c_str(), match->table.c_str(), match->hand[i].c_str());
                    }
                    else
                    {
                        ImGui::TextColored(orange, "%s%s is not a word; %s%s is untried.", match->table.c_str(),
                                           match->hand[i].c_str(), match->hand[i].c_str(), match->table.c_str());
                    }
                }
                ImGui::EndTooltip();
            }
        }
        ImGui::PopID();
    }
    ImGui::SetWindowFontScale(1.0f);

    // ── The Cut quiz (D17, field design): the kanji drawn large, the
    //    player CLICKS THE STROKES they believe form the radical. Seeing
    //    the character is free; knowing where its radical ends is the
    //    bet. Exactly right → keep the radical; anything else → shatter.
    static std::vector<char> s_cutStrokes;
    if (s_cutting && cuttable(s_selected))
    {
        const std::string &card = match->hand[static_cast<std::size_t>(s_selected)];
        const auto cardCps = UnicodeConvert::detail::utf8ToUtf32(card);
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.6f);
        char ask[128];
        (void)std::snprintf(ask, sizeof(ask), "Cut %s - select the strokes of its radical.", card.c_str());
        centerNextItem(ImGui::CalcTextSize(ask).x);
        ImGui::TextUnformatted(ask);
        const char *stake =
            "Click strokes to light them. One chance: exactly the radical keeps it; anything else shatters.";
        ImGui::SetWindowFontScale(0.5f);
        centerNextItem(ImGui::CalcTextSize(stake).x);
        ImGui::TextDisabled("%s", stake);
        ImGui::Spacing();
        ImGui::SetWindowFontScale(1.0f);

        const float kQuiz = 190.0f;
        centerNextItem(kQuiz);
        int strokeCount = 0;
        if (!cardCps.empty())
        {
            strokeCount = KaiwaUI::drawKanjiStrokePicker(static_cast<uint32_t>(cardCps[0]), kQuiz, s_cutStrokes);
        }
        int chosen = 0;
        for (const char flag : s_cutStrokes)
        {
            chosen += flag != 0 ? 1 : 0;
        }

        ImGui::SetWindowFontScale(0.5f);
        ImGui::Spacing();
        centerNextItem(220.0f + 16.0f + 120.0f);
        ImGui::BeginDisabled(strokeCount == 0 || chosen == 0);
        if (ImGui::Button("Cut the lit strokes", ImVec2(220, 36)))
        {
            std::vector<int> strokes;
            for (int s = 0; s < static_cast<int>(s_cutStrokes.size()); ++s)
            {
                if (s_cutStrokes[static_cast<std::size_t>(s)] != 0)
                {
                    strokes.push_back(s);
                }
            }
            s_break = game.jukugoCut(s_selected, strokes);
            s_cutting = false;
            s_selected = -1;
            s_last = {};
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 16.0f);
        if (ImGui::Button("Cancel", ImVec2(120, 36)))
        {
            s_cutting = false;
        }
        ImGui::SetWindowFontScale(1.0f);
    }
    if (s_cutting && !cuttable(s_selected))
    {
        s_cutting = false; // the selection changed under the quiz
    }
    if (!s_cutting && !s_cutStrokes.empty())
    {
        s_cutStrokes.clear(); // next Cut starts with nothing lit
    }

    // ── Placement: the two candidate pairs, spelled out (§9) — but not
    //    in a dead hand: the game just certified no pair is a word, so
    //    the pair buttons would only sell guaranteed penalties (field
    //    feedback). Dead-hand mode is exchange, crack, cut — nothing
    //    pretending to be a play. ──
    if (!s_cutting && hasMove && s_selected >= 0 && s_selected < static_cast<int>(match->hand.size()))
    {
        const std::string &card = match->hand[static_cast<std::size_t>(s_selected)];
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.7f);
        // A pair already proven not-a-word goes orange and dead: the game
        // answered that question this match, and an answered question must
        // not look clickable (field feedback).
        const auto placement = [&](const std::string &label, bool leftSide)
        {
            const std::string &l = leftSide ? card : match->table;
            const std::string &r = leftSide ? match->table : card;
            const bool dead = match->tried(l, r);
            if (dead)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, kGameCardExhausted);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kGameCardExhausted);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, kGameCardExhausted);
            }
            if (ImGui::Button(label.c_str(), ImVec2(170, 46)) && !dead)
            {
                s_last = game.jukugoPlay(s_selected, leftSide);
                s_break = {};
                if (s_last.valid || s_last.defenseOpened)
                {
                    s_selected = -1;
                }
            }
            if (dead)
            {
                ImGui::PopStyleColor(3);
                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip("Not a word - already tried this match.");
                }
            }
        };
        centerNextItem(170.0f * 2.0f + 16.0f);
        placement(card + match->table + "?", true);
        ImGui::SameLine(0.0f, 16.0f);
        placement(match->table + card + "?", false);
        ImGui::SetWindowFontScale(1.0f);
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::SetWindowFontScale(0.5f);
    // Exchange, not draw (field redesign): the chosen card returns to the
    // recycling pool and replacements are drawn until the hand can play —
    // classic dominoes. The hand never grows; playing shrinks it.
    // Airless, an exchange IS a pass — the button says so instead of
    // pretending cards will move. And when the hand is fully dead (no
    // air, nothing splits), passing must not demand a selection that
    // every disabled card refuses to give.
    const bool fullyDead = !hasMove && match->air == 0 && !anyBreakable;
    ImGui::BeginDisabled(s_selected < 0 && !fullyDead);
    if (ImGui::Button(match->air > 0 ? "Exchange" : "Pass the turn", ImVec2(150, 40)))
    {
        game.jukugoExchange(s_selected); // airless the engine passes; -1 is fine
        s_last = {};
        s_break = {};
        s_selected = -1;
        s_cutting = false;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        if (s_selected < 0 && !fullyDead)
        {
            ImGui::SetTooltip(match->air > 0 ? "Pick the card to give back to the pool first."
                                             : "No swaps left - this only gives up the turn.");
        }
        else if (match->air == 0)
        {
            ImGui::SetTooltip("No swaps left - the turn is given up without a word.");
        }
    }
    // Crack and Cut (D17): the escape hatch that costs no air — a dead
    // card is raw material, not a wall.
    const bool canBreak = breakable(s_selected);
    ImGui::SameLine(0.0f, 16.0f);
    ImGui::BeginDisabled(!canBreak);
    if (ImGui::Button("Crack", ImVec2(110, 40)))
    {
        s_break = game.jukugoCrack(s_selected);
        s_cutting = false;
        s_selected = -1;
        s_last = {};
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip(canBreak ? "Shatter the card - a RANDOM part becomes your card. Ends your turn."
                                   : "Pick a card first; only a card with known parts can break.");
    }
    ImGui::SameLine(0.0f, 16.0f);
    const bool canCutSel = cuttable(s_selected);
    ImGui::BeginDisabled(!canCutSel);
    if (ImGui::Button(s_cutting ? "Cutting..." : "Cut", ImVec2(110, 40)))
    {
        s_cutting = !s_cutting;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        // The refusal states a FACT about the kanji, not "data missing"
        // (field report read the old wording as a bug: 週's radical ⻌
        // is real, it just cannot become a card; 日 IS its own radical).
        // Measured on N5/N4 worlds: 83% of kanji cut, 11% are their own
        // radical, 6% have a non-kanji radical.
        ImGui::SetTooltip(canCutSel  ? "Select the radical's strokes on the drawn kanji - exactly right "
                                       "keeps the radical, anything else shatters. Ends your turn."
                          : canBreak ? "This kanji's radical is not a standalone kanji, so it cannot "
                                       "become a card - Crack is the way in."
                                     : "Pick a card first. A kanji that IS its own radical has nothing "
                                       "to cut or crack.");
    }
    ImGui::SameLine(0.0f, 16.0f);
    // A hint that "gives nothing" reads as broken; when the position is
    // dead the button says the truth instead of pretending to help.
    ImGui::BeginDisabled(!hasMove);
    if (ImGui::Button("Hint (x0.5 next word)", ImVec2(220, 40)))
    {
        game.jukugoHint();
    }
    ImGui::EndDisabled();
    if (!hasMove && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Nothing to reveal - no word is possible right now.");
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Stop Game", ImVec2(140, 40)))
    {
        s_selected = -1;
        s_last = {};
        s_break = {};
        s_cutting = false;
        game.skipRound();
        game.returnToMenu();
    }

    // ── Debug: the possibility tree the core prepared ──
    ImGui::Spacing();
    ImGui::SetWindowFontScale(0.45f);
    if (ImGui::CollapsingHeader("Possibility tree (debug)"))
    {
        if (!match->plannedChain.empty())
        {
            std::string plan = "Dealt plan: ";
            for (std::size_t i = 0; i < match->plannedChain.size(); ++i)
            {
                if (i > 0)
                {
                    plan += " -> ";
                }
                plan += match->plannedChain[i];
            }
            ImGui::PushStyleColor(ImGuiCol_Text, kGameCorrectSoft);
            ImGui::TextWrapped("%s", plan.c_str());
            ImGui::PopStyleColor();
            ImGui::Separator();
        }
        const auto tree = game.getJukugoDebugTree();
        if (tree.empty())
        {
            ImGui::TextDisabled("No continuations from this position.");
        }
        for (const auto &line : tree)
        {
            ImGui::TextUnformatted(line.c_str());
        }
    }
    ImGui::SetWindowFontScale(1.0f);
}

/**
 * The Chain Puzzle (D24). A start kanji, every tile face-up, one chain
 * to find. No clock, no deck, no luck: the whole problem is on the
 * table from the first move, and the only currency is moves.
 *
 * The layout says the puzzle: the CHAIN grows left to right along the
 * top (the work), the TRAY sits below it (the material), and a tile
 * that cannot follow the current end is dimmed — the board answers
 * "what fits here?" only after you have thought about it, because
 * dimming is by TRIED pairs, never by the solution.
 */
static void drawChainPuzzleScreen(KotobaBattle &game)
{
    RECORD_CALL();
    const auto *puzzle = game.getChainPuzzle();
    if (puzzle == nullptr)
    {
        ImGui::TextUnformatted("No puzzle.");
        return;
    }

    static Kotoba::ChainPuzzle::PlaceResult s_last;
    static int s_length = 5;
    static int s_decoys = 0;
    static bool s_wasSolved = false;
    static double s_solvedAt = -100.0;
    const bool fresh = puzzle->chain.empty() && puzzle->moves == 0;
    static bool s_wasFresh = false;
    if (fresh && !s_wasFresh)
    {
        s_last = {};
        s_wasSolved = false;
        s_solvedAt = -100.0;
    }
    s_wasFresh = fresh;
    if (puzzle->solved && !s_wasSolved)
    {
        s_solvedAt = ImGui::GetTime();
    }
    s_wasSolved = puzzle->solved;

    // ── Header: the goal, the cost, and how forced the path is ──
    ImGui::SetWindowFontScale(0.5f);
    ImGui::Text("%d of %d placed", static_cast<int>(puzzle->chain.size()), puzzle->required);
    ImGui::SameLine(0.0f, 40.0f);
    const bool overPar = puzzle->moves > puzzle->required;
    ImGui::PushStyleColor(ImGuiCol_Text, overPar ? kGameCaution : kGameCorrectSoft);
    ImGui::Text("moves %d   (par %d)", puzzle->moves, puzzle->required);
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("Every placement and every wrong guess counts. Undo does not refund.");
    }
    if (puzzle->mistakes > 0)
    {
        ImGui::SameLine(0.0f, 24.0f);
        ImGui::TextColored(ImVec4(0.90f, 0.55f, 0.45f, 1.0f), "%d wrong", puzzle->mistakes);
    }
    {
        // "One way home" is the puzzle telling you the path is forced —
        // information about the SHAPE of the problem, not its answer.
        const int ways = game.chainPuzzleSolutions();
        const char *fact = puzzle->solved ? "Solved"
                           : ways == 0    ? "Stuck - undo and try another order"
                           : ways == 1    ? "One way home"
                                          : "Several ways home";
        const ImVec4 tone = puzzle->solved ? kGameCorrect : ways == 0 ? kGameUrgent : ImVec4(0.72f, 0.76f, 0.86f, 1.0f);
        ImGui::SameLine();
        const ImVec2 textSize = ImGui::CalcTextSize(fact);
        const float rightEdge = ImGui::GetWindowWidth() - textSize.x - 34.0f;
        if (rightEdge > ImGui::GetCursorPosX())
        {
            ImGui::SetCursorPosX(rightEdge);
        }
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x - 9.0f, at.y - 3.0f),
                                                  ImVec2(at.x + textSize.x + 9.0f, at.y + textSize.y + 3.0f),
                                                  ImGui::GetColorU32(ImVec4(tone.x, tone.y, tone.z, 0.14f)), 7.0f);
        ImGui::GetWindowDrawList()->AddRect(ImVec2(at.x - 9.0f, at.y - 3.0f),
                                            ImVec2(at.x + textSize.x + 9.0f, at.y + textSize.y + 3.0f),
                                            ImGui::GetColorU32(tone), 7.0f, 0, 1.5f);
        ImGui::PushStyleColor(ImGuiCol_Text, tone);
        ImGui::TextUnformatted(fact);
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("How many orders still finish the chain from here. "
                              "It never says WHICH.");
        }
    }
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Separator();

    // ── The chain: the anchor, then every link, left to right ──
    ImGui::SetWindowFontScale(0.5f);
    ImGui::TextDisabled("The chain:");
    ImGui::SetWindowFontScale(1.1f);
    {
        // The anchor is not a tile and can never be spent; it reads as
        // stone, not as a card.
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.24f, 0.32f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.24f, 0.32f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.20f, 0.24f, 0.32f, 1.0f));
        ImGui::Button(puzzle->start.c_str(), ImVec2(62, 62));
        ImGui::PopStyleColor(3);
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("The anchor - the chain starts here.");
        }
        for (std::size_t i = 0; i < puzzle->chain.size(); ++i)
        {
            const auto &link = puzzle->chain[i];
            ImGui::SameLine(0.0f, 6.0f);
            // The word formed, small, between the two kanji it joins.
            ImGui::SetWindowFontScale(0.42f);
            ImGui::BeginGroup();
            ImGui::TextUnformatted(link.surface.c_str());
            ImGui::TextDisabled("%s", link.reading.c_str());
            ImGui::EndGroup();
            ImGui::SetWindowFontScale(1.1f);
            if (ImGui::IsItemHovered())
            {
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(link.reading.c_str());
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 14.0f);
                ImGui::TextUnformatted(link.meaning.c_str());
                ImGui::PopTextWrapPos();
                if (link.discovered)
                {
                    ImGui::TextColored(kGameNew, "NEW");
                }
                ImGui::EndTooltip();
            }
            ImGui::SameLine(0.0f, 6.0f);
            const bool isLast = i + 1 == puzzle->chain.size();
            ImGui::PushStyleColor(ImGuiCol_Button, isLast ? kGameCardSelected : ImVec4(0.24f, 0.45f, 0.22f, 1.0f));
            ImGui::PushID(static_cast<int>(i) + 700);
            const std::string &kanji = puzzle->tray[static_cast<std::size_t>(link.tile)].kanji;
            if (ImGui::Button(kanji.c_str(), ImVec2(62, 62)) && isLast)
            {
                game.chainPuzzleUndo();
                s_last = {};
            }
            ImGui::PopID();
            ImGui::PopStyleColor();
            if (isLast && ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("The end of the chain. Click to take it back.");
            }
        }
    }
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Spacing();

    // ── The reveal of the last placed link ──
    if (s_last.placed)
    {
        ImGui::SetWindowFontScale(0.65f);
        char line[512];
        (void)std::snprintf(line, sizeof(line), "%s  %s  %s%s", s_last.link.surface.c_str(),
                            s_last.link.reading.c_str(), s_last.link.meaning.c_str(),
                            s_last.link.discovered ? "   NEW!" : "");
        centerNextItem(ImGui::CalcTextSize(line).x);
        ImGui::PushStyleColor(ImGuiCol_Text, s_last.link.discovered ? kGameNew : kGameCorrectSoft);
        ImGui::TextUnformatted(line);
        ImGui::PopStyleColor();
        ImGui::SetWindowFontScale(1.0f);
    }
    ImGui::Separator();

    // ── The tray: every tile, face-up ──
    ImGui::SetWindowFontScale(0.5f);
    ImGui::TextDisabled("The tiles - place them all:");
    ImGui::SetWindowFontScale(1.1f);
    const int hinted = game.chainPuzzleHint();
    static bool s_showHint = false;
    int drawn = 0;
    for (std::size_t i = 0; i < puzzle->tray.size(); ++i)
    {
        const auto &tile = puzzle->tray[i];
        if (tile.placed)
        {
            continue;
        }
        if (drawn > 0 && drawn % 8 != 0)
        {
            ImGui::SameLine(0.0f, 8.0f);
        }
        ++drawn;
        ImGui::PushID(static_cast<int>(i));
        // A pair already proven wrong is dimmed and inert: the puzzle
        // answered that question, and an answered question must not look
        // clickable (the rule versus taught us).
        const bool dead = puzzle->tried(puzzle->end, tile.kanji) || puzzle->tried(tile.kanji, puzzle->end);
        const bool isHint = s_showHint && static_cast<int>(i) == hinted;
        if (dead)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.28f, 0.24f, 0.22f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.48f, 0.45f, 1.0f));
        }
        else if (isHint)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, kGameCardHinted);
        }
        if (ImGui::Button(tile.kanji.c_str(), ImVec2(64, 64)) && !dead && !puzzle->solved)
        {
            s_last = game.chainPuzzlePlace(static_cast<int>(i));
            s_showHint = false;
        }
        if (dead)
        {
            ImGui::PopStyleColor(2);
        }
        else if (isHint)
        {
            ImGui::PopStyleColor();
        }
        if (ImGui::IsItemHovered())
        {
            if (dead)
            {
                ImGui::SetTooltip("%s%s is not a word - already tried.", puzzle->end.c_str(), tile.kanji.c_str());
            }
            else
            {
                ImGui::SetTooltip("Try %s%s / %s%s", puzzle->end.c_str(), tile.kanji.c_str(), tile.kanji.c_str(),
                                  puzzle->end.c_str());
            }
        }
        ImGui::PopID();
    }
    ImGui::SetWindowFontScale(1.0f);

    // ── Solved banner ──
    if (puzzle->solved)
    {
        if (const double age = ImGui::GetTime() - s_solvedAt; age < 3.0)
        {
            ImDrawList *fg = ImGui::GetForegroundDrawList();
            ImFont *font = ImGui::GetFont();
            const ImVec2 winPos = ImGui::GetWindowPos();
            const ImVec2 winSize = ImGui::GetWindowSize();
            const float cx = winPos.x + winSize.x * 0.5f;
            const float cy = winPos.y + winSize.y * 0.34f;
            const float alpha = age > 2.2 ? static_cast<float>((3.0 - age) / 0.8) : 1.0f;
            char sub[96];
            (void)std::snprintf(sub, sizeof(sub), "%d moves, par %d%s", puzzle->moves, puzzle->required,
                                puzzle->moves == puzzle->required ? " - perfect" : "");
            const ImVec2 headSz = font->CalcTextSizeA(46.0f, FLT_MAX, 0.0f, "SOLVED");
            const ImVec2 subSz = font->CalcTextSizeA(21.0f, FLT_MAX, 0.0f, sub);
            const float halfW = (std::max)(headSz.x, subSz.x) * 0.5f + 26.0f;
            fg->AddRectFilled(ImVec2(cx - halfW, cy - 16.0f), ImVec2(cx + halfW, cy + headSz.y + subSz.y + 24.0f),
                              ImGui::GetColorU32(ImVec4(0.102f, 0.125f, 0.188f, 0.88f * alpha)), 10.0f);
            fg->AddText(font, 46.0f, ImVec2(cx - headSz.x * 0.5f, cy),
                        ImGui::GetColorU32(ImVec4(0.42f, 0.85f, 0.39f, alpha)), "SOLVED");
            fg->AddText(font, 21.0f, ImVec2(cx - subSz.x * 0.5f, cy + headSz.y + 6.0f),
                        ImGui::GetColorU32(ImVec4(0.75f, 0.78f, 0.70f, alpha)), sub);
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::SetWindowFontScale(0.5f);
    ImGui::BeginDisabled(puzzle->chain.empty());
    if (ImGui::Button("Undo", ImVec2(110, 40)))
    {
        game.chainPuzzleUndo();
        s_last = {};
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::BeginDisabled(puzzle->chain.empty());
    if (ImGui::Button("Reset", ImVec2(110, 40)))
    {
        game.chainPuzzleReset();
        s_last = {};
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Every tile back to the tray. The move count remembers.");
    }
    ImGui::SameLine(0.0f, 12.0f);
    ImGui::BeginDisabled(hinted < 0 || puzzle->solved);
    if (ImGui::Button("Show a tile", ImVec2(150, 40)))
    {
        s_showHint = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip(hinted < 0 ? "Nothing fits the current end - undo instead."
                                     : "Light up one tile that fits here. It may still be the "
                                       "wrong turn to take.");
    }
    ImGui::SameLine(0.0f, 12.0f);
    if (ImGui::Button(puzzle->solved ? "Next puzzle" : "New puzzle", ImVec2(150, 40)))
    {
        // The ramp: solving grows the puzzle, up to a length where the
        // tray stops fitting the eye. Decoys arrive once the chains are
        // long. [H] - the shape of the ramp is a playtest question.
        if (puzzle->solved)
        {
            s_length = (std::min)(s_length + 1, 9);
            if (s_length >= 7)
            {
                s_decoys = (std::min)(s_decoys + 1, 3);
            }
        }
        game.setChainPuzzleShape(s_length, s_decoys);
        startRoundAsync(game, GameMode::ChainPuzzle);
    }
    ImGui::SameLine(0.0f, 12.0f);
    if (ImGui::Button("Menu", ImVec2(110, 40)))
    {
        s_last = {};
        game.skipRound();
        game.returnToMenu();
    }
    ImGui::SetWindowFontScale(1.0f);
}

/**
 * Kanji Solitaire (D21+D22): the proof-of-game. Two-sided tiles — click
 * a HALF to choose the face — a solo-word on-ramp, and one crisp goal:
 * empty your hand before the chain dies. The defense quiz, the badge,
 * the dead-hand flash and the swap economy all carry over from versus.
 */
static void drawSolitaireScreen(KotobaBattle &game)
{
    RECORD_CALL();
    const auto *match = game.getSolitaireMatch();
    if (match == nullptr)
    {
        ImGui::TextUnformatted("No match.");
        return;
    }

    static int s_tile = -1; // selected tile
    static int s_face = 0;  // selected half of it
    static Kotoba::Jukugo::MoveResult s_last;
    static int s_defLeft = -1, s_defRight = -1;
    static bool s_defenseWasOpen = false;
    if (!match->defense.has_value() && !s_defenseWasOpen)
    {
        s_defLeft = s_defRight = -1;
    }
    const bool fresh = match->chain.empty() && match->score == 0 && match->passes == 0 && match->triedWords.empty();
    static bool s_wasFresh = false;
    static bool s_wasDead = false;
    static double s_deadAt = -100.0;
    if (fresh && !s_wasFresh)
    {
        s_tile = -1;
        s_face = 0;
        s_last = {};
        s_wasDead = false;
        s_deadAt = -100.0;
    }
    s_wasFresh = fresh;

    const bool hasCompound = game.solitaireHasCompound();
    const bool hasAnyPlay = game.solitaireHasAnyPlay();

    // ── Header: goal on the left, economy on the right ──
    ImGui::SetWindowFontScale(0.5f);
    ImGui::Text("Score %d", match->score);
    ImGui::SameLine(0.0f, 40.0f);
    const bool lowConf = match->confidence < 0.95f;
    ImGui::PushStyleColor(ImGuiCol_Text, lowConf ? kGameLowConfidence : kGameCorrectSoft);
    ImGui::Text("Confidence x%.2f", static_cast<double>(match->confidence));
    ImGui::PopStyleColor();
    ImGui::SameLine(0.0f, 40.0f);
    {
        std::string pips = "swaps ";
        for (int i = 0; i < Kotoba::Solitaire::Match::kSwaps; ++i)
        {
            pips += i < match->swaps ? "\xE2\x97\x86" : "\xE2\x97\x87";
        }
        ImGui::TextUnformatted(pips.c_str());
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Tile swaps left. At zero, being stuck only burns the clock.");
        }
    }
    ImGui::SameLine(0.0f, 40.0f);
    {
        // The clock, stated as what it is: wordless turns until the
        // chain dies (D22 - the loss must be visible coming).
        const int leftTicks = Kotoba::Solitaire::Match::kStallLimit - match->passes;
        ImGui::PushStyleColor(ImGuiCol_Text,
                              leftTicks <= 3 ? kGameUrgent : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::Text("chain dies in %d", leftTicks);
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Wordless turns left. Any word - compound or solo - resets it.");
        }
    }
    ImGui::SameLine(0.0f, 40.0f);
    ImGui::TextDisabled("tiles left %d + %d in hand", static_cast<int>(match->deck.size()),
                        static_cast<int>(match->hand.size()));
    if (match->nextRewardHalved)
    {
        ImGui::SameLine(0.0f, 40.0f);
        ImGui::TextDisabled("next word x0.5 (hint)");
    }

    // ── The status badge, same idiom as versus ──
    {
        const char *fact;
        const char *why;
        ImVec4 tone;
        if (match->defense.has_value())
        {
            fact = "Reading defense";
            why = "The pair was not a word. Say how each kanji reads in a compound, or take the penalty.";
            tone = ImVec4(0.85f, 0.50f, 0.45f, 1.0f);
        }
        else if (hasCompound)
        {
            fact = "Your move";
            why = "A compound is possible - pick a tile half, then a side.";
            tone = kGameCorrectSoft;
        }
        else if (hasAnyPlay)
        {
            fact = "Solo words only";
            why = "No compound fits, but a kanji that IS a word can be played alone - for less.";
            tone = kGameCaution;
        }
        else if (match->swaps > 0)
        {
            fact = "Dead hand";
            why = "Nothing plays. Swap a tile (uses 1 swap) before the clock runs down.";
            tone = kGameCaution;
        }
        else
        {
            fact = "Dead hand - no swaps";
            why = "Nothing plays and nothing is left to spend. Pass, and hope the clock is kind.";
            tone = kGameUrgent;
        }
        ImGui::SameLine();
        const ImVec2 textSize = ImGui::CalcTextSize(fact);
        const float rightEdge = ImGui::GetWindowWidth() - textSize.x - 34.0f;
        if (rightEdge > ImGui::GetCursorPosX())
        {
            ImGui::SetCursorPosX(rightEdge);
        }
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x - 9.0f, at.y - 3.0f),
                                                  ImVec2(at.x + textSize.x + 9.0f, at.y + textSize.y + 3.0f),
                                                  ImGui::GetColorU32(ImVec4(tone.x, tone.y, tone.z, 0.14f)), 7.0f);
        ImGui::GetWindowDrawList()->AddRect(ImVec2(at.x - 9.0f, at.y - 3.0f),
                                            ImVec2(at.x + textSize.x + 9.0f, at.y + textSize.y + 3.0f),
                                            ImGui::GetColorU32(tone), 7.0f, 0, 1.5f);
        ImGui::PushStyleColor(ImGuiCol_Text, tone);
        ImGui::TextUnformatted(fact);
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", why);
        }
    }

    // ── The chain so far ──
    if (!match->chain.empty())
    {
        ImGui::SetWindowFontScale(0.75f);
        const std::size_t from = match->chain.size() > 8 ? match->chain.size() - 8 : 0;
        for (std::size_t i = from; i < match->chain.size(); ++i)
        {
            const auto &word = match->chain[i];
            if (i > from)
            {
                ImGui::SameLine(0.0f, 6.0f);
                ImGui::TextDisabled("-");
                ImGui::SameLine(0.0f, 6.0f);
            }
            ImGui::TextUnformatted(word.surface.c_str());
            if (ImGui::IsItemHovered())
            {
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(word.reading.c_str());
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 14.0f);
                ImGui::TextUnformatted(word.meaning.c_str());
                ImGui::PopTextWrapPos();
                ImGui::TextDisabled("+%d%s", word.points, word.discovered ? " - NEW" : "");
                ImGui::EndTooltip();
            }
        }
    }
    ImGui::SetWindowFontScale(1.0f);
    ImGui::Separator();

    // ── The table kanji ──
    const auto tableCps = UnicodeConvert::detail::utf8ToUtf32(match->table);
    constexpr float kTable = 120.0f;
    centerNextItem(kTable);
    if (tableCps.size() == 1 && !KaiwaUI::drawKanjiStrokes(static_cast<uint32_t>(tableCps[0]), kTable, false))
    {
        ImGui::SetWindowFontScale(2.2f);
        centerNextItem(ImGui::CalcTextSize(match->table.c_str()).x);
        ImGui::TextUnformatted(match->table.c_str());
        ImGui::SetWindowFontScale(1.0f);
    }

    // ── Reveal / verdict, same idiom as versus ──
    if (s_last.valid)
    {
        ImGui::SetWindowFontScale(0.65f);
        char line[512];
        (void)std::snprintf(line, sizeof(line), "%s  %s  %s  +%d%s", s_last.word.surface.c_str(),
                            s_last.word.reading.c_str(), s_last.word.meaning.c_str(), s_last.word.points,
                            s_last.word.discovered ? "  NEW!" : "");
        centerNextItem(ImGui::CalcTextSize(line).x);
        ImGui::PushStyleColor(ImGuiCol_Text, s_last.word.discovered ? kGameNew : kGameCorrectSoft);
        ImGui::TextUnformatted(line);
        ImGui::PopStyleColor();
        ImGui::SetWindowFontScale(1.0f);
    }
    else if (match->verdict != Kotoba::Jukugo::Match::DefenseVerdict::None)
    {
        using Verdict = Kotoba::Jukugo::Match::DefenseVerdict;
        const char *line = nullptr;
        ImVec4 tint;
        switch (match->verdict)
        {
        case Verdict::Defended:
            line = "DEFENDED - plausible reading, no penalty";
            tint = kGameCorrect;
            break;
        case Verdict::Failed:
            line = "NOT HOW THOSE READ - confidence -0.25";
            tint = kGameUrgent;
            break;
        default:
            line = "Penalty taken - confidence -0.20";
            tint = kGameCaution;
            break;
        }
        ImGui::SetWindowFontScale(0.7f);
        ImGui::PushStyleColor(ImGuiCol_Text, tint);
        centerNextItem(ImGui::CalcTextSize(line).x);
        ImGui::TextUnformatted(line);
        ImGui::PopStyleColor();
        if (!match->verdictTruth.empty())
        {
            ImGui::SetWindowFontScale(0.62f);
            centerNextItem(ImGui::CalcTextSize(match->verdictTruth.c_str()).x);
            ImGui::TextUnformatted(match->verdictTruth.c_str());
        }
        ImGui::SetWindowFontScale(1.0f);
    }
    ImGui::Separator();

    // ── Reading Defense (shared card, shared rules) ──
    if (match->defense.has_value())
    {
        s_defenseWasOpen = true;
        const auto &d = *match->defense;
        ImGui::SetWindowFontScale(0.6f);
        char headline[256];
        (void)std::snprintf(headline, sizeof(headline), "%s%s is not a word.", d.left.c_str(), d.right.c_str());
        centerNextItem(ImGui::CalcTextSize(headline).x);
        ImGui::TextUnformatted(headline);
        const char *ask = "If it were - how would each kanji read in a compound?";
        centerNextItem(ImGui::CalcTextSize(ask).x);
        ImGui::TextDisabled("%s", ask);
        ImGui::Spacing();
        const float colW = 220.0f;
        centerNextItem(colW * 2.0f + 40.0f);
        ImGui::BeginGroup();
        ImGui::SetWindowFontScale(0.9f);
        ImGui::TextUnformatted(d.left.c_str());
        ImGui::SetWindowFontScale(0.55f);
        for (std::size_t i = 0; i < d.leftOptions.size(); ++i)
        {
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::RadioButton(d.leftOptions[i].c_str(), s_defLeft == static_cast<int>(i)))
            {
                s_defLeft = static_cast<int>(i);
            }
            ImGui::PopID();
        }
        ImGui::EndGroup();
        ImGui::SameLine(0.0f, 40.0f);
        ImGui::BeginGroup();
        ImGui::SetWindowFontScale(0.9f);
        ImGui::TextUnformatted(d.right.c_str());
        ImGui::SetWindowFontScale(0.55f);
        for (std::size_t i = 0; i < d.rightOptions.size(); ++i)
        {
            ImGui::PushID(1000 + static_cast<int>(i));
            if (ImGui::RadioButton(d.rightOptions[i].c_str(), s_defRight == static_cast<int>(i)))
            {
                s_defRight = static_cast<int>(i);
            }
            ImGui::PopID();
        }
        ImGui::EndGroup();
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        centerNextItem(180.0f + 16.0f + 220.0f);
        ImGui::BeginDisabled(s_defLeft < 0 || s_defRight < 0);
        if (ImGui::Button("Defend", ImVec2(180, 40)))
        {
            game.solitaireDefend(s_defLeft, s_defRight);
            s_last = {};
            s_defenseWasOpen = false;
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 16.0f);
        if (ImGui::Button("Take the penalty", ImVec2(220, 40)))
        {
            game.solitaireAcceptPenalty();
            s_last = {};
            s_defenseWasOpen = false;
        }
        ImGui::SetWindowFontScale(1.0f);
        return;
    }
    s_defenseWasOpen = false;

    // ── The dead-hand flash, on the transition ──
    if (!hasAnyPlay && !s_wasDead)
    {
        s_deadAt = ImGui::GetTime();
    }
    s_wasDead = !hasAnyPlay;
    if (const double deadAge = ImGui::GetTime() - s_deadAt; deadAge < 2.4)
    {
        const float alpha = deadAge > 1.6 ? static_cast<float>((2.4 - deadAge) / 0.8) : 1.0f;
        ImDrawList *fg = ImGui::GetForegroundDrawList();
        ImFont *font = ImGui::GetFont();
        const ImVec2 winPos = ImGui::GetWindowPos();
        const ImVec2 winSize = ImGui::GetWindowSize();
        const float cx = winPos.x + winSize.x * 0.5f;
        const float cy = winPos.y + winSize.y * 0.40f;
        const char *head = "DEAD HAND";
        const char *sub =
            match->swaps > 0 ? "swap a tile before the clock runs down" : "no swaps left - the clock is running";
        constexpr float headSize = 46.0f;
        constexpr float subSize = 21.0f;
        const ImVec2 headSz = font->CalcTextSizeA(headSize, FLT_MAX, 0.0f, head);
        const ImVec2 subSz = font->CalcTextSizeA(subSize, FLT_MAX, 0.0f, sub);
        const float halfW = (std::max)(headSz.x, subSz.x) * 0.5f + 26.0f;
        fg->AddRectFilled(ImVec2(cx - halfW, cy - 16.0f), ImVec2(cx + halfW, cy + headSz.y + subSz.y + 24.0f),
                          ImGui::GetColorU32(ImVec4(0.102f, 0.125f, 0.188f, 0.85f * alpha)), 10.0f);
        fg->AddText(font, headSize, ImVec2(cx - headSz.x * 0.5f, cy),
                    ImGui::GetColorU32(ImVec4(0.90f, 0.72f, 0.35f, alpha)), head);
        fg->AddText(font, subSize, ImVec2(cx - subSz.x * 0.5f, cy + headSz.y + 6.0f),
                    ImGui::GetColorU32(ImVec4(0.75f, 0.70f, 0.60f, alpha)), sub);
    }

    // ── The hand: two-faced tiles; click a HALF to choose the face ──
    ImGui::SetWindowFontScale(0.5f);
    ImGui::TextDisabled("Your tiles - pick a half, then a side:");
    ImGui::SetWindowFontScale(1.1f);
    const auto soloOf = [&game](const std::string &k) { return game.getSolitaireSoloWord(k); };
    for (std::size_t i = 0; i < match->hand.size(); ++i)
    {
        if (i > 0)
        {
            ImGui::SameLine(0.0f, 10.0f);
        }
        const auto &tile = match->hand[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginGroup();
        for (int face = 0; face < 2; ++face)
        {
            const std::string &k = face == 0 ? tile.a : tile.b;
            const bool isSel = s_tile == static_cast<int>(i) && s_face == face;
            const bool isHint = match->hintTile == static_cast<int>(i) && match->hintFace == face;
            if (face == 1)
            {
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y + 2.0f);
            }
            if (isSel)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, kGameCardSelected);
            }
            else if (isHint)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, kGameCardHinted);
            }
            ImGui::PushID(face);
            if (ImGui::Button(k.c_str(), ImVec2(64, 52)))
            {
                if (isSel)
                {
                    s_tile = -1;
                }
                else
                {
                    s_tile = static_cast<int>(i);
                    s_face = face;
                }
            }
            ImGui::PopID();
            if (isSel || isHint)
            {
                ImGui::PopStyleColor();
            }
            // A solo-capable face wears a small green corner dot: the
            // on-ramp is visible before it is needed.
            if (soloOf(k) != nullptr)
            {
                const ImVec2 mx = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(mx.x - 7.0f, mx.y - 7.0f), 3.5f,
                                                            ImGui::GetColorU32(ImVec4(0.42f, 0.85f, 0.39f, 0.95f)));
            }
            if (ImGui::IsItemHovered())
            {
                std::string readingsLine;
                std::string meanings;
                if (const auto *info = game.getSolitaireKanjiInfo(k))
                {
                    for (const auto &r : info->on)
                    {
                        readingsLine += readingsLine.empty() ? r : ("\xE3\x83\xBB" + r);
                    }
                    for (const auto &r : info->kun)
                    {
                        readingsLine += readingsLine.empty() ? r : ("\xE3\x83\xBB" + r);
                    }
                    for (const auto &meaning : info->meanings)
                    {
                        meanings += meanings.empty() ? meaning : (", " + meaning);
                    }
                }
                const auto *solo = soloOf(k);
                if (!readingsLine.empty() || !meanings.empty() || solo != nullptr)
                {
                    ImGui::BeginTooltip();
                    if (!readingsLine.empty())
                    {
                        ImGui::TextUnformatted(readingsLine.c_str());
                    }
                    if (!meanings.empty())
                    {
                        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 14.0f);
                        ImGui::TextDisabled("%s", meanings.c_str());
                        ImGui::PopTextWrapPos();
                    }
                    if (solo != nullptr)
                    {
                        ImGui::TextColored(kGameCorrect, "a word by itself: %s (%s)", solo->surface.c_str(),
                                           solo->reading.c_str());
                    }
                    ImGui::EndTooltip();
                }
            }
        }
        ImGui::EndGroup();
        // The tile boundary: both halves are ONE card, spent together.
        {
            const ImVec2 mn = ImGui::GetItemRectMin();
            const ImVec2 mx = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRect(ImVec2(mn.x - 2.0f, mn.y - 2.0f), ImVec2(mx.x + 2.0f, mx.y + 2.0f),
                                                ImGui::GetColorU32(ImGuiCol_Border), 5.0f, 0, 1.5f);
        }
        ImGui::PopID();
    }
    ImGui::SetWindowFontScale(1.0f);

    // ── Placement for the chosen face ──
    if (s_tile >= 0 && s_tile < static_cast<int>(match->hand.size()))
    {
        const auto &tile = match->hand[static_cast<std::size_t>(s_tile)];
        const std::string &k = s_face == 0 ? tile.a : tile.b;
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.7f);
        const auto placement = [&](const std::string &label, bool leftSide)
        {
            const std::string &l = leftSide ? k : match->table;
            const std::string &r = leftSide ? match->table : k;
            const bool dead = match->tried(l, r);
            if (dead)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, kGameCardExhausted);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kGameCardExhausted);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, kGameCardExhausted);
            }
            if (ImGui::Button(label.c_str(), ImVec2(170, 46)) && !dead)
            {
                s_last = game.solitairePlay(s_tile, s_face, leftSide);
                if (s_last.valid || s_last.defenseOpened)
                {
                    s_tile = -1;
                }
            }
            if (dead)
            {
                ImGui::PopStyleColor(3);
                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip("Not a word - already tried this match.");
                }
            }
        };
        const auto *solo = game.getSolitaireSoloWord(k);
        const float soloW = solo != nullptr ? 190.0f + 16.0f : 0.0f;
        centerNextItem(170.0f * 2.0f + 16.0f + soloW);
        placement(k + match->table + "?", true);
        ImGui::SameLine(0.0f, 16.0f);
        placement(match->table + k + "?", false);
        if (solo != nullptr)
        {
            ImGui::SameLine(0.0f, 16.0f);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.45f, 0.22f, 1.0f));
            char soloLabel[64];
            (void)std::snprintf(soloLabel, sizeof(soloLabel), "%s alone (half points)", k.c_str());
            if (ImGui::Button(soloLabel, ImVec2(190, 46)))
            {
                s_last = game.solitairePlaySolo(s_tile, s_face);
                if (s_last.valid)
                {
                    s_tile = -1;
                }
            }
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s (%s) - a word on its own. The on-ramp: less value, "
                                  "but the chain moves and the clock resets.",
                                  solo->surface.c_str(), solo->reading.c_str());
            }
        }
        ImGui::SetWindowFontScale(1.0f);
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::SetWindowFontScale(0.5f);
    const bool canPass = !hasAnyPlay && match->swaps == 0;
    ImGui::BeginDisabled(s_tile < 0 && !canPass);
    if (ImGui::Button(match->swaps > 0 ? "Swap" : "Pass", ImVec2(140, 40)))
    {
        game.solitaireExchange(s_tile);
        s_last = {};
        s_tile = -1;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        if (match->swaps > 0)
        {
            ImGui::SetTooltip(s_tile < 0 ? "Pick the tile to give back first."
                                         : "Return this tile, draw toward a playable one. Costs 1 swap "
                                           "and a wordless turn.");
        }
        else
        {
            ImGui::SetTooltip("No swaps left - passing only burns the clock.");
        }
    }
    ImGui::SameLine(0.0f, 16.0f);
    ImGui::BeginDisabled(!hasAnyPlay);
    if (ImGui::Button("Hint (x0.5 next word)", ImVec2(220, 40)))
    {
        game.solitaireHint();
    }
    ImGui::EndDisabled();
    if (!hasAnyPlay && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("Nothing to reveal - no play is possible right now.");
    }
    ImGui::SameLine(0.0f, 16.0f);
    if (ImGui::Button("Stop Game", ImVec2(140, 40)))
    {
        s_tile = -1;
        s_last = {};
        game.skipRound();
        game.returnToMenu();
    }
    ImGui::SetWindowFontScale(1.0f);
}

static void drawRoundResultScreen(KotobaBattle &game)
{
    RECORD_CALL();
    // The Chain Puzzle keeps the solved board on screen (the chain IS
    // the reward) and offers the next puzzle from there; it never
    // reaches this screen.
    if (game.isChainPuzzleMode())
    {
        drawChainPuzzleScreen(game);
        return;
    }

    // ── Kanji Solitaire result: won or lost, then the chain (D22: the
    //    loss must be legible as a loss) ──
    if (game.isSolitaireMode())
    {
        const auto *match = game.getSolitaireMatch();
        if (match != nullptr)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, match->won ? kGameCorrect : kGameWrong);
            centerNextItem(ImGui::CalcTextSize(match->outcome.c_str()).x);
            ImGui::TextUnformatted(match->outcome.c_str());
            ImGui::PopStyleColor();
            ImGui::SetWindowFontScale(0.5f);
            if (match->soloPlays > 0)
            {
                char solo[64];
                (void)std::snprintf(solo, sizeof(solo), "%d of them solo words", match->soloPlays);
                centerNextItem(ImGui::CalcTextSize(solo).x);
                ImGui::TextDisabled("%s", solo);
            }
            ImGui::Spacing();
            if (!match->chain.empty() &&
                ImGui::BeginTable("solitaireChain", 4, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg))
            {
                for (const auto &word : match->chain)
                {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(word.surface.c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(word.reading.c_str());
                    ImGui::TableNextColumn();
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 260.0f);
                    ImGui::TextUnformatted(word.meaning.c_str());
                    ImGui::PopTextWrapPos();
                    ImGui::TableNextColumn();
                    ImGui::Text("+%d%s", word.points, word.discovered ? " NEW" : "");
                }
                ImGui::EndTable();
            }
            ImGui::Spacing();
            centerNextItem(170.0f + 16.0f + 140.0f);
            // Reachable only from a Solitaire result, and the mode is off the
            // menu since 2026-09-20; kept with the mode's code (#396).
            if (ImGui::Button("Deal Again", ImVec2(170, 40)))
            {
                startRoundAsync(game, GameMode::KanjiSolitaire);
            }
            ImGui::SameLine(0.0f, 16.0f);
            if (ImGui::Button("Menu", ImVec2(140, 40)))
            {
                game.returnToMenu();
            }
            ImGui::SetWindowFontScale(1.0f);
            return;
        }
    }

    // ── Jukugo Dominoes result: the chain IS the artifact (§35) ──
    if (game.isJukugoMode())
    {
        const auto *match = game.getJukugoMatch();
        if (match != nullptr)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, match->playerWon ? kGameCorrect : kGameWrong);
            centerNextItem(ImGui::CalcTextSize(match->outcome.c_str()).x);
            ImGui::TextUnformatted(match->outcome.c_str());
            ImGui::PopStyleColor();
            ImGui::SetWindowFontScale(0.55f);
            char score[96];
            (void)std::snprintf(score, sizeof(score), "You %d : %d CPU", match->score, match->cpuScore);
            centerNextItem(ImGui::CalcTextSize(score).x);
            ImGui::TextUnformatted(score);
            ImGui::Spacing();

            // The vocabulary list this match created.
            if (ImGui::BeginTable("##jkchain", 4, ImGuiTableFlags_SizingStretchProp))
            {
                for (const auto &word : match->chain)
                {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(word.surface.c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(word.reading.c_str());
                    ImGui::TableNextColumn();
                    ImGui::TextWrapped("%s", word.meaning.c_str());
                    ImGui::TableNextColumn();
                    if (word.discovered)
                    {
                        ImGui::PushStyleColor(ImGuiCol_Text, kGameNew);
                        ImGui::TextUnformatted("NEW");
                        ImGui::PopStyleColor();
                        ImGui::SameLine();
                    }
                    ImGui::TextDisabled(word.byPlayer ? "you" : "cpu");
                }
                ImGui::EndTable();
            }

            ImGui::Spacing();
            centerNextItem(170.0f + 16.0f + 140.0f);
            // Reachable only from a Jukugo result, and the mode is off the
            // menu since 2026-09-20; kept with the mode's code (#396).
            if (ImGui::Button("Next Match", ImVec2(170, 40)))
            {
                startRoundAsync(game, GameMode::JukugoDominoes);
            }
            ImGui::SameLine(0.0f, 16.0f);
            if (ImGui::Button("Menu", ImVec2(140, 40)))
            {
                game.returnToMenu();
            }
            ImGui::SetWindowFontScale(1.0f);
            return;
        }
    }

    // ── Cloze result: the sentence restored, the word taught, and the
    //    lookup history that put it in the round (#368) ──
    if (game.isClozeMode())
    {
        const int chosen = game.getClozeChosenIndex();
        const int correct = game.getClozeCorrectIndex();
        const bool won = chosen >= 0 && chosen == correct;
        const auto choices = game.getClozeChoices();
        const auto readings = game.getClozeChoiceReadings();

        ImGui::PushStyleColor(ImGuiCol_Text, won ? kGameCorrect : kGameWrong);
        centerNextItem(ImGui::CalcTextSize(won ? "CORRECT!" : "NOT THIS ONE").x);
        ImGui::TextUnformatted(won ? "CORRECT!" : "NOT THIS ONE");
        ImGui::PopStyleColor();
        ImGui::Spacing();

        // The sentence, restored — every word hoverable, the answer too.
        ImGui::SetWindowFontScale(0.85f);
        drawClozeSentenceTokens(game, true);

        // The word, taught in full: surface（reading）, then the gloss.
        if (correct >= 0 && correct < static_cast<int>(choices.size()))
        {
            const std::string &surface = choices[static_cast<std::size_t>(correct)];
            const std::string reading =
                correct < static_cast<int>(readings.size()) ? readings[static_cast<std::size_t>(correct)] : "";
            char line[512];
            if (!reading.empty() && reading != surface)
            {
                (void)std::snprintf(line, sizeof(line), "%s（%s）", surface.c_str(), reading.c_str());
            }
            else
            {
                (void)std::snprintf(line, sizeof(line), "%s", surface.c_str());
            }
            ImGui::SetWindowFontScale(1.2f);
            centerNextItem(ImGui::CalcTextSize(line).x);
            ImGui::TextUnformatted(line);
        }
        ImGui::SetWindowFontScale(0.6f);
        if (!game.getClozeWordMeaning().empty())
        {
            centerNextItem(ImGui::CalcTextSize(game.getClozeWordMeaning().c_str()).x);
            ImGui::TextUnformatted(game.getClozeWordMeaning().c_str());
        }

        // Why this word was in the round: the player's own history.
        if (game.getClozeLookupCount() > 0)
        {
            char why[96];
            (void)std::snprintf(why, sizeof(why), "You have looked this up %d times.", game.getClozeLookupCount());
            centerNextItem(ImGui::CalcTextSize(why).x);
            ImGui::TextDisabled("%s", why);
            if (!game.getClozeLookupContext().empty())
            {
                const std::string met = "Last met: " + game.getClozeLookupContext();
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                const float w = ImGui::CalcTextSize(met.c_str()).x;
                if (w <= ImGui::GetContentRegionAvail().x)
                {
                    centerNextItem(w);
                    ImGui::TextUnformatted(met.c_str());
                }
                else
                {
                    ImGui::TextWrapped("%s", met.c_str());
                }
                ImGui::PopStyleColor();
            }
        }
        ImGui::SetWindowFontScale(1.0f);

        if (game.getLastRoundPoints() > 0)
        {
            char pts[48];
            (void)std::snprintf(pts, sizeof(pts), "+%d points", game.getLastRoundPoints());
            centerNextItem(ImGui::CalcTextSize(pts).x);
            ImGui::Text("%s", pts);
        }
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        centerNextItem(160.0f + 16.0f + 140.0f);
        if (ImGui::Button("Next Round", ImVec2(160, 40)))
        {
            startRoundAsync(game, GameMode::Cloze);
        }
        ImGui::SameLine(0.0f, 16.0f);
        if (ImGui::Button("Menu", ImVec2(140, 40)))
        {
            game.returnToMenu();
        }
        ImGui::SetWindowFontScale(1.0f);
        return;
    }

    // ── Sounds the Same result: the right word, and what every rival means ──
    // The miss teaches (spec 021 FR-008): every homophone is glossed, so the
    // learner leaves knowing which sound-alike they confused it with.
    if (game.isHomophoneDuelMode())
    {
        const int chosen = game.getHomophoneChosenIndex();
        const int correct = game.getHomophoneCorrectIndex();
        const bool won = chosen >= 0 && chosen == correct;
        const auto choices = game.getHomophoneChoices();
        const auto glosses = game.getHomophoneChoiceGlosses();

        ImGui::PushStyleColor(ImGuiCol_Text, won ? kGameCorrect : kGameWrong);
        centerNextItem(ImGui::CalcTextSize(won ? "CORRECT!" : "NOT THIS ONE").x);
        ImGui::TextUnformatted(won ? "CORRECT!" : "NOT THIS ONE");
        ImGui::PopStyleColor();
        ImGui::Spacing();

        if (correct >= 0 && correct < static_cast<int>(choices.size()))
        {
            char line[256];
            (void)std::snprintf(line, sizeof(line), "%s  =  %s", game.getHomophonePrompt().c_str(),
                                choices[static_cast<std::size_t>(correct)].c_str());
            ImGui::SetWindowFontScale(1.2f);
            centerNextItem(ImGui::CalcTextSize(line).x);
            ImGui::TextUnformatted(line);
            ImGui::SetWindowFontScale(0.6f);
            centerNextItem(ImGui::CalcTextSize(game.getHomophoneGloss().c_str()).x);
            ImGui::TextUnformatted(game.getHomophoneGloss().c_str());
        }

        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.55f);
        centerNextItem(ImGui::CalcTextSize("The others, same sound:").x);
        ImGui::TextDisabled("The others, same sound:");
        for (std::size_t i = 0; i < choices.size(); ++i)
        {
            if (static_cast<int>(i) == correct)
            {
                continue;
            }
            const std::string row = choices[i] + "  -  " + (i < glosses.size() ? glosses[i] : std::string());
            const bool wasPick = static_cast<int>(i) == chosen;
            centerNextItem(ImGui::CalcTextSize(row.c_str()).x);
            if (wasPick)
            {
                ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "%s", row.c_str());
            }
            else
            {
                ImGui::TextUnformatted(row.c_str());
            }
        }
        drawSameFamily(game);
        ImGui::SetWindowFontScale(1.0f);
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        centerNextItem(140.0f + 16.0f + 140.0f);
        if (ImGui::Button("Next", ImVec2(140, 40)))
        {
            startRoundAsync(game, GameMode::HomophoneDuel);
        }
        ImGui::SameLine(0.0f, 16.0f);
        if (ImGui::Button("Menu", ImVec2(140, 40)))
        {
            game.returnToMenu();
        }
        ImGui::SetWindowFontScale(1.0f);
        return;
    }

    // ── Opposites result: the pair, what the answer means, and the rivals ──
    // The miss teaches (spec 021 FR-008): every rival is glossed, with its
    // reading, so the learner leaves knowing what they picked instead.
    if (game.isAntonymMode())
    {
        const int chosen = game.getAntonymChosenIndex();
        const int correct = game.getAntonymCorrectIndex();
        const bool won = chosen >= 0 && chosen == correct;
        const auto choices = game.getAntonymChoices();
        const auto readings = game.getAntonymChoiceReadings();
        const auto glosses = game.getAntonymChoiceGlosses();

        ImGui::PushStyleColor(ImGuiCol_Text, won ? kGameCorrect : kGameWrong);
        centerNextItem(ImGui::CalcTextSize(won ? "CORRECT!" : "NOT THIS ONE").x);
        ImGui::TextUnformatted(won ? "CORRECT!" : "NOT THIS ONE");
        ImGui::PopStyleColor();
        ImGui::Spacing();

        if (correct >= 0 && correct < static_cast<int>(choices.size()))
        {
            const auto ci = static_cast<std::size_t>(correct);
            char line[256];
            (void)std::snprintf(line, sizeof(line), "%s  <->  %s", game.getAntonymPrompt().c_str(),
                                choices[ci].c_str());
            ImGui::SetWindowFontScale(1.2f);
            centerNextItem(ImGui::CalcTextSize(line).x);
            ImGui::TextUnformatted(line);
            ImGui::SetWindowFontScale(0.6f);
            std::string detail = ci < readings.size() ? readings[ci] : std::string();
            if (!game.getAntonymGloss().empty())
            {
                detail += detail.empty() ? game.getAntonymGloss() : "  -  " + game.getAntonymGloss();
            }
            centerNextItem(ImGui::CalcTextSize(detail.c_str()).x);
            ImGui::TextUnformatted(detail.c_str());
        }

        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.55f);
        centerNextItem(ImGui::CalcTextSize("The others:").x);
        ImGui::TextDisabled("The others:");
        for (std::size_t i = 0; i < choices.size(); ++i)
        {
            if (static_cast<int>(i) == correct)
            {
                continue;
            }
            std::string row = choices[i];
            if (i < readings.size() && !readings[i].empty())
            {
                row += " (" + readings[i] + ")";
            }
            row += "  -  " + (i < glosses.size() ? glosses[i] : std::string());
            const bool wasPick = static_cast<int>(i) == chosen;
            centerNextItem(ImGui::CalcTextSize(row.c_str()).x);
            if (wasPick)
            {
                ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f), "%s", row.c_str());
            }
            else
            {
                ImGui::TextUnformatted(row.c_str());
            }
        }
        drawSameFamily(game);
        ImGui::SetWindowFontScale(1.0f);
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        centerNextItem(140.0f + 16.0f + 140.0f);
        if (ImGui::Button("Next", ImVec2(140, 40)))
        {
            startRoundAsync(game, GameMode::Antonym);
        }
        ImGui::SameLine(0.0f, 16.0f);
        if (ImGui::Button("Menu", ImVec2(140, 40)))
        {
            game.returnToMenu();
        }
        ImGui::SetWindowFontScale(1.0f);
        return;
    }

    // ── 外来語 result: the pair, its meaning, and where the word came from ──
    if (game.isGairaigoMode())
    {
        const int chosen = game.getGairaigoChosenIndex();
        const int correct = game.getGairaigoCorrectIndex();
        const bool won = chosen >= 0 && chosen == correct;
        const auto choices = game.getGairaigoChoices();
        const auto readings = game.getGairaigoChoiceReadings();

        ImGui::PushStyleColor(ImGuiCol_Text, won ? kGameCorrect : kGameWrong);
        centerNextItem(ImGui::CalcTextSize(won ? "CORRECT!" : "NOT THIS ONE").x);
        ImGui::TextUnformatted(won ? "CORRECT!" : "NOT THIS ONE");
        ImGui::PopStyleColor();
        ImGui::Spacing();

        if (correct >= 0 && correct < static_cast<int>(choices.size()))
        {
            char pair[256];
            (void)std::snprintf(pair, sizeof(pair), "%s  =  %s", game.getGairaigoPrompt().c_str(),
                                choices[static_cast<std::size_t>(correct)].c_str());
            ImGui::SetWindowFontScale(1.2f);
            centerNextItem(ImGui::CalcTextSize(pair).x);
            ImGui::TextUnformatted(pair);
            ImGui::SetWindowFontScale(0.6f);
            if (correct < static_cast<int>(readings.size()) && !readings[static_cast<std::size_t>(correct)].empty())
            {
                centerNextItem(ImGui::CalcTextSize(readings[static_cast<std::size_t>(correct)].c_str()).x);
                ImGui::TextDisabled("%s", readings[static_cast<std::size_t>(correct)].c_str());
            }
        }

        ImGui::SetWindowFontScale(0.6f);
        if (!game.getGairaigoGloss().empty())
        {
            centerNextItem(ImGui::CalcTextSize(game.getGairaigoGloss().c_str()).x);
            ImGui::TextUnformatted(game.getGairaigoGloss().c_str());
        }
        // The etymology is the reward for finishing the round: アルバイト being
        // German surprises people, and 和製英語 is worth knowing by name.
        {
            std::string note;
            if (game.getGairaigoWasei())
            {
                note = "和製英語 — English-looking, coined in Japan";
            }
            else if (!game.getGairaigoSourceLanguage().empty())
            {
                note = "from " + languageName(game.getGairaigoSourceLanguage());
            }
            if (!note.empty())
            {
                centerNextItem(ImGui::CalcTextSize(note.c_str()).x);
                ImGui::TextDisabled("%s", note.c_str());
            }
        }
        ImGui::SetWindowFontScale(1.0f);

        if (game.getLastRoundPoints() > 0)
        {
            char pts[48];
            (void)std::snprintf(pts, sizeof(pts), "+%d points", game.getLastRoundPoints());
            centerNextItem(ImGui::CalcTextSize(pts).x);
            ImGui::Text("%s", pts);
        }
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        centerNextItem(160.0f + 16.0f + 140.0f);
        if (ImGui::Button("Next Round", ImVec2(160, 40)))
        {
            startRoundAsync(game, GameMode::Gairaigo);
        }
        ImGui::SameLine(0.0f, 16.0f);
        if (ImGui::Button("Menu", ImVec2(140, 40)))
        {
            game.returnToMenu();
        }
        ImGui::SetWindowFontScale(1.0f);
        return;
    }

    // ── Pattern Hunt result: the sentence restored, the pattern named ──
    if (game.isPatternHuntMode())
    {
        const int chosen = game.getPatternHuntChosenIndex();
        const bool won = chosen >= 0 && chosen == game.getPatternHuntCorrectIndex();
        ImGui::PushStyleColor(ImGuiCol_Text, won ? kGameCorrect : kGameWrong);
        centerNextItem(ImGui::CalcTextSize(won ? "CORRECT!" : "NOT QUITE").x);
        ImGui::TextUnformatted(won ? "CORRECT!" : "NOT QUITE");
        ImGui::PopStyleColor();
        ImGui::Spacing();

        const auto sentenceLine = [](const std::string &text)
        {
            const float w = ImGui::CalcTextSize(text.c_str()).x;
            if (w <= ImGui::GetContentRegionAvail().x)
            {
                centerNextItem(w);
                ImGui::TextUnformatted(text.c_str());
            }
            else
            {
                ImGui::TextWrapped("%s", text.c_str());
            }
        };

        ImGui::SetWindowFontScale(0.8f);
        sentenceLine(game.getPatternHuntSentence());
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.65f);
        {
            char label[192];
            if (game.getPatternHuntPage() > 0)
            {
                (void)std::snprintf(label, sizeof(label), "%s — Lesson %d, p. %d",
                                    game.getPatternHuntPatternName().c_str(), game.getPatternHuntLesson(),
                                    game.getPatternHuntPage());
            }
            else
            {
                (void)std::snprintf(label, sizeof(label), "%s — Lesson %d", game.getPatternHuntPatternName().c_str(),
                                    game.getPatternHuntLesson());
            }
            centerNextItem(ImGui::CalcTextSize(label).x);
            ImGui::TextUnformatted(label);
        }
        ImGui::SetWindowFontScale(0.55f);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        sentenceLine(game.getPatternHuntTranslation());
        ImGui::PopStyleColor();
        ImGui::SetWindowFontScale(1.0f);

        if (game.getLastRoundPoints() > 0)
        {
            char pts[48];
            (void)std::snprintf(pts, sizeof(pts), "+%d points", game.getLastRoundPoints());
            centerNextItem(ImGui::CalcTextSize(pts).x);
            ImGui::Text("%s", pts);
        }
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        centerNextItem(160.0f + 16.0f + 140.0f);
        if (ImGui::Button("Next Round", ImVec2(160, 40)))
        {
            startRoundAsync(game, GameMode::PatternHunt);
        }
        ImGui::SameLine(0.0f, 16.0f);
        if (ImGui::Button("Menu", ImVec2(140, 40)))
        {
            game.returnToMenu();
        }
        ImGui::SetWindowFontScale(1.0f);
        return;
    }

    // ── Sentence Builder result: the sentence, what was built, translation ──
    if (game.isSentenceMode())
    {
        auto &history = game.getGuessHistory();
        const bool won = !history.empty() && history.back().isCorrect;
        ImGui::PushStyleColor(ImGuiCol_Text, won ? kGameCorrect : kGameWrong);
        centerNextItem(ImGui::CalcTextSize(won ? "PERFECT!" : "NOT QUITE").x);
        ImGui::TextUnformatted(won ? "PERFECT!" : "NOT QUITE");
        ImGui::PopStyleColor();
        ImGui::Spacing();

        // Centre one-liners; wrap anything longer. Sentences vary too much
        // for the fixed centring the kanji results use.
        auto sentenceLine = [](const std::string &text)
        {
            const float w = ImGui::CalcTextSize(text.c_str()).x;
            if (w <= ImGui::GetContentRegionAvail().x)
            {
                centerNextItem(w);
                ImGui::TextUnformatted(text.c_str());
            }
            else
            {
                ImGui::TextWrapped("%s", text.c_str());
            }
        };

        ImGui::SetWindowFontScale(0.55f);
        centerNextItem(ImGui::CalcTextSize("The sentence was:").x);
        ImGui::TextDisabled("The sentence was:");
        ImGui::SetWindowFontScale(0.8f);
        sentenceLine(game.getSentenceAnswer());
        if (!won && !history.empty() && history.back().guess != game.getSentenceAnswer())
        {
            ImGui::Spacing();
            ImGui::SetWindowFontScale(0.55f);
            centerNextItem(ImGui::CalcTextSize("You built:").x);
            ImGui::TextDisabled("You built:");
            ImGui::SetWindowFontScale(0.7f);
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.55f, 0.55f, 1.0f));
            sentenceLine(history.back().guess);
            ImGui::PopStyleColor();
        }
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.55f);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        sentenceLine(game.getSentencePrompt());
        ImGui::PopStyleColor();
        ImGui::SetWindowFontScale(1.0f);

        if (game.getLastRoundPoints() > 0)
        {
            char pts[48];
            (void)std::snprintf(pts, sizeof(pts), "+%d points", game.getLastRoundPoints());
            centerNextItem(ImGui::CalcTextSize(pts).x);
            ImGui::Text("%s", pts);
        }
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        centerNextItem(160.0f + 16.0f + 140.0f);
        if (ImGui::Button("Next Round", ImVec2(160, 40)))
        {
            startRoundAsync(game, GameMode::SentenceBuilder);
        }
        ImGui::SameLine(0.0f, 16.0f);
        if (ImGui::Button("Menu", ImVec2(140, 40)))
        {
            game.returnToMenu();
        }
        ImGui::SetWindowFontScale(1.0f);
        return;
    }

    // ── Kanji Forge result: the built kanji, large, with its parts ──
    if (game.isKanjiForgeMode())
    {
        auto &history = game.getGuessHistory();
        const bool won = !history.empty() && history.back().isCorrect;
        ImGui::PushStyleColor(ImGuiCol_Text, won ? kGameCorrect : kGameWrong);
        centerNextItem(ImGui::CalcTextSize(won ? "FORGED!" : "NOT QUITE").x);
        ImGui::TextUnformatted(won ? "FORGED!" : "NOT QUITE");
        ImGui::PopStyleColor();
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.55f);
        {
            char label[192];
            (void)std::snprintf(label, sizeof(label), "The %s \"%s\" builds:", game.getKanjiForgePromptKindName(),
                                game.getKanjiForgePrompt().c_str());
            centerNextItem(ImGui::CalcTextSize(label).x);
            ImGui::TextDisabled("%s", label);
        }
        ImGui::SetWindowFontScale(1.0f);

        const auto tray = game.getKanjiForgeTray();
        const auto answer = game.getKanjiForgeAnswerIndices();
        // The whole, with stroke order — the teaching moment — then its parts.
        // Sized to the window like the quiz cells, so a wide window gets a
        // properly large kanji rather than a fixed 200px one.
        const float kBig = kanjiCellSize(1, 0.0f, 200.0f, 320.0f);
        const auto targetU32 = UnicodeConvert::detail::utf8ToUtf32(game.getKanjiForgeTargetLiteral());
        if (!targetU32.empty())
        {
            centerNextItem(kBig);
            KaiwaUI::drawKanjiStrokes(static_cast<uint32_t>(targetU32[0]), kBig, /*showOrder=*/true);
        }
        ImGui::SetWindowFontScale(0.5f);
        {
            char slots[128];
            (void)std::snprintf(slots, sizeof(slots), "= %s", game.getKanjiForgeSlotSummary().c_str());
            centerNextItem(ImGui::CalcTextSize(slots).x);
            ImGui::TextDisabled("%s", slots);
        }
        ImGui::SetWindowFontScale(1.0f);
        constexpr float kPart = 72.0f;
        constexpr float kPartGap = 14.0f;
        bool first = true;
        for (const int idx : answer)
        {
            if (!first)
            {
                ImGui::SameLine(0.0f, kPartGap);
            }
            else
            {
                const auto n = static_cast<float>(answer.size());
                centerNextItem(kPart * n + kPartGap * (n - 1.0f));
            }
            first = false;
            if (idx >= 0 && idx < static_cast<int>(tray.size()))
            {
                KaiwaUI::drawKanjiStrokes(tray[static_cast<std::size_t>(idx)].codepoint, kPart, false);
            }
        }

        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.55f);
        if (!game.getKanjiResultReadings().empty())
        {
            centerNextItem(ImGui::CalcTextSize(game.getKanjiResultReadings().c_str()).x);
            ImGui::TextUnformatted(game.getKanjiResultReadings().c_str());
        }
        if (!game.getKanjiResultMeanings().empty())
        {
            centerNextItem(ImGui::CalcTextSize(game.getKanjiResultMeanings().c_str()).x);
            ImGui::TextDisabled("%s", game.getKanjiResultMeanings().c_str());
        }
        ImGui::SetWindowFontScale(1.0f);

        if (game.getLastRoundPoints() > 0)
        {
            char pts[48];
            (void)std::snprintf(pts, sizeof(pts), "+%d points", game.getLastRoundPoints());
            centerNextItem(ImGui::CalcTextSize(pts).x);
            ImGui::Text("%s", pts);
        }
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        centerNextItem(160.0f + 16.0f + 140.0f);
        if (ImGui::Button("Next Round", ImVec2(160, 40)))
        {
            startRoundAsync(game, GameMode::KanjiForge);
        }
        ImGui::SameLine(0.0f, 16.0f);
        if (ImGui::Button("Menu", ImVec2(140, 40)))
        {
            game.returnToMenu();
        }
        ImGui::SetWindowFontScale(1.0f);
        return;
    }

    // ── Kanji Duel result: the answer, drawn large with stroke order ──
    if (game.isKanjiDuelMode())
    {
        const int chosen = game.getKanjiDuelChosenIndex();
        const int correct = game.getKanjiDuelCorrectIndex();
        const bool won = chosen >= 0 && chosen == correct;
        ImGui::PushStyleColor(ImGuiCol_Text, won ? kGameCorrect : kGameWrong);
        centerNextItem(ImGui::CalcTextSize(won ? "CORRECT!" : "NOT THIS ONE").x);
        ImGui::TextUnformatted(won ? "CORRECT!" : "NOT THIS ONE");
        ImGui::PopStyleColor();
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.55f);
        {
            char label[192];
            (void)std::snprintf(label, sizeof(label), "The %s \"%s\" belongs to:", game.getKanjiDuelPromptKindName(),
                                game.getKanjiDuelPrompt().c_str());
            centerNextItem(ImGui::CalcTextSize(label).x);
            ImGui::TextDisabled("%s", label);
        }
        ImGui::SetWindowFontScale(1.0f);
        const auto cps = game.getKanjiDuelChoices();
        if (correct >= 0 && correct < static_cast<int>(cps.size()))
        {
            // Order numbers ON here: the result screen is where the stroke
            // order teaches, not the quiz. Sized to the window like the
            // quiz cells.
            const float kBig = kanjiCellSize(1, 0.0f, 220.0f, 340.0f);
            centerNextItem(kBig);
            KaiwaUI::drawKanjiStrokes(cps[static_cast<std::size_t>(correct)], kBig, /*showOrder=*/true);
        }
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.55f);
        if (!game.getKanjiResultReadings().empty())
        {
            centerNextItem(ImGui::CalcTextSize(game.getKanjiResultReadings().c_str()).x);
            ImGui::TextUnformatted(game.getKanjiResultReadings().c_str());
        }
        if (!game.getKanjiResultMeanings().empty())
        {
            centerNextItem(ImGui::CalcTextSize(game.getKanjiResultMeanings().c_str()).x);
            ImGui::TextDisabled("%s", game.getKanjiResultMeanings().c_str());
        }
        ImGui::SetWindowFontScale(1.0f);

        if (game.getLastRoundPoints() > 0)
        {
            char pts[48];
            (void)std::snprintf(pts, sizeof(pts), "+%d points", game.getLastRoundPoints());
            centerNextItem(ImGui::CalcTextSize(pts).x);
            ImGui::Text("%s", pts);
        }
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        centerNextItem(160.0f + 16.0f + 140.0f);
        if (ImGui::Button("Next Round", ImVec2(160, 40)))
        {
            startRoundAsync(game, GameMode::KanjiDuel);
        }
        ImGui::SameLine(0.0f, 16.0f);
        if (ImGui::Button("Menu", ImVec2(140, 40)))
        {
            game.returnToMenu();
        }
        ImGui::SetWindowFontScale(1.0f);
        return;
    }

    // ── Crossword result: show the filled grid with correct answers ──
    if (game.isCrosswordMode())
    {
        auto &history = game.getGuessHistory();
        bool won = !history.empty() && history.back().isCorrect;

        if (won)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, kGameCorrect);
            ImGui::TextUnformatted("CROSSWORD COMPLETE!");
            ImGui::PopStyleColor();
        }
        else
        {
            ImGui::PushStyleColor(ImGuiCol_Text, kGameWrong);
            ImGui::TextUnformatted("CROSSWORD — ANSWERS");
            ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        int gw = game.getCrosswordWidth();
        int gh = game.getCrosswordHeight();
        float cellSize = 40.0f;
        float cellPad = 2.0f;

        // Highlighted clue tracking (persists across frames, reset on new round)
        static int s_resultHlClue = -1; // 0-based clue index, -1 = none

        // Pre-fetch clues so we can highlight cells during grid render
        auto clues = game.getCrosswordClues();

        // Helper: check if (r,c) belongs to the highlighted clue
        auto isCellHighlighted = [&](int r, int c) -> bool
        {
            if (s_resultHlClue < 0 || s_resultHlClue >= static_cast<int>(clues.size()))
            {
                return false;
            }
            auto &cl = elementAt(clues, s_resultHlClue);
            int dr = (cl.direction == "Down") ? 1 : 0;
            int dc = (cl.direction == "Across") ? 1 : 0;
            for (int k = 0; k < cl.length; ++k)
            {
                if (cl.row + dr * k == r && cl.col + dc * k == c)
                {
                    return true;
                }
            }
            return false;
        };

        // Render grid showing correct answers, colour-coded against user input
        for (int r = 0; r < gh; ++r)
        {
            for (int c = 0; c < gw; ++c)
            {
                const auto &cell = game.getCrosswordCell(r, c);
                const auto &userIn = game.getCrosswordUserInput(r, c);
                ImGui::PushID(r * gw + c);

                if (cell.empty())
                {
                    // Blocked cell
                    ImGui::PushStyleColor(ImGuiCol_Button, kGameShadow);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kGameShadow);
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kGameShadow);
                    ImGui::Button(" ", ImVec2(cellSize, cellSize));
                    ImGui::PopStyleColor(3);
                }
                else
                {
                    bool hl = isCellHighlighted(r, c);
                    ImVec4 bg;
                    if (hl)
                    {
                        bg = ImVec4(0.85f, 0.75f, 0.20f, 1.0f); // highlighted (gold)
                    }
                    else if (userIn == cell)
                    {
                        bg = kFeedbackCorrect; // correct (green)
                    }
                    else if (!userIn.empty())
                    {
                        bg = ImVec4(0.72f, 0.35f, 0.35f, 1.0f); // wrong (red)
                    }
                    else
                    {
                        bg = ImVec4(0.25f, 0.45f, 0.65f, 1.0f); // unfilled (blue)
                    }

                    ImGui::PushStyleColor(ImGuiCol_Button, bg);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, bg);
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, bg);
                    // Show the correct answer
                    ImGui::Button(cell.c_str(), ImVec2(cellSize, cellSize));
                    ImGui::PopStyleColor(3);
                }

                ImGui::PopID();
                if (c + 1 < gw)
                {
                    ImGui::SameLine(0.0f, cellPad);
                }
            }
        }

        ImGui::Spacing();

        // Show clues — clickable to highlight the word in the grid
        for (int ci = 0; ci < static_cast<int>(clues.size()); ++ci)
        {
            auto &cl = elementAt(clues, ci);
            bool selected = (ci == s_resultHlClue);

            // Build label: "1 Across: absurd"
            char label[256];
            (void)std::snprintf(label, sizeof(label), "%d %s: %s", cl.index, cl.direction.c_str(), cl.clue.c_str());

            // Highlight the selected clue text in gold
            if (selected)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.75f, 0.20f, 1.0f));
            }

            if (ImGui::Selectable(label, selected))
            {
                // Toggle: click again to deselect
                s_resultHlClue = selected ? -1 : ci;
            }

            if (selected)
            {
                ImGui::PopStyleColor();
            }
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // Navigation buttons
        ImGui::SetWindowFontScale(0.5f);
        if (ImGui::Button("Next Round", ImVec2(150, 35)))
        {
            s_resultHlClue = -1;
            game.nextRound();
        }
        ImGui::SameLine();
        if (ImGui::Button("Back to Menu", ImVec2(150, 35)))
        {
            s_resultHlClue = -1;
            game.returnToMenu();
        }
        ImGui::SetWindowFontScale(1.0f);
        return;
    }

    // ── Wordle-style result for non-crossword modes ──
    auto &history = game.getGuessHistory();
    bool won = !history.empty() && history.back().isCorrect;

    // Boss indicator
    if (game.isBossRound())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.65f, 0.0f, 1.0f));
        ImGui::TextUnformatted("BOSS ROUND!");
        ImGui::PopStyleColor();
    }

    // Win / Loss banner
    if (won)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kGameCorrect);
        ImGui::TextUnformatted("YOU WIN!");
        ImGui::PopStyleColor();

        int pts = game.getLastRoundPoints();
        ImGui::Text("+%d XP  (%d attempt%s)", pts, game.getAttempt(), game.getAttempt() == 1 ? "" : "s");
    }
    else
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kGameWrong);
        ImGui::TextUnformatted("GAME OVER");
        ImGui::PopStyleColor();
        ImGui::Text("Used all %d attempts.", game.getMaxAttempts());
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Target word details
    auto &target = game.getTargetWord();
    ImGui::Text("Word:    %s", target.surface.c_str());
    ImGui::Text("Reading: %s", target.reading.c_str());
    if (!target.meaning.empty())
    {
        ImGui::Text("Meaning: %s", target.meaning.c_str());
    }
    else
    {
        ImGui::TextDisabled("Meaning: (not available)");
    }
    if (!target.exampleJa.empty())
    {
        ImGui::Spacing();
        ImGui::TextWrapped("Example: %s", target.exampleJa.c_str());
        if (!target.exampleEn.empty())
        {
            ImGui::TextWrapped("         %s", target.exampleEn.c_str());
        }
    }
    else
    {
        ImGui::TextDisabled("(No example sentence available)");
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Navigation buttons
    ImGui::SetWindowFontScale(0.5f);
    if (ImGui::Button("Next Round", ImVec2(150, 35)))
    {
        game.nextRound();
    }
    ImGui::SameLine();
    if (ImGui::Button("Back to Menu", ImVec2(150, 35)))
    {
        game.returnToMenu();
    }
    ImGui::SetWindowFontScale(1.0f);
}

/* ======== T034: Dashboard screen ======== */

static void drawDashboardScreen(KotobaBattle &game)
{
    RECORD_CALL();
    ImGui::TextUnformatted("Dashboard");
    ImGui::Separator();
    ImGui::Spacing();

    auto &prof = game.getProfile();

    // Stats table
    ImGui::Text("Total Games:  %d", prof.totalGames);
    ImGui::Text("Win Rate:     %.1f%%",
                static_cast<double>(prof.totalGames > 0 ? 100.0f * static_cast<float>(prof.totalWins) /
                                                              static_cast<float>(prof.totalGames)
                                                        : 0.0f));
    ImGui::Text("Current Streak: %d", prof.currentStreak);
    ImGui::Text("Best Streak:    %d", prof.bestStreak);

    ImGui::Spacing();

    // XP bar
    ImGui::Text("Level %d", prof.level);
    float xpProgress = 0.0f;
    {
        auto threshold = [](int lv) -> int
        {
            switch (lv)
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
                return (lv > 5) ? 7000 + 3500 * (lv - 5) : 0;
            }
        };
        int curThresh = threshold(prof.level);
        int nextThresh = threshold(prof.level + 1);
        int range = nextThresh - curThresh;
        if (range > 0)
        {
            xpProgress = static_cast<float>(prof.totalXp - curThresh) / static_cast<float>(range);
        }
    }
    ImGui::ProgressBar(xpProgress, ImVec2(300, 20));
    ImGui::SameLine();
    ImGui::Text("%d XP", prof.totalXp);

    ImGui::Spacing();

    // Vocabulary coverage
    float cov = game.getVocabCoverage();
    ImGui::Text("Vocab Coverage: %.1f%%  (%d words in pool)", static_cast<double>(cov), game.getWordPoolSize());

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Badges
    ImGui::TextUnformatted("Badges");
    auto &badges = game.getBadges();
    for (auto &b : badges)
    {
        if (b.unlocked)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.84f, 0.0f, 1.0f)); // gold
            ImGui::BulletText("%s - %s", b.name.c_str(), b.description.c_str());
            ImGui::PopStyleColor();
        }
        else
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.5f, 0.5f, 0.5f, 1.0f)); // grey
            ImGui::BulletText("%s - %s", b.name.c_str(), b.description.c_str());
            ImGui::PopStyleColor();
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Daily Streak Calendar — shows current month with completed days highlighted
    ImGui::TextUnformatted("Daily Streak Calendar");
    {
        // Get current date parts
        auto now = std::chrono::system_clock::now();
        auto tt = std::chrono::system_clock::to_time_t(now);
        const struct tm tmNow = Kaiwa::Platform::Locale::localTime(tt);
        int year = tmNow.tm_year + 1900;
        int month = tmNow.tm_mon + 1; // 1-12
        int today = tmNow.tm_mday;

        // Days in current month
        int daysInMonth = 31;
        if (month == 2)
        {
            daysInMonth = ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0) ? 29 : 28;
        }
        else if (month == 4 || month == 6 || month == 9 || month == 11)
        {
            daysInMonth = 30;
        }

        // Day of week for 1st of month (0=Sun)
        struct tm tmFirst{};
        tmFirst.tm_year = year - 1900;
        tmFirst.tm_mon = month - 1;
        tmFirst.tm_mday = 1;
        (void)mktime(&tmFirst);
        int startWday = tmFirst.tm_wday; // 0=Sun

        // Fetch completed daily dates
        static std::vector<std::string> dailyDates;
        static int cachedMonth = -1;
        if (cachedMonth != month)
        {
            dailyDates = game.getDailyCompletedDates();
            cachedMonth = month;
        }
        // Build a set of completed day numbers this month
        char monthPrefix[32];
        (void)snprintf(monthPrefix, sizeof(monthPrefix), "%04d-%02d-", year, month);

        static const char *dayHeaders[] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};
        const float cellW = 28.0f;

        // Month/year header
        static const char *monthNames[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                           "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        ImGui::Text("%s %d", (month >= 1 && month <= 12) ? monthNames[month - 1] : "?", year);

        // Day-of-week headers
        for (int d = 0; d < 7; ++d)
        {
            if (d > 0)
            {
                ImGui::SameLine(0, 4);
            }
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (d == 0 ? 4.0f : 0.0f));
            ImVec2 sz = ImGui::CalcTextSize(dayHeaders[d]);
            float pad = (cellW - sz.x) * 0.5f;
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + pad);
            ImGui::TextUnformatted(dayHeaders[d]);
            if (d < 6)
            {
                ImGui::SameLine(0, 4);
            }
        }

        // Calendar grid
        int col = startWday;
        // Indent first row for starting weekday
        if (col > 0)
        {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + static_cast<float>(col) * (cellW + 4.0f));
        }

        for (int day = 1; day <= daysInMonth; ++day)
        {
            // Check if this day was completed
            char dateBuf[48];
            (void)snprintf(dateBuf, sizeof(dateBuf), "%s%02d", monthPrefix, day);
            bool completed = false;
            for (auto &dt : dailyDates)
            {
                if (dt == dateBuf)
                {
                    completed = true;
                    break;
                }
            }

            // Colour: green=completed, dim=future/empty, white=today, grey=past
            bool isToday = (day == today);
            if (completed)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.2f, 1.0f, 0.2f, 1.0f)); // green
            }
            else if (isToday)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 0.4f, 1.0f)); // bright yellow
            }
            else if (day > today)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.35f, 0.35f, 0.35f, 1.0f)); // dim
            }
            else
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.6f, 0.6f, 1.0f)); // past grey
            }

            char label[8];
            (void)snprintf(label, sizeof(label), "%02d", day);
            ImVec2 sz = ImGui::CalcTextSize(label);
            float pad = (cellW - sz.x) * 0.5f;
            if (pad > 0)
            {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + pad);
            }
            ImGui::Text("%s%s", label, completed ? "*" : " ");
            ImGui::PopStyleColor();

            col++;
            if (col < 7 && day < daysInMonth)
            {
                ImGui::SameLine(0, 4);
            }
            else
            {
                col = 0;
            }
        }

        // Legend
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.2f, 1.0f, 0.2f, 1.0f));
        ImGui::TextUnformatted("*");
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::TextUnformatted("= completed");
        ImGui::SameLine(0, 12);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 0.4f, 1.0f));
        ImGui::TextUnformatted("today");
        ImGui::PopStyleColor();

        auto &p = game.getProfile();
        if (p.dailyStreak > 0)
        {
            ImGui::Text("Current daily streak: %d  |  Best: %d", p.dailyStreak, p.bestDailyStreak);
        }
    }

    ImGui::Spacing();
    ImGui::SetWindowFontScale(0.5f);
    if (ImGui::Button("Back to Menu", ImVec2(150, 35)))
    {
        s_showDashboard = false;
    }
    ImGui::SetWindowFontScale(1.0f);
}

/* ══════════════════════════ Main entry ══════════════════════════════════ */

/** Transition out of KotobaBattle mode — reset window attributes. */
static void leaveKotobaBattle()
{
    RECORD_CALL();
    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
    glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
    s_windowPlaced = false;
}

void drawKaiwa_kotobaBattleWindow()
{
    RECORD_CALL();
    // Handle OS close button (X on decorated title bar) — clear the flag
    // and transition to Idle instead of leaving the window in limbo.
    if (glfwWindowShouldClose(overlayWindow))
    {
        glfwSetWindowShouldClose(overlayWindow, GLFW_FALSE);
        leaveKotobaBattle();
        return;
    }

    // Guard against invalid framebuffer (minimised, hidden, or transient
    // DWM state). Skip the frame entirely — no ImGui NewFrame without a
    // valid surface.
    {
        int w = 0, h = 0;
        glfwGetWindowSize(overlayWindow, &w, &h);
        if (w <= 0 || h <= 0)
        {
            return;
        }
    }

    auto &game = KotobaBattle::get();

    // Lazy-init: create AnkiConnect context + initialise engine on first render
    if (!s_initialized.load(std::memory_order_acquire) && !s_initInProgress.load(std::memory_order_acquire))
    {
        s_initInProgress.store(true, std::memory_order_release);

        // AnkiConnect HTTP setup — fast, stays on UI thread
        auto ankiDbPath =
            (std::filesystem::path(Settings::getMainDatabasePath()).parent_path() / "ankiconnect.db3").string();
        s_ankiCtx = ac_create(ankiDbPath.c_str());
        if (s_ankiCtx)
        {
            AcStatus st = ac_check_connection(s_ankiCtx);
            if (st == AC_STATUS_CONNECTED)
            {
                // Pre-fetch deck names while Anki is idle (before import)
                char **names = nullptr;
                int n = ac_get_deck_names(s_ankiCtx, &names);
                if (n > 0 && names)
                {
                    s_deckNames.clear();
                    s_deckNames.push_back("All decks");
                    for (int i = 0; i < n; ++i)
                    {
                        if (names[i])
                        {
                            s_deckNames.push_back(names[i]);
                        }
                    }
                    ac_free_strings(names, n);
                    s_decksLoaded = true;
                    LOG_INFO("KotobaBattle: pre-fetched {} deck names\n", n);
                }

                // Full sync, but only when the cache has gone stale.
                //
                // This used to run on every launch: all cards, all decks,
                // every time, while the local DB already held exactly the
                // same set. The importer stamped last_import_timestamp and
                // nothing read it. anki.sync.max_age_minutes is that stamp
                // finally being used; 0 restores the old always-sync.
                const int64_t maxAgeSeconds =
                    static_cast<int64_t>(Settings::SettingsManager::get().getInt("anki.sync.max_age_minutes", 60)) * 60;
                const int64_t age = ac_seconds_since_last_import(s_ankiCtx);
                if (ac_should_resync(s_ankiCtx, maxAgeSeconds) == 0)
                {
                    LOG_INFO("KotobaBattle: Anki cache is {} min old, under the {} min limit — skipping sync\n",
                             age / 60, maxAgeSeconds / 60);
                    s_syncing = false;
                    // The cache stands in for the sync: the menu says so,
                    // with its age, rather than showing nothing (#390).
                    s_syncAgeMin = static_cast<int>(age / 60);
                    s_syncCount = ac_get_item_count(s_ankiCtx, nullptr);
                    s_syncDone = true;
                }
                else
                {
                    LOG_INFO("KotobaBattle: connected — starting full Anki sync\n");
                    AcErrorCode err = ac_import_due(s_ankiCtx, "card:1", 0);
                    if (err == AC_OK)
                    {
                        s_syncing = true;
                    }
                    else
                    {
                        LOG_INFO("KotobaBattle: ac_import_due failed (err={})\n", static_cast<int>(err));
                    }
                }
            }

            // Anki unreachable, or reachable but we skipped the sync: either
            // way the deck list can come from the cards already imported.
            // The pool is built from that same table, so a deck chosen here
            // gives a real pool with Anki closed.
            if (!s_decksLoaded)
            {
                char **cached = nullptr;
                const int n = ac_get_cached_deck_names(s_ankiCtx, &cached);
                if (n > 0 && cached)
                {
                    s_deckNames.clear();
                    s_deckNames.push_back("All decks");
                    for (int i = 0; i < n; ++i)
                    {
                        if (cached[i])
                        {
                            s_deckNames.push_back(cached[i]);
                        }
                    }
                    ac_free_strings(cached, n);
                    s_decksLoaded = true;
                    LOG_INFO("KotobaBattle: {} deck names from the local cache\n", n);
                }
            }
        }

        // Heavy init (DictSearch + reloadWordPool) in background thread
        // so the render loop stays responsive.
        AcHandle ankiCtx = s_ankiCtx;
        // Deliberately NOT the snippet worker's DictSearch (#328). Kotoba kept
        // that raw pointer for its whole session and queried it from the UI
        // thread and its own, never taking searchMutex_ — a data race on the
        // shared statement and LRU caches, and a lifetime it did not own.
        // Passing null makes KotobaBattle::init build its own connection, the
        // path it already had. SQLite is happy with several; sharing the
        // caches was the problem, and locking instead would make a word game
        // and hover lookups block each other.
        backgroundWork().run(
            [ankiCtx]()
            {
                try
                {
                    auto &g = KotobaBattle::get();
                    // Apply saved filter settings BEFORE init() so that
                    // reloadWordPool() inside init() uses the correct source
                    // (avoids unnecessary slow dictionary load when Anki is saved).
                    auto kbs = Settings::SettingsManager::get().getKotobaBattleSettings();
                    g.setWordSource(kbs.wordSource == "anki"         ? WordSource::Anki
                                    : kbs.wordSource == "curriculum" ? WordSource::Curriculum
                                                                     : WordSource::Dictionary);
                    g.setLessonRange(kbs.lessonFrom, kbs.lessonTo);
                    g.setJlptFilter(kbs.jlptFilter);
                    g.setDeckFilter(kbs.deckFilter);
                    g.setPosFilter(static_cast<PartOfSpeech>(kbs.posFilter));
                    g.setExcludeLoanWords(kbs.excludeLoanWords);
                    g.setWordLengthRange(kbs.wordLenMin, kbs.wordLenMax);
                    g.setMinReviewCount(kbs.minReviewCount);
                    g.setKanjiDuelPromptSelection(kbs.kanjiDuelPrompt);
                    g.setKanjiForgeScreenMode(kbs.kanjiForgePlace);

                    g.init(ankiCtx, nullptr);
                    LOG_INFO("KotobaBattle: lazy-init complete (ankiCtx={}, pool={})\n", ankiCtx ? "ok" : "null",
                             g.getWordPoolSize());
                }
                catch (const std::exception &e)
                {
                    LOG_INFO("KotobaBattle: init thread exception: {}\n", e.what());
                }
                catch (...)
                {
                    LOG_INFO("KotobaBattle: init thread unknown exception\n");
                }
                s_initialized.store(true, std::memory_order_release);
                s_initInProgress.store(false, std::memory_order_release);
            });
        s_lastPoolReload = std::chrono::steady_clock::now();
    }

    // Poll async sync progress — only after init is complete to avoid
    // racing with the background init thread.
    if (s_initialized.load(std::memory_order_acquire) && s_syncing && s_ankiCtx && !ac_is_busy(s_ankiCtx))
    {
        AcResult res = ac_get_last_result(s_ankiCtx);
        s_syncCount = res.count;
        s_syncAgeMin = -1;
        s_syncDone = true;
        s_syncing = false;
        // Deck names already cached from init; no reset needed.
        LOG_INFO("KotobaBattle: full sync complete — {} items imported\n", s_syncCount);
        // Mark pool dirty so it reloads on next startRound (non-blocking)
        game.reloadWordPool();
        LOG_INFO("KotobaBattle: pool after sync — {} words, src={}\n", game.getWordPoolSize(),
                 game.getWordPoolSource());
    }

    // If pool is empty and not syncing, no need to keep retrying on the
    // render thread — the user must change filters (sets poolDirty) and
    // startRound will reload automatically.
    if (s_initialized.load(std::memory_order_acquire) && !s_syncing && !s_syncDone && !s_poolRetried &&
        game.getWordPoolSize() == 0)
    {
        // One-time retry after init in case Anki DB had data from a
        // previous session that wasn't loaded during init.
        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::seconds>(now - s_lastPoolReload).count() >= 10)
        {
            s_lastPoolReload = now;
            s_poolRetried = true; // one retry, as the comment says - not one every 10 s
            LOG_INFO("KotobaBattle: pool empty, retrying reload\n");
            backgroundWork().run([&game]() { game.reloadWordPool(); });
        }
    }

    // Window setup — OS chrome for title bar + dragging.
    // Guard each attribute call to avoid calling updateWindowStyles()
    // (SetWindowLongW + SetWindowPos with SWP_FRAMECHANGED) every frame,
    // which generates spurious WM_SIZE / WM_NCCALCSIZE messages.
    if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_TRUE);
    }
    if (!glfwGetWindowAttrib(overlayWindow, GLFW_RESIZABLE))
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_TRUE);
    }
    if (glfwGetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH))
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    }

    // Set position/size only on first frame so the user can move freely.
    // The standalone game pre-places the window before its splash and
    // says so via kotobaBattleWindowAlreadyPlaced() — moving it again
    // here put the splash and the game in different places.
    if (!s_windowPlaced)
    {
        centerWindowOnCursorMonitor(overlayWindow, 860, 720);
        restoreAndShow(overlayWindow);
        glfwFocusWindow(overlayWindow);
        s_windowPlaced = true;
    }
    glfwSetWindowOpacity(overlayWindow, 0.95f);

    // Final framebuffer validity check — GLFW attribute changes above
    // (DECORATED toggle, SetWindowPos) can put the surface in a transient
    // state where the framebuffer dimensions are zero while the window
    // size is non-zero, causing FramebufferScale == 0.  Skip the frame
    // until the window manager settles.
    {
        int fbW = 0, fbH = 0;
        glfwGetFramebufferSize(overlayWindow, &fbW, &fbH);
        int winW = 0, winH = 0;
        glfwGetWindowSize(overlayWindow, &winW, &winH);
        if (fbW <= 0 || fbH <= 0 || winW <= 0 || winH <= 0)
        {
            return;
        }
    }

    glClearColor(0.12f, 0.12f, 0.14f, 1.0f);

    // Fill the GLFW viewport; user can resize the OS window freely
    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.12f, 0.12f, 0.14f, 1.0f));

    ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;

    bool open = true;
    if (ImGui::Begin("\xe3\x81\x93\xe3\x81\xa8\xe3\x81\xb0\xe3\x83\x90\xe3\x83\x88\xe3\x83\xab", &open, flags))
    {
        if (!open)
        {
            leaveKotobaBattle();
        }

        if (!s_initialized.load(std::memory_order_acquire))
        {
            // The banner owns THIS wait too (field feedback: the bare
            // "Loading word pool..." line looked nothing like the splash
            // it directly follows). Same face, same board colour — the
            // whole start-up reads as one continuous curtain.
            const ImVec2 origin = ImGui::GetWindowPos();
            const ImVec2 size = ImGui::GetWindowSize();
            ImGui::GetWindowDrawList()->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y),
                                                      ImGui::GetColorU32(ImVec4(0.149f, 0.180f, 0.259f, 1.0f)));
            drawKotobaBanner("Loading the word pool", 0.40f);
        }
        else
        {
            // Settings were already applied in the background init thread
            // before init() called reloadWordPool(). Just mark the flag.
            if (!s_settingsApplied)
            {
                s_settingsApplied = true;
            }

            switch (game.getState())
            {
            case GameState::Menu:
                if (s_showDashboard)
                {
                    drawDashboardScreen(game);
                }
                else if (KaiwaUI::Learn::active())
                {
                    // Menu-hosted like the dashboard: the run is a screen,
                    // not a round, and the engine never hears of it.
                    ImGui::SetWindowFontScale(0.5f);
                    KaiwaUI::Learn::draw();
                    ImGui::SetWindowFontScale(1.0f);
                }
                else
                {
                    drawMenuScreen(game);
                }
                break;
            case GameState::Loading:
                drawLoadingScreen();
                break;
            case GameState::Playing:
                if (game.isCrosswordMode())
                {
                    drawCrosswordScreen(game);
                }
                else if (game.isKanjiDuelMode())
                {
                    drawKanjiDuelScreen(game);
                }
                else if (game.isKanjiForgeMode())
                {
                    drawKanjiForgeScreen(game);
                }
                else if (game.isSentenceMode())
                {
                    drawSentenceScreen(game);
                }
                else if (game.isPatternHuntMode())
                {
                    drawPatternHuntScreen(game);
                }
                else if (game.isHomophoneDuelMode())
                {
                    drawHomophoneScreen(game);
                }
                else if (game.isAntonymMode())
                {
                    drawAntonymScreen(game);
                }
                else if (game.isGairaigoMode())
                {
                    drawGairaigoScreen(game);
                }
                else if (game.isClozeMode())
                {
                    drawClozeScreen(game);
                }
                else if (game.isChainPuzzleMode())
                {
                    drawChainPuzzleScreen(game);
                }
                else if (game.isSolitaireMode())
                {
                    drawSolitaireScreen(game);
                }
                else if (game.isJukugoMode())
                {
                    drawJukugoScreen(game);
                }
                else
                {
                    drawPlayingScreen(game);
                }
                break;
            case GameState::RoundResult:
                drawRoundResultScreen(game);
                break;
            case GameState::Dashboard:
                drawDashboardScreen(game);
                break;
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
}
