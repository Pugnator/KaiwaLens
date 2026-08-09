#include <format>
#include <chrono>
#include <cctype>
#include <memory>
#include <cstdlib>
#include <optional>
#include <string_view>

#include "kanji_dict_compiler.hpp"
#include "utils.hpp"
#include "dict_mgmt.hpp"
#include "xmlcontent.hpp"
#include "dicts/unpacker.hpp"
#include "logger/log.hpp"
#include "settings/manager.hpp"
#include "metrics/profiler.hpp"
#include <SQLiteCpp/SQLiteCpp.h>

namespace
{
const std::string DICT_NAME = "KANJIDICT";

bool isNumericKanjiField(std::string_view field)
{
    return field == "grade" || field == "stroke_count" || field == "freq" || field == "jlpt";
}

std::string trimWhitespace(std::string_view value)
{
    auto begin = value.begin();
    while (begin != value.end() && std::isspace(static_cast<unsigned char>(*begin)))
    {
        ++begin;
    }

    auto end = value.end();
    while (end != begin && std::isspace(static_cast<unsigned char>(*(end - 1))))
    {
        --end;
    }

    if (begin == end)
    {
        return std::string();
    }

    return std::string(begin, end);
}

std::optional<long> parseNumericField(const std::string &raw)
{
    std::string trimmed = trimWhitespace(raw);
    if (trimmed.empty())
    {
        return std::nullopt;
    }

    char *parseEnd = nullptr;
    const long parsed = std::strtol(trimmed.c_str(), &parseEnd, 10);
    if (parseEnd == trimmed.c_str() || (parseEnd != nullptr && *parseEnd != '\0'))
    {
        return std::nullopt;
    }
    return parsed;
}

std::string kanjiQuoteEscape(const std::string &line)
{
    std::string escaped;
    escaped.reserve(line.size() * 2);
    for (const char &c : line)
    {
        if ('\'' == c)
        {
            escaped += '\'';
        }
        else if ('\\' == c)
        {
            escaped += '\\';
        }
        escaped += c;
    }
    return escaped;
}

bool insertReadingRecord(SQLite::Database &db, TableName table, const std::string &reading, uint32_t kanjiID)
{
    try
    {
        SQLite::Statement stmt(
            db, std::format("INSERT INTO {}(read, kanjiID) VALUES (?, ?)", SQLBuilder::TableNameToString(table)));
        stmt.bind(1, reading);
        stmt.bind(2, kanjiID);
        stmt.exec();
        return true;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return false;
    }
}

bool insertMeaningRecord(SQLite::Database &db, const std::string &translation, const std::string &lang,
                         uint32_t kanjiID)
{
    try
    {
        SQLite::Statement stmt(db, std::format("INSERT INTO {}(translation, m_lang, kanjiID) VALUES (?, ?, ?)",
                                               SQLBuilder::TableNameToString(TableName::KanjiDictMeaning)));
        stmt.bind(1, translation);
        stmt.bind(2, lang);
        stmt.bind(3, kanjiID);
        stmt.exec();
        return true;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return false;
    }
}

bool processReadingNode(const xmlNode *rm, SQLite::Database &db, uint32_t kanjiID)
{
    xmlContent r_type(xmlGetProp(rm, reinterpret_cast<const xmlChar *>("r_type")));
    std::string content = xmlContent(xmlNodeGetContent(rm)).str();

    if (!strcmp(r_type.c_str(), "ja_kun"))
    {
        return insertReadingRecord(db, TableName::KanjiDictKun, content, kanjiID);
    }

    if (!strcmp(r_type.c_str(), "ja_on"))
    {
        return insertReadingRecord(db, TableName::KanjiDictOn, content, kanjiID);
    }

    return true;
}

bool processMeaningNode(const xmlNode *rm, SQLite::Database &db, uint32_t kanjiID)
{
    xmlContent m_lang(xmlGetProp(rm, reinterpret_cast<const xmlChar *>("m_lang")));
    std::string lang = m_lang ? m_lang.str() : "eng";
    return insertMeaningRecord(db, xmlContent(xmlNodeGetContent(rm)).str(), lang, kanjiID);
}

bool processRmGroup(xmlNode *rmgroup, SQLite::Database &db, uint32_t kanjiID)
{
    for (xmlNode *rm = rmgroup->children; rm; rm = rm->next)
    {
        if (!strcmp(_s(rm->name), "reading"))
        {
            if (!processReadingNode(rm, db, kanjiID))
            {
                return false;
            }
            continue;
        }
        if (!strcmp(_s(rm->name), "meaning") && !processMeaningNode(rm, db, kanjiID))
        {
            return false;
        }
    }
    return true;
}

std::string buildKanjiInsertQuery(const KanjiMap &kmap)
{
    if (kmap.empty())
    {
        return {};
    }

    std::string columns;
    std::string values;
    for (const auto &[column, content] : kmap)
    {
        columns += (column + ',');
        if (isNumericKanjiField(column))
        {
            auto numericValue = parseNumericField(content.str());
            values += numericValue.has_value() ? std::format("{},", numericValue.value()) : "NULL,";
            continue;
        }

        std::string s = content.str();
        values += ('\'' + kanjiQuoteEscape(s) + "',");
    }

    columns.pop_back();
    values.pop_back();

    return std::format("INSERT OR IGNORE INTO {}({}) VALUES ({})", SQLBuilder::TableNameToString(TableName::KanjiDict),
                       columns, values);
}
} // namespace

