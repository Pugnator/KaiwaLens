#include "dicts/kanji_vg_dict_compiler_v2.hh"

#include "dicts/dict_mgmt.hh"

#include <cstdint>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <ctime>
#include <format>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <vector>
#include <string_view>
#include <util/string_hash.hh>

#include <SQLiteCpp/SQLiteCpp.h>
#include <libxml/xmlreader.h>

#include "base64.hh"
#include "dict_mgmt.hh"
#include "dicts/sqlite_pragma_tuner.hh"
#include "error.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "settings/manager.hh"
#include <dicts/unpacker.hh>
#include "utils.hh"

namespace
{
const std::string DICT_NAME = "KANJI_VG";
const std::unordered_set<std::string, StringHash, std::equal_to<>> GROUP_ATTRIBUTE_COLUMNS = {
    "bottom", "element",  "jis",   "kamae",   "left",     "nelson",   "number",  "nyo",
    "nyoc",   "original", "part",  "partial", "phon",     "position", "radical", "radicalForm",
    "right",  "tare",     "tarec", "top",     "tradForm", "tradit",   "variant"};
const std::unordered_set<std::string, StringHash, std::equal_to<>> STROKE_ATTRIBUTE_COLUMNS = {"type", "d"};

std::string getLocalName(xmlTextReaderPtr reader)
{
    const xmlChar *localName = xmlTextReaderConstLocalName(reader);
    return localName ? reinterpret_cast<const char *>(localName) : std::string();
}

std::unordered_map<std::string, std::string, StringHash, std::equal_to<>> readAttributes(xmlTextReaderPtr reader)
{
    std::unordered_map<std::string, std::string, StringHash, std::equal_to<>> attributes;
    if (xmlTextReaderMoveToFirstAttribute(reader))
    {
        do
        {
            const xmlChar *name = xmlTextReaderConstLocalName(reader);
            const xmlChar *value = xmlTextReaderConstValue(reader);
            if (name != nullptr && value != nullptr)
            {
                attributes.try_emplace(reinterpret_cast<const char *>(name), reinterpret_cast<const char *>(value));
            }
        } while (xmlTextReaderMoveToNextAttribute(reader));
        xmlTextReaderMoveToElement(reader);
    }
    return attributes;
}

uint32_t extractGroupNumber(std::string_view id)
{
    auto npos = id.find("-g");
    if (npos == std::string_view::npos)
    {
        return 0;
    }
    std::string group(id.substr(npos + 1));
    if (group.empty())
    {
        return 0;
    }
    group.erase(0, 1);
    if (group.empty())
    {
        return 0;
    }
    try
    {
        return static_cast<uint32_t>(std::stoi(group));
    }
    catch (const std::invalid_argument &)
    {
        return 0;
    }
}

std::string normalizeGroupId(const std::string &rawId)
{
    if (rawId.rfind("kvg:", 0) == 0)
    {
        return rawId.substr(4);
    }
    return rawId;
}

std::string normalizeStrokeId(std::string_view rawId)
{
    if (rawId.size() <= 4)
    {
        return std::string();
    }
    return std::string(rawId.substr(4));
}

void bindOptional(SQLite::Statement &stmt, int32_t index, const std::string &value)
{
    if (value.empty())
    {
        stmt.bind(index);
    }
    else
    {
        stmt.bind(index, value);
    }
}

uint32_t countKanjiEntries(const std::string &unpackedFilename)
{
    xmlTextReaderPtr reader = xmlReaderForFile(
        unpackedFilename.c_str(), "UTF-8", XML_PARSE_HUGE | XML_PARSE_NONET | XML_PARSE_NOBLANKS | XML_PARSE_COMPACT);
    if (!reader)
    {
        return 0;
    }

    uint32_t total = 0;
    int32_t ret = xmlTextReaderRead(reader);
    while (ret == 1)
    {
        if (xmlTextReaderNodeType(reader) == XML_READER_TYPE_ELEMENT)
        {
            std::string name = getLocalName(reader);
            if (name == "kanji")
            {
                ++total;
            }
        }
        ret = xmlTextReaderRead(reader);
    }
    xmlFreeTextReader(reader);
    return total;
}

struct ScopedFileRemover
{
    std::string path;
    explicit ScopedFileRemover(std::string p) : path(std::move(p))
    {
    }
    ~ScopedFileRemover()
    {
        if (!path.empty())
        {
            (void)std::remove(path.c_str());
        }
    }
    ScopedFileRemover(const ScopedFileRemover &) = delete;
    ScopedFileRemover &operator=(const ScopedFileRemover &) = delete;
    ScopedFileRemover(ScopedFileRemover &&) = delete;
    ScopedFileRemover &operator=(ScopedFileRemover &&) = delete;
};

struct XmlReaderGuard
{
    xmlTextReaderPtr reader = nullptr;
    explicit XmlReaderGuard(xmlTextReaderPtr r) : reader(r)
    {
    }
    ~XmlReaderGuard()
    {
        if (reader)
        {
            xmlFreeTextReader(reader);
        }
    }
    XmlReaderGuard(const XmlReaderGuard &) = delete;
    XmlReaderGuard &operator=(const XmlReaderGuard &) = delete;
};

SQLite::Statement &getOrPrepareGroupUpdateStmt(
    std::unordered_map<std::string, std::unique_ptr<SQLite::Statement>, StringHash, std::equal_to<>> &cache,
    SQLite::Database &db, const std::string &columnName)
{
    auto it = cache.find(columnName);
    if (it == cache.end())
    {
        it = cache
                 .try_emplace(
                     columnName,
                     std::make_unique<SQLite::Statement>(
                         db, std::format("UPDATE KanjiVG_group SET {}=? WHERE groupID=? AND groupNUM=?;", columnName)))
                 .first;
    }
    return *it->second;
}

void processGroupElement(
    const std::unordered_map<std::string, std::string, StringHash, std::equal_to<>> &attributes,
    SQLite::Statement &insertGroupStmt,
    std::unordered_map<std::string, std::unique_ptr<SQLite::Statement>, StringHash, std::equal_to<>> &groupUpdateStmts,
    SQLite::Database &db)
{
    auto idIt = attributes.find("id");
    if (idIt == attributes.end())
    {
        return;
    }

    std::string normalizedId = normalizeGroupId(idIt->second);
    if (normalizedId.empty())
    {
        return;
    }

    uint32_t groupNumber = extractGroupNumber(normalizedId);
    std::string groupId = normalizedId.substr(0, normalizedId.find('-'));
    if (groupId.empty())
    {
        return;
    }

    insertGroupStmt.clearBindings();
    bindOptional(insertGroupStmt, 1, groupId);
    insertGroupStmt.bind(2, static_cast<int32_t>(groupNumber));
    insertGroupStmt.exec();
    insertGroupStmt.reset();

    for (const auto &[attrName, attrValue] : attributes)
    {
        if (attrName == "id" || !GROUP_ATTRIBUTE_COLUMNS.contains(attrName))
        {
            continue;
        }
        SQLite::Statement &stmt = getOrPrepareGroupUpdateStmt(groupUpdateStmts, db, attrName);
        stmt.clearBindings();
        bindOptional(stmt, 1, attrValue);
        bindOptional(stmt, 2, groupId);
        stmt.bind(3, static_cast<int32_t>(groupNumber));
        stmt.exec();
        stmt.reset();
    }
}

void processPathElement(const std::unordered_map<std::string, std::string, StringHash, std::equal_to<>> &attributes,
                        SQLite::Statement &insertStrokeStmt)
{
    auto idIt = attributes.find("id");
    if (idIt == attributes.end())
    {
        return;
    }

    std::string strokeId = normalizeStrokeId(idIt->second);
    if (strokeId.empty())
    {
        return;
    }

    auto typeIt = attributes.find("type");
    std::string type = (typeIt != attributes.end()) ? typeIt->second : std::string();
    auto dIt = attributes.find("d");
    std::string d = (dIt != attributes.end()) ? dIt->second : std::string();

    insertStrokeStmt.clearBindings();
    bindOptional(insertStrokeStmt, 1, strokeId);
    bindOptional(insertStrokeStmt, 2, type);
    bindOptional(insertStrokeStmt, 3, d);
    insertStrokeStmt.exec();
    insertStrokeStmt.reset();
}
} // namespace

