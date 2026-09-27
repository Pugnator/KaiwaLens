#include <charconv>
#include <chrono>
#include <cstring>
#include <functional>
#include <memory>

#include "jm_dict_compiler.hpp"
#include "utils.hpp"
#include <SQLiteCpp/SQLiteCpp.h>
#include "xmlcontent.hpp"
#include "dict_mgmt.hpp"
#include "dicts/unpacker.hpp"
#include "logger/log.hpp"
#include "settings/manager.hpp"
#include "metrics/profiler.hpp"

namespace
{
const std::string DICT_NAME = "JMDICT";
}

std::string JmdictCompiler::getSelfName() const
{
    RECORD_CALL();
    return DICT_NAME;
}

bool JmdictCompiler::createTables()
{
    RECORD_CALL();
    using enum TableName;
    if (!drop())
    {
        return false;
    }

    std::string createTablesQ;
    for (const TableName &table : {KanjiElement, ReadElement, SenseElement, POS, GLOSS, MISC})
    {
        std::string query = SQLBuilder::CreateTableQuery(table);
        createTablesQ += query + "\n";
    }
    LOG_DEBUG("Creating tables\r\n{}\n", createTablesQ);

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

bool JmdictCompiler::drop()
{
    RECORD_CALL();
    using enum TableName;
    LOG_DEBUG("Removing {}\n", DICT_NAME);
    base_->dropTable(SQLBuilder::TableNameToString(KanjiElement).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(ReadElement).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(SenseElement).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(POS).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(GLOSS).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(MISC).c_str());
    return true;
}

namespace
{

// Standalone quote-escape identical to BaseDictCompiler::quoteEscape,
// needed so anonymous-namespace helpers can build SQL value literals.
std::string escapeQuotes(std::string const &line)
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

// Build column/value INSERT from a map and execute it.
// Returns true on success or if values is empty (no-op).
bool insertMappedValues(SQLite::Database &db, const std::string &table,
                        const std::map<std::string, xmlContent, std::less<>> &values, uint32_t entryID)
{
    if (values.empty())
    {
        return true;
    }

    std::string columns;
    std::string vals;
    for (const auto &[column, content] : values)
    {
        std::string s = content.str();
        vals += ('\'' + escapeQuotes(s) + "\',");
        columns += (column + ',');
    }
    columns.pop_back();
    vals.pop_back();
    try
    {
        SQLite::Statement stmt(db, "INSERT INTO " + table + "(" + columns + ",entry_id) VALUES (" + vals + ",?)");
        stmt.bind(1, entryID);
        stmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return false;
    }
    return true;
}

// Insert a single parameterised column (used for POS, MISC).
bool insertSingleColumn(SQLite::Database &db, const std::string &table, const std::string &column,
                        const xmlContent &content, uint32_t entryID)
{
    try
    {
        SQLite::Statement stmt(db, "INSERT INTO " + table + "(" + column + ", entry_id) VALUES (?,?)");
        stmt.bind(1, content.str());
        stmt.bind(2, entryID);
        stmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return false;
    }
    return true;
}

// Collect known sense sub-element values from a single XML node.
void collectSenseElements(const xmlNode *cur_node, const std::initializer_list<std::string> &names,
                          std::map<std::string, xmlContent, std::less<>> &elementValues)
{
    for (auto const &name : names)
    {
        xmlContent tmp(cur_node, name);
        if (tmp)
        {
            elementValues[name] = xmlContent(cur_node, name);
        }
    }
}

/*
  Within each sense will be one or more "glosses", i.e.
  target-language words or phrases which are equivalents to the
  Japanese word. This element would normally be present, however it
  may be omitted in entries which are purely for a cross-reference.
*/
bool processGlossNode(SQLite::Database &db, const xmlNode *cur_node, uint32_t entryID)
{
    std::map<std::string, xmlContent, std::less<>> glossValues;
    xmlContent lang(xmlNodeGetLang(cur_node));
    xmlContent content(xmlNodeGetContent(cur_node));
    xmlContent g_gend(xmlGetProp(cur_node, reinterpret_cast<const xmlChar *>("g_gend")));
    xmlContent g_type(xmlGetProp(cur_node, reinterpret_cast<const xmlChar *>("g_type")));
    glossValues["g_lang"] = lang ? lang : xmlContent("eng");
    glossValues["g_gend"] = g_gend ? g_gend : xmlContent("");
    glossValues["g_type"] = g_type ? g_type : xmlContent("");
    glossValues["gloss"] = content ? content : xmlContent("");
    return insertMappedValues(db, "GLOSS", glossValues, entryID);
}

/*
  This element records the information about the source
  language(s) of a loan-word/gairaigo. If the source language is other
  than English, the language is indicated by the xml:lang attribute.
  The element value (if any) is the source word or phrase.
*/
void processLsourceNode(const xmlNode *cur_node, std::map<std::string, xmlContent, std::less<>> &elementValues)
{
    xmlContent lang(xmlNodeGetLang(cur_node));
    xmlContent content(xmlNodeGetContent(cur_node));
    elementValues["ls_lang"] = lang ? lang : xmlContent("eng");
    elementValues["lsource"] = !content.str().empty() ? content : xmlContent("");
}

} // anonymous namespace

void JmdictCompiler::senseNode(xmlNode *sense) const
{
    RECORD_CALL();
    static const std::initializer_list<std::string> senseElementsNames = {"stagk", "stagr", "xref",
                                                                          "field", "s_inf", "dial"};
    std::map<std::string, xmlContent, std::less<>> elementValues;

    for (xmlNode *cur_node = sense; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }

        collectSenseElements(cur_node, senseElementsNames, elementValues);

        auto *nodeName = _s(cur_node->name);
        if (!strcmp(nodeName, "gloss"))
        {
            if (!processGlossNode(*base_->getDatabase(), cur_node, entryID))
            {
                return;
            }
        }
        else if (!strcmp(nodeName, "lsource"))
        {
            processLsourceNode(cur_node, elementValues);
        }
        else if (!strcmp(nodeName, "pos"))
        {
            xmlContent content(xmlNodeGetContent(cur_node));
            if (!insertSingleColumn(*base_->getDatabase(), "POS", "pos", content, entryID))
            {
                return;
            }
        }
        else if (!strcmp(nodeName, "misc"))
        {
            xmlContent content(xmlNodeGetContent(cur_node));
            if (!insertSingleColumn(*base_->getDatabase(), "MISC", "misc", content, entryID))
            {
                return;
            }
        }
    }

    insertMappedValues(*base_->getDatabase(), "SenseElement", elementValues, entryID);
}

