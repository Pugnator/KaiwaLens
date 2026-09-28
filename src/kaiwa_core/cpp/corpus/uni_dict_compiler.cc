#include <array>
#include <chrono>
#include <filesystem>
#include <memory>
#include <regex>
#include <format>
#include "rapidcsv.h"
#include "uni_dict_compiler.hpp"
#include <curl/curl.h>
#include "utils.hpp"
#include "dict_mgmt.hpp"
#include "dicts/unpacker.hpp"
#include <SQLiteCpp/SQLiteCpp.h>
#include "settings/manager.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace
{
const std::string DICT_NAME = "UNIDIC";
}

std::string UniDictCompiler::getSelfName() const
{
    RECORD_CALL();
    return DICT_NAME;
}

bool UniDictCompiler::createTables()
{
    RECORD_CALL();
    if (!drop())
    {
        return false;
    }

    std::string createTablesQ;
    for (const TableName &table : {TableName::UniDic})
    {
        std::string query = SQLBuilder::CreateTableQuery(table);
        createTablesQ += query + "\n";
    }
    LOG_DEBUG("Creating tables\n{}\n", createTablesQ);
    try
    {
        base_->getDatabase()->exec(createTablesQ);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return false;
    }
    return true;
}

UpdateResult UniDictCompiler::compile(bool force)
{
    RECORD_CALL();
    LOG_DEBUG("Starting {}update of {}\n", force ? "forced " : "", DICT_NAME);
    auto dict = Settings::SettingsManager::get().getDictionarySettings(DICT_NAME);
    if (!force && !dict.enabled)
    {
        LOG_DEBUG("Dictionary {} is disabled\n", DICT_NAME);
        return UpdateResult::Disabled;
    }

    auto url = dict.urls[0];
    auto dictTime = dict.last_update;
    time_t serverTime = 0;
    LOG_DEBUG("Current dictionary's date: {}", dateText(dictTime));
    if (dictTime)
    {
        serverTime = urlGetDatetime(url);
        LOG_DEBUG("Server dictionary's date: {}", dateText(serverTime));
        // Up to date when our copy is at least as new as the server's. This
        // read "<=" — up to date when the SERVER is newer — which inverted
        // every decision: JMdict skipped a genuinely newer file while UniDic
        // re-downloaded half a gigabyte it already had, on every run.
        // serverTime == 0 means the HEAD request failed; treat an unknown
        // server date as "cannot tell" and update, rather than as epoch,
        // which would make everything look current for ever.
        if (!force && serverTime > 0 && dictTime >= serverTime)
        {
            LOG_DEBUG("Up to date\n");
            return UpdateResult::NoUpdateRequired;
        }
    }

    LOG_DEBUG("Opening the dictionary {} as {}\n", DICT_NAME, getSelfFileNameRef());
    base_ = Nihongo::CorpusBaseFactory::create(getSelfFileNameRef());
    if (!createTables())
    {
        return UpdateResult::SQLerror;
    }

    auto dict_file = downloadURL(url, getTempFileName(), true);
    if (dict_file.empty())
    {
        return UpdateResult::NetworkError;
    }

    // Every exit removes the archive, including the ones nobody wrote code
    // for. It was deleted on the two returns below and nowhere else, so a
    // throw from commit() or the retention step left half a gigabyte in the
    // temp directory — the leftovers from those runs are how this was found.
    struct ArchiveRemover
    {
        const std::string &path;
        ~ArchiveRemover()
        {
            (void)std::remove(path.c_str());
        }
    } archiveRemover{dict_file};

    SQLite::Transaction transaction(*base_->getDatabase());

    if (!parseDictionary(dict_file))
    {
        transaction.rollback();
        return UpdateResult::ParseError;
    }

    transaction.commit();
    retainMeCabDictionary(dict_file, url);

    return UpdateResult::Success;
}

