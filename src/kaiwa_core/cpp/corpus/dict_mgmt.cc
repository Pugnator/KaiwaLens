#include "dicts/engine_tables.hh"
#include <cstdint>
#include <chrono>
#include <filesystem>

#include "xmlhelper.hh"
#include "dict_mgmt.hh"
#include "nihongo/nihongo.hh"
#include "settings/manager.hh"

#include "tatoeba_dict_compiler.hh"
#include "tatoeba_audio_compiler.hh"
#include "wordnet_syn_dict_compiler.hh"
#include "jm_dict_compiler_v2.hh"
#include "kanji_dict_compiler.hh"
#include "jlpt_dict_compiler.hh"
#include "kanji_vg_dict_compiler_v2.hh"
#include "uni_dict_compiler.hh"
#include "conjugations_compiler.hh"

#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "../sqlite3/sqlite3.h"

#include "libxml/xmlmemory.h"
#include <SQLiteCpp/SQLiteCpp.h>
#include "utils.hh"
#include "update/scratch.hh"
#include "dicts/published_corpus.hh"
#include <array>
#include <atomic>
#include <vector>
#include <functional>
#include <unordered_map>
#include <algorithm>
#include <cctype>
#include <sstream>
#include <string_view>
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
    /// Built here, from data compiled in or already in the corpus: nothing
    /// to download, and so no settings entry to enable it by.
    bool builtLocally = false;
};

