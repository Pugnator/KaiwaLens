#include <chrono>
#include <filesystem>

#include "xmlhelper.hpp"
#include "dict_mgmt.hpp"
#include "nihongo/nihongo.hpp"
#include "settings/manager.hpp"

#include "tatoeba_dict_compiler.hpp"
#include "tatoeba_audio_compiler.hpp"
#include "wordnet_syn_dict_compiler.hpp"
#include "jm_dict_compiler_v2.hpp"
#include "kanji_dict_compiler.hpp"
#include "jlpt_dict_compiler.hpp"
#include "kanji_vg_dict_compiler_v2.hpp"
#include "uni_dict_compiler.hpp"
#include "nihongo/tokenizer_factory.hpp"

#include "logger/log.hpp"
#include "metrics/profiler.hpp"
#include "../sqlite3/sqlite3.h"

#include "libxml/xmlmemory.h"
#include <SQLiteCpp/SQLiteCpp.h>
#include "utils.hpp"
#include <array>
#include <atomic>
#include <vector>
#include <functional>
#include <unordered_map>
#include <algorithm>
#include <cctype>
#include <sstream>
#include <iostream>

namespace DictManagement
{
namespace
{
struct DictionaryFactoryEntry
{
    std::string displayName;
    std::vector<std::string> aliases;
    std::function<std::unique_ptr<BaseDictCompiler>()> factory;
};

std::string normalizeDictionaryName(const std::string &name)
{
    std::string normalized;
    normalized.reserve(name.size());
    for (unsigned char ch : name)
    {
        if (std::isalnum(ch))
        {
            normalized.push_back(static_cast<char>(std::tolower(ch)));
        }
    }
    return normalized;
}

const std::vector<DictionaryFactoryEntry> dictionaryRegistry = {
    {"JMDICT", {}, []() { return JmdictCompilerV2::Create(); }},
    {"KANJIDICT", {}, []() { return KanjiDictCompiler::KanjiDictCompilerPtr(); }},
    {"KANJI_VG", {}, []() { return KanjiVgDictCompilerV2::Create(); }},
    {"TATOEBA", {}, []() { return TatoebaDictCompiler::TatoebaCompilerPtr(); }},
    {"TATOEBA_AUDIO", {}, []() { return TatoebaAudioCompiler::TatoebaAudioCompilerPtr(); }},
    {"WORDNET_SYN", {"WORDNETSYNONYMS"}, []() { return WordNetSynonymsCompiler::WordNetSynonymsCompilerPtr(); }},
    {"JLPT", {}, []() { return JlptDictCompiler::JlptCompilerPtr(); }},
    {"UNIDIC", {}, []() { return UniDictCompiler::UniDictCompilerPtr(); }}};

const DictionaryFactoryEntry *resolveDictionaryEntry(const std::string &dictName)
{
    auto normalizedInput = normalizeDictionaryName(dictName);
    if (normalizedInput.empty())
    {
        return nullptr;
    }

    for (const auto &entry : dictionaryRegistry)
    {
        if (normalizeDictionaryName(entry.displayName) == normalizedInput)
        {
            return &entry;
        }
        for (const auto &alias : entry.aliases)
        {
            if (normalizeDictionaryName(alias) == normalizedInput)
            {
                return &entry;
            }
        }
    }

    return nullptr;
}

std::atomic<bool> cancelRequested{false};  // NOSONAR — std::atomic requires mutability
std::atomic<bool> cancelledLastRun{false}; // NOSONAR — std::atomic requires mutability

bool shouldCancel(const ProgressCallback &progressCallback, int progressValue = 100,
                  const char *message = "Update cancelled.")
{
    if (!cancelRequested.load(std::memory_order_relaxed))
    {
        return false;
    }

    cancelledLastRun.store(true, std::memory_order_relaxed);
    if (progressCallback != nullptr)
    {
        progressCallback(progressValue, message);
    }
    cancelRequested.store(false, std::memory_order_relaxed);
    return true;
}

std::string formatDictionaryList(const std::vector<std::string> &names)
{
    std::ostringstream oss;
    for (size_t i = 0; i < names.size(); ++i)
    {
        if (i > 0)
        {
            oss << ", ";
        }
        oss << names[i];
    }
    return oss.str();
}

struct DictUpdateStep
{
    int progressValue;
    const char *progressMessage;
    std::function<bool()> updateFunc;
    const char *successMsg;
    const char *failureMsg;
};

template <typename CancelCheck>
bool executeUpdateStep(const DictUpdateStep &step, const ProgressCallback &progressCallback,
                       const CancelCheck &checkCancel)
{
    if (progressCallback != nullptr)
    {
        progressCallback(step.progressValue, step.progressMessage);
    }

    if (checkCancel(step.progressValue))
    {
        return false;
    }

    if (!step.updateFunc())
    {
        LOG_DEBUG("{}\n", step.failureMsg);
        return false;
    }

    LOG_DEBUG("{}\n", step.successMsg);
    return true;
}
} // namespace

bool updateOneDictionary(const std::string &dictName, bool force)
{
    RECORD_CALL();
    const auto *entry = resolveDictionaryEntry(dictName);
    if (entry == nullptr)
    {
        LOG_DEBUG("Unknown dictionary name: {}\n", dictName);
        if (auto available = getAvailableDictionaryNames(); !available.empty())
        {
            LOG_DEBUG("Available dictionaries: {}\n", formatDictionaryList(available));
        }
        return false;
    }

    auto compiler = entry->factory();
    if (!compiler)
    {
        LOG_DEBUG("Failed to construct compiler for {}\n", entry->displayName);
        return false;
    }

    // Check if dictionary is disabled before handing off to updateDictionary,
    // which silently skips disabled dicts (correct for bulk update, wrong for
    // an explicit single-dict request from the user).
    if (!force)
    {
        auto dictSettings = Settings::SettingsManager::get().getDictionarySettings(entry->displayName);
        if (!dictSettings.enabled)
        {
            std::cerr << "Dictionary '" << entry->displayName << "' is disabled in settings.\n"
                      << "  Re-run with --force to enable and download.\n";
            return false;
        }
    }

    return updateDictionary(compiler.get(), force);
}

bool meCabDictionaryFetchable()
{
    RECORD_CALL();
    // A fresh install has no UniDic yet, and its first update retains the
    // MeCab files by itself — there is nothing to offer and saying otherwise
    // would race the first-run download.
    if (isUniDicEmpty())
    {
        return false;
    }
    return Tokenizer::mecabDictionaryDir().empty();
}

bool fetchMeCabDictionary()
{
    RECORD_CALL();
    auto compiler = UniDictCompiler::UniDictCompilerPtr();
    if (!compiler)
    {
        LOG_DEBUG("Failed to construct the UniDic compiler for the MeCab fetch\n");
        return false;
    }
    return compiler->retainMeCabDictionaryOnly() == UpdateResult::Success;
}

bool accentDataMissing()
{
    RECORD_CALL();
    // A fresh install has no UniDic yet; its first import fills the accent
    // columns itself, and offering a re-download would race it — the same
    // guard meCabDictionaryFetchable uses.
    if (isUniDicEmpty())
    {
        return false;
    }
    try
    {
        auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
        SQLite::Statement cols(*db, "SELECT COUNT(*) FROM pragma_table_info('UniDic') WHERE name='accent_type';");
        cols.executeStep();
        if (cols.getColumn(0).getInt() == 0)
        {
            return true; // pre-#341 schema: the columns do not exist at all
        }
        // The columns can exist yet hold nothing (an import interrupted
        // between schema and data): as far as pitch accent is concerned,
        // that is still missing.
        SQLite::Statement any(
            *db, "SELECT EXISTS(SELECT 1 FROM UniDic WHERE accent_type IS NOT NULL AND accent_type != '');");
        any.executeStep();
        return any.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("Failed to check the accent columns: {}\n", e.what());
    }
    return false;
}

std::vector<std::string> getAvailableDictionaryNames()
{
    std::vector<std::string> names;
    const auto &registry = dictionaryRegistry;
    names.reserve(registry.size());
    for (const auto &entry : registry)
    {
        names.push_back(entry.displayName);
    }
    std::sort(names.begin(), names.end());
    return names;
}
struct DictUpdateResult
{
    bool success;
    std::string dictionaryName;
};

bool backupDatabase()
{
    RECORD_CALL();
    if (!std::filesystem::exists(Settings::getMainDatabasePath()))
    {
        return true;
    }
    auto source = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(),
                                                     SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
    auto backup = std::make_unique<SQLite::Database>(DictManagement::MAIN_DATABASE_BACKUP_FILENAME,
                                                     SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);

    auto backupHandle = sqlite3_backup_init(backup->getHandle(), "main", source->getHandle(), "main");
    if (backupHandle == nullptr)
    {
        return false;
    }

    // copy all data at once
    int err = sqlite3_backup_step(backupHandle, -1);
    if (err != SQLITE_DONE)
    {
        sqlite3_backup_finish(backupHandle);
        return false;
    }

    // clean up and return
    err = sqlite3_backup_finish(backupHandle);
    return err == SQLITE_DONE ? true : false;
}

bool recoverDatabase()
{
    RECORD_CALL();
    auto source = std::make_unique<SQLite::Database>(DictManagement::MAIN_DATABASE_BACKUP_FILENAME,
                                                     SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
    auto destination = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(),
                                                          SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
    destination->exec(Nihongo::SQL_DROP_ALL);

    auto backupHandle = sqlite3_backup_init(destination->getHandle(), "main", source->getHandle(), "main");
    if (backupHandle == nullptr)
    {
        return false;
    }

    // copy all data at once
    int err = sqlite3_backup_step(backupHandle, -1);
    if (err != SQLITE_DONE)
    {
        sqlite3_backup_finish(backupHandle);

        return false;
    }

    // clean up and return
    err = sqlite3_backup_finish(backupHandle);
    return err == SQLITE_DONE ? true : false;
}

/**
 * @brief Is this dictionary's data actually in the corpus right now?
 *
 * `last_update` records when we last imported, not whether the corpus still
 * holds the result. The two disagree whenever the corpus is newer than the
 * config: delete corpus.db3, or point a fresh corpus at an existing
 * config.yml, and every dictionary reports "up to date" while its tables do
 * not exist. That is how a rebuilt corpus came back with no KanjiVG — and
 * therefore no stroke diagrams, no Kanji Duel and no Kanji Forge — with the
 * update reporting success. Same family as #342.
 *
 * Unknown names answer true: the date check is the authority unless we have
 * a specific reason to override it.
 */
bool dictionaryDataPresent(const std::string &dictName)
{
    const auto normalized = normalizeDictionaryName(dictName);
    const auto is = [&normalized](const char *name) { return normalized == normalizeDictionaryName(name); };

    if (is("JMDICT"))
    {
        return !isJmDictEmpty();
    }
    if (is("KANJIDICT"))
    {
        return !isKanjiEmpty();
    }
    if (is("KANJI_VG"))
    {
        return !isKanjiVGEmpty();
    }
    if (is("TATOEBA"))
    {
        return !isTatoebaDictEmpty();
    }
    if (is("TATOEBA_AUDIO"))
    {
        return !isTatoebaAudioEmpty();
    }
    if (is("JLPT"))
    {
        return !isJLPTdictEmpty();
    }
    if (is("UNIDIC"))
    {
        return !isUniDicEmpty();
    }
    if (is("WORDNET_SYN"))
    {
        return !isWordNetSynonymsEmpty();
    }
    return true;
}

UpdateResult updateDictionaryDetailed(BaseDictCompiler *compiler, bool forceUpdate)
{
    RECORD_CALL();

    auto result = compiler->compile(forceUpdate);
    if (result == UpdateResult::NoUpdateRequired && !forceUpdate && !dictionaryDataPresent(compiler->getSelfName()))
    {
        // Current by date, absent from the corpus. Import it rather than
        // reporting success over a hole the user will meet later as a game
        // that cannot start or a card with no strokes.
        LOG_INFO("Dictionary {} is up to date but missing from the corpus — importing anyway\n",
                 compiler->getSelfName());
        result = compiler->compile(/*forceUpdate=*/true);
    }
    if (result == UpdateResult::NoUpdateRequired)
    {
        LOG_DEBUG("Dictionary {} is up to date, skipped\n", compiler->getSelfName());
        return result;
    }

    if (result == UpdateResult::Disabled)
    {
        LOG_DEBUG("Dictionary {} is disabled, skipped\n", compiler->getSelfName());
        return result;
    }

    if (result == UpdateResult::Success)
    {
        LOG_DEBUG("Dictionary compiled successfully\n");
        auto corpus = Nihongo::CorpusBaseFactory::create();
        LOG_DEBUG("Merging to the main database\n");
        if (!corpus->mergeDatabase(compiler->getSelfFileNameRef()))
        {
            // Compiled but never merged: the data did not reach the corpus, so
            // this is a failure however well the compile itself went (#318).
            LOG_DEBUG("Dictionary {} compiled but could not be merged\n", compiler->getSelfName());
            return UpdateResult::SQLerror;
        }

        LOG_DEBUG("Dictionary {} updated successfully\n", compiler->getSelfName());
        auto dict = Settings::SettingsManager::get().getDictionarySettings(compiler->getSelfName());
        dict.last_update = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        Settings::SettingsManager::get().setDictionarySettings(compiler->getSelfName(), dict);
        return UpdateResult::Success;
    }

    return result;
}

bool updateDictionary(BaseDictCompiler *compiler, bool forceUpdate)
{
    // "Nothing failed" — a disabled or already-current dictionary counts as
    // success here, which is why this bool cannot answer "is the corpus
    // complete". Callers that need that must use the detailed form (#318).
    const UpdateResult result = updateDictionaryDetailed(compiler, forceUpdate);
    return result == UpdateResult::Success || result == UpdateResult::NoUpdateRequired ||
           result == UpdateResult::Disabled;
}

bool updateKanji(bool force)
{
    RECORD_CALL();
    auto compiler = KanjiDictCompiler::KanjiDictCompilerPtr();
    auto result = updateDictionary(compiler.get(), force);
    return result;
}

bool updateKanjiVG(bool force)
{
    RECORD_CALL();
    auto compiler = KanjiVgDictCompilerV2::Create();
    auto result = updateDictionary(compiler.get(), force);
    return result;
}

bool updateJmDict(bool force)
{
    RECORD_CALL();
    auto compiler = JmdictCompilerV2::Create();
    return updateDictionary(compiler.get(), force);
}

bool updateTatoebaDict(bool force)
{
    RECORD_CALL();
    auto compiler = TatoebaDictCompiler::TatoebaCompilerPtr();
    return updateDictionary(compiler.get(), force);
}

bool updateTatoebaAudio(bool force)
{
    RECORD_CALL();
    auto compiler = TatoebaAudioCompiler::TatoebaAudioCompilerPtr();
    return updateDictionary(compiler.get(), force);
}

bool updateWordNetSynonyms(bool force)
{
    RECORD_CALL();
    auto compiler = WordNetSynonymsCompiler::WordNetSynonymsCompilerPtr();
    return updateDictionary(compiler.get(), force);
}

bool updateJLPTdict()
{
    RECORD_CALL();
    auto compiler = JlptDictCompiler::JlptCompilerPtr();
    auto result = updateDictionary(compiler.get());
    return result;
}

bool updateUniDic(bool force)
{
    RECORD_CALL();
    auto compiler = UniDictCompiler::UniDictCompilerPtr();
    auto result = updateDictionary(compiler.get(), force);
    return result;
}

bool removeDictionaries()
{
    RECORD_CALL();
    bool result = true;
    try
    {
        auto base = Nihongo::CorpusBaseFactory::create();
        base->dropAll();
        base->vacuum();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("Failed to drop all tables with {0}\n", e.what());
        result = false;
    }
    return result;
}

// ── "is this dictionary populated?" ─────────────────────────────────────────
//
// These answer a yes/no question, so they must not count rows. They used to:
// isJmDictEmpty summed COUNT(*) over six JMdict tables — three million rows,
// ~30 ms against a 900 MB corpus — to learn whether the first one was
// non-empty. EXISTS stops at the first row and the same query drops to below
// timer resolution. The callers all test "== 0", and a sum of EXISTS flags is
// zero exactly when a sum of counts would be, so the answers are unchanged.
//
// Cost still matters even at O(1): each call opens its own read-only
// connection, so callers on a per-frame path must cache the answer rather
// than lean on these being cheap now (first_run_window.cc, and #337).
namespace
{
/**
 * @brief Is there a corpus file at all?
 *
 * The is-it-empty probes below open the corpus and let SQLite complain
 * when it is not there. The setup screen polls them every two seconds, so
 * a first run with no corpus wrote four "unable to open database file"
 * lines per poll - 5,372 of them in one session's log, drowning
 * everything a support question would actually need (#374).
 *
 * A missing corpus on first run is the expected state, not an error. No
 * file means empty; say so without opening anything.
 */
bool corpusFilePresent()
{
    std::error_code ec;
    return std::filesystem::exists(Settings::getMainDatabasePath(), ec);
}
} // namespace

bool isKanjiEmpty()
{
    RECORD_CALL();
    bool result = true;
    try
    {
        auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
        SQLite::Statement query(*db, "SELECT"
                                     "(SELECT EXISTS(SELECT 1 FROM KanjiDict)) + "
                                     "(SELECT EXISTS(SELECT 1 FROM KanjiDictMeaning)) +"
                                     "(SELECT EXISTS(SELECT 1 FROM KanjiDictNanori)) +"
                                     "(SELECT EXISTS(SELECT 1 FROM KanjiDictOn)) +"
                                     "(SELECT EXISTS(SELECT 1 FROM KanjiDictKun))");
        query.executeStep();
        result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("Failed to check if KanjiDict is empty with {}\n", e.what());
    }
    return result;
}

bool isKanjiVGEmpty()
{
    RECORD_CALL();
    if (!corpusFilePresent())
    {
        return true;
    }
    bool result = true;
    try
    {
        auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
        SQLite::Statement query(*db, "SELECT"
                                     "(SELECT EXISTS(SELECT 1 FROM KanjiVG)) +"
                                     "(SELECT EXISTS(SELECT 1 FROM KanjiVG_group)) +"
                                     "(SELECT EXISTS(SELECT 1 FROM KanjiVG_stroke))");
        query.executeStep();
        result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("Failed to check if KanjiVG is empty with {0}\n", e.what());
    }
    return result;
}

bool isJmDictEmpty()
{
    RECORD_CALL();
    if (!corpusFilePresent())
    {
        return true;
    }
    bool result = true;
    try
    {
        auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
        SQLite::Statement query(*db, "SELECT"
                                     "(SELECT EXISTS(SELECT 1 FROM KanjiElement)) + "
                                     "(SELECT EXISTS(SELECT 1 FROM ReadElement)) +"
                                     "(SELECT EXISTS(SELECT 1 FROM SenseElement)) +"
                                     "(SELECT EXISTS(SELECT 1 FROM POS)) +"
                                     "(SELECT EXISTS(SELECT 1 FROM GLOSS)) +"
                                     "(SELECT EXISTS(SELECT 1 FROM MISC))");
        query.executeStep();
        result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("Failed to check if JM dict is empty with {0}\n", e.what());
    }
    return result;
}

bool isTatoebaDictEmpty()
{
    RECORD_CALL();
    if (!corpusFilePresent())
    {
        return true;
    }
    bool result = true;
    try
    {
        auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
        SQLite::Statement query(*db, "SELECT"
                                     "(SELECT EXISTS(SELECT 1 FROM TatoebaJPNExamples)) + "
                                     "(SELECT EXISTS(SELECT 1 FROM TatoebaIndices))");
        query.executeStep();
        result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("Failed to check if Tatoeba dict is empty with {0}\n", e.what());
    }
    return result;
}

bool isTatoebaAudioEmpty()
{
    RECORD_CALL();
    if (!corpusFilePresent())
    {
        return true;
    }
    bool result = true;
    LOG_DEBUG("Checking if Tatoeba audio is empty\n");
    try
    {
        auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
        SQLite::Statement query(*db, "SELECT EXISTS(SELECT 1 FROM TatoebaAudio)");
        query.executeStep();
        result = query.getColumn(0).getInt() == 0;
        LOG_DEBUG("TatoebaAudio present: {}\n", !result);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("Failed to check if Tatoeba audio is empty with {0}\n", e.what());
    }
    return result;
}

bool isJLPTdictEmpty()
{
    RECORD_CALL();
    if (!corpusFilePresent())
    {
        return true;
    }
    bool result = true;
    try
    {
        auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
        SQLite::Statement query(*db, "SELECT EXISTS(SELECT 1 FROM JLPT)");
        query.executeStep();
        result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("Failed to check if JLPT dict is empty with {0}\n", e.what());
    }
    return result;
}

bool isUniDicEmpty()
{
    RECORD_CALL();
    if (!corpusFilePresent())
    {
        return true;
    }
    bool result = true;
    try
    {
        auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
        SQLite::Statement query(*db, "SELECT EXISTS(SELECT 1 FROM UniDic)");
        query.executeStep();
        result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
        // An absent table IS the answer: the dictionary was never
        // installed, so it is empty. Reporting that as a failure put
        // seven identical error lines in the log for a normal state
        // (field report, 2026-09-06).
        LOG_DEBUG("UniDic is not present in the corpus ({})\n", e.what());
    }
    return result;
}

bool isWordNetSynonymsEmpty()
{
    RECORD_CALL();
    bool result = true;
    try
    {
        auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
        SQLite::Statement query(*db, "SELECT EXISTS(SELECT 1 FROM WordNetSynonyms)");
        query.executeStep();
        result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("Failed to check if WordNet synonyms is empty with {}\n", e.what());
    }
    return result;
}

bool reindexDatabases()
{
    RECORD_CALL();
    LOG_DEBUG("Starting dictionary reindex\n");
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    // custom memory allocation functions. For better error handling.
    try
    {
        auto base_ = Nihongo::CorpusBaseFactory::create();
        base_->dropIndex();
        SQLite::Statement queryList(*base_->getDatabase(), "SELECT name FROM sqlite_master WHERE type='table'");

        while (queryList.executeStep())
        {
            std::string tableName = queryList.getColumn(0).getText();
            if (tableName == "sqlite_sequence")
            {
                continue;
            }

            std::vector<std::string> indexQueries;
            switch (SQLBuilder::StringToTableName(tableName))
            {
                using enum TableName;
            case GLOSS:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_gloss_lang_gloss ON GLOSS(g_lang, gloss);",
                                "CREATE INDEX IF NOT EXISTS idx_gloss_entry ON GLOSS(entry_id);"};
                break;
            case ReadElement:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_readelement_entryid ON ReadElement(entry_id);",
                                "CREATE INDEX IF NOT EXISTS idx_readelement_reb ON ReadElement(reb);"};
                break;
            case KanjiElement:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_kanjielement_entryid ON KanjiElement(entry_id);",
                                "CREATE INDEX IF NOT EXISTS idx_kanjielement_keb ON KanjiElement(keb);"};
                break;
            case SenseElement:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_sense_entry ON SenseElement(entry_id);",
                                "CREATE INDEX IF NOT EXISTS idx_sense_field ON SenseElement(field);",
                                "CREATE INDEX IF NOT EXISTS idx_sense_dial ON SenseElement(dial);"};
                break;
            case POS:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_pos_entry ON POS(entry_id);",
                                "CREATE INDEX IF NOT EXISTS idx_pos_pos ON POS(pos);"};
                break;
            case MISC:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_misc_entry ON MISC(entry_id);"};
                break;
            case KanjiDict:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_kanjidict_literal ON KanjiDict(literal);",
                                "CREATE INDEX IF NOT EXISTS idx_kanjidict_cp_value ON KanjiDict(cp_value);",
                                "CREATE INDEX IF NOT EXISTS idx_kanjidict_jlpt ON KanjiDict(jlpt);",
                                "CREATE INDEX IF NOT EXISTS idx_kanjidict_strokes ON KanjiDict(stroke_count);",
                                "CREATE INDEX IF NOT EXISTS idx_kanjidict_grade ON KanjiDict(grade);",
                                "CREATE INDEX IF NOT EXISTS idx_kanjidict_freq ON KanjiDict(freq);"};
                break;
            case KanjiDictMeaning:
                indexQueries = {
                    "CREATE INDEX IF NOT EXISTS idx_kanjidictmeaning_kanjiId ON KanjiDictMeaning(kanjiID);"};
                break;
            case KanjiDictNanori:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_kanjidictnanori_kanjiId ON KanjiDictNanori(kanjiID);"};
                break;
            case KanjiDictOn:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_kanjidicton_kanjiId ON KanjiDictOn(kanjiID);"};
                break;
            case KanjiDictKun:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_kanjidictkun_kanjiId ON KanjiDictKun(kanjiID);"};
                break;
            case KanjiVG:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_kanjivg_id ON KanjiVG(ID);"};
                break;
            case KanjiVG_group:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_kanjivg_group_groupId ON KanjiVG_group(groupID);"};
                break;
            case KanjiVG_stroke:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_kanjivg_stroke_strokeId ON KanjiVG_stroke(strokeID);"};
                break;
            case TatoebaIndices:
                indexQueries = {
                    "CREATE INDEX IF NOT EXISTS idx_tatoeba_indices_plain ON TatoebaIndices(plain_form);",
                    "CREATE INDEX IF NOT EXISTS idx_tatoeba_indices_reading ON TatoebaIndices(reading);",
                    "CREATE INDEX IF NOT EXISTS idx_tatoeba_indices_as_written ON TatoebaIndices(as_written);"};
                // sense and good_example are not indexed: no query filters on
                // them (see kRetiredIndexes in corpus_base.cc).
                break;
            case TatoebaJPNExamples:
                // Queried by ID for every example sentence displayed (#336).
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_tatoeba_jpnexamples_id ON TatoebaJPNExamples(ID);"};
                break;
            case TatoebaENGExamples:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_tatoeba_engexamples_id ON TatoebaENGExamples(ID);"};
                break;
            case TatoebaJPNENGLinks:
                indexQueries = {
                    "CREATE INDEX IF NOT EXISTS idx_tatoeba_jpnenglinks_jpnid ON TatoebaJPNENGLinks(JPNID);",
                    "CREATE INDEX IF NOT EXISTS idx_tatoeba_jpnenglinks_engid ON TatoebaJPNENGLinks(ENGID);"};
                break;
            case TatoebaJPNRUSLinks:
                indexQueries = {
                    "CREATE INDEX IF NOT EXISTS idx_tatoeba_jpnruslinks_jpnid ON TatoebaJPNRUSLinks(JPNID);",
                    "CREATE INDEX IF NOT EXISTS idx_tatoeba_jpnruslinks_rusid ON TatoebaJPNRUSLinks(RUSID);"};
                break;
            case TatoebaTranscriptions:
                indexQueries = {
                    "CREATE INDEX IF NOT EXISTS idx_tatoeba_transcriptions_id ON TatoebaTranscriptions(TatoebaID);"};
                break;
            case TatoebaAudio:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_tatoeba_audio_audioid ON TatoebaAudio(AudioID);"};
                break;
            case JLPT:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_jlpt_level ON JLPT(level);",
                                "CREATE INDEX IF NOT EXISTS idx_jlpt_word ON JLPT(word);"};
                break;
            case WordNetSynonyms:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_wordnet_wordlemma ON WordNetSynonyms(wordLemma);",
                                "CREATE INDEX IF NOT EXISTS idx_wordnet_synonymlemma ON WordNetSynonyms(synonymLemma);",
                                "CREATE INDEX IF NOT EXISTS idx_wordnet_wordid ON WordNetSynonyms(wordID);",
                                "CREATE INDEX IF NOT EXISTS idx_wordnet_synonymid ON WordNetSynonyms(synonymID);"};
                break;
            case UniDic:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_unidic_surface ON UniDic(surface);",
                                "CREATE INDEX IF NOT EXISTS idx_unidic_lemma ON UniDic(lemma);",
                                "CREATE INDEX IF NOT EXISTS idx_unidic_surface_form ON UniDic(surface_form);"};
                break;
            default:
                break;
            }

            for (const auto &indexQuery : indexQueries)
            {
                SQLite::Statement indexSt(*base_->getDatabase(), indexQuery);
                indexSt.exec();
            }
        }
        base_->getDatabase()->exec(Nihongo::SQL_VACUUM);
        base_->getDatabase()->exec(Nihongo::SQL_CHECKPOINT);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("Database reindex failed with: {} {}:{}\n", e.what(), __FUNCTION__, __LINE__);
        return false;
    }
    std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
    LOG_DEBUG("In total the reindex took {0}s\n",
              std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
    return true;
}