void UniDictCompiler::retainMeCabDictionary(const std::string &zipPath, const std::string &url, bool force) const
{
    RECORD_CALL();

    // Opt-in (#317): the MeCab-format files inside the UniDic zip are the
    // dictionary the MeCab tokenizer runs on, and we used to throw them away
    // after extracting the lexicon rows. On by default since #317 made MeCab
    // the preferred engine: without these files the factory silently falls
    // back to max-match (boundary F1 0.922 vs 0.988), and a segmentation
    // difference is the hardest kind of regression for a user to report.
    // The cost is real — ~724 MB for unidic-cwj-3.1.0, on top of an ~800 MB
    // install — so the default is a genuine trade, not a free win.
    // The C++ default matters as much as the YAML one: an install whose
    // config.yml predates this key falls through to here.
    if (!force && !Settings::SettingsManager::get().getBool("dictionaries.UNIDIC.keep_mecab_dic", true))
    {
        return;
    }

    // Entry paths inside the zip are "<archive-stem>/<file>". Derive the stem
    // from the URL basename instead of hardcoding unidic-cwj-3.1.0, so the
    // commented-out csj variant in basic_settings.yml keeps working if it is
    // ever switched on.
    std::string stem = url;
    if (const auto slash = stem.find_last_of('/'); slash != std::string::npos)
    {
        stem.erase(0, slash + 1);
    }
    if (const auto dot = stem.rfind(".zip"); dot != std::string::npos)
    {
        stem.erase(dot);
    }

    namespace fs = std::filesystem;
    const fs::path targetDir = fs::path(Settings::getMainDatabasePath()).parent_path() / "unidic-mecab";

    std::error_code ec;
    fs::create_directories(targetDir, ec);
    if (ec)
    {
        LOG_DEBUG("keep_mecab_dic: cannot create {} ({})\n", targetDir.string(), ec.message());
        return;
    }

    // A retention failure must not fail the dictionary build — the corpus is
    // already committed and correct; this is a bonus artefact.
    static constexpr std::array kFiles = {"sys.dic", "matrix.bin", "char.bin", "unk.dic", "dicrc"};
    std::size_t kept = 0;
    for (const char *name : kFiles)
    {
        try
        {
            DictManagement::ArchiveExtractor extractor(DictManagement::ArchiveFormat::ZIP, zipPath);
            const std::string entry = stem + "/" + name;
            const std::string out = (targetDir / name).string();
            if (extractor.extract(entry, out))
            {
                ++kept;
            }
            else
            {
                LOG_DEBUG("keep_mecab_dic: entry {} not found in {}\n", entry, zipPath);
                // A partial file left here would pass for part of the MeCab
                // dictionary.
                if (std::remove(out.c_str()) != 0 && std::filesystem::exists(out))
                {
                    LOG_INFO("keep_mecab_dic: could not remove the partial {}\n", out);
                }
            }
        }
        catch (const std::exception &e)
        {
            LOG_DEBUG("keep_mecab_dic: {} failed: {}\n", name, e.what());
        }
    }

    // Partial retention is worse than none: a dicdir missing matrix.bin fails
    // at tagger creation with an error the user cannot act on. All or nothing.
    if (kept != kFiles.size())
    {
        LOG_INFO("keep_mecab_dic: retained {}/{} files — removing incomplete {}\n", kept, kFiles.size(),
                 targetDir.string());
        fs::remove_all(targetDir, ec);
        return;
    }

    LOG_INFO("keep_mecab_dic: MeCab dictionary retained at {}\n", targetDir.string());
}

bool UniDictCompiler::meCabDictionaryPresent()
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = fs::path(Settings::getMainDatabasePath()).parent_path() / "unidic-mecab";
    // Same two-file test the tokenizer factory uses to decide whether MeCab
    // can start (tokenizer_factory.cc). Kept in agreement deliberately: if
    // this said "present" for a directory the factory rejects, the offer to
    // download would vanish while max-match kept running.
    return fs::exists(dir / "sys.dic", ec) && fs::exists(dir / "matrix.bin", ec);
}