void JmdictCompiler::readNode(xmlNode *read) const
{
    RECORD_CALL();
    std::initializer_list<std::string> readElementsNames = {"reb", "re_nokanji", "re_restr", "re_inf", "re_pri"};
    std::string columns;
    std::string values;
    bool empty = true;
    for (xmlNode *cur_node = read; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }
        for (auto const &name : readElementsNames)
        {
            xmlContent content(cur_node, name);
            if (content)
            {
                empty = false;
                values += ('\'' + _q(content.str()) + "\',");
                columns += (name + ',');
            }
        }
    }
    if (empty)
    {
        return;
    }

    // Remove trailing column
    columns.pop_back();
    values.pop_back();
    try
    {
        SQLite::Statement stmt(*base_->getDatabase(),
                               "INSERT INTO ReadElement(" + columns + ",entry_id) VALUES (" + values + ",?)");
        stmt.bind(1, entryID);
        stmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return;
    }
}

void JmdictCompiler::kanjiNode(xmlNode *kanji) const
{
    RECORD_CALL();
    std::initializer_list<std::string> kanjiElementsNames = {"keb", "ke_inf", "ke_pri"};
    std::string columns;
    std::string values;
    bool empty = true;
    for (xmlNode *cur_node = kanji; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }
        for (auto const &name : kanjiElementsNames)
        {
            xmlContent content(cur_node, name);
            if (content)
            {
                empty = false;
                values += ('\'' + _q(content.str()) + "\',");
                columns += (name + ',');
            }
        }
    }
    if (empty)
    {
        return;
    }

    // Remove trailing column
    columns.pop_back();
    values.pop_back();
    try
    {
        SQLite::Statement stmt(*base_->getDatabase(),
                               "INSERT INTO KanjiElement(" + columns + ",entry_id) VALUES (" + values + ",?)");
        stmt.bind(1, entryID);
        stmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return;
    }
}