std::string normalizeDictionaryName(const std::string &name)
{
    std::string normalized;
    normalized.reserve(name.size());
    for (const char c : name)
    {
        const auto ch = static_cast<uint8_t>(c);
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
    {"JLPT", {}, []() { return JlptDictCompiler::JlptCompilerPtr(); }, /*builtLocally=*/true},
    {"UNIDIC", {}, []() { return UniDictCompiler::UniDictCompilerPtr(); }},
    // Built from the corpus's own JMdict, after it (spec 032 T052).
    {"CONJUGATIONS", {"CONJUGATEDFORMS"}, []() { return ConjugationsCompiler::Create(); }, /*builtLocally=*/true}};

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

/// The progress tokens (see describeProgress in dict_mgmt.hh), each with
/// the English the log and the CLI show for it. tools/check_lang.py reads
/// this table: every token here needs an update.progress.<token> phrase.
struct ProgressText
{
    const char *token;
    const char *english;
};
constexpr ProgressText kProgressTexts[] = {
    {"dict.jlpt", "Updating the JLPT dictionary"},
    {"dict.jmdict", "Updating the JM dict"},
    {"dict.tatoeba", "Updating the Tatoeba dict"},
    {"dict.tatoeba_audio", "Updating the Tatoeba audio"},
    {"dict.kanjidic", "Updating the Kanji dict"},
    {"dict.kanjivg", "Updating the KanjiVG dict"},
    {"dict.wordnet", "Updating the WordNet synonyms"},
    {"dict.unidic", "Updating the UniDic"},
    {"dict.conjugations", "Updating the conjugation tables"},
    {"settings", "Updating the settings"},
    {"done", "Update completed"},
    {"cancelling", "Cancelling update..."},
    {"cancelled", "Update cancelled."},
};

bool shouldCancel(const ProgressCallback &progressCallback, int32_t progressValue = 100,
                  const char *message = "cancelled")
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
    int32_t progressValue;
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

namespace
{
/// The source build writes into the live corpus. A published corpus staged
/// earlier would then be installed OVER that work at the next start -
/// 913 MB of debris that is also a silent rollback. Whichever road the user
/// took last wins, so building from the sources retires the download.
void retireStagedCorpus()
{
    const std::string pending = pendingCorpusPath(Settings::getMainDatabasePath());
    std::error_code ec;
    if (std::filesystem::remove(pending, ec))
    {
        LOG_INFO("Building from the sources: discarded the staged corpus at {}\n", pending);
    }
}
} // namespace

bool updateOneDictionary(const std::string &dictName, bool force)
{
    RECORD_CALL();
    retireStagedCorpus();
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
    if (!force && !entry->builtLocally)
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

bool deriveEngineTables(std::string &why)
{
    RECORD_CALL();
    auto corpus = Nihongo::CorpusBaseFactory::create();
    const auto db = corpus ? corpus->getDatabase() : nullptr;
    if (!db)
    {
        why = "the corpus cannot be opened";
        return false;
    }
    return EngineTables::derive(*db, why);
}

bool deriveWordJoins(const std::string &unidicDir)
{
    RECORD_CALL();
    const Scratch::Job job("word-joins");
    auto compiler = UniDictCompiler::UniDictCompilerPtr();
    if (!compiler)
    {
        LOG_DEBUG("Failed to construct the UniDic compiler for the word joins\n");
        return false;
    }
    return compiler->deriveWordJoinsOnly(unidicDir) == UpdateResult::Success;
}

bool accentDataMissing()
{
    RECORD_CALL();
    // A fresh install has no UniDic yet; its first import fills the accent
    // columns itself, and offering a re-download would race it.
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
    if (is("CONJUGATIONS"))
    {
        return !isConjugationsEmpty();
    }
    return true;
}

UpdateResult updateDictionaryDetailed(BaseDictCompiler *compiler, bool forceUpdate)
{
    RECORD_CALL();
    // Every archive this dictionary downloads lands in this job's folder
    // (getTempFileName asks Scratch), and the folder goes when the
    // dictionary is done - imported, skipped, failed or thrown. The one
    // place every dictionary import passes through, so the rule cannot be
    // forgotten by a new entry point.
    const Scratch::Job job("dictionary");

    auto result = compiler->compile(forceUpdate);
    if (result == UpdateResult::NoUpdateRequired && !forceUpdate && !dictionaryDataPresent(compiler->getSelfName()))
    {
        // Current by date, absent from the corpus. Import it rather than
        // reporting success over a hole the user will meet later as a game
        // that cannot start or a card with no strokes.
        LOG_INFO("Dictionary {} is up to date but missing from the corpus — importing anyway\n",
                 compiler->getSelfName());
        result = compiler->compile(/*force=*/true);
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

        compiler->afterMerge(*corpus);
        // The engine's tables are derived from UniDic and JMdict (spec 038):
        // an import of either derives them again, or the corpus would be
        // refused as changed since they were.
        if (const std::string name = compiler->getSelfName(); name == "UNIDIC" || name == "JMDICT")
        {
            std::string why;
            if (!EngineTables::derive(*corpus->getDatabase(), why))
            {
                LOG_ERROR("Dictionary {} imported, the engine tables not derived: {}\n", name, why);
            }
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

/**
 * @brief Do this dictionary's tables hold anything?
 *
 * Distinguishes two answers the old code could not tell apart. "no such
 * table" means the dictionary is genuinely not installed, and true is
 * correct. Any other SQLite failure - the corpus locked, busy, corrupt,
 * unreadable - means the question could not be ASKED, and answering "empty"
 * to that makes updateDictionaryDetailed() re-import a dictionary that is
 * sitting right there. That is the re-download reported in #383: invisible,
 * because the only trace was a DEBUG line.
 *
 * On an unanswerable question we say "present" and let `last_update` decide,
 * which is what dictionaryDataPresent() documents as the authority.
 */
bool corpusTablesEmpty(const char *dictName, const char *sql)
{
    if (!corpusFilePresent())
    {
        return true;
    }
    // A lock held for a moment is waited for: on a first run the corpus is
    // being created by another connection as the setup screen asks, and an
    // unanswerable question there, kept, skipped offering the dictionaries
    // (a clean Ubuntu install of 0.70.52).
    constexpr int32_t kBusyTimeoutMs = 5000;
    try
    {
        auto db =
            std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY, kBusyTimeoutMs);
        SQLite::Statement query(*db, sql);
        query.executeStep();
        return query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
        const std::string reason = e.what() != nullptr ? e.what() : "";
        if (reason.find("no such table") != std::string::npos)
        {
            // Not installed. Normal, and the caller should import it.
            LOG_DEBUG("{} is not in the corpus ({})\n", dictName, reason);
            return true;
        }
        LOG_INFO("Could not check whether {} is in the corpus: {}. Treating it as present so the "
                 "update date decides - answering \"empty\" here would re-download it.\n",
                 dictName, reason);
        return false;
    }
}
} // namespace

bool isKanjiEmpty()
{
    RECORD_CALL();
    return corpusTablesEmpty("KanjiDict", "SELECT"
                                          "(SELECT EXISTS(SELECT 1 FROM KanjiDict)) + "
                                          "(SELECT EXISTS(SELECT 1 FROM KanjiDictMeaning)) +"
                                          "(SELECT EXISTS(SELECT 1 FROM KanjiDictNanori)) +"
                                          "(SELECT EXISTS(SELECT 1 FROM KanjiDictOn)) +"
                                          "(SELECT EXISTS(SELECT 1 FROM KanjiDictKun))");
}

bool isKanjiVGEmpty()
{
    RECORD_CALL();
    return corpusTablesEmpty("KanjiVG", "SELECT"
                                        "(SELECT EXISTS(SELECT 1 FROM KanjiVG)) +"
                                        "(SELECT EXISTS(SELECT 1 FROM KanjiVG_group)) +"
                                        "(SELECT EXISTS(SELECT 1 FROM KanjiVG_stroke))");
}

bool isJmDictEmpty()
{
    RECORD_CALL();
    return corpusTablesEmpty("JMdict", "SELECT"
                                       "(SELECT EXISTS(SELECT 1 FROM KanjiElement)) + "
                                       "(SELECT EXISTS(SELECT 1 FROM ReadElement)) +"
                                       "(SELECT EXISTS(SELECT 1 FROM SenseElement)) +"
                                       "(SELECT EXISTS(SELECT 1 FROM POS)) +"
                                       "(SELECT EXISTS(SELECT 1 FROM GLOSS)) +"
                                       "(SELECT EXISTS(SELECT 1 FROM MISC))");
}

bool isTatoebaDictEmpty()
{
    RECORD_CALL();
    return corpusTablesEmpty("Tatoeba", "SELECT"
                                        "(SELECT EXISTS(SELECT 1 FROM TatoebaJPNExamples)) + "
                                        "(SELECT EXISTS(SELECT 1 FROM TatoebaIndices))");
}

bool isTatoebaAudioEmpty()
{
    RECORD_CALL();
    return corpusTablesEmpty("Tatoeba audio", "SELECT EXISTS(SELECT 1 FROM TatoebaAudio)");
}

bool isJLPTdictEmpty()
{
    RECORD_CALL();
    return corpusTablesEmpty("JLPT", "SELECT EXISTS(SELECT 1 FROM JLPT)");
}

bool isUniDicEmpty()
{
    RECORD_CALL();
    return corpusTablesEmpty("UniDic", "SELECT EXISTS(SELECT 1 FROM UniDic)");
}

bool isWordNetSynonymsEmpty()
{
    RECORD_CALL();
    return corpusTablesEmpty("WordNet synonyms", "SELECT EXISTS(SELECT 1 FROM WordNetSynonyms)");
}

bool isConjugationsEmpty()
{
    RECORD_CALL();
    return corpusTablesEmpty("ConjugatedForms", "SELECT EXISTS(SELECT 1 FROM ConjugatedForms)");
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
                    "CREATE INDEX IF NOT EXISTS idx_tatoeba_indices_as_written ON TatoebaIndices(as_written);",
                    "CREATE INDEX IF NOT EXISTS idx_tatoeba_indices_tatoebaid ON TatoebaIndices(TatoebaID);"};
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
                                "CREATE INDEX IF NOT EXISTS idx_unidic_surface_form ON UniDic(surface_form);",
                                "CREATE INDEX IF NOT EXISTS idx_unidic_id ON UniDic(ID);"};
                break;
            case ConjugatedForms:
                indexQueries = {"CREATE INDEX IF NOT EXISTS idx_conjugated_entry ON ConjugatedForms(entry_id);",
                                "CREATE INDEX IF NOT EXISTS idx_conjugated_form ON ConjugatedForms(form);"};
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

const char *describeProgress(const char *token)
{
    for (const auto &entry : kProgressTexts)
    {
        if (token != nullptr && std::string_view(entry.token) == token)
        {
            return entry.english;
        }
    }
    return token != nullptr ? token : "";
}

std::vector<std::string> progressTokens()
{
    std::vector<std::string> out;
    for (const auto &entry : kProgressTexts)
    {
        out.emplace_back(entry.token);
    }
    return out;
}

UpdateSummary updateDatabasesDetailed(const ProgressCallback &progressCallback)
{
    RECORD_CALL();
    LOG_DEBUG("Starting dictionary update\n");
    retireStagedCorpus();
    cancelledLastRun.store(false, std::memory_order_relaxed);
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();

    UpdateSummary summary;

    // custom memory allocation functions. For better error handling.
    if (xmlMemSetup(&xmlFreeFuncEx, &xmlMallocFuncEx, &xmlReallocFuncEx, &xmlStrdupFuncEx))
    {
        LOG_DEBUG("Failed to reallocate memory functions\n");
        return summary;
    }

    auto checkCancel = [&progressCallback](int32_t progressValue)
    { return shouldCancel(progressCallback, progressValue, "cancelling"); };

    // Driven from the dictionary registry rather than a parallel list of
    // lambdas, so a dictionary cannot be added to one and forgotten in the
    // other. Order is preserved from the previous hand-written sequence.
    struct DictStep
    {
        int32_t progressValue;
        const char *progressMessage;
        const char *dictName;
    };
    const std::array<DictStep, 9> dictSteps = {{
        {10, "dict.jlpt", "JLPT"},
        {20, "dict.jmdict", "JMDICT"},
        {30, "dict.tatoeba", "TATOEBA"},
        {40, "dict.tatoeba_audio", "TATOEBA_AUDIO"},
        {50, "dict.kanjidic", "KANJIDICT"},
        {60, "dict.kanjivg", "KANJI_VG"},
        {70, "dict.wordnet", "WORDNET_SYN"},
        {80, "dict.unidic", "UNIDIC"},
        // Last: it reads JMdict, and the generators consult the corpus.
        {85, "dict.conjugations", "CONJUGATIONS"},
    }};

    for (const auto &step : dictSteps)
    {
        LOG_INFO("{}\n", describeProgress(step.progressMessage));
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
        progressCallback(90, "settings");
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
        progressCallback(100, "done");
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