UpdateResult UniDictCompiler::retainMeCabDictionaryOnly()
{
    RECORD_CALL();

    if (meCabDictionaryPresent())
    {
        LOG_DEBUG("MeCab dictionary already present; nothing to fetch\n");
        return UpdateResult::Success;
    }

    const auto dict = Settings::SettingsManager::get().getDictionarySettings(DICT_NAME);
    if (dict.urls.empty())
    {
        LOG_INFO("No UniDic URL configured; cannot fetch the MeCab dictionary\n");
        return UpdateResult::Error;
    }
    const auto url = dict.urls[0];

    LOG_INFO("Fetching {} for its MeCab dictionary only (the corpus is left untouched)\n", url);
    const auto dict_file = downloadURL(url, getTempFileName(), true);
    if (dict_file.empty())
    {
        return UpdateResult::NetworkError;
    }

    retainMeCabDictionary(dict_file, url, true);
    (void)std::remove(dict_file.c_str());

    // retainMeCabDictionary is best-effort by design (it must never fail a
    // corpus build). Here it is the entire point of the call, so its outcome
    // is the return value rather than a log line.
    if (!meCabDictionaryPresent())
    {
        LOG_INFO("MeCab dictionary not recovered from {}\n", url);
        return UpdateResult::Error;
    }
    return UpdateResult::Success;
}

bool UniDictCompiler::drop()
{
    RECORD_CALL();
    base_->dropTable(SQLBuilder::TableNameToString(TableName::UniDic).c_str());
    return true;
}

