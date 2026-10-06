/**
 * @file card_body.hh
 * @brief The word card's body, drawn from plain data (spec 031 T016,
 *        contracts/drawing-seams.md).
 *
 * The real card (word_info_window.cc) gathers what it shows from the live
 * lookup - the snippet processor's snapshot, KANJIDIC, UniDic's accents,
 * the analyzer, the lookup log, Anki, the voice - into a View, and hands
 * the actions back through a Sink. The tour builds its View from the mock
 * set and its Sink raises pretend-screen events. Both draw here, so the
 * pretend card is the real one (FR-005).
 *
 * Pure drawing: nothing here looks anything up, writes a setting, speaks
 * or changes a mode (tools/check_tour_isolation.py).
 */

#pragma once

#include "imgui.h"
#include "nihongo/kanji_strokes.hh"
#include "word_card_model.hh"
#include "word_examples.hh"

#include <cstdint>
#include <ctime>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace KaiwaUI::Card
{

enum class Page
{
    Word,
    Kanji,
    Examples,
};

/// A kanji easy to confuse with a row's (spec 032 US7, spec 011 D002-D003).
struct LookAlikeView
{
    uint32_t cp = 0;
    std::string literal;
    /// The outermost component each side has alone: the row's ("彳") and
    /// this one's ("扌"); either may be empty.
    std::string onlyInRow;
    std::string onlyInThis;
    /// Its stroke paths, valid for the frame; null or empty draws the glyph.
    const std::vector<Nihongo::KanjiStroke> *strokes = nullptr;
};

/// One character of the word with its KANJIDIC facts (#338).
struct KanjiRow
{
    uint32_t cp = 0;
    std::string kun;
    std::string on;
    std::string meanings;
    uint32_t strokeCount = 0;
    /// Its stroke paths, valid for the frame; null or empty draws the
    /// character large instead.
    const std::vector<Nihongo::KanjiStroke> *strokes = nullptr;
    /// Up to eight look-alikes, most similar first; empty when it has none
    /// or the look-alike pool is still loading.
    std::vector<LookAlikeView> lookAlikes;
};

/// One row of a word's conjugation table (spec 032 T055).
struct ConjugationRow
{
    /// The form's name as the analyzer reports it ("past negative"); shown
    /// through grammar.term.*.
    std::string label;
    std::string form;
    /// The form looked up: drawn marked, not by colour alone.
    bool highlighted = false;
};

/// One dictionary entry, as the Word and Examples pages show it.
struct Entry
{
    uint32_t id = 0;
    std::string surface;
    std::vector<std::string> kanji;
    std::vector<std::string> readings;
    std::vector<std::string> meanings;
    std::vector<ExampleSentence> examples;
    /// On the learner's word list ("My words", spec 032 T062).
    bool inMyWords = false;
};

enum class Voices
{
    /// Not known yet: Hear it is not drawn.
    Unknown,
    Present,
    Absent,
};

struct View
{
    /// What was looked up. The per-word state resets when it changes.
    std::string snippet;
    /// The lookup is still in flight.
    bool loading = false;
    /// The dictionary has an entry for it.
    bool hasEntry = false;
    WordCardModel header;
    /// The word's class by JMdict and by UniDic, both set only when they
    /// disagree (spec 015 C003): "Na-adjective", "Noun".
    std::string posJmdict;
    std::string posUnidic;
    /// The dictionary reading in letters, as the learner chose in Settings
    /// (Hepburn or Polivanov); empty when off.
    std::string romanizedReading;
    /// UniDic accent types of the dictionary form.
    std::vector<int32_t> accents;
    /// How often the word was looked up, and since when (#368).
    int32_t lookups = 0;
    std::time_t firstSeen = 0;
    std::vector<Entry> entries;
    /// The example sentences are still text: their words are made when the
    /// Examples page is open (Sink::exampleWords), and arrive later.
    bool exampleWordsPending = false;
    std::vector<KanjiRow> kanji;
    /// The examples are offered i+1 first (spec 032 T061); the learner's
    /// choice, which the owner keeps. With no known words there is nothing
    /// to order by, and the page says how to have some.
    bool iPlusOne = false;
    bool knownWordsEmpty = false;
    /// The conjugation table of the entry conjugationEntry, shown on that
    /// entry's Word page; empty for a word that does not conjugate.
    uint32_t conjugationEntry = 0;
    std::vector<ConjugationRow> conjugation;

    /// The action row (spec 022 US3), and what the last Save said.
    std::vector<CardAction> actions;
    bool saving = false;
    bool saved = false;
    std::string saveMessage;
    Voices voices = Voices::Unknown;
    /// "Computer voice (Haruka)": what Hear it speaks with.
    std::string voiceLabel;
    /// Hear it is speaking now: the button says so.
    bool speaking = false;

    /// For a demonstration (spec 031 T026): the pitch explanation shown
    /// without a hover, and the kanji row @c zoomKanji enlarged without one.
    bool explainPitch = false;
    /// The relationships panel's contents, once the press's query answered;
    /// nothing while it runs.
    std::optional<RelationshipsView> relations;
    int32_t zoomKanji = -1;
    /// Where an enlarged diagram must stay; unset, the window's work area.
    bool zoomWithinSet = false;
    ImVec2 zoomWithinMin;
    ImVec2 zoomWithinMax;
};

/// What the card asks its owner to do. Any may be empty.
struct Sink
{
    /// A related word or an example's word was clicked: open its card.
    std::function<void(const std::string &word)> openWord;
    std::function<void()> save;
    std::function<void()> hear;
    /// No Japanese voice: the setup helper was asked for. Called where the
    /// popup it opens is drawn, so ImGui::OpenPopup finds it.
    std::function<void()> setupVoice;
    /// Draws the voice-setup popup, every frame, at its place in the row.
    std::function<void()> voicePopup;
    /// The relationships panel was opened: ask for its contents, one query
    /// a press, made off the UI thread; they arrive in View::relations.
    std::function<void()> relationships;
    /// The Examples page is open and View::exampleWordsPending: make the
    /// sentences' words. Asked every frame until they arrive.
    std::function<void()> exampleWords;
    /// The i+1 switch was turned.
    std::function<void(bool on)> iPlusOneChanged;
    /// "Add to my words" (@p add true) or its undoing, for entry @p entryId.
    std::function<void(uint32_t entryId, bool add)> myWords;

    /// For the tour (spec 031 T026): a page was opened, the pitch line or a
    /// stroke diagram is pointed at.
    std::function<void(Page)> pageOpened;
    std::function<void()> pitchPointed;
    std::function<void()> strokesPointed;
    /// Where a part was drawn this frame, in screen pixels: "pitch",
    /// "tab.word", "tab.kanji", "tab.examples", "hear", "strokes.<n>" - for
    /// a demonstration to point at.
    std::function<void(const char *part, ImVec2 min, ImVec2 max)> placed;
};

enum class Panel
{
    None,
    Grammar,
    Relationships,
};

/// A kanji's stroke-order playback on the Kanji page (spec 032 T041,
/// data-model.md "Stroke playback state"). Not saved.
struct StrokePlayback
{
    /// Below 0: the whole drawing, as before playback. Otherwise the whole
    /// part is the strokes drawn, the fraction how far along the next one.
    double strokesDone = -1.0;
    bool playing = false;
    /// Seconds left of the pause between two strokes.
    double pause = 0.0;
};

/// One card's state between frames; the real card keeps one, the tour its own.
struct State
{
    /// Stroke playback per character on the Kanji page (spec 032 T041).
    std::map<uint32_t, StrokePlayback> playback;
    /// The snippet the per-word state belongs to.
    std::string stateFor;
    Page page = Page::Word;
    /// The Word page's entry pager (#338 Q3).
    int32_t entry = 0;
    /// The header's measured height, reused the next frame.
    float headerHeight = 150.0f;
    Panel panel = Panel::None;
};

/// The card from its header down, into the current ImGui window, filling it.
void drawBody(const View &view, State &state, const Sink &sink);

} // namespace KaiwaUI::Card