std::string KanjiDictCompiler::getSelfName() const
{
    RECORD_CALL();
    return DICT_NAME;
}

bool KanjiDictCompiler::createTables()
{
    RECORD_CALL();
    using enum TableName;
    if (!drop())
    {
        return false;
    }
    std::string createTablesQ;
    for (const TableName &table : {KanjiDict, KanjiDictMeaning, KanjiDictNanori, KanjiDictOn, KanjiDictKun})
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

bool KanjiDictCompiler::drop()
{
    RECORD_CALL();
    using enum TableName;
    base_->dropTable(SQLBuilder::TableNameToString(KanjiDict).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(KanjiDictMeaning).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(KanjiDictNanori).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(KanjiDictOn).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(KanjiDictKun).c_str());
    return true;
}

UpdateResult KanjiDictCompiler::compile(bool force)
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
    LOG_DEBUG("Current dictionary's date: {}", ctime(&dictTime));
    if (dictTime)
    {
        const time_t serverTime = urlGetDatetime(url);
        LOG_DEBUG("Server dictionary's date: {}", ctime(&serverTime));
        if (!force && dictTime >= serverTime)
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
        LOG_DEBUG("Failed to download the dictionary file\n");
        return UpdateResult::NetworkError;
    }

    SQLite::Transaction transaction(*base_->getDatabase());
    if (!parseDictionary(dict_file))
    {
        transaction.rollback();
        return UpdateResult::ParseError;
    }

    transaction.commit();
    std::remove(dict_file.c_str());
    return UpdateResult::Success;
}

void KanjiDictCompiler::character(xmlNode *entry, KanjiMap &kmap) const
{
    RECORD_CALL();
    for (xmlNode *cur_node = entry->children; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }

        if (!strcmp(NODENAME, "literal"))
        {
            kmap[NODENAME] = xmlContent(xmlNodeGetContent(cur_node));
        }
        else if (!strcmp(NODENAME, "codepoint"))
        {
            codepoint(cur_node, kmap);
        }
        else if (!strcmp(NODENAME, "radical"))
        {
            radical(cur_node, kmap);
        }
        else if (!strcmp(NODENAME, "misc"))
        {
            misc_group(cur_node, kmap);
        }
        else if (!strcmp(NODENAME, "reading_meaning"))
        {
            reading_meaning(cur_node);
        }
    }
}

void KanjiDictCompiler::misc_group(xmlNode *entry, KanjiMap &kmap) const
{
    RECORD_CALL();
    for (xmlNode *cur_node = entry->children; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }

        if (!strcmp(NODENAME, "grade"))
        {
            kmap[NODENAME] = xmlContent(xmlNodeGetContent(cur_node));
        }
        else if (!strcmp(NODENAME, "stroke_count"))
        {
            kmap[NODENAME] = xmlContent(xmlNodeGetContent(cur_node));
        }
        else if (!strcmp(NODENAME, "freq"))
        {
            kmap[NODENAME] = xmlContent(xmlNodeGetContent(cur_node));
        }
        else if (!strcmp(NODENAME, "jlpt"))
        {
            kmap[NODENAME] = xmlContent(xmlNodeGetContent(cur_node));
        }
    }
}

void KanjiDictCompiler::codepoint(xmlNode *entry, KanjiMap &kmap) const
{
    RECORD_CALL();
    for (xmlNode *cur_node = entry->children; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }
        xmlContent cp_value(xmlGetProp(cur_node, reinterpret_cast<const xmlChar *>("cp_type")));
        if (!strcmp(cp_value.c_str(), "ucs"))
        {
            kmap[NODENAME] = xmlContent(xmlNodeGetContent(cur_node));
        }
    }
}

void KanjiDictCompiler::radical(xmlNode *entry, KanjiMap &kmap) const
{
    RECORD_CALL();
    for (xmlNode *cur_node = entry->children; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }

        xmlContent rad_value(xmlGetProp(cur_node, reinterpret_cast<const xmlChar *>("rad_type")));
        if (!strcmp(rad_value.c_str(), "classical"))
        {
            kmap[NODENAME] = xmlContent(xmlNodeGetContent(cur_node));
        }
    }
}

