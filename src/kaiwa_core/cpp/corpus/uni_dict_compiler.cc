#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <regex>
#include <format>
#include "rapidcsv.h"
#include "uni_dict_compiler.hh"
#include <curl/curl.h>
#include "utils.hh"
#include "dict_mgmt.hh"
#include "dicts/unpacker.hh"
#include <SQLiteCpp/SQLiteCpp.h>
#include "settings/manager.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "dicts/unidic_joins.hh"
#include "dicts/unidic_unknown.hh"
#include "nihongo/unidic_search.hh"
#include "nihongo/grammar/lemmatizer.hh"
#include "nihongo/grammar/char_class_table.hh"
#include <map>
#include <vector>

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

    // The archive's own matrix.bin, set aside for the joining tables (spec
    // 033): they are derived once UniDic is in the corpus (afterMerge), where
    // the Tatoeba sentences their counts are taken on live. In the update's
    // scratch folder, which goes when this dictionary is done.
    pendingMatrix_.clear();
    pendingUnknown_.clear();
    try
    {
        const std::string matrix = getTempFileName() + ".matrix.bin";
        DictManagement::ArchiveExtractor extractor(DictManagement::ArchiveFormat::ZIP, dict_file);
        if (extractor.extract(archiveStem(url) + "/matrix.bin", matrix))
        {
            pendingMatrix_ = matrix;
        }
        else
        {
            LOG_INFO("Word joins: no matrix.bin in {}\n", dict_file);
        }
        // And what an unknown word of each character class costs (spec 034).
        const std::string unknown = getTempFileName() + ".unk.def";
        if (extractor.extract(archiveStem(url) + "/unk.def", unknown))
        {
            pendingUnknown_ = unknown;
        }
        else
        {
            LOG_INFO("Unknown words: no unk.def in {}\n", dict_file);
        }
    }
    catch (const std::exception &e)
    {
        LOG_INFO("Word joins: {}\n", e.what());
    }

    return UpdateResult::Success;
}

void UniDictCompiler::afterMerge(Nihongo::CorpusBase &corpus)
{
    RECORD_CALL();
    // A failure is logged and leaves the analyser on word costs alone; the
    // reader-corpus check refuses to publish a corpus without the tables.
    // The unknown words first: the joining tables key and count their
    // contexts (spec 034).
    if (!pendingUnknown_.empty())
    {
        (void)deriveUnknownWords(pendingUnknown_, corpus);
        (void)std::remove(pendingUnknown_.c_str());
        pendingUnknown_.clear();
    }
    if (!pendingMatrix_.empty())
    {
        (void)deriveWordJoins(pendingMatrix_, corpus);
        (void)std::remove(pendingMatrix_.c_str());
        pendingMatrix_.clear();
    }
}

bool UniDictCompiler::deriveUnknownWords(const std::string &unkDefPath, Nihongo::CorpusBase &corpus)
{
    RECORD_CALL();
    std::ifstream in(unkDefPath, std::ios::binary);
    if (!in)
    {
        LOG_INFO("Unknown words: cannot read {}\n", unkDefPath);
        return false;
    }
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::size_t skipped = 0;
    const auto rows = DictManagement::UnknownWords::parse(text, &skipped);
    if (rows.empty())
    {
        LOG_INFO("Unknown words: {} holds no rows\n", unkDefPath);
        return false;
    }
    if (!DictManagement::UnknownWords::write(*corpus.getDatabase(), rows))
    {
        return false;
    }
    LOG_INFO("Unknown words: {} rows from {} ({} lines skipped)\n", rows.size(), unkDefPath, skipped);
    return true;
}

std::string UniDictCompiler::archiveStem(const std::string &url)
{
    std::string stem = url;
    if (const auto slash = stem.find_last_of('/'); slash != std::string::npos)
    {
        stem.erase(0, slash + 1);
    }
    if (const auto dot = stem.rfind(".zip"); dot != std::string::npos)
    {
        stem.erase(dot);
    }
    return stem;
}

