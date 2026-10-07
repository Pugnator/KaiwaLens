/**
 * @file ac_context.cc
 * @brief AcContext implementation — lifecycle, config, command dispatch.
 */

#include "ac_context.hh"
#include "ac_http.hh"
#include "ac_importer.hh"
#include "ac_exporter.hh"
#include "ac_session.hh"
#include "settings/manager.hh"
#include <cstdint>
#include <chrono>
#include <cstring>
#include <format>
#include <new>
#include <sstream>

namespace Anki
{
using enum AcErrorCode;
using enum AcStatus;

// ──────── Command structs ────────

struct ImportDueCommand : AcCommand
{
    std::string query;
    int32_t limit = 0;
    ImportDueCommand()
    {
        type = CommandType::ImportDue;
    }
};

struct AddNoteCommand : AcCommand
{
    AcNoteFields note{};
    // Store owned strings
    std::string deck;
    std::string model;
    std::string surface;
    std::string reading;
    std::string meaning;
    std::string exJa;
    std::string exEn;
    std::string tags;
    AddNoteCommand()
    {
        type = CommandType::AddNote;
    }
};

struct AddBatchCommand : AcCommand
{
    std::vector<AcNoteFields> notes;
    // Store owned strings
    std::vector<std::string> decks;
    std::vector<std::string> models;
    std::vector<std::string> surfaces;
    std::vector<std::string> readings;
    std::vector<std::string> meanings;
    std::vector<std::string> exJas;
    std::vector<std::string> exEns;
    std::vector<std::string> tags;
    AddBatchCommand()
    {
        type = CommandType::AddBatch;
    }
};

// ──────── Construction / Destruction ────────

AcContext::AcContext(const std::string &dbPath)
{
    store_ = std::make_unique<AcStore>(dbPath);
    worker_ = std::make_unique<AcWorker>();
    worker_->setCommandHandler([this](AcCommand &cmd, std::atomic<bool> &cancel)
                               { return handleCommand(cmd, cancel); });
}

AcContext::~AcContext()
{
    // Worker destructor will stop the thread
}

// ──────── Configuration ────────

void AcContext::configure(const std::string &host, int32_t port, int32_t timeoutMs)
{
    host_ = host.empty() ? "127.0.0.1" : host;
    port_ = port > 0 ? port : 8765;
    timeoutMs_ = timeoutMs > 0 ? timeoutMs : 5000;
}

void AcContext::setDefaults(std::string_view deck, std::string_view model, std::string_view tagPrefix)
{
    if (!deck.empty())
    {
        defaultDeck_ = deck;
    }
    if (!model.empty())
    {
        defaultModel_ = model;
    }
    if (!tagPrefix.empty())
    {
        tagPrefix_ = tagPrefix;
    }
}

void AcContext::setFieldMapping(std::string_view field, std::string_view ankiFieldName)
{
    if (field == "surface")
    {
        fieldMapping_.surface = ankiFieldName;
    }
    else if (field == "reading")
    {
        fieldMapping_.reading = ankiFieldName;
    }
    else if (field == "meaning")
    {
        fieldMapping_.meaning = ankiFieldName;
    }
    else if (field == "example_ja")
    {
        fieldMapping_.exampleJa = ankiFieldName;
    }
    else if (field == "example_en")
    {
        fieldMapping_.exampleEn = ankiFieldName;
    }
    else if (field == "furigana")
    {
        fieldMapping_.furigana = ankiFieldName;
    }
    else if (field == "level")
    {
        fieldMapping_.level = ankiFieldName;
    }
    else if (field == "part_of_speech")
    {
        fieldMapping_.partOfSpeech = ankiFieldName;
    }
}

void AcContext::setProgressCallback(AcProgressCallback cb, void *userData)
{
    worker_->setProgressCallback(cb, userData);
}

void AcContext::setLogCallback(AcLogCallback cb, void *userData)
{
    worker_->setLogCallback(cb, userData);
}

void AcContext::applySettingsFromManager()
{
    auto s = Settings::SettingsManager::get().getAnkiSettings();
    configure(s.host, s.port, s.timeoutMs);
    setDefaults(s.deck, s.model, s.tagPrefix);
    setFieldMapping("surface", s.fieldMapping.surface);
    setFieldMapping("reading", s.fieldMapping.reading);
    setFieldMapping("meaning", s.fieldMapping.meaning);
    setFieldMapping("example_ja", s.fieldMapping.exampleJa);
    setFieldMapping("example_en", s.fieldMapping.exampleEn);
}

// ──────── URL helper ────────

std::string AcContext::url() const
{
    return std::format("http://{}:{}", host_, port_);
}

// ──────── Connection ────────

AcStatus AcContext::checkConnection()
{
    if (!isLocalhostHost(host_))
    {
        status_.store(AC_STATUS_DISCONNECTED);
        return AC_STATUS_DISCONNECTED;
    }

    std::string req = buildVersionRequest();
    auto res = httpPostJson(url(), req, timeoutMs_);

    if (!res.ok())
    {
        status_.store(AC_STATUS_DISCONNECTED);
        version_.store(0);
        return AC_STATUS_DISCONNECTED;
    }

    int32_t ver = parseVersionResponse(res.body);
    if (ver < 0)
    {
        status_.store(AC_STATUS_DISCONNECTED);
        return AC_STATUS_DISCONNECTED;
    }

    version_.store(ver);

    if (ver < 6)
    {
        status_.store(AC_STATUS_VERSION_MISMATCH);
        return AC_STATUS_VERSION_MISMATCH;
    }

    status_.store(AC_STATUS_CONNECTED);
    return AC_STATUS_CONNECTED;
}

int32_t AcContext::getDeckNames(char ***names) const
{
    std::string req = buildDeckNamesRequest();
    auto res = httpPostJson(url(), req, timeoutMs_);
    if (!res.ok())
    {
        return -1;
    }
    auto vec = parseStringArrayResponse(res.body);
    return stringVecToCharArray(vec, names);
}

int32_t AcContext::getCachedDeckNames(char ***names)
{
    // The same answer as getDeckNames(), from the cards already imported,
    // without asking Anki. Every deck the local DB holds cards for is a deck
    // the player can filter by, whether or not Anki happens to be running —
    // and the filter reads that same DB, so an offline pool is real.
    return stringVecToCharArray(store_->getDistinctDeckNames(), names);
}

int64_t AcContext::secondsSinceLastImport()
{
    const std::string stamp = store_->readSyncMeta("last_import_timestamp");
    if (stamp.empty())
    {
        return -1; // never imported
    }
    try
    {
        const auto then = int64_t{std::stoll(stamp)};
        const auto now = int64_t{std::time(nullptr)};
        return now >= then ? now - then : -1; // a clock that went backwards is not freshness
    }
    catch (const std::exception &)
    {
        return -1; // unreadable stamp: treat as never, and re-import
    }
}

bool AcContext::createDeck(const std::string &deckName) const
{
    std::string req = buildCreateDeckRequest(deckName);
    auto res = httpPostJson(url(), req, timeoutMs_);
    if (!res.ok())
    {
        return false;
    }
    auto parsed = parseResponse(res.body);
    return parsed.has_value() && !parsed->hasError();
}

bool AcContext::ensureNoteType(const NoteTypeSpec &spec) const
{
    auto listed = httpPostJson(url(), buildModelNamesRequest(), timeoutMs_);
    if (!listed.ok())
    {
        return false;
    }
    for (const auto &name : parseStringArrayResponse(listed.body))
    {
        if (name == spec.name)
        {
            return true;
        }
    }
    auto res = httpPostJson(url(), buildCreateModelRequest(spec), timeoutMs_);
    if (!res.ok())
    {
        return false;
    }
    auto parsed = parseResponse(res.body);
    return parsed.has_value() && !parsed->hasError();
}

int32_t AcContext::getModelNames(char ***names) const
{
    std::string req = buildModelNamesRequest();
    auto res = httpPostJson(url(), req, timeoutMs_);
    if (!res.ok())
    {
        return -1;
    }
    auto vec = parseStringArrayResponse(res.body);
    return stringVecToCharArray(vec, names);
}

int32_t AcContext::getModelFields(const std::string &model, char ***fields) const
{
    std::string req = buildModelFieldNamesRequest(model);
    auto res = httpPostJson(url(), req, timeoutMs_);
    if (!res.ok())
    {
        return -1;
    }
    auto vec = parseFieldNamesResponse(res.body);
    return stringVecToCharArray(vec, fields);
}

int32_t AcContext::stringVecToCharArray(const std::vector<std::string> &vec, char ***out) const
{
    if (vec.empty())
    {
        *out = nullptr;
        return 0;
    }

    *out = new (std::nothrow) char *[vec.size()];
    if (!*out)
    {
        return -1;
    }

    for (size_t i = 0; i < vec.size(); ++i)
    {
        (*out)[i] = new (std::nothrow) char[vec[i].size() + 1];
        if ((*out)[i])
        {
            std::memcpy((*out)[i], vec[i].c_str(), vec[i].size() + 1);
        }
    }

    return static_cast<int32_t>(vec.size());
}

// ──────── Import (Async) ────────

AcErrorCode AcContext::importDue(std::string_view query, int32_t limit)
{
    auto cmd = std::make_unique<ImportDueCommand>();
    cmd->query = query;
    cmd->limit = limit;

    if (!worker_->enqueue(std::move(cmd)))
    {
        return AC_ERR_BUSY;
    }
    return AC_OK;
}

// ──────── Add Note (Async) ────────

AcErrorCode AcContext::addNote(const AcNoteFields &note)
{
    if (!note.surface || note.surface[0] == '\0')
    {
        return AC_ERR_INVALID_ARG;
    }

    auto cmd = std::make_unique<AddNoteCommand>();
    // Copy strings to owned storage
    cmd->surface = note.surface;
    cmd->reading = note.reading ? note.reading : "";
    cmd->meaning = note.meaning ? note.meaning : "";
    cmd->exJa = note.example_ja ? note.example_ja : "";
    cmd->exEn = note.example_en ? note.example_en : "";
    cmd->tags = note.tags ? note.tags : "";
    cmd->deck = note.deck ? note.deck : "";
    cmd->model = note.model ? note.model : "";

    cmd->note.surface = cmd->surface.c_str();
    cmd->note.reading = cmd->reading.c_str();
    cmd->note.meaning = cmd->meaning.c_str();
    cmd->note.example_ja = cmd->exJa.c_str();
    cmd->note.example_en = cmd->exEn.c_str();
    cmd->note.tags = cmd->tags.c_str();
    cmd->note.deck = cmd->deck.c_str();
    cmd->note.model = cmd->model.c_str();

    if (!worker_->enqueue(std::move(cmd)))
    {
        return AC_ERR_BUSY;
    }
    return AC_OK;
}

AcErrorCode AcContext::addNotesBatch(const AcNoteFields *notes, int32_t count)
{
    if (!notes || count <= 0)
    {
        return AC_ERR_INVALID_ARG;
    }

    auto cmd = std::make_unique<AddBatchCommand>();
    cmd->notes.resize(static_cast<size_t>(count));
    cmd->decks.resize(static_cast<size_t>(count));
    cmd->models.resize(static_cast<size_t>(count));
    cmd->surfaces.resize(static_cast<size_t>(count));
    cmd->readings.resize(static_cast<size_t>(count));
    cmd->meanings.resize(static_cast<size_t>(count));
    cmd->exJas.resize(static_cast<size_t>(count));
    cmd->exEns.resize(static_cast<size_t>(count));
    cmd->tags.resize(static_cast<size_t>(count));

    for (int32_t i = 0; i < count; ++i)
    {
        auto idx = static_cast<size_t>(i);
        cmd->surfaces[idx] = notes[i].surface ? notes[i].surface : "";
        cmd->readings[idx] = notes[i].reading ? notes[i].reading : "";
        cmd->meanings[idx] = notes[i].meaning ? notes[i].meaning : "";
        cmd->exJas[idx] = notes[i].example_ja ? notes[i].example_ja : "";
        cmd->exEns[idx] = notes[i].example_en ? notes[i].example_en : "";
        cmd->tags[idx] = notes[i].tags ? notes[i].tags : "";
        cmd->decks[idx] = notes[i].deck ? notes[i].deck : "";
        cmd->models[idx] = notes[i].model ? notes[i].model : "";

        cmd->notes[idx].surface = cmd->surfaces[idx].c_str();
        cmd->notes[idx].reading = cmd->readings[idx].c_str();
        cmd->notes[idx].meaning = cmd->meanings[idx].c_str();
        cmd->notes[idx].example_ja = cmd->exJas[idx].c_str();
        cmd->notes[idx].example_en = cmd->exEns[idx].c_str();
        cmd->notes[idx].tags = cmd->tags[idx].c_str();
        cmd->notes[idx].deck = cmd->decks[idx].c_str();
        cmd->notes[idx].model = cmd->models[idx].c_str();
    }

    if (!worker_->enqueue(std::move(cmd)))
    {
        return AC_ERR_BUSY;
    }
    return AC_OK;
}

// ──────── Control ────────

bool AcContext::isBusy() const
{
    return worker_->isBusy();
}
void AcContext::cancel()
{
    worker_->requestCancel();
}
AcResult AcContext::getLastResult() const
{
    return worker_->getLastResult();
}
std::string AcContext::getLastError() const
{
    return worker_->getLastError();
}

// ──────── Query ────────

AcStudyItem *AcContext::getSessionItems(const AcSessionConfig &config, int32_t *outCount)
{
    return Anki::getSessionItems(*store_, config, outCount);
}

int32_t AcContext::getItemCount(const std::string &deckFilter)
{
    return store_->getStudyItemCount(deckFilter);
}

bool AcContext::hasNoteFor(const std::string &surface)
{
    return store_->hasNoteFor(surface);
}

AcStudyItem *AcContext::getItem(int64_t localId)
{
    auto item = store_->getStudyItemById(localId);
    if (!item)
    {
        return nullptr;
    }

    auto *result = new (std::nothrow) AcStudyItem{};
    if (!result)
    {
        return nullptr;
    }

    auto safeStrdup = [](const std::string &s) -> char *
    {
        if (s.empty())
        {
            return nullptr;
        }
        auto *p = new (std::nothrow) char[s.size() + 1];
        if (p)
        {
            std::memcpy(p, s.c_str(), s.size() + 1);
        }
        return p;
    };

    result->surface = safeStrdup(item->surface);
    result->reading = safeStrdup(item->reading);
    result->meaning = safeStrdup(item->meaning);
    result->example_ja = safeStrdup(item->exampleJa);
    result->example_en = safeStrdup(item->exampleEn);
    result->parts_of_speech = safeStrdup(item->partsOfSpeech);
    result->tags = safeStrdup(item->tags);
    result->jlpt_level = safeStrdup(item->jlptLevel);
    result->deck = safeStrdup(item->deckName);
    result->model = safeStrdup(item->modelName);
    result->anki_note_id = item->ankiNoteId;
    result->local_id = item->id;

    return result;
}

// ──────── Command Dispatch ────────

AcResult AcContext::handleCommand(AcCommand &cmd, std::atomic<bool> &cancelFlag)
{
    switch (cmd.type)
    {
    case CommandType::ImportDue:
    {
        const auto &importCmd = static_cast<const ImportDueCommand &>(cmd);
        AcImporter importer(*this);
        return importer.importDue(importCmd.query, importCmd.limit, cancelFlag);
    }
    case CommandType::AddNote:
    {
        const auto &addCmd = static_cast<const AddNoteCommand &>(cmd);
        AcExporter exporter(*this);
        return exporter.addNote(addCmd.note, cancelFlag);
    }
    case CommandType::AddBatch:
    {
        auto &batchCmd = static_cast<AddBatchCommand &>(cmd);
        AcExporter exporter(*this);
        return exporter.addBatch(batchCmd.notes.data(), static_cast<int32_t>(batchCmd.notes.size()), cancelFlag);
    }
    default:
    {
        AcResult r{};
        r.error_code = AC_ERR_UNKNOWN;
        return r;
    }
    }
}

} // namespace Anki