bool UniDictCompiler::parseDictionary(const std::string &filename)
{
    RECORD_CALL();
    LOG_DEBUG("Opening {0} for parsing\n", filename);
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    LOG_DEBUG("Loading the archive {}\n", filename);
    std::string unpackedFilename = filename + ".unpacked";
    try
    {

        if (auto extractor =
                std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::ZIP, filename);
            !extractor->extract("unidic-cwj-3.1.0/lex_3_1.csv", unpackedFilename))
        {
            LOG_DEBUG("Could not extract file {}\n", filename);
            (void)std::remove(unpackedFilename.c_str());
            return false;
        }

        rapidcsv::Document doc(unpackedFilename, rapidcsv::LabelParams(-1, -1));
        size_t rows = doc.GetRowCount();
        size_t cols = doc.GetColumnCount();
        LOG_DEBUG("Rows: {0}, Cols: {1}\n", rows, cols);

        std::string surface;
        std::string left_id;
        std::string right_id;
        std::string cost;
        std::string POS1;
        std::string POS2;
        std::string POS3;
        std::string POS4;
        std::string conjugation_type;
        std::string conjugation_form;
        std::string lemma_reading;
        std::string lemma;
        std::string surface_form;
        std::string pronunciation_form;
        std::string surface_base;
        std::string pronunciation_base;
        std::string language_type;
        std::string accent_type;
        std::string accent_con_type;
        std::string accent_mod_type;

        std::size_t lastLoggedProgress = 0;
        for (size_t i = 0; i < rows; i++)
        {
            if (DictManagement::cancelledDuringImport(i))
            {
                return false;
            }
            if (std::size_t progress = (i * 100) / rows; progress - lastLoggedProgress >= 1)
            {
                LOG_DEBUG("Progress: {}%\n", progress);
                lastLoggedProgress = progress;
            }

            // 0-16 are the fields we already used; 28-30 are the accent
            // columns (#289 §4). Everything between is orthography detail we
            // have no use for, so the switch skips it rather than the loop
            // stopping short as it did.
            //
            // Those indices are into the CSV, which is four columns wider
            // than the feature list dicrc documents: surface/left_id/right_id/
            // cost come first, then f[0..28]. So dicrc's f[24] aType is column
            // 28 here. The existing mapping already encodes that offset —
            // f[0] pos1 is column 4, f[12] goshu is column 16 — and 4 + 29 is
            // the 33 columns the parse reports.
            for (size_t j = 0; j < 31 && j < cols; j++)
            {
                std::string cell = doc.GetCell<std::string>(j, i);
                switch (j)
                {
                case 0:
                    surface = cell;
                    break;
                case 1:
                    left_id = cell;
                    break;
                case 2:
                    right_id = cell;
                    break;
                case 3:
                    cost = cell;
                    break;
                case 4:
                    POS1 = cell;
                    break;
                case 5:
                    POS2 = cell;
                    break;
                case 6:
                    POS3 = cell;
                    break;
                case 7:
                    POS4 = cell;
                    break;
                case 8:
                    conjugation_type = cell;
                    break;
                case 9:
                    conjugation_form = cell;
                    break;
                case 10:
                    lemma_reading = cell;
                    break;
                case 11:
                    lemma = cell;
                    break;
                case 12:
                    surface_form = cell;
                    break;
                case 13:
                    pronunciation_form = cell;
                    break;
                case 14:
                    surface_base = cell;
                    break;
                case 15:
                    pronunciation_base = cell;
                    break;
                case 16:
                    language_type = cell;
                    break;
                case 28:
                    accent_type = cell;
                    break;
                case 29:
                    accent_con_type = cell;
                    break;
                case 30:
                    accent_mod_type = cell;
                    break;
                default:
                    break;
                }
            }

            SQLite::Statement stmt(
                *base_->getDatabase(),
                "INSERT INTO UniDic (surface, left_id, right_id, cost, POS1, POS2, POS3, POS4, conjugation_type, "
                "conjugation_form, lemma_reading, lemma, surface_form, pronunciation_form, "
                "surface_base, pronunciation_base, language_type, accent_type, accent_con_type, accent_mod_type) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);");

            stmt.bind(1, surface);
            stmt.bind(2, left_id);
            stmt.bind(3, right_id);
            stmt.bind(4, cost);
            stmt.bind(5, POS1);
            stmt.bind(6, POS2);
            stmt.bind(7, POS3);
            stmt.bind(8, POS4);
            stmt.bind(9, conjugation_type);
            stmt.bind(10, conjugation_form);
            stmt.bind(11, lemma_reading);
            stmt.bind(12, lemma);
            stmt.bind(13, surface_form);
            stmt.bind(14, pronunciation_form);
            stmt.bind(15, surface_base);
            stmt.bind(16, pronunciation_base);
            stmt.bind(17, language_type);
            stmt.bind(18, accent_type);
            stmt.bind(19, accent_con_type);
            stmt.bind(20, accent_mod_type);
            stmt.exec();
        }
    }
    catch (const std::runtime_error &e) // NOSONAR — most specific type for this context
    {
        LOG_DEBUG("Parsing failed: {}\n", e.what());
        (void)std::remove(unpackedFilename.c_str());
        return false;
    }

    (void)std::remove(unpackedFilename.c_str());
    std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
    LOG_DEBUG("Operation took {0}s\n",
              std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
    return true;
}

UniDictCompiler::UniDictCompiler(const std::string &filename) : BaseDictCompiler(filename)
{
    RECORD_CALL();
}

std::unique_ptr<UniDictCompiler> UniDictCompiler::UniDictCompilerPtr(const std::string &filename)
{
    RECORD_CALL();
    if (!filename.empty())
    {
        return std::make_unique<UniDictCompiler>(filename);
    }

    LOG_DEBUG("Filename is empty, using temporary filename\n");
    auto temp = getTempFileName();
    return std::make_unique<UniDictCompiler>(temp);
}

UniDictCompiler::~UniDictCompiler()
{
    RECORD_CALL();
    LOG_DEBUG("Closing the dictionary UniDic\n");
    (void)std::remove(getSelfFileNameRef().c_str());
}