std::unique_ptr<KanjiVgDictCompilerV2> KanjiVgDictCompilerV2::Create(const std::string &filename)
{
    RECORD_CALL();
    if (filename.empty())
    {
        return std::make_unique<KanjiVgDictCompilerV2>(getTempFileName());
    }
    return std::make_unique<KanjiVgDictCompilerV2>(filename);
}

KanjiVgDictCompilerV2::KanjiVgDictCompilerV2(const std::string &filename) : BaseDictCompiler(filename)
{
    RECORD_CALL();
}

KanjiVgDictCompilerV2::~KanjiVgDictCompilerV2()
{
    RECORD_CALL();
    LOG_DEBUG("Closing the dictionary KanjiVG\n");
    (void)std::remove(getSelfFileNameRef().c_str());
}

std::string KanjiVgDictCompilerV2::getSelfName() const
{
    RECORD_CALL();
    return DICT_NAME;
}

bool KanjiVgDictCompilerV2::drop()
{
    RECORD_CALL();
    using enum TableName;
    base_->dropTable(SQLBuilder::TableNameToString(KanjiVG).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(KanjiVG_group).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(KanjiVG_stroke).c_str());
    return true;
}

bool KanjiVgDictCompilerV2::createTables()
{
    RECORD_CALL();
    using enum TableName;
    if (!drop())
    {
        return false;
    }

    try
    {
        std::string create;
        for (const TableName &table : {KanjiVG, KanjiVG_group, KanjiVG_stroke})
        {
            create += SQLBuilder::CreateTableQuery(table) + '\n';
        }
        LOG_DEBUG("Creating tables\n{}\n", create);
        base_->getDatabase()->exec(create);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return false;
    }
    return true;
}

