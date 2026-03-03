/**
 * @file ac_protocol.cc
 * @brief AnkiConnect request/response serialization implementation.
 */

#include "ac_protocol.hpp"
#include <algorithm>
#include <cctype>

namespace Anki
{

    // ═══════════════════════════ Request Builders ════════════════════════════

    std::string buildVersionRequest()
    {
        JsonBuilder b;
        b.beginObject()
            .kv("action", "version")
            .kv("version", 6)
            .endObject();
        return b.str();
    }

    std::string buildDeckNamesRequest()
    {
        JsonBuilder b;
        b.beginObject()
            .kv("action", "deckNames")
            .kv("version", 6)
            .endObject();
        return b.str();
    }

    std::string buildCreateDeckRequest(const std::string &deckName)
    {
        JsonBuilder b;
        b.beginObject()
            .kv("action", "createDeck")
            .kv("version", 6)
            .key("params")
            .beginObject()
            .kv("deck", deckName)
            .endObject()
            .endObject();
        return b.str();
    }

    std::string buildModelNamesRequest()
    {
        JsonBuilder b;
        b.beginObject()
            .kv("action", "modelNames")
            .kv("version", 6)
            .endObject();
        return b.str();
    }

    std::string buildModelFieldNamesRequest(const std::string &modelName)
    {
        JsonBuilder b;
        b.beginObject()
            .kv("action", "modelFieldNames")
            .kv("version", 6)
            .key("params")
            .beginObject()
            .kv("modelName", modelName)
            .endObject()
            .endObject();
        return b.str();
    }

    std::string buildAddNoteRequest(const std::string &deckName,
                                    const std::string &modelName,
                                    const std::map<std::string, std::string, std::less<>> &fields,
                                    const std::vector<std::string> &tags,
                                    bool allowDuplicate,
                                    const std::string &duplicateScope)
    {
        JsonBuilder b;
        b.beginObject()
            .kv("action", "addNote")
            .kv("version", 6)
            .key("params")
            .beginObject()
            .key("note")
            .beginObject()
            .kv("deckName", deckName)
            .kv("modelName", modelName)
            .key("fields")
            .beginObject();

        for (const auto &[k, v] : fields)
        {
            b.kv(k, v);
        }

        b.endObject() // fields
            .key("options")
            .beginObject()
            .kv("allowDuplicate", allowDuplicate)
            .kv("duplicateScope", duplicateScope)
            .key("duplicateScopeOptions")
            .beginObject()
            .kv("deckName", deckName)
            .kv("checkChildren", true)
            .endObject()
            .endObject() // options
            .key("tags")
            .beginArray();

        for (const auto &tag : tags)
        {
            b.value(tag);
        }

        b.endArray()
            .endObject() // note
            .endObject() // params
            .endObject();

        return b.str();
    }

    std::string buildFindNotesRequest(const std::string &query)
    {
        JsonBuilder b;
        b.beginObject()
            .kv("action", "findNotes")
            .kv("version", 6)
            .key("params")
            .beginObject()
            .kv("query", query)
            .endObject()
            .endObject();
        return b.str();
    }

    std::string buildNotesInfoRequest(const std::vector<int64_t> &noteIds)
    {
        JsonBuilder b;
        b.beginObject()
            .kv("action", "notesInfo")
            .kv("version", 6)
            .key("params")
            .beginObject()
            .key("notes")
            .beginArray();

        for (auto id : noteIds)
        {
            b.value(id);
        }

        b.endArray()
            .endObject() // params
            .endObject();

        return b.str();
    }

    std::string buildCardsInfoRequest(const std::vector<int64_t> &cardIds)
    {
        JsonBuilder b;
        b.beginObject()
            .kv("action", "cardsInfo")
            .kv("version", 6)
            .key("params")
            .beginObject()
            .key("cards")
            .beginArray();

        for (auto id : cardIds)
        {
            b.value(id);
        }

        b.endArray()
            .endObject() // params
            .endObject();

        return b.str();
    }