namespace
{
/// The analyser's source over the corpus being built, with UniDic's full
/// joining costs: what decides which contexts text uses.
class FullJoinSource final : public Grammar::IUniDicSource
{
  public:
    FullJoinSource(Search::UniDicSearch &search, const DictManagement::WordJoins::Matrix &matrix,
                   const std::vector<DictManagement::UnknownWords::Row> &unknown)
        : search_(search), matrix_(matrix)
    {
        // The words the dictionary lacks take their contexts too (spec 034),
        // so the contexts text uses are counted with them.
        const Grammar::CharClasses &table = Grammar::charClassTable();
        if (table.empty())
        {
            return;
        }
        std::map<std::string, std::size_t> index;
        for (std::size_t i = 0; i < table.classes.size(); ++i)
        {
            index[table.classes[i].name] = i;
        }
        unknownByClass_.assign(table.classes.size(), {});
        for (const auto &row : unknown)
        {
            if (const auto at = index.find(row.className); at != index.end())
            {
                unknownByClass_[at->second].push_back({row.leftId, row.rightId, row.cost, {}});
            }
        }
        classes_ = &table;
    }
    const Grammar::CharClasses *charClasses() const override
    {
        return classes_;
    }
    const std::vector<Grammar::UnknownRow> &unknownRows(std::uint8_t cls) const override
    {
        static const std::vector<Grammar::UnknownRow> none;
        return cls < unknownByClass_.size() ? unknownByClass_[cls] : none;
    }
    Search::UniDicEntry lookup(std::string_view surface) const override
    {
        return search_.lookup_first(std::string(surface));
    }
    std::string longestPrefix(std::string_view) const override
    {
        return {};
    }
    std::vector<Grammar::MorphCandidate> commonPrefixes(std::string_view text) const override
    {
        std::vector<Grammar::MorphCandidate> out;
        for (const Search::UniDicMorpheme &m : search_.common_prefix_morphemes(std::string(text)))
        {
            Grammar::MorphCandidate c;
            c.surface = m.surface;
            c.cost = m.cost;
            out.push_back(std::move(c));
        }
        return out;
    }
    std::vector<std::pair<std::size_t, std::int32_t>> commonPrefixCosts(std::string_view text) const override
    {
        return search_.common_prefix_costs(std::string(text));
    }
    bool hasJoins() const override
    {
        return true;
    }
    std::vector<Grammar::LatticeRow> commonPrefixRows(std::string_view text) const override
    {
        std::vector<Grammar::LatticeRow> out;
        for (const Search::UniDicPrefixRow &row : search_.common_prefix_rows(std::string(text)))
        {
            out.push_back({row.codepoints, row.left_id, row.right_id, row.cost});
        }
        return out;
    }
    std::int32_t joinCost(std::int32_t rightId, std::int32_t leftId) const override
    {
        if (rightId < 0 || leftId < 0 || static_cast<std::size_t>(rightId) >= matrix_.rightContexts ||
            static_cast<std::size_t>(leftId) >= matrix_.leftContexts)
        {
            return 0;
        }
        return matrix_.at(static_cast<std::size_t>(rightId), static_cast<std::size_t>(leftId));
    }

  private:
    Search::UniDicSearch &search_;
    const DictManagement::WordJoins::Matrix &matrix_;
    const Grammar::CharClasses *classes_ = nullptr;
    std::vector<std::vector<Grammar::UnknownRow>> unknownByClass_;
};
} // namespace

