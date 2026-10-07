/**
 * @file flashcard_save.hh
 * @brief The card's Save: one word into the learner's Anki (spec 022, US3).
 *
 * The flashcards are Anki, reached through AnkiConnect - the same library the
 * CLI's `anki add` and the Anki deck window use. Anki is often not running,
 * so a save is expected to fail and must say why in words (FR-006), and it
 * must never hold up a frame: the whole exchange - reach Anki, make the deck,
 * read the note type's fields, add the note - runs on its own thread, and the
 * card polls for the outcome.
 *
 * Where it goes: the deck and note type in Settings (anki.save.deck,
 * anki.save.model; "KaiwaLens" and "KaiwaLens Vocab" by default). The deck
 * is created if missing, and so is the KaiwaLens note type when it is the
 * one chosen: its own fields, card and styling (nihongo/anki/ac_note_type.hh).
 * Any other note type's fields decide where the word goes (planNoteFields),
 * so a stock Basic and a Japanese note type with Expression / Reading /
 * Meaning both work without configuring a mapping.
 */
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace KaiwaUI::Flashcards
{

/// What a save came to, in the terms the card speaks.
enum class SaveOutcome
{
    Saved,          ///< Anki added it.
    AlreadySaved,   ///< Anki had it already - also a success.
    Unreachable,    ///< Anki not running, or AnkiConnect not installed.
    OldAnkiConnect, ///< AnkiConnect answered but is too old.
    NoNoteType,     ///< The configured note type does not exist in Anki.
    Refused,        ///< Anki answered with an error of its own.
    Failed          ///< Anything else; the library's message is shown.
};

/// The AnkiConnect library's error code, as the card's outcome.
SaveOutcome outcomeFromAnki(int32_t acErrorCode);

/// Phrase key for an outcome; its text takes {word}, {deck}, {model} and
/// {error}.
const char *outcomeKey(SaveOutcome outcome);

/// True when the word is now in the flashcards (the strip then colours it
/// at least Learning); false for every failure.
bool isInFlashcards(SaveOutcome outcome);

/// Which of a note type's fields gets what.
struct NoteFieldPlan
{
    std::string surfaceField;
    std::string readingField; ///< empty: the reading goes into the meaning field
    std::string meaningField;
    /// The rest are used by name only, and empty when the note type has no
    /// such field: the example then goes into the meaning field, and the
    /// furigana, level and word class are left out.
    std::string furiganaField{};
    std::string sentenceField{};
    std::string translationField{};
    std::string levelField{};
    std::string partOfSpeechField{};
};

/**
 * @brief Where the word, its reading and its meaning go in a note type.
 *
 * Fields named Expression / Reading / Meaning (any case) are used by name -
 * the mapping the rest of the Anki code assumes - and with them Furigana,
 * SentenceJa, SentenceEn, Level and PartOfSpeech when present. Otherwise the first field
 * takes the word and the second the reading and meaning together, which is
 * what a stock Basic (Front / Back) wants. A note type with one field gets
 * everything in it. No fields: empty plan.
 */
NoteFieldPlan planNoteFields(const std::vector<std::string> &modelFields);

/// One word to save.
struct Note
{
    std::string word; ///< The dictionary form - what the strip colours by.
    std::string reading;
    std::string meaning; ///< The first gloss; used when @ref senses is empty.
    /// Every sense the learner sees, each its glosses.
    std::vector<std::vector<std::string>> senses{};
    std::string scanned{};      ///< The form looked up, to find in the example.
    std::string sentence{};     ///< An example sentence; empty for none.
    std::string translation{};  ///< Its English, when the corpus has one.
    uint32_t jlptLevel = 0;     ///< 5 = N5 ... 1 = N1; 0 unlisted.
    std::string partOfSpeech{}; ///< "Noun", "Godan verb"; empty when unknown.
};

/// The text of each field, as Anki's HTML.
struct NoteText
{
    std::string surface;
    std::string reading;
    std::string furigana;
    std::string meaning;
    std::string sentence;
    std::string translation;
    std::string level;
    std::string partOfSpeech;
    std::string tags; ///< Space-separated, for the exporter's tag rules.
};

/// What tags a save adds besides the library's own prefix tag.
struct TagRules
{
    bool level = true;         ///< anki.auto_tag_jlpt: <prefix>::jlpt-n4
    bool partOfSpeech = false; ///< anki.auto_tag_pos: <prefix>::pos-godan-verb
    std::string prefix = "kaiwalens";
};

/**
 * @brief The fields' text for @p note in a note type planned as @p plan.
 *
 * Everything from the dictionary is escaped; the meaning is a list when
 * there are several senses; the example marks the word. What has no field
 * of its own joins the meaning field (the reading and the example on a
 * stock Basic), and what cannot be shown there (furigana, level, word
 * class) is left out.
 */
NoteText composeNote(const Note &note, const NoteFieldPlan &plan, const TagRules &tags);

/// A finished save.
struct Result
{
    std::string word;
    SaveOutcome outcome = SaveOutcome::Failed;
    std::string deck;
    std::string model;
    std::string error; ///< The library's words, for Refused and Failed.
};

/// Starts saving @p note off the UI thread. False, and nothing started, when
/// a save is already running.
bool save(const Note &note);

/// True while a save runs.
bool saving();

/// The finished save, once: the next call returns nothing until another
/// save finishes.
std::optional<Result> takeResult();

/// Wait for a save still running. The application calls it once at exit,
/// before the library closes: the save used to be detached and could still
/// be talking to Anki then (sweep 2026-09-30, F12). A save is bounded by
/// AnkiConnect's request timeout.
void shutdown();

/// Whether @p word is in the flashcards, from the local record alone -
/// never contacts Anki, so it is safe per line. Still a file and a query:
/// off the UI thread (ui_tasks.hh). Any thread may ask; the record locks
/// itself (AcStore).
bool isSaved(const std::string &word);

} // namespace KaiwaUI::Flashcards
