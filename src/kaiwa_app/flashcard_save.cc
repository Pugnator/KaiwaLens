/**
 * @file flashcard_save.cc
 * @brief The card's Save, through AnkiConnect, off the UI thread.
 */

#include "flashcard_save.hh"
#include "ui_text.hh"

#include <cstdint>
#include <nihongo/anki/ac_note_type.hh>
#include <nihongo/anki/ankiconnect_api.h>
#include <settings/manager.hh>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <thread>

namespace ui = KaiwaUI::Text;

namespace KaiwaUI::Flashcards
{

SaveOutcome outcomeFromAnki(int32_t acErrorCode)
{
    switch (acErrorCode)
    {
    case AC_OK:
        return SaveOutcome::Saved;
    case AC_ERR_DUPLICATE:
        return SaveOutcome::AlreadySaved;
    case AC_ERR_CONNECTION:
    case AC_ERR_TIMEOUT:
        return SaveOutcome::Unreachable;
    case AC_ERR_VERSION:
        return SaveOutcome::OldAnkiConnect;
    case AC_ERR_ANKI:
        return SaveOutcome::Refused;
    default:
        return SaveOutcome::Failed;
    }
}

const char *outcomeKey(SaveOutcome outcome)
{
    switch (outcome)
    {
    case SaveOutcome::Saved:
        return ui::key("card.save.saved");
    case SaveOutcome::AlreadySaved:
        return ui::key("card.save.already");
    case SaveOutcome::Unreachable:
        return ui::key("card.save.unreachable");
    case SaveOutcome::OldAnkiConnect:
        return ui::key("card.save.old_ankiconnect");
    case SaveOutcome::NoNoteType:
        return ui::key("card.save.no_note_type");
    case SaveOutcome::Refused:
        return ui::key("card.save.refused");
    case SaveOutcome::Failed:
        break;
    }
    return ui::key("card.save.failed");
}

bool isInFlashcards(SaveOutcome outcome)
{
    return outcome == SaveOutcome::Saved || outcome == SaveOutcome::AlreadySaved;
}

NoteFieldPlan planNoteFields(const std::vector<std::string> &modelFields)
{
    const auto named = [&modelFields](const char *wanted)
    {
        for (const auto &field : modelFields)
        {
            std::string lower = field;
            std::transform(lower.begin(), lower.end(), lower.begin(),
                           [](uint8_t c) { return static_cast<char>(std::tolower(c)); });
            if (lower == wanted)
            {
                return field;
            }
        }
        return std::string();
    };
    NoteFieldPlan plan;
    if (modelFields.empty())
    {
        return plan;
    }
    plan.surfaceField = named("expression");
    plan.meaningField = named("meaning");
    if (!plan.surfaceField.empty() && !plan.meaningField.empty())
    {
        plan.readingField = named("reading");
        plan.furiganaField = named("furigana");
        plan.sentenceField = named("sentenceja");
        plan.translationField = named("sentenceen");
        plan.levelField = named("level");
        plan.partOfSpeechField = named("partofspeech");
        return plan;
    }
    plan.surfaceField = modelFields[0];
    plan.meaningField = modelFields.size() > 1 ? modelFields[1] : modelFields[0];
    return plan;
}

NoteText composeNote(const Note &note, const NoteFieldPlan &plan, const TagRules &tags)
{
    NoteText text;
    text.surface = note.word;
    text.meaning = note.senses.empty() ? Anki::escapeHtml(note.meaning) : Anki::meaningsHtml(note.senses);

    // With no reading field, the back of the card says both.
    if (!plan.readingField.empty())
    {
        text.reading = Anki::escapeHtml(note.reading);
    }
    else if (!note.reading.empty())
    {
        const std::string reading = Anki::escapeHtml(note.reading);
        text.meaning = text.meaning.empty() ? reading : reading + "<br>" + text.meaning;
    }
    if (!plan.furiganaField.empty())
    {
        text.furigana = Anki::bracketFurigana(note.word, note.reading);
    }

    if (!note.sentence.empty())
    {
        const std::string sentence = Anki::markedSentence(note.sentence, {note.word, note.scanned});
        const std::string translation = Anki::escapeHtml(note.translation);
        if (!plan.sentenceField.empty())
        {
            text.sentence = sentence;
            if (!plan.translationField.empty())
            {
                text.translation = translation;
            }
            else if (!translation.empty())
            {
                text.sentence += "<br>" + translation;
            }
        }
        else
        {
            text.meaning += "<br><br>" + sentence;
            if (!translation.empty())
            {
                text.meaning += "<br>" + translation;
            }
        }
    }

    const std::string level = Anki::jlptLabel(note.jlptLevel);
    if (!plan.levelField.empty())
    {
        text.level = level;
    }
    if (!plan.partOfSpeechField.empty())
    {
        text.partOfSpeech = Anki::escapeHtml(note.partOfSpeech);
    }

    // A level goes in as N4, which the exporter turns into <prefix>::jlpt-n4.
    if (tags.level && !level.empty())
    {
        text.tags = level;
    }
    if (tags.partOfSpeech && !note.partOfSpeech.empty() && !tags.prefix.empty())
    {
        std::string pos;
        for (const char c : note.partOfSpeech)
        {
            pos += c == ' ' ? '-' : static_cast<char>(std::tolower(static_cast<uint8_t>(c)));
        }
        text.tags += (text.tags.empty() ? "" : " ") + tags.prefix + "::pos-" + pos;
    }
    return text;
}

namespace
{
/// Heap-held and never freed: a save still running when the process
/// exits must not find its mutex destroyed under it.
struct State
{
    std::mutex mutex;
    std::atomic<bool> saving{false};
    std::optional<Result> result;
    /// The last save's thread, joined by the next save() or by shutdown().
    /// Touched only from the thread that calls those.
    std::thread worker;
};
State &state()
{
    static State *s = new State;
    return *s;
}

/// Ours alone, so the field mapping set per save touches no other window's
/// exports. Never destroyed: its worker thread would have to be joined
/// during static destruction, and the process is ending anyway.
std::filesystem::path recordPath()
{
    return std::filesystem::path(Settings::getMainDatabasePath()).parent_path() / "ankiconnect.db3";
}

AcHandle handle()
{
    static AcHandle ctx = ac_create(recordPath().string().c_str());
    return ctx;
}

std::vector<std::string> modelFieldsOf(AcHandle ctx, const std::string &model)
{
    char **names = nullptr;
    const int32_t count = ac_get_model_fields(ctx, model.c_str(), &names);
    std::vector<std::string> fields;
    for (int32_t i = 0; i < count; ++i)
    {
        fields.emplace_back(names[i] ? names[i] : "");
    }
    if (count > 0)
    {
        ac_free_strings(names, count);
    }
    return fields;
}

Result run(const Note &note, const std::string &deck, const std::string &model, const TagRules &tags)
{
    Result result{note.word, SaveOutcome::Failed, deck, model, {}};
    AcHandle ctx = handle();
    if (!ctx)
    {
        return result;
    }
    switch (ac_check_connection(ctx))
    {
    case AC_STATUS_CONNECTED:
        break;
    case AC_STATUS_VERSION_MISMATCH:
        result.outcome = SaveOutcome::OldAnkiConnect;
        return result;
    default:
        result.outcome = SaveOutcome::Unreachable;
        return result;
    }

    // Ours is made on the first save; any other note type is the learner's.
    if (model == Anki::kNoteTypeName && ac_ensure_kaiwa_note_type(ctx) != 1)
    {
        result.outcome = SaveOutcome::NoNoteType;
        return result;
    }
    const NoteFieldPlan plan = planNoteFields(modelFieldsOf(ctx, model));
    if (plan.surfaceField.empty())
    {
        result.outcome = SaveOutcome::NoNoteType;
        return result;
    }
    // AnkiConnect's createDeck is a no-op for a deck that exists.
    ac_create_deck(ctx, deck.c_str());

    // A role with no field is mapped to none and left out of the note.
    ac_set_field_mapping(ctx, "surface", plan.surfaceField.c_str());
    ac_set_field_mapping(ctx, "reading", plan.readingField.c_str());
    ac_set_field_mapping(ctx, "meaning", plan.meaningField.c_str());
    ac_set_field_mapping(ctx, "example_ja", plan.sentenceField.c_str());
    ac_set_field_mapping(ctx, "example_en", plan.translationField.c_str());
    ac_set_field_mapping(ctx, "furigana", plan.furiganaField.c_str());
    ac_set_field_mapping(ctx, "level", plan.levelField.c_str());
    ac_set_field_mapping(ctx, "part_of_speech", plan.partOfSpeechField.c_str());

    const NoteText text = composeNote(note, plan, tags);
    AcNoteFields fields{};
    fields.deck = deck.c_str();
    fields.model = model.c_str();
    fields.surface = text.surface.c_str();
    fields.reading = text.reading.c_str();
    fields.meaning = text.meaning.c_str();
    fields.example_ja = text.sentence.c_str();
    fields.example_en = text.translation.c_str();
    fields.furigana = text.furigana.c_str();
    fields.level = text.level.c_str();
    fields.part_of_speech = text.partOfSpeech.c_str();
    fields.tags = text.tags.c_str();
    if (const AcErrorCode started = ac_add_note(ctx, &fields); started != AC_OK)
    {
        result.outcome = outcomeFromAnki(started);
        return result;
    }
    while (ac_is_busy(ctx))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    const AcResult done = ac_get_last_result(ctx);
    result.outcome = outcomeFromAnki(done.error_code);
    if (!isInFlashcards(result.outcome))
    {
        result.error = ac_get_last_error(ctx);
    }
    return result;
}
} // namespace

bool save(const Note &note)
{
    bool expected = false;
    if (note.word.empty() || !state().saving.compare_exchange_strong(expected, true))
    {
        return false;
    }
    const auto &settings = Settings::SettingsManager::get();
    const std::string deck = settings.getString("anki.save.deck", "KaiwaLens");
    const std::string model = settings.getString("anki.save.model", Anki::kNoteTypeName);
    const TagRules tags{settings.getBool("anki.auto_tag_jlpt", true), settings.getBool("anki.auto_tag_pos", false),
                        settings.getString("anki.tag_prefix", "kaiwalens")};
    // The previous save has cleared `saving`, so its thread is at its last
    // line: this join waits for nothing but its return.
    if (state().worker.joinable())
    {
        state().worker.join();
    }
    state().worker = std::thread(
        [note, deck, model, tags]
        {
            Result result;
            try
            {
                result = run(note, deck, model, tags);
            }
            catch (const std::exception &e)
            {
                // Shown as any failed save; Save can be pressed again.
                result = Result{note.word, SaveOutcome::Failed, deck, model, e.what()};
            }
            {
                std::scoped_lock lock(state().mutex);
                state().result = std::move(result);
            }
            state().saving = false;
        });
    return true;
}

bool saving()
{
    return state().saving;
}

void shutdown()
{
    if (state().worker.joinable())
    {
        state().worker.join();
    }
}

std::optional<Result> takeResult()
{
    std::scoped_lock lock(state().mutex);
    std::optional<Result> result;
    result.swap(state().result);
    return result;
}

bool isSaved(const std::string &word)
{
    // No record yet means nothing was ever saved or imported; opening one
    // would create it, and looking at a card must not write a file.
    std::error_code missing;
    if (!std::filesystem::exists(recordPath(), missing))
    {
        return false;
    }
    AcHandle ctx = handle();
    return ctx && ac_has_note_for(ctx, word.c_str()) == 1;
}

} // namespace KaiwaUI::Flashcards