bool UniDictCompiler::deriveWordJoins(const std::string &matrixPath, Nihongo::CorpusBase &corpus)
{
    RECORD_CALL();
    namespace WJ = DictManagement::WordJoins;
    const auto t0 = std::chrono::steady_clock::now();
    WJ::Matrix matrix;
    if (!matrix.load(matrixPath))
    {
        LOG_INFO("Word joins: {} is not a joining table\n", matrixPath);
        return false;
    }
    SQLite::Database &db = *corpus.getDatabase();

    // Each context's grouping key: UniDic's four part-of-speech fields and
    // its conjugation type and form, as the rows that carry it most say.
    std::vector<std::map<std::string, std::uint64_t>> leftKeys(matrix.leftContexts), rightKeys(matrix.rightContexts);
    std::vector<std::uint64_t> leftRows(matrix.leftContexts, 0), rightRows(matrix.rightContexts, 0);
    try
    {
        SQLite::Statement keys(db, "SELECT CAST(left_id AS INTEGER), CAST(right_id AS INTEGER), POS1, POS2, POS3, "
                                   "POS4, conjugation_type, conjugation_form, COUNT(*) FROM UniDic "
                                   "GROUP BY 1, 2, 3, 4, 5, 6, 7, 8;");
        while (keys.executeStep())
        {
            const int left = keys.getColumn(0).getInt(), right = keys.getColumn(1).getInt();
            std::string key;
            for (int column = 2; column <= 7; ++column)
            {
                key += keys.getColumn(column).getString();
                key += '\x1f';
            }
            const auto count = static_cast<std::uint64_t>(keys.getColumn(8).getInt64());
            if (left >= 0 && static_cast<std::size_t>(left) < matrix.leftContexts)
            {
                leftKeys[static_cast<std::size_t>(left)][key] += count;
                leftRows[static_cast<std::size_t>(left)] += count;
            }
            if (right >= 0 && static_cast<std::size_t>(right) < matrix.rightContexts)
            {
                rightKeys[static_cast<std::size_t>(right)][key] += count;
                rightRows[static_cast<std::size_t>(right)] += count;
            }
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDictCompiler::deriveWordJoins", e);
        return false;
    }
    // The words the dictionary lacks (spec 034) use contexts no dictionary
    // row carries: their own part of speech keys them, as a row's would, so
    // an unknown katakana noun joins as the nouns do.
    const auto unknown = DictManagement::UnknownWords::read(db);
    for (const auto &row : unknown)
    {
        std::string key;
        std::size_t fieldsWritten = 0;
        for (std::size_t start = 0; start <= row.pos.size() && fieldsWritten < 4;)
        {
            const std::size_t dash = row.pos.find('-', start);
            key += row.pos.substr(start, dash == std::string::npos ? std::string::npos : dash - start);
            key += '\x1f';
            ++fieldsWritten;
            if (dash == std::string::npos)
            {
                break;
            }
            start = dash + 1;
        }
        for (; fieldsWritten < 6; ++fieldsWritten)
        {
            key += "*\x1f";
        }
        if (row.leftId >= 0 && static_cast<std::size_t>(row.leftId) < matrix.leftContexts &&
            leftRows[static_cast<std::size_t>(row.leftId)] == 0)
        {
            leftKeys[static_cast<std::size_t>(row.leftId)][key] += 1;
        }
        if (row.rightId >= 0 && static_cast<std::size_t>(row.rightId) < matrix.rightContexts &&
            rightRows[static_cast<std::size_t>(row.rightId)] == 0)
        {
            rightKeys[static_cast<std::size_t>(row.rightId)][key] += 1;
        }
    }
    const auto commonest = [](const std::map<std::string, std::uint64_t> &counts)
    {
        std::string best;
        std::uint64_t most = 0;
        for (const auto &[key, count] : counts)
        {
            if (count > most)
            {
                best = key;
                most = count;
            }
        }
        return best;
    };
    std::vector<std::string> leftKey(matrix.leftContexts), rightKey(matrix.rightContexts);
    for (std::size_t id = 0; id < matrix.leftContexts; ++id)
    {
        leftKey[id] = commonest(leftKeys[id]);
    }
    for (std::size_t id = 0; id < matrix.rightContexts; ++id)
    {
        rightKey[id] = commonest(rightKeys[id]);
    }

    // Which contexts text uses: the corpus's own Japanese example sentences,
    // read with the full table. Without them, the contexts with most rows.
    constexpr int kSentences = 20000;
    constexpr std::size_t kKept = 1000; // research R2; 2000 measured 2026-10-02, +0.01
    std::vector<std::uint64_t> leftUse(matrix.leftContexts, 0), rightUse(matrix.rightContexts, 0);
    int read = 0;
    try
    {
        Search::UniDicSearch search(&corpus);
        const FullJoinSource source(search, matrix, unknown);
        const Grammar::Lemmatizer lattice(source);
        if (db.tableExists("TatoebaJPNExamples"))
        {
            SQLite::Statement sentences(db, "SELECT example FROM TatoebaJPNExamples ORDER BY ID LIMIT ?;");
            sentences.bind(1, kSentences);
            while (sentences.executeStep())
            {
                for (const auto &step : lattice.analyzeContexts(sentences.getColumn(0).getString()))
                {
                    if (!step.unknown && step.left_id >= 0 && step.right_id >= 0 &&
                        static_cast<std::size_t>(step.left_id) < leftUse.size() &&
                        static_cast<std::size_t>(step.right_id) < rightUse.size())
                    {
                        ++leftUse[static_cast<std::size_t>(step.left_id)];
                        ++rightUse[static_cast<std::size_t>(step.right_id)];
                    }
                }
                ++read;
            }
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDictCompiler::deriveWordJoins (counting)", e);
    }
    if (read == 0)
    {
        LOG_INFO("Word joins: no example sentences to count on; keeping the contexts with most rows\n");
        leftUse = leftRows;
        rightUse = rightRows;
    }

    const WJ::Tables tables = WJ::derive(matrix, leftKey, rightKey, leftUse, rightUse, kKept);
    if (!WJ::write(db, tables))
    {
        return false;
    }
    LOG_INFO("Word joins: {} x {} contexts -> {} x {} groups ({} KB), exact among {} x {} most used ({} KB), "
             "counted on {} sentences, in {} ms\n",
             matrix.rightContexts, matrix.leftContexts, tables.rightGroups, tables.leftGroups,
             tables.groupCosts.size() * 2 / 1024, tables.keptRight.size(), tables.keptLeft.size(),
             tables.exactCosts.size() * 2 / 1024, read,
             std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
    return true;
}

UpdateResult UniDictCompiler::deriveWordJoinsOnly()
{
    RECORD_CALL();
    // The corpus itself, not this compiler's scratch database.
    const auto corpus = Nihongo::CorpusBaseFactory::create();
    if (!corpus || !corpus->getDatabase()->tableExists("UniDic"))
    {
        LOG_INFO("Word joins: UniDic is not in the corpus; import it first\n");
        return UpdateResult::Error;
    }
    namespace fs = std::filesystem;
    const fs::path retained = fs::path(Settings::getMainDatabasePath()).parent_path() / "unidic-mecab" / "matrix.bin";
    std::error_code ec;
    if (fs::exists(retained, ec))
    {
        LOG_INFO("Word joins: from the retained {}\n", retained.string());
        // The retained folder holds MeCab's compiled unk.dic, not unk.def; a
        // unk.def put beside it (UniDic's, from the same archive) is read.
        const fs::path unknown = retained.parent_path() / "unk.def";
        if (fs::exists(unknown, ec))
        {
            (void)deriveUnknownWords(unknown.string(), *corpus);
        }
        else
        {
            LOG_INFO("Unknown words: no unk.def beside {}; UniDicUnknown is left as it is\n", retained.string());
        }
        return deriveWordJoins(retained.string(), *corpus) ? UpdateResult::Success : UpdateResult::Error;
    }
    const auto dict = Settings::SettingsManager::get().getDictionarySettings(DICT_NAME);
    if (dict.urls.empty())
    {
        return UpdateResult::Error;
    }
    const auto url = dict.urls[0];
    LOG_INFO("Word joins: fetching {} for its matrix.bin\n", url);
    const auto dict_file = downloadURL(url, getTempFileName(), true);
    if (dict_file.empty())
    {
        return UpdateResult::NetworkError;
    }
    const std::string matrix = getTempFileName() + ".matrix.bin";
    const std::string unknown = getTempFileName() + ".unk.def";
    bool ok = false;
    try
    {
        DictManagement::ArchiveExtractor extractor(DictManagement::ArchiveFormat::ZIP, dict_file);
        ok = extractor.extract(archiveStem(url) + "/unk.def", unknown) && deriveUnknownWords(unknown, *corpus);
        ok = extractor.extract(archiveStem(url) + "/matrix.bin", matrix) && deriveWordJoins(matrix, *corpus) && ok;
    }
    catch (const std::exception &e)
    {
        LOG_INFO("Word joins: {}\n", e.what());
    }
    (void)std::remove(matrix.c_str());
    (void)std::remove(unknown.c_str());
    (void)std::remove(dict_file.c_str());
    return ok ? UpdateResult::Success : UpdateResult::Error;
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
    const std::string stem = archiveStem(url);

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