void KanjiDictCompiler::reading_meaning(xmlNode *entry) const
{
    RECORD_CALL();
    auto &db = *base_->getDatabase();
    for (xmlNode *cur_node = entry->children; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }

        if (!strcmp(NODENAME, "nanori"))
        {
            insertReadingRecord(db, TableName::KanjiDictNanori, xmlContent(xmlNodeGetContent(cur_node)).str(), kanjiID);
            continue;
        }

        if (!strcmp(NODENAME, "rmgroup") && !processRmGroup(cur_node, db, kanjiID))
        {
            return;
        }
    }
}

void KanjiDictCompiler::iterateXmlDoc(xmlDocPtr doc)
{
    RECORD_CALL();
    if (doc == nullptr)
    {
        return;
    }
    xmlNodePtr root = xmlDocGetRootElement(doc);
    if (root == nullptr)
    {
        xmlFreeDoc(doc);
        return;
    }

    uint32_t totalNodes = 0;

    for (xmlNode *cur_node = root->children; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type == XML_ELEMENT_NODE && !strcmp(reinterpret_cast<const char *>(cur_node->name), "character"))
        {
            totalNodes++;
        }
    }

    if (!totalNodes)
    {
        LOG_DEBUG("Nothing found in the KanjiDict XML\n");
        return;
    }

    uint32_t processedNodes = 0;
    uint32_t lastLoggedProgress = 0;

    kanjiID = 1;
    for (xmlNode *cur_node = root->children; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }

        if (!strcmp(NODENAME, "character"))
        {
            KanjiMap kmap;
            character(cur_node, kmap);
            std::string sqlQuery = buildKanjiInsertQuery(kmap);
            if (sqlQuery.empty())
            {
                continue;
            }

            try
            {
                SQLite::Statement stmt(*base_->getDatabase(), sqlQuery);
                stmt.exec();
            }
            catch (const SQLite::Exception &e)
            {
                LOG_DEBUG("KanjiDict SQL exception: {} in query: {}:{}\n", e.what(), __FUNCTION__, __LINE__);
                return;
            }
            kanjiID++;
        }

        processedNodes++;
        uint32_t progress = (processedNodes * 100) / totalNodes;

        if (progress - lastLoggedProgress >= 1)
        {
            LOG_DEBUG("Progress: {}%\n", progress);
            lastLoggedProgress = progress;
        }
    }
}

bool KanjiDictCompiler::parseDictionary(const std::string &filename)
{
    RECORD_CALL();
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    LOG_DEBUG("Loading the archive\n");
    std::string unpackedFilename = filename + ".unpacked";
    try
    {
        if (auto extractor =
                std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::GZ, filename);
            !extractor->extract(unpackedFilename))
        {
            LOG_DEBUG("Could not extract file {}\n", filename);
            return false;
        }

        xmlDocPtr doc = xmlReadFile(unpackedFilename.c_str(), "UTF-8", XML_PARSE_HUGE);

        if (doc == nullptr)
        {
            std::remove(unpackedFilename.c_str());
            throw XMLerror("Failed to parse XML");
        }
        LOG_DEBUG("Opening the XML DOM\n");
        iterateXmlDoc(doc);
        xmlFreeDoc(doc);
        std::remove(unpackedFilename.c_str());
        std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
        LOG_DEBUG("Operation took {0}s\n",
                  std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
    }
    catch (const std::runtime_error &e) // NOSONAR — most specific type for this context
    {
        LOG_DEBUG("Decompression failed: {}\n", e.what());
        std::remove(unpackedFilename.c_str());
        return false;
    }
    catch (std::bad_alloc &exception)
    {
        LOG_DEBUG("Exception: {0}\n", exception.what());
        std::remove(unpackedFilename.c_str());
        return false;
    }
    catch (const XMLerror &e)
    {
        LOG_DEBUG("XML error: {0}\n", e.what());
        std::remove(unpackedFilename.c_str());
        return false;
    }
    return true;
}

std::unique_ptr<KanjiDictCompiler> KanjiDictCompiler::KanjiDictCompilerPtr(const std::string &filename)
{
    RECORD_CALL();
    if (!filename.empty())
    {
        return std::make_unique<KanjiDictCompiler>(filename);
    }
    LOG_DEBUG("Filename is empty, using temporary filename\n");
    auto temp = getTempFileName();
    return std::make_unique<KanjiDictCompiler>(temp);
}

KanjiDictCompiler::KanjiDictCompiler(const std::string &filename) : BaseDictCompiler(filename)
{
    RECORD_CALL();
}

KanjiDictCompiler::~KanjiDictCompiler()
{
    RECORD_CALL();
    LOG_DEBUG("Closing the dictionary\n");
    std::remove(getSelfFileNameRef().c_str());
}