UpdateSummary updateDatabasesDetailed(const ProgressCallback &progressCallback)
{
    RECORD_CALL();
    LOG_DEBUG("Starting dictionary update\n");
    cancelledLastRun.store(false, std::memory_order_relaxed);
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();

    UpdateSummary summary;

    // custom memory allocation functions. For better error handling.
    if (xmlMemSetup(&xmlFreeFuncEx, &xmlMallocFuncEx, &xmlReallocFuncEx, &xmlStrdupFuncEx))
    {
        LOG_DEBUG("Failed to reallocate memory functions\n");
        return summary;
    }

    auto checkCancel = [&progressCallback](int progressValue)
    { return shouldCancel(progressCallback, progressValue, "Cancelling update..."); };

    // Driven from the dictionary registry rather than a parallel list of
    // lambdas, so a dictionary cannot be added to one and forgotten in the
    // other. Order is preserved from the previous hand-written sequence.
    struct DictStep
    {
        int progressValue;
        const char *progressMessage;
        const char *dictName;
    };
    const std::array<DictStep, 8> dictSteps = {{
        {10, "Updating the JLPT dictionary", "JLPT"},
        {20, "Updating the JM dict", "JMDICT"},
        {30, "Updating the Tatoeba dict", "TATOEBA"},
        {40, "Updating the Tatoeba audio", "TATOEBA_AUDIO"},
        {50, "Updating the Kanji dict", "KANJIDICT"},
        {60, "Updating the KanjiVG dict", "KANJI_VG"},
        {70, "Updating the WordNet synonyms", "WORDNET_SYN"},
        {80, "Updating the UniDic", "UNIDIC"},
    }};

    for (const auto &step : dictSteps)
    {
        if (progressCallback != nullptr)
        {
            progressCallback(step.progressValue, step.progressMessage);
        }
        if (checkCancel(step.progressValue))
        {
            summary.cancelled = true;
            return summary;
        }

        const auto *entry = resolveDictionaryEntry(step.dictName);
        auto compiler = (entry != nullptr) ? entry->factory() : nullptr;
        if (!compiler)
        {
            LOG_DEBUG("No compiler for {}\n", step.dictName);
            summary.failed.emplace_back(step.dictName);
            return summary;
        }

        // A compiler that throws used to unwind all the way out of the
        // update thread, taking the completion callback with it. Catching per
        // dictionary keeps the name of the one that failed, which the summary
        // then reports instead of a bare "update".
        UpdateResult stepResult = UpdateResult::Error;
        try
        {
            stepResult = updateDictionaryDetailed(compiler.get());
        }
        catch (const std::exception &e)
        {
            LOG_INFO("Dictionary {} threw during update: {}\n", step.dictName, e.what());
            summary.failed.emplace_back(step.dictName);
            return summary;
        }

        // Asked BEFORE the result is interpreted. The import loops abort by
        // returning false, which reaches here as ParseError - and a step the
        // user stopped on purpose must not be reported as a dictionary that
        // failed to install.
        if (checkCancel(step.progressValue))
        {
            summary.cancelled = true;
            return summary;
        }

        switch (stepResult)
        {
        case UpdateResult::Success:
            LOG_DEBUG("{} updated successfully\n", step.dictName);
            summary.updated.emplace_back(step.dictName);
            break;
        case UpdateResult::NoUpdateRequired:
            summary.alreadyCurrent.emplace_back(step.dictName);
            break;
        case UpdateResult::Disabled:
            // Not a failure — but not an installation either, and the
            // difference is the whole point of this summary (#318).
            summary.disabled.emplace_back(step.dictName);
            break;
        default:
            LOG_DEBUG("Failed to update {}\n", step.dictName);
            summary.failed.emplace_back(step.dictName);
            return summary;
        }
    }

    if (progressCallback != nullptr)
    {
        progressCallback(90, "Updating the settings");
    }
    if (checkCancel(90))
    {
        summary.cancelled = true;
        return summary;
    }
    if (!reindexDatabases())
    {
        LOG_DEBUG("Failed to reindex databases\n");
        summary.failed.emplace_back("reindex");
        return summary;
    }

    if (checkCancel(95))
    {
        summary.cancelled = true;
        return summary;
    }

    auto end = std::chrono::steady_clock::now();
    LOG_DEBUG("In total the update took {0}s\n",
              std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);

    if (progressCallback != nullptr)
    {
        progressCallback(100, "Update completed");
    }

    summary.ok = true;
    LOG_INFO("Dictionary update finished: {} updated, {} already current, {} disabled, {} failed", //
             summary.updated.size(), summary.alreadyCurrent.size(), summary.disabled.size(), summary.failed.size());
    return summary;
}

bool updateDatabases(const ProgressCallback &progressCallback)
{
    // Preserves the historical meaning: true when nothing FAILED. A disabled
    // dictionary is skipped and still reports success, so this cannot answer
    // "is the corpus complete" — use updateDatabasesDetailed for that (#318).
    return updateDatabasesDetailed(progressCallback).ok;
}

void cancelUpdate()
{
    cancelRequested.store(true, std::memory_order_relaxed);
}

bool isUpdateCancelled()
{
    return cancelledLastRun.load(std::memory_order_relaxed);
}
} // namespace DictManagement