    // ═══════════════════════════ Response Parsers ════════════════════════════

    std::optional<AcResponse> parseResponse(const std::string &json)
    {
        auto parsed = parseJson(json);
        if (!parsed || !parsed->isObject())
            return std::nullopt;

        AcResponse resp;

        if (parsed->has("error") && !(*parsed)["error"].isNull())
        {
            resp.error = (*parsed)["error"].asString();
        }

        if (parsed->has("result"))
        {
            resp.result = (*parsed)["result"];
        }

        return resp;
    }

    int parseVersionResponse(const std::string &json)
    {
        auto resp = parseResponse(json);
        if (!resp || resp->hasError())
            return -1;
        if (!resp->result.isNumber())
            return -1;
        return static_cast<int>(resp->result.asInt());
    }

    std::vector<std::string> parseStringArrayResponse(const std::string &json)
    {
        std::vector<std::string> result;
        auto resp = parseResponse(json);
        if (!resp || resp->hasError() || !resp->result.isArray())
            return result;

        for (size_t i = 0; i < resp->result.size(); ++i)
        {
            if (resp->result[i].isString())
            {
                result.push_back(resp->result[i].asString());
            }
        }
        return result;
    }

    std::vector<std::string> parseFieldNamesResponse(const std::string &json)
    {
        return parseStringArrayResponse(json);
    }

    int64_t parseAddNoteResponse(const std::string &json, std::string &outError)
    {
        auto resp = parseResponse(json);
        if (!resp)
        {
            outError = "Failed to parse response";
            return -1;
        }
        if (resp->hasError())
        {
            outError = resp->error;
            // Check if it's a duplicate error
            if (outError.contains("duplicate"))
                return 0;
            return -1;
        }
        if (resp->result.isNull())
        {
            outError = "Null result";
            return 0;
        }
        if (!resp->result.isNumber())
        {
            outError = "Unexpected result type";
            return -1;
        }
        return resp->result.asInt();
    }

    std::vector<int64_t> parseFindNotesResponse(const std::string &json)
    {
        std::vector<int64_t> result;
        auto resp = parseResponse(json);
        if (!resp || resp->hasError() || !resp->result.isArray())
            return result;

        result.reserve(resp->result.size());
        for (size_t i = 0; i < resp->result.size(); ++i)
        {
            if (resp->result[i].isNumber())
            {
                result.push_back(resp->result[i].asInt());
            }
        }
        return result;
    }

    namespace
    {

        void parseNoteTags(const JsonValue &note, AnkiNoteInfo &info)
        {
            if (!note.has("tags") || !note["tags"].isArray())
                return;
            const auto &tags = note["tags"];
            for (size_t t = 0; t < tags.size(); ++t)
            {
                if (tags[t].isString())
                    info.tags.push_back(tags[t].asString());
            }
        }

        void parseNoteFields(const JsonValue &note, AnkiNoteInfo &info)
        {
            if (!note.has("fields") || !note["fields"].isObject())
                return;

            std::vector<std::pair<int, std::string>> ordered;
            for (const auto &[fieldName, fieldObj] : note["fields"].objectItems())
            {
                if (!fieldObj.isObject() || !fieldObj.has("value"))
                    continue;
                info.fields[fieldName] = fieldObj["value"].asString();
                int ord = fieldObj.has("order")
                              ? static_cast<int>(fieldObj["order"].asInt())
                              : static_cast<int>(ordered.size());
                ordered.emplace_back(ord, fieldName);
            }

            std::sort(ordered.begin(), ordered.end());
            info.fieldOrder.reserve(ordered.size());
            for (auto &[o, name] : ordered)
                info.fieldOrder.push_back(std::move(name));
        }

        void parseNoteCardIds(const JsonValue &note, AnkiNoteInfo &info)
        {
            if (!note.has("cards") || !note["cards"].isArray())
                return;
            const auto &cards = note["cards"];
            for (size_t c = 0; c < cards.size(); ++c)
            {
                if (cards[c].isNumber())
                    info.cardIds.push_back(cards[c].asInt());
            }
        }

    } // anonymous namespace