bool KanjiVgDictCompilerV2::prepareStatements()
{
    RECORD_CALL();
    try
    {
        const auto dbHandle = base_->getDatabase();
        auto &db = *dbHandle;
        insertKanjiStmt_ = std::make_unique<SQLite::Statement>(db, "INSERT INTO KanjiVG(KVG,SVG) VALUES (?,?)");
        insertGroupStmt_ =
            std::make_unique<SQLite::Statement>(db, "INSERT INTO KanjiVG_group(groupID,groupNUM) VALUES (?,?)");
        insertStrokeStmt_ =
            std::make_unique<SQLite::Statement>(db, "INSERT INTO KanjiVG_stroke(strokeID,type,d) VALUES (?,?,?)");
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        clearStatements();
        return false;
    }
    return true;
}

void KanjiVgDictCompilerV2::clearStatements()
{
    RECORD_CALL();
    insertKanjiStmt_.reset();
    insertGroupStmt_.reset();
    insertStrokeStmt_.reset();
    groupUpdateStatements_.clear();
}

SQLite::Statement &KanjiVgDictCompilerV2::prepareGroupUpdateStatement(const std::string &columnName)
{
    return getOrPrepareGroupUpdateStmt(groupUpdateStatements_, *base_->getDatabase(), columnName);
}

