/**
 * @file ac_protocol.hh
 * @brief AnkiConnect request/response serialization.
 *
 * Builds JSON requests for the 7 AnkiConnect actions and parses
 * typed responses from the AnkiConnect envelope.
 */

#ifndef AC_PROTOCOL_HPP
#define AC_PROTOCOL_HPP

#include "ac_json.hh"
#include "nihongo/anki/ac_note_type.hh"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <map>
#include <optional>
#include <unordered_map>

namespace Anki
{

/**
 * Parsed note info from a notesInfo response.
 */
struct AnkiNoteInfo
{
    AnkiNoteInfo() = default;
    AnkiNoteInfo(AnkiNoteInfo &&) noexcept = default;
    AnkiNoteInfo &operator=(AnkiNoteInfo &&) noexcept = default;

    int64_t noteId = 0;
    std::string modelName;
    std::vector<std::string> tags;
    std::map<std::string, std::string, std::less<>> fields; ///< fieldName → value
    std::vector<std::string> fieldOrder;                    ///< field names sorted by Anki order (index 0 = front)
    std::vector<int64_t> cardIds;
    int64_t mod = 0;
};

/**
 * Field mapping from StudyItem field names to Anki field names.
 */
struct FieldMapping
{
    std::string surface = "Expression";
    std::string reading = "Reading";
    std::string meaning = "Meaning";
    std::string exampleJa = "SentenceJa";
    std::string exampleEn = "SentenceEn";
    /// The KaiwaLens note type's extra fields; an empty name leaves the
    /// role out of the note, so a note type without them is not refused.
    std::string furigana = "Furigana";
    std::string level = "Level";
    std::string partOfSpeech = "PartOfSpeech";
};

// ═══════════════════════════ Request Builders ════════════════════════════

/** Build a "version" request. */
std::string buildVersionRequest();

/** Build a "deckNames" request. */
std::string buildDeckNamesRequest();

/** Build a "createDeck" request. */
std::string buildCreateDeckRequest(const std::string &deckName);

/** Build a "createModel" request: fields, styling and card templates. */
std::string buildCreateModelRequest(const NoteTypeSpec &spec);

/** Build a "modelNames" request. */
std::string buildModelNamesRequest();

/** Build a "modelFieldNames" request. */
std::string buildModelFieldNamesRequest(const std::string &modelName);

/** Build an "addNote" request. */
std::string buildAddNoteRequest(const std::string &deckName, const std::string &modelName,
                                const std::map<std::string, std::string, std::less<>> &fields,
                                const std::vector<std::string> &tags, bool allowDuplicate = false,
                                const std::string &duplicateScope = "deck");

/** Build a "findNotes" request. */
std::string buildFindNotesRequest(const std::string &query);

/** Build a "notesInfo" request. */
std::string buildNotesInfoRequest(const std::vector<int64_t> &noteIds);

/** Build a "cardsInfo" request. */
std::string buildCardsInfoRequest(const std::vector<int64_t> &cardIds);

// ═══════════════════════════ Response Parsers ════════════════════════════

/**
 * Parse AnkiConnect response envelope. Extracts result and error.
 * Returns nullopt if the JSON is malformed.
 */
struct AcResponse
{
    AcResponse() = default;
    AcResponse(AcResponse &&) noexcept = default;
    AcResponse &operator=(AcResponse &&) noexcept = default;

    JsonValue result;
    std::string error;
    bool hasError() const
    {
        return !error.empty();
    }
};

std::optional<AcResponse> parseResponse(const std::string &json);

/** Parse version response → int. Returns -1 on error. */
int32_t parseVersionResponse(const std::string &json);

/** Parse deckNames/modelNames response → vector of strings. */
std::vector<std::string> parseStringArrayResponse(const std::string &json);

/** Parse modelFieldNames response → vector of strings. */
std::vector<std::string> parseFieldNamesResponse(const std::string &json);

/** Parse addNote response → note ID. Returns 0 on duplicate, -1 on error. */
int64_t parseAddNoteResponse(const std::string &json, std::string &outError);

/** Parse findNotes response → vector of note IDs. */
std::vector<int64_t> parseFindNotesResponse(const std::string &json);

/** Parse notesInfo response → vector of AnkiNoteInfo. */
std::vector<AnkiNoteInfo> parseNotesInfoResponse(const std::string &json);

/**
 * Parse cardsInfo response → map of noteId → deckName.
 * Each card carries its deck; we take the first card's deck per note.
 */
std::unordered_map<int64_t, std::string> parseCardsInfoDeckMap(const std::string &json);

// ═══════════════════════════ Auto-Mapping ════════════════════════════════

/**
 * Attempt to auto-map Anki field names to StudyItem fields.
 *
 * Given a list of Anki model field names, tries default names first,
 * then fallback names per spec §4.2.
 *
 * @param ankiFields  List of field names from the Anki model.
 * @return            Best-effort FieldMapping.
 */
FieldMapping autoMapFields(const std::vector<std::string> &ankiFields);

/**
 * Is a full re-import worth running?
 *
 * The importer has always stamped `last_import_timestamp` and nothing ever
 * read it, so every launch re-imported every card — 2112 of them on the
 * machine this was found on, with the cache sitting right there holding the
 * same 2112. This is that missing decision, kept pure so it can be tested
 * without Anki, a network or a clock.
 *
 * @param secondsSinceLastImport  From ac_seconds_since_last_import(); a
 *                                negative value means "never imported".
 * @param maxAgeSeconds           How stale the cache may be before a sync is
 *                                due. Zero or negative disables skipping —
 *                                always sync, the old behaviour.
 * @return                        True when the import should run.
 */
bool shouldResync(int64_t secondsSinceLastImport, int64_t maxAgeSeconds);

} // namespace Anki

#endif // AC_PROTOCOL_HPP
