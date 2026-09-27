/**
 * @file kotoba_bridge.cc
 * @brief The mobile C ABI over KotobaBattle (#370). See kotoba_bridge.h.
 *
 * Everything here is translation: JSON in, engine call, engine state out
 * as JSON. No game logic lives at this layer — if a rule needs writing,
 * it belongs in the engine where the desktop gets it too.
 */

#include "nihongo/kotoba_bridge.h"

#include "nihongo/kotoba_battle.hpp"
#include "anki/ac_json.hpp"
#include "kaiwa_runtime.hpp"
#include "nihongo/unicode_convert.hpp"
#include "logger/log.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>

using Anki::JsonBuilder;
using Kotoba::GameMode;
using Kotoba::GameState;
using Kotoba::KotobaBattle;

namespace
{

/// Returned strings are owned by the library. Thread-local so two threads
/// calling the bridge cannot tear each other's buffer, and stable until
/// the same thread calls again — the contract the header states.
thread_local std::string tlsSnapshot;
thread_local std::string tlsError;

std::atomic<bool> ready{false};

void setError(const std::string &message)
{
    tlsError = message;
    if (!message.empty())
    {
        LOG_INFO("kb bridge: {}\n", message);
    }
}

const char *modeName(GameMode mode)
{
    switch (mode)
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

bool modeFromName(const std::string &name, GameMode &out)
{
    // JukugoDominoes and KanjiSolitaire left the menu on 2026-09-20 (spec
    // 016) and stay startable here on purpose: BridgeTest plays a whole
    // Jukugo match through this API, and the engine and rules remain the
    // record of the mode. A shell that lists modes should not offer them
    // (the Android menu does not); one that names them gets what it asked
    // for (#396).
    static constexpr GameMode kAll[] = {
        GameMode::Classic,     GameMode::MeaningClue,   GameMode::KanjiReveal,     GameMode::Crossword,
        GameMode::KanjiDuel,   GameMode::KanjiForge,    GameMode::SentenceBuilder, GameMode::PatternHunt,
        GameMode::Gairaigo,    GameMode::Cloze,         GameMode::JukugoDominoes,  GameMode::KanjiSolitaire,
        GameMode::ChainPuzzle, GameMode::HomophoneDuel, GameMode::Antonym,
    };
    for (const GameMode mode : kAll)
    {
        if (name == modeName(mode))
        {
            out = mode;
            return true;
        }
    }
    return false;
}

const char *stateName(GameState state)
{
    switch (state)
    {
        using enum GameState;
    case Menu:
        return "Menu";
    case Loading:
        return "Loading";
    case Playing:
        return "Playing";
    case RoundResult:
        return "RoundResult";
    case Dashboard:
        return "Dashboard";
    }
    return "Unknown";
}

/**
 * @brief Write one kanji's strokes as nested arrays of numbers.
 *
 * [[x0,y0,x1,y1,...], ...] - one array per stroke, in writing order,
 * already flattened from SVG by core and expressed in KanjiVG's 109x109
 * viewBox. A shell scales by (size / 109) and draws polylines; it needs
 * no path parser and no font (#370).
 */
void writeStrokes(JsonBuilder &out, KotobaBattle &game, std::uint32_t codepoint)
{
    out.beginArray();
    for (const auto &stroke : game.getKanjiStrokes(codepoint))
    {
        out.beginArray();
        for (const float value : stroke.points)
        {
            // One decimal is plenty on a 109-unit canvas and keeps the
            // snapshot small: four choices of a dozen strokes each.
            out.value(static_cast<int64_t>(value * 10.0f + (value < 0 ? -0.5f : 0.5f)));
        }
        out.endArray();
    }
    out.endArray();
}

/**
 * @brief Write the finished round's target kanji as stroke data.
 *
 * The result screen should DRAW the answer the same way the choices were
 * drawn during play — a typeset glyph next to hand-shaped ones looks like
 * a different character. Emitted only for a single-character literal,
 * which is what both kanji modes target.
 */
void writeTargetStrokes(JsonBuilder &out, KotobaBattle &game, const std::string &literal)
{
    const std::u32string cps = UnicodeConvert::detail::utf8ToUtf32(literal);
    if (cps.size() == 1)
    {
        out.key("targetStrokes");
        writeStrokes(out, game, static_cast<std::uint32_t>(cps.front()));
    }
}

void writeStrings(JsonBuilder &out, const std::string &key, const std::vector<std::string> &values)
{
    out.key(key).beginArray();
    for (const auto &v : values)
    {
        out.value(v);
    }
    out.endArray();
}

/// The round's own fields. Each mode contributes only what its view needs,
/// so a Compose or SwiftUI screen can switch on "mode" and read exactly
/// the keys its layout binds.
void writeRound(JsonBuilder &out, KotobaBattle &game)
{
    if (game.isClozeMode())
    {
        out.kv("blanked", game.getClozeBlanked());
        out.kv("translation", game.getClozeTranslation());
        out.kv("sentence", game.getClozeSentence());
        out.kv("meaning", game.getClozeWordMeaning());
        out.kv("lookupCount", game.getClozeLookupCount());
        out.kv("lookupContext", game.getClozeLookupContext());
        // Constitution V: the key crosses the bridge only once the round is
        // decided. A phone that could read it during play could show it.
        if (game.getState() != GameState::Playing)
        {
            out.kv("correctIndex", game.getClozeCorrectIndex());
        }
        out.kv("chosenIndex", game.getClozeChosenIndex());
        writeStrings(out, "choices", game.getClozeChoices());
        writeStrings(out, "readings", game.getClozeChoiceReadings());
        return;
    }
    if (game.isHomophoneDuelMode())
    {
        // Spec 021 / constitution V: the snapshot carries the question and
        // the choices, and NOTHING that identifies the right one. The shell
        // learns the outcome from the answer reply, after the pick.
        out.kv("prompt", game.getHomophonePrompt());
        out.kv("gloss", game.getHomophoneGloss());
        out.kv("chosenIndex", game.getHomophoneChosenIndex());
        writeStrings(out, "choices", game.getHomophoneChoices());
        if (game.getState() != GameState::Playing)
        {
            // Result state only: the key and the teaching line.
            out.kv("correctIndex", game.getHomophoneCorrectIndex());
            writeStrings(out, "choiceGlosses", game.getHomophoneChoiceGlosses());
            writeStrings(out, "family", game.getSameFamily());
        }
        return;
    }
    if (game.isAntonymMode())
    {
        // Spec 021 / constitution V: the word, its reading, the sense meant
        // and the choices - nothing that identifies the right one until the
        // round is decided. What the ANSWER means is result-only too: with
        // it the round would be a translation quiz.
        out.kv("prompt", game.getAntonymPrompt());
        out.kv("promptReading", game.getAntonymPromptReading());
        out.kv("promptGloss", game.getAntonymPromptGloss());
        out.kv("chosenIndex", game.getAntonymChosenIndex());
        writeStrings(out, "choices", game.getAntonymChoices());
        writeStrings(out, "readings", game.getAntonymChoiceReadings());
        if (game.getState() != GameState::Playing)
        {
            out.kv("correctIndex", game.getAntonymCorrectIndex());
            out.kv("gloss", game.getAntonymGloss());
            writeStrings(out, "choiceGlosses", game.getAntonymChoiceGlosses());
            writeStrings(out, "family", game.getSameFamily());
        }
        return;
    }
    if (game.isGairaigoMode())
    {
        out.kv("prompt", game.getGairaigoPrompt());
        out.kv("gloss", game.getGairaigoGloss());
        out.kv("sourceLanguage", game.getGairaigoSourceLanguage());
        out.kv("wasei", game.getGairaigoWasei());
        if (game.getState() != GameState::Playing)
        {
            out.kv("correctIndex", game.getGairaigoCorrectIndex());
        }
        out.kv("chosenIndex", game.getGairaigoChosenIndex());
        writeStrings(out, "choices", game.getGairaigoChoices());
        writeStrings(out, "readings", game.getGairaigoChoiceReadings());
        return;
    }
    if (game.isPatternHuntMode())
    {
        out.kv("blanked", game.getPatternHuntBlanked());
        out.kv("translation", game.getPatternHuntTranslation());
        out.kv("sentence", game.getPatternHuntSentence());
        out.kv("patternName", game.getPatternHuntPatternName());
        out.kv("lesson", game.getPatternHuntLesson());
        out.kv("page", game.getPatternHuntPage());
        if (game.getState() != GameState::Playing)
        {
            out.kv("correctIndex", game.getPatternHuntCorrectIndex());
        }
        out.kv("chosenIndex", game.getPatternHuntChosenIndex());
        writeStrings(out, "choices", game.getPatternHuntChoices());
        return;
    }
    if (game.isSentenceMode())
    {
        out.kv("prompt", game.getSentencePrompt());
        out.kv("trailing", game.getSentenceTrailing());
        writeStrings(out, "tiles", game.getSentenceTiles());
        // `answer` is the complete sentence the player is being asked to
        // rebuild from these very tiles. It went out on every frame until
        // 2026-09-05: harmless on the desktop, where the shell is in-process
        // and can call the getter anyway, and a solved puzzle for any phone
        // client that reads its own snapshot (constitution V).
        if (game.getState() != GameState::Playing)
        {
            out.kv("answer", game.getSentenceAnswer());
        }
        return;
    }
    if (game.isKanjiDuelMode())
    {
        out.kv("prompt", game.getKanjiDuelPrompt());
        out.kv("promptKind", game.getKanjiDuelPromptKindName());
        out.kv("chosenIndex", game.getKanjiDuelChosenIndex());
        // Result-only fields. The duel was believed to be the mode that did
        // NOT leak its key (spec 021 research R9 named the other three); the
        // compliance test found it serialising the target glyph itself and
        // correctIndex from the first frame. Constitution V: a client cannot
        // leak what it was never sent.
        if (game.getState() != GameState::Playing)
        {
            out.kv("targetLiteral", game.getKanjiDuelTargetLiteral());
            out.kv("correctIndex", game.getKanjiDuelCorrectIndex());
            out.kv("resultReadings", game.getKanjiResultReadings());
            out.kv("resultMeanings", game.getKanjiResultMeanings());
        }
        // Codepoints, not glyphs: the view draws them from the stroke data
        // the corpus carries, so the phone needs no Japanese font for these.
        const auto choices = game.getKanjiDuelChoices();
        out.key("choices").beginArray();
        for (const uint32_t cp : choices)
        {
            out.value(static_cast<int64_t>(cp));
        }
        out.endArray();
        // Parallel to "choices": strokes[i] belongs to choices[i].
        out.key("strokes").beginArray();
        for (const uint32_t cp : choices)
        {
            writeStrokes(out, game, cp);
        }
        out.endArray();
        if (game.getState() == GameState::RoundResult)
        {
            writeTargetStrokes(out, game, game.getKanjiDuelTargetLiteral());
        }
        return;
    }
    if (game.isJukugoMode())
    {
        const auto *match = game.getJukugoMatch();
        if (match == nullptr)
        {
            return;
        }
        out.kv("table", match->table);
        writeStrings(out, "hand", match->hand);
        // Parallel to "hand": each card's own face for the shells'
        // tooltips — free information, unlike compound hints.
        out.key("handInfo").beginArray();
        for (const auto &card : match->hand)
        {
            out.beginObject();
            if (const auto *info = game.getJukugoKanjiInfo(card))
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
                out.kv("readings", readings);
                out.kv("meanings", meanings);
                // What Crack/Cut can break this card into (D17). Elements
                // only — the radical flag and its stroke set are Cut's
                // answer and stay server side, like the defense key does.
                std::vector<std::string> parts;
                for (const auto &part : info->parts)
                {
                    parts.push_back(part.element);
                }
                writeStrings(out, "parts", parts);
                out.kv("cuttable", !info->radicals.empty() && !info->parts.empty());
            }
            out.endObject();
        }
        out.endArray();
        out.kv("cpuCards", static_cast<int64_t>(match->cpuHand.size()));
        out.kv("deckCards", static_cast<int64_t>(match->deck.size()));
        // JsonBuilder has no double; ×100 keeps the multiplier exact enough.
        out.kv("confidencePct", static_cast<int64_t>(std::lround(match->confidence * 100.0f)));
        out.kv("score", static_cast<int64_t>(match->score));
        out.kv("cpuScore", static_cast<int64_t>(match->cpuScore));
        out.kv("hintCard", static_cast<int64_t>(match->hintCard));
        out.kv("hintSide", match->hintSide == Kotoba::Jukugo::Side::Left ? "Left" : "Right");
        out.kv("outcome", match->outcome);
        // How the last defense ended — a silently shrinking multiplier
        // reads as nothing happening, so the shells announce it.
        using Verdict = Kotoba::Jukugo::Match::DefenseVerdict;
        if (match->verdict != Verdict::None)
        {
            out.kv("defenseVerdict", match->verdict == Verdict::Defended ? "Defended"
                                     : match->verdict == Verdict::Failed ? "Failed"
                                                                         : "Folded");
            out.kv("defenseTruth", match->verdictTruth);
        }
        writeStrings(out, "tried", std::vector<std::string>(match->triedWords.begin(), match->triedWords.end()));
        // A dead position must be ANNOUNCED by every shell, not waited out.
        out.kv("hasMove", game.jukugoPlayerHasMove());
        writeStrings(out, "planned", match->plannedChain);
        out.key("chain").beginArray();
        for (const auto &word : match->chain)
        {
            out.beginObject();
            out.kv("surface", word.surface);
            out.kv("reading", word.reading);
            out.kv("meaning", word.meaning);
            out.kv("points", static_cast<int64_t>(word.points));
            out.kv("discovered", word.discovered);
            out.kv("byPlayer", word.byPlayer);
            out.endObject();
        }
        out.endArray();
        if (match->defense.has_value())
        {
            const auto &d = *match->defense;
            out.key("defense").beginObject();
            out.kv("left", d.left);
            out.kv("right", d.right);
            writeStrings(out, "leftOptions", d.leftOptions);
            writeStrings(out, "rightOptions", d.rightOptions);
            // Which options are real stays server-side: the quiz would be
            // no quiz if the snapshot carried the answer key.
            out.endObject();
        }
        return;
    }
    if (game.isKanjiForgeMode())
    {
        out.kv("prompt", game.getKanjiForgePrompt());
        out.kv("promptKind", game.getKanjiForgePromptKindName());
        out.kv("slotSummary", game.getKanjiForgeSlotSummary());
        // The target glyph is the answer in Pick and Place - and the PROMPT
        // in Recall, where the mode shows the kanji first and asks the player
        // to rebuild it from memory (#352). So this is not a blanket guard:
        // Recall may have it while playing because the screen is meant to
        // show it, and the other two variants may not.
        if (game.getState() != GameState::Playing || game.getKanjiForgeScreenMode() == 2)
        {
            out.kv("targetLiteral", game.getKanjiForgeTargetLiteral());
        }
        out.kv("answerSize", static_cast<int64_t>(game.getKanjiForgeAnswerSize()));
        out.kv("screenMode", game.getKanjiForgeScreenMode());
        out.kv("resultReadings", game.getKanjiResultReadings());
        out.kv("resultMeanings", game.getKanjiResultMeanings());
        writeStrings(out, "slots", game.getKanjiForgeSlots());
        out.key("tray").beginArray();
        for (const auto &piece : game.getKanjiForgeTray())
        {
            out.beginObject();
            out.kv("codepoint", static_cast<int64_t>(piece.codepoint));
            out.kv("element", piece.element);
            out.key("strokes");
            writeStrokes(out, game, piece.codepoint);
            out.endObject();
        }
        out.endArray();
        // The composition, only once there is nothing left to spoil: which
        // tray pieces build the target, and the target's own strokes so
        // the result can be drawn rather than typeset.
        if (game.getState() == GameState::RoundResult)
        {
            out.key("answerIndices").beginArray();
            for (const int index : game.getKanjiForgeAnswerIndices())
            {
                out.value(static_cast<int64_t>(index));
            }
            out.endArray();
            writeTargetStrokes(out, game, game.getKanjiForgeTargetLiteral());
        }
        return;
    }

    if (game.isCrosswordMode())
    {
        const int width = game.getCrosswordWidth();
        const int height = game.getCrosswordHeight();
        out.kv("width", width);
        out.kv("height", height);
        // One string per row, '1' = playable, '0' = blocked. The mask is
        // the puzzle's SHAPE; the solution stays engine-side until the
        // round is over.
        out.key("mask").beginArray();
        for (int r = 0; r < height; ++r)
        {
            std::string row;
            for (int c = 0; c < width; ++c)
            {
                row.push_back(game.getCrosswordCell(r, c).empty() ? '0' : '1');
            }
            out.value(row);
        }
        out.endArray();
        // What the player has entered, cell by cell (kana are multi-byte,
        // so each cell is its own string).
        out.key("input").beginArray();
        for (int r = 0; r < height; ++r)
        {
            out.beginArray();
            for (int c = 0; c < width; ++c)
            {
                out.value(game.getCrosswordUserInput(r, c));
            }
            out.endArray();
        }
        out.endArray();
        out.key("clues").beginArray();
        for (const auto &clue : game.getCrosswordClues())
        {
            out.beginObject();
            out.kv("index", clue.index);
            out.kv("direction", clue.direction);
            out.kv("clue", clue.clue);
            out.kv("row", clue.row);
            out.kv("col", clue.col);
            out.kv("length", clue.length);
            out.endObject();
        }
        out.endArray();
        // The answer grid only once there is nothing left to spoil.
        if (game.getState() == GameState::RoundResult)
        {
            out.key("solution").beginArray();
            for (int r = 0; r < height; ++r)
            {
                out.beginArray();
                for (int c = 0; c < width; ++c)
                {
                    out.value(game.getCrosswordCell(r, c));
                }
                out.endArray();
            }
            out.endArray();
        }
        return;
    }

    // Classic and MeaningClue: the guessing modes.
    const auto &word = game.getTargetWord();
    out.kv("targetLength", game.getTargetLength());
    out.kv("attempt", game.getAttempt());
    out.kv("maxAttempts", game.getMaxAttempts());
    out.kv("meaningClue", game.getMeaningClue());
    // The answer itself only after the round has ended.
    const bool over = game.getState() != GameState::Playing;
    out.kv("answerReading", over ? word.reading : std::string());
    out.kv("answerSurface", over ? word.surface : std::string());
    out.kv("answerMeaning", over ? word.meaning : std::string());
    out.key("guesses").beginArray();
    for (const auto &guess : game.getGuessHistory())
    {
        out.beginObject();
        out.kv("guess", guess.guess);
        out.kv("correct", guess.isCorrect);
        out.key("feedback").beginArray();
        for (const auto fb : guess.feedback)
        {
            out.value(static_cast<int>(fb));
        }
        out.endArray();
        out.endObject();
    }
    out.endArray();
}

} // namespace