    std::vector<AnkiNoteInfo> parseNotesInfoResponse(const std::string &json)
    {
        std::vector<AnkiNoteInfo> result;
        auto resp = parseResponse(json);
        if (!resp || resp->hasError() || !resp->result.isArray())
            return result;

        for (size_t i = 0; i < resp->result.size(); ++i)
        {
            const auto &note = resp->result[i];
            if (!note.isObject())
                continue;

            AnkiNoteInfo info;
            info.noteId = note["noteId"].asInt();
            info.modelName = note["modelName"].asString();
            info.mod = note["mod"].asInt();

            parseNoteTags(note, info);
            parseNoteFields(note, info);
            parseNoteCardIds(note, info);

            result.push_back(std::move(info));
        }

        return result;
    }

    std::unordered_map<int64_t, std::string> parseCardsInfoDeckMap(const std::string &json)
    {
        std::unordered_map<int64_t, std::string> result;
        auto resp = parseResponse(json);
        if (!resp || resp->hasError() || !resp->result.isArray())
            return result;

        for (size_t i = 0; i < resp->result.size(); ++i)
        {
            const auto &card = resp->result[i];
            if (!card.isObject())
                continue;

            int64_t noteId = 0;
            std::string deckName;
            if (card.has("note") && card["note"].isNumber())
                noteId = card["note"].asInt();
            if (card.has("deckName") && card["deckName"].isString())
                deckName = card["deckName"].asString();

            // Keep first card's deck per note (don't overwrite)
            if (noteId != 0 && !deckName.empty())
                result.try_emplace(noteId, std::move(deckName));
        }
        return result;
    }

    // ═══════════════════════════ Auto-Mapping ════════════════════════════════

    namespace
    {

        std::string toLower(const std::string &s)
        {
            std::string r = s;
            std::transform(r.begin(), r.end(), r.begin(),
                           [](unsigned char c)
                           { return static_cast<char>(std::tolower(c)); });
            return r;
        }

        bool matchField(const std::vector<std::string> &ankiFields,
                        const std::vector<std::string> &candidates,
                        std::string &out)
        {
            for (const auto &candidate : candidates)
            {
                std::string lc = toLower(candidate);
                for (const auto &af : ankiFields)
                {
                    if (toLower(af) == lc)
                    {
                        out = af;
                        return true;
                    }
                }
            }
            return false;
        }

    } // anonymous namespace

    FieldMapping autoMapFields(const std::vector<std::string> &ankiFields)
    {
        FieldMapping m;

        matchField(ankiFields, {"Expression", "Front", "Word", "Vocabulary", "Vocab-Expression", "VocabExpression", "Japanese", "Kanji", "Term", "Question", "Prompt"}, m.surface);
        matchField(ankiFields, {"Reading", "Kana", "Pronunciation", "Vocab-Kana", "VocabKana", "Hiragana", "Furigana"}, m.reading);
        matchField(ankiFields, {"Meaning", "Back", "English", "Definition", "Gloss", "Vocab-Meaning", "VocabMeaning", "Translation", "Answer"}, m.meaning);
        matchField(ankiFields, {"SentenceJa", "Sentence", "Example", "Context", "Vocab-Sentence-Ja", "VocabSentenceJa"}, m.exampleJa);
        matchField(ankiFields, {"SentenceEn", "SentenceTranslation", "ExampleTranslation", "Vocab-Sentence-En", "VocabSentenceEn"}, m.exampleEn);

        // If surface still unmatched and there are fields, use the first one (Anki convention)
        if (m.surface == "Expression" && !ankiFields.empty())
        {
            bool found = false;
            for (const auto &af : ankiFields)
            {
                if (af == "Expression")
                {
                    found = true;
                    break;
                }
            }
            if (!found)
                m.surface = ankiFields[0];
        }

        return m;
    }

} // namespace Anki