void JmdictCompiler::entryNode(xmlNode *entry)
{
    RECORD_CALL();
    for (xmlNode *cur_node = entry->children; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }

        if (!strcmp(_s(cur_node->name), "sense"))
        {
            senseNode(cur_node->children);
        }
        else if (!strcmp(_s(cur_node->name), "r_ele"))
        {
            readNode(cur_node->children);
        }
        else if (!strcmp(_s(cur_node->name), "k_ele"))
        {
            kanjiNode(cur_node->children);
        }
        else if (!strcmp(_s(cur_node->name), "ent_seq"))
        {
            xmlChar *value = xmlNodeGetContent(cur_node);
            const char *text = value != nullptr ? reinterpret_cast<const char *>(value) : "";
            uint32_t id = 0;
            const auto parsed = std::from_chars(text, text + std::strlen(text), id);
            entryID = parsed.ec == std::errc{} ? id : 0; // 0 for no number, as atoi gave
            xmlFree(value);
        }
    }
}

void JmdictCompiler::iterateXmlDoc(xmlDocPtr doc)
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
        if (cur_node->type == XML_ELEMENT_NODE && !strcmp(reinterpret_cast<const char *>(cur_node->name), "entry"))
        {
            totalNodes++;
        }
    }

    if (!totalNodes)
    {
        return;
    }

    uint32_t processedNodes = 0;
    uint32_t lastLoggedProgress = 0;
    for (xmlNode *cur_node = root->children; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }
        if (!strcmp(_s(cur_node->name), "entry"))
        {
            try
            {
                entryNode(cur_node);
            }
            catch (const SQLite::Exception &e)
            {
                LOG_DEBUG("exception: {0}\n", e.what());
            }
        }
        processedNodes++;
        uint32_t progress = (processedNodes * 100) / totalNodes;

        if (progress != lastLoggedProgress && progress - lastLoggedProgress >= 1)
        {
            LOG_DEBUG("Progress: {}%\n", progress);
            lastLoggedProgress = progress;
        }
    }
}

bool JmdictCompiler::parseDictionary(const std::string &filename)
{
    RECORD_CALL();
    LOG_DEBUG("Opening {0} for parsing\n", filename.c_str());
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

        xmlDocPtr doc = xmlReadFile(unpackedFilename.c_str(), "UTF-8",
                                    XML_PARSE_HUGE | XML_PARSE_NONET | XML_PARSE_NOBLANKS | XML_PARSE_COMPACT);

        if (doc == nullptr)
        {
            // The XMLerror handler below removes the unpacked file.
            throw XMLerror("Failed to parse XML\n");
        }
        LOG_DEBUG("Opening the XML DOM\n");
        iterateXmlDoc(doc);
        xmlFreeDoc(doc);
        std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
        LOG_DEBUG("Operation took {0}s\n",
                  std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
    }
    catch (const std::runtime_error &e) // NOSONAR — most specific type for this context
    {
        LOG_DEBUG("Decompression failed: {}\n", e.what());
        (void)std::remove(unpackedFilename.c_str());
        return false;
    }
    catch (std::bad_alloc &exception)
    {
        (void)std::remove(unpackedFilename.c_str());
        LOG_DEBUG("Memory exception: {0}\n", exception.what());
        return false;
    }
    catch (const XMLerror &e)
    {
        (void)std::remove(unpackedFilename.c_str());
        LOG_DEBUG("XML error: {0}\n", e.what());
        return false;
    }
    return true;
}

UpdateResult JmdictCompiler::compile(bool force)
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
    LOG_DEBUG("Current dictionary's date: {}", dateText(dictTime));
    if (dictTime)
    {
        const time_t serverTime = urlGetDatetime(url);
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

    auto dictFile = downloadURL(url, getTempFileName(), true);
    if (dictFile.empty())
    {
        (void)std::remove(dictFile.c_str());
        return UpdateResult::NetworkError;
    }

    SQLite::Transaction transaction(*base_->getDatabase());

    if (!parseDictionary(dictFile))
    {
        transaction.rollback();
        return UpdateResult::ParseError;
    }

    transaction.commit();
    (void)std::remove(dictFile.c_str());
    return UpdateResult::Success;
}

std::unique_ptr<JmdictCompiler> JmdictCompiler::JmdictCompilerPtr(const std::string &filename)
{
    RECORD_CALL();
    if (!filename.empty())
    {
        return std::make_unique<JmdictCompiler>(filename);
    }

    LOG_DEBUG("Filename is empty, using temporary filename\n");
    auto temp = getTempFileName();
    return std::make_unique<JmdictCompiler>(temp);
}

JmdictCompiler::JmdictCompiler(const std::string &filename) : BaseDictCompiler(filename)
{
    RECORD_CALL();
}

JmdictCompiler::~JmdictCompiler()
{
    RECORD_CALL();
    LOG_DEBUG("Closing the dictionary JMDict\n");
    (void)std::remove(getSelfFileNameRef().c_str());
}