extern "C"
{

    int kb_init(const char *data_dir, const char *corpus_path)
    {
        setError("");
        if (data_dir == nullptr || corpus_path == nullptr)
        {
            setError("kb_init needs a data directory and a corpus path");
            return KB_ERR_BAD_ARGUMENT;
        }
        if (ready.load())
        {
            return KB_OK;
        }

        // The host owns its storage; nothing is derived from an install
        // layout, which on Android does not exist (#370).
        KaiwaCoreConfig config;
        config.corpusPath = corpus_path;
        config.userDataDir = data_dir;
        // Settings live in the app's own storage, written from the embedded
        // defaults on first run. Without this the library looks for a
        // config relative to a working directory an app does not have.
        config.configPath = std::string(data_dir) + "/kotoba_settings.yml";
        kaiwaCoreInit(config);

        if (!KotobaBattle::get().init(nullptr))
        {
            setError("Could not open the corpus: " + KotobaBattle::get().getLastError());
            return KB_ERR_NO_CORPUS;
        }
        ready.store(true);
        LOG_INFO("kb bridge: ready on {}\n", corpus_path);
        return KB_OK;
    }

    void kb_shutdown(void)
    {
        if (ready.exchange(false))
        {
            KotobaBattle::get().shutdown();
        }
        kaiwaCoreShutdown();
    }

    int kb_command(const char *json)
    {
        setError("");
        if (!ready.load())
        {
            setError("kb_init has not been called");
            return KB_ERR_NOT_INITIALIZED;
        }
        if (json == nullptr)
        {
            setError("kb_command needs a JSON object");
            return KB_ERR_BAD_ARGUMENT;
        }

        const auto parsed = Anki::parseJson(json);
        if (!parsed || !parsed->has("cmd"))
        {
            setError("Malformed command JSON");
            return KB_ERR_BAD_ARGUMENT;
        }
        const std::string cmd = (*parsed)["cmd"].asString();
        auto &game = KotobaBattle::get();

        if (cmd == "startRound")
        {
            GameMode mode = GameMode::Classic;
            if (!parsed->has("mode") || !modeFromName((*parsed)["mode"].asString(), mode))
            {
                setError("Unknown mode");
                return KB_ERR_BAD_ARGUMENT;
            }
            if (!game.startRound(mode))
            {
                setError(game.getLastError());
                return KB_ERR_REFUSED;
            }
            return KB_OK;
        }
        if (cmd == "submitChoice")
        {
            if (!parsed->has("index"))
            {
                setError("submitChoice needs an index");
                return KB_ERR_BAD_ARGUMENT;
            }
            const int index = static_cast<int>((*parsed)["index"].asInt());
            // One entry point for every one-click mode: the shells send a
            // choice, the engine knows which round is live.
            const bool accepted = game.isClozeMode()           ? game.submitClozeChoice(index)
                                  : game.isGairaigoMode()      ? game.submitGairaigoChoice(index)
                                  : game.isHomophoneDuelMode() ? game.submitHomophoneChoice(index)
                                  : game.isAntonymMode()       ? game.submitAntonymChoice(index)
                                  : game.isPatternHuntMode()   ? game.submitPatternHuntChoice(index)
                                  : game.isKanjiDuelMode()     ? game.submitKanjiDuelChoice(index)
                                                               : false;
            // A wrong answer is a legitimate outcome, not an error: only a
            // choice the engine could not accept at all is refused.
            if (!accepted && game.getState() == GameState::Playing)
            {
                setError("This round does not take a single choice");
                return KB_ERR_REFUSED;
            }
            return KB_OK;
        }
        if (cmd == "submitOrder")
        {
            // The modes that answer with an ARRANGEMENT rather than a
            // single pick: tile order for Sentence Builder, chosen pieces
            // for Kanji Forge. One command, because the shell knows it is
            // sending an ordered list and the engine knows which round is
            // live — the same reasoning as submitChoice.
            if (!parsed->has("order"))
            {
                setError("submitOrder needs an order array");
                return KB_ERR_BAD_ARGUMENT;
            }
            const auto &array = (*parsed)["order"];
            std::vector<int> order;
            order.reserve(array.size());
            for (std::size_t i = 0; i < array.size(); ++i)
            {
                order.push_back(static_cast<int>(array[i].asInt()));
            }

            const bool accepted = game.isSentenceMode()     ? game.submitSentenceOrder(order)
                                  : game.isKanjiForgeMode() ? game.submitKanjiForgeSelection(order)
                                                            : false;
            if (!accepted && game.getState() == GameState::Playing)
            {
                setError("This round does not take an arrangement");
                return KB_ERR_REFUSED;
            }
            return KB_OK;
        }
        if (cmd == "enterWord")
        {
            // The phone types whole words via the system IME rather than
            // steering a cursor cell by cell: the shell names the clue and
            // the text, and this walks the run. Distribution is
            // translation, not game logic - the checking stays in
            // checkCrosswordComplete, which also ends the round when the
            // grid is right.
            if (!game.isCrosswordMode())
            {
                setError("No crossword round is live");
                return KB_ERR_REFUSED;
            }
            if (!parsed->has("clue") || !parsed->has("text"))
            {
                setError("enterWord needs a clue index and text");
                return KB_ERR_BAD_ARGUMENT;
            }
            const int clueIndex = static_cast<int>((*parsed)["clue"].asInt());
            const auto clues = game.getCrosswordClues();
            const auto found =
                std::find_if(clues.begin(), clues.end(), [&](const auto &c) { return c.index == clueIndex; });
            if (found == clues.end())
            {
                setError("No such clue");
                return KB_ERR_BAD_ARGUMENT;
            }
            const std::u32string text = UnicodeConvert::detail::utf8ToUtf32((*parsed)["text"].asString());
            const bool across = found->direction == "Across";
            for (int i = 0; i < found->length; ++i)
            {
                const int r = found->row + (across ? 0 : i);
                const int c = found->col + (across ? i : 0);
                // Shorter text clears the tail of the run, so retyping a
                // word never leaves stale kana behind it.
                const std::string cell =
                    i < static_cast<int>(text.size())
                        ? UnicodeConvert::detail::utf32ToUtf8(std::u32string(1, text[static_cast<std::size_t>(i)]))
                        : std::string();
                game.setCrosswordUserInput(r, c, cell);
            }
            game.checkCrosswordComplete();
            return KB_OK;
        }
        if (cmd == "submitGuess")
        {
            if (!parsed->has("guess"))
            {
                setError("submitGuess needs a guess");
                return KB_ERR_BAD_ARGUMENT;
            }
            game.submitGuess((*parsed)["guess"].asString());
            return KB_OK;
        }
        if (cmd == "jukugoPlay")
        {
            if (!game.isJukugoMode())
            {
                setError("No dominoes match is live");
                return KB_ERR_REFUSED;
            }
            if (!parsed->has("index") || !parsed->has("side"))
            {
                setError("jukugoPlay needs index and side");
                return KB_ERR_BAD_ARGUMENT;
            }
            game.jukugoPlay(static_cast<int>((*parsed)["index"].asInt()), (*parsed)["side"].asString() == "Left");
            return KB_OK;
        }
        if (cmd == "jukugoDefend")
        {
            if (!game.isJukugoMode())
            {
                setError("No dominoes match is live");
                return KB_ERR_REFUSED;
            }
            game.jukugoDefend(static_cast<int>((*parsed)["left"].asInt()),
                              static_cast<int>((*parsed)["right"].asInt()));
            return KB_OK;
        }
        if (cmd == "jukugoAccept")
        {
            game.jukugoAcceptPenalty();
            return KB_OK;
        }
        if (cmd == "jukugoExchange" || cmd == "jukugoDraw")
        {
            // jukugoDraw is the old name; with no index it exchanges the
            // least connected card, which is what drawing became.
            const int index = parsed->has("index") ? static_cast<int>((*parsed)["index"].asInt()) : -1;
            game.jukugoExchange(index);
            return KB_OK;
        }
        if (cmd == "jukugoCrack")
        {
            game.jukugoCrack(parsed->has("index") ? static_cast<int>((*parsed)["index"].asInt()) : -1);
            return KB_OK;
        }
        if (cmd == "jukugoCut")
        {
            const int index = parsed->has("index") ? static_cast<int>((*parsed)["index"].asInt()) : -1;
            // The named radical strokes, 0-based ordinals (D17).
            std::vector<int> strokes;
            if (parsed->has("strokes") && (*parsed)["strokes"].isArray())
            {
                const auto &arr = (*parsed)["strokes"];
                for (std::size_t i = 0; i < arr.size(); ++i)
                {
                    strokes.push_back(static_cast<int>(arr[i].asInt()));
                }
            }
            game.jukugoCut(index, strokes);
            return KB_OK;
        }
        if (cmd == "jukugoHint")
        {
            game.jukugoHint();
            return KB_OK;
        }
        if (cmd == "skipRound")
        {
            game.skipRound();
            return KB_OK;
        }
        if (cmd == "nextRound")
        {
            if (!game.nextRound())
            {
                setError(game.getLastError());
                return KB_ERR_REFUSED;
            }
            return KB_OK;
        }
        if (cmd == "returnToMenu")
        {
            game.returnToMenu();
            return KB_OK;
        }
        if (cmd == "setFilter")
        {
            if (parsed->has("source"))
            {
                const std::string source = (*parsed)["source"].asString();
                game.setWordSource(source == "Anki"         ? Kotoba::WordSource::Anki
                                   : source == "Curriculum" ? Kotoba::WordSource::Curriculum
                                                            : Kotoba::WordSource::Dictionary);
            }
            if (parsed->has("jlpt"))
            {
                game.setJlptFilter((*parsed)["jlpt"].asString());
            }
            return KB_OK;
        }

        setError("Unknown command: " + cmd);
        return KB_ERR_BAD_ARGUMENT;
    }

    const char *kb_snapshot(void)
    {
        JsonBuilder out;
        out.beginObject();
        if (!ready.load())
        {
            out.kv("state", "Uninitialized");
            out.kv("mode", "");
            out.kv("error", tlsError);
            out.endObject();
            tlsSnapshot = out.str();
            return tlsSnapshot.c_str();
        }

        auto &game = KotobaBattle::get();
        out.kv("state", stateName(game.getState()));
        out.kv("mode", modeName(game.getMode()));
        out.kv("error", tlsError);
        out.kv("bossRound", game.isBossRound());
        // Round identity for a client that needs to notice a new deal. Every
        // mode gets it, so no mode has to reach for its answer to tell one
        // round from the next.
        out.kv("roundId", static_cast<int64_t>(game.getRoundId()));
        out.kv("lastRoundPoints", game.getLastRoundPoints());
        // Points cannot carry this: a wrong answer and a reveal both score
        // zero, and the shell's banner has to tell them apart.
        if (game.getState() == GameState::RoundResult)
        {
            const char *outcome = "";
            switch (game.getLastRoundOutcome())
            {
                using enum Kotoba::RoundOutcome;
            case Win:
                outcome = "Win";
                break;
            case Loss:
                outcome = "Loss";
                break;
            case Abandoned:
                outcome = "Abandoned";
                break;
            case InProgress:
                break;
            }
            out.kv("outcome", outcome);
        }
        out.kv("wordPoolSize", game.getWordPoolSize());

        const auto &profile = game.getProfile();
        out.key("profile").beginObject();
        out.kv("level", profile.level);
        out.kv("totalXp", profile.totalXp);
        out.kv("totalGames", profile.totalGames);
        out.kv("totalWins", profile.totalWins);
        out.kv("currentStreak", profile.currentStreak);
        out.kv("bestStreak", profile.bestStreak);
        out.kv("dailyStreak", profile.dailyStreak);
        out.endObject();

        if (game.getState() == GameState::Playing || game.getState() == GameState::RoundResult)
        {
            out.key("round").beginObject();
            writeRound(out, game);
            out.endObject();
        }
        out.endObject();

        tlsSnapshot = out.str();
        return tlsSnapshot.c_str();
    }

    const char *kb_last_error(void)
    {
        return tlsError.c_str();
    }

} // extern "C"