std::string KanjiVgDictCompilerV2::file2base64(const std::string &filename) const
{
    RECORD_CALL();
    std::string unpackedFilename = filenameVG_ + ".unpacked";
    if (auto extractor =
            std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::ZIP, filenameVG_);
        !extractor->extract(filename, unpackedFilename))
    {
        LOG_DEBUG("Could not extract file {}\n", filename);
        (void)std::remove(unpackedFilename.c_str());
        return std::string();
    }
    std::ifstream ifs(unpackedFilename, std::ios::binary);
    std::string svgData((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    std::string data64 = base64_encode(svgData.data(), svgData.size());
    (void)std::remove(unpackedFilename.c_str());
    return data64;
}

void KanjiVgDictCompilerV2::updateGraphics(const std::string &kanjiId)
{
    RECORD_CALL();
    auto underscorePos = kanjiId.find('_');
    std::string vgId = underscorePos == std::string::npos ? kanjiId : kanjiId.substr(underscorePos + 1);
    currentID_ = vgId;
    std::string svgPath = std::format("kanji/{}.svg", vgId);
    std::string encodedSvg = file2base64(svgPath);
    if (encodedSvg.empty())
    {
        throw SQLerror(std::format("Failed to open the file {}\n", svgPath));
    }

    insertKanjiStmt_->clearBindings();
    bindOptional(*insertKanjiStmt_, 1, vgId);
    bindOptional(*insertKanjiStmt_, 2, encodedSvg);
    insertKanjiStmt_->exec();
    insertKanjiStmt_->reset();
}

void KanjiVgDictCompilerV2::logProgress(uint32_t processed, uint32_t totalEstimate) const
{
    if (processed == 0)
    {
        return;
    }

    if (totalEstimate == 0)
    {
        if (processed % 500 == 0 && processed != lastProgress_)
        {
            LOG_DEBUG("Processed {} KanjiVG entries\n", processed);
            lastProgress_ = processed;
        }
        return;
    }

    auto progress = static_cast<uint32_t>((processed * 100ULL) / totalEstimate);
    if (progress != lastProgress_)
    {
        lastProgress_ = progress;
        LOG_DEBUG("Progress: {}%\n", progress);
    }
}

bool KanjiVgDictCompilerV2::parseDictionary(
    const std::string &filename) // NOSONAR — complexity justified by XML streaming parse logic
{
    RECORD_CALL();
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();

    LOG_DEBUG("Loading the archive {}\n", filename);
    std::string unpackedFilename = filename + ".unpacked";
    ScopedFileRemover fileGuard{unpackedFilename};

    try
    {
        if (auto extractor =
                std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::GZ, filename);
            !extractor->extract(unpackedFilename))
        {
            LOG_DEBUG("Could not extract file {}\n", filename);
            return false;
        }

        const uint32_t totalEstimate = countKanjiEntries(unpackedFilename);
        lastProgress_ = 0;

        XmlReaderGuard readerGuard(
            xmlReaderForFile(unpackedFilename.c_str(), "UTF-8",
                             XML_PARSE_HUGE | XML_PARSE_NONET | XML_PARSE_NOBLANKS | XML_PARSE_COMPACT));
        if (!readerGuard.reader)
        {
            throw XMLerror("Failed to create XML reader");
        }
        xmlTextReaderPtr reader = readerGuard.reader;

        bool inKanji = false;
        uint32_t processedEntries = 0;
        std::vector<std::string> elementStack;
        elementStack.reserve(16);

        auto handleEnd = [&](std::string_view name)
        {
            if (name == "kanji" && inKanji)
            {
                inKanji = false;
                ++processedEntries;
                logProgress(processedEntries, totalEstimate);
                // A cancel has to be noticed HERE. The download half honours it
                // - sliced back-off sleeps, an abort callback on the transfer -
                // but once parsing began nothing asked again, and this is the
                // longest parse we have. Checked between entries, so the throw
                // lands between two complete kanji and the transaction rolls
                // the partial import back (field report, 2026-09-06).
                if (DictManagement::cancelledDuringImport(processedEntries, 64))
                {
                    throw XMLerror("KanjiVG import cancelled");
                }
            }
            if (!elementStack.empty())
            {
                elementStack.pop_back();
            }
        };

        int32_t ret = 0;
        for (ret = xmlTextReaderRead(reader); ret == 1; ret = xmlTextReaderRead(reader))
        {
            const int32_t nodeType = xmlTextReaderNodeType(reader);
            if (nodeType == XML_READER_TYPE_END_ELEMENT)
            {
                handleEnd(getLocalName(reader));
                continue;
            }
            if (nodeType != XML_READER_TYPE_ELEMENT)
            {
                continue;
            }

            std::string name = getLocalName(reader);
            elementStack.emplace_back(name);
            auto attributes = readAttributes(reader);

            if (name == "kanji")
            {
                inKanji = true;
                if (auto it = attributes.find("id"); it != attributes.end())
                {
                    updateGraphics(it->second);
                }
            }
            else if (inKanji && name == "g")
            {
                processGroupElement(attributes, *insertGroupStmt_, groupUpdateStatements_, *base_->getDatabase());
            }
            else if (inKanji && name == "path")
            {
                processPathElement(attributes, *insertStrokeStmt_);
            }

            if (xmlTextReaderIsEmptyElement(reader))
            {
                handleEnd(name);
            }
        }

        if (ret < 0)
        {
            throw XMLerror("Failed to parse XML stream");
        }

        std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
        LOG_DEBUG("Operation took {}s\n",
                  std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return false;
    }
    catch (const std::runtime_error &e) // NOSONAR — most specific type for this context
    {
        LOG_DEBUG("Parse error: {}\n", e.what());
        return false;
    }

    return true;
}

UpdateResult KanjiVgDictCompilerV2::compile(bool force)
{
    RECORD_CALL();
    LOG_DEBUG("Starting {}update of {}\n", force ? "forced " : "", DICT_NAME);

    auto dict = Settings::SettingsManager::get().getDictionarySettings(DICT_NAME);
    if (!force && !dict.enabled)
    {
        LOG_DEBUG("Dictionary {} is disabled\n", DICT_NAME);
        return UpdateResult::Disabled;
    }

    auto dictTime = dict.last_update;
    auto kanjiSvgUrl = dict.urls[0];
    LOG_DEBUG("Current dictionary's date: {}", dateText(dictTime));
    if (dictTime)
    {
        const time_t serverTime = urlGetDatetime(kanjiSvgUrl);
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

    if (!prepareStatements())
    {
        return UpdateResult::SQLerror;
    }

    SqlitePragmaTuner pragmaTuner(*base_->getDatabase());

    filenameVG_ = downloadURL(kanjiSvgUrl, getTempFileName(), true);
    if (filenameVG_.empty())
    {
        clearStatements();
        return UpdateResult::NetworkError;
    }

    std::string kanjiXmlUrl = dict.urls[1];
    std::string dictFile = downloadURL(kanjiXmlUrl, getTempFileName(), true);
    if (dictFile.empty())
    {
        clearStatements();
        if (!filenameVG_.empty())
        {
            (void)std::remove(filenameVG_.c_str());
        }
        return UpdateResult::NetworkError;
    }

    UpdateResult result = UpdateResult::Success;
    try
    {
        SQLite::Transaction transaction(*base_->getDatabase());
        if (!parseDictionary(dictFile))
        {
            transaction.rollback();
            result = UpdateResult::ParseError;
        }
        else
        {
            transaction.commit();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        result = UpdateResult::SQLerror;
    }

    clearStatements();
    (void)std::remove(dictFile.c_str());
    if (!filenameVG_.empty())
    {
        (void)std::remove(filenameVG_.c_str());
    }

    return result;
}
