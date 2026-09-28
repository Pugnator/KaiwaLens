
/**
 * @class KanjiVgDictCompilerDom
 * @brief A class responsible for compiling and managing the KanjiVG dictionary.
 *
 * This class provides functionality to download, parse, and store KanjiVG data
 * into a SQLite database. It handles XML parsing, table creation, and data insertion
 * for KanjiVG entries, groups, and strokes.
 *
 * @details
 * The class interacts with external resources such as URLs for downloading KanjiVG
 * data and uses SQLite for database operations. It also supports namespace handling
 * in XML documents and provides detailed logging for debugging purposes.
 *
 * Key functionalities include:
 * - Downloading and extracting KanjiVG data.
 * - Parsing XML documents to extract KanjiVG entries, groups, and strokes.
 * - Creating and managing SQLite tables for storing KanjiVG data.
 * - Handling errors during database operations, XML parsing, and network requests.
 *
 * @note This class is designed to work with the KanjiVG dictionary format and assumes
 * specific XML structure and database schema.
 */
#include <charconv>
#include <memory>

#include "base64.hpp"
#include "error.hpp"
#include "dict_mgmt.hpp"
#include "kanji_vg_dict_compiler.hpp"
#include "dict_search.hpp"
#include "nihongo/nihongo.hpp"
#include "logger/log.hpp"
#include "xmlcontent.hpp"
#include <chrono>
#include <format>
#include "utils.hpp"
#include <dicts/unpacker.hpp>
#include <SQLiteCpp/SQLiteCpp.h>
#include "settings/manager.hpp"
#include "metrics/profiler.hpp"

namespace
{
const std::string DICT_NAME = "KANJI_VG";
}

std::string KanjiVgDictCompilerDom::getSelfName() const
{
    RECORD_CALL();
    return DICT_NAME;
}

bool KanjiVgDictCompilerDom::createTables()
{
    RECORD_CALL();
    if (!drop())
    {
        return false;
    }

    std::string createTablesQ;
    for (const TableName &table : {TableName::KanjiVG, TableName::KanjiVG_group, TableName::KanjiVG_stroke})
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

bool KanjiVgDictCompilerDom::drop()
{
    RECORD_CALL();
    using enum TableName;
    base_->dropTable(SQLBuilder::TableNameToString(KanjiVG).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(KanjiVG_group).c_str());
    base_->dropTable(SQLBuilder::TableNameToString(KanjiVG_stroke).c_str());
    return true;
}

/**
 * @brief Compiles the KanjiVG dictionary, updating its data if necessary.
 *
 * This function checks whether the dictionary needs to be updated based on
 * the last update timestamp and the server's dictionary timestamp. If an
 * update is required or forced, it downloads the necessary files, parses
 * the dictionary, and updates the database. The function ensures proper
 * transaction handling and cleans up temporary files after processing.
 *
 * @param force A boolean flag indicating whether to force the update
 *              regardless of timestamps.
 *
 * @return UpdateResult
 *         - UpdateResult::Disabled: The dictionary is disabled and no update is performed.
 *         - UpdateResult::NoUpdateRequired: The dictionary is already up-to-date.
 *         - UpdateResult::SQLerror: An error occurred while creating database tables.
 *         - UpdateResult::NetworkError: An error occurred while downloading files.
 *         - UpdateResult::ParseError: An error occurred while parsing the dictionary.
 *         - UpdateResult::Success: The dictionary was successfully updated.
 */
UpdateResult KanjiVgDictCompilerDom::compile(bool force)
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
    auto kanjiSVG = dict.urls[0];
    LOG_DEBUG("Current dictionary's date: {}", dateText(dictTime));
    if (dictTime)
    {
        const time_t serverTime = urlGetDatetime(kanjiSVG);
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

    filenameVG_ = downloadURL(kanjiSVG, getTempFileName(), true);
    if (filenameVG_.empty())
    {
        (void)std::remove(filenameVG_.c_str());
        return UpdateResult::NetworkError;
    }

    std::string kanjiXML = dict.urls[1];
    std::string dict_file = downloadURL(kanjiXML, getTempFileName(), true);
    if (dict_file.empty())
    {
        (void)std::remove(dict_file.c_str());
        return UpdateResult::NetworkError;
    }

    SQLite::Transaction transaction(*base_->getDatabase());

    if (!parseDictionary(dict_file))
    {
        transaction.rollback();
        return UpdateResult::ParseError;
    }

    transaction.commit();
    (void)std::remove(dict_file.c_str());
    (void)std::remove(filenameVG_.c_str());

    return UpdateResult::Success;
}

uint32_t getGroupID(std::string &attrib)
{
    RECORD_CALL();
    auto npos = attrib.find("-g");
    std::string id;
    if (npos != std::string::npos)
    {
        id = attrib.substr(npos + 1);
    }

    if (id.empty())
    {
        return 0;
    }

    id.erase(0, 1);
    if (id.empty())
    {
        return 0;
    }
    uint32_t result = 0;
    if (std::from_chars(id.data(), id.data() + id.size(), result).ec != std::errc())
    {
        LOG_DEBUG("Failed to convert the number {} [{}]\n", attrib, id);
    }
    return result;
}

uint32_t getStrokeID(std::string &attrib)
{
    RECORD_CALL();
    auto npos = attrib.find("-s");
    std::string id;
    if (npos != std::string::npos)
    {
        id = attrib.substr(npos + 1);
    }
    if (id.empty())
    {
        return 0;
    }
    id.erase(0, 1);
    if (id.empty())
    {
        return 0;
    }
    uint32_t result = 0;
    if (std::from_chars(id.data(), id.data() + id.size(), result).ec != std::errc())
    {
        LOG_DEBUG("Failed to convert the number {} [{}]\n", attrib, id);
    }
    return result;
}

void KanjiVgDictCompilerDom::handleStrokeGroup(xmlNode *entry) const
{
    RECORD_CALL();
    xmlContent groupID(xmlGetProp(entry, reinterpret_cast<const xmlChar *>("id")));
    std::string idstr = groupID.str();
    idstr.erase(0, 4);
    try
    {
        SQLite::Statement stmt(*base_->getDatabase(), "INSERT INTO KanjiVG_stroke (strokeID) VALUES (?);");
        stmt.bind(1, idstr);
        stmt.exec();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return;
    }

    for (xmlAttrPtr attr = entry->properties; nullptr != attr; attr = attr->next)
    {
        if (!strcmp(reinterpret_cast<const char *>(attr->name), "id"))
        {
            // We have already filled it
            continue;
        }
        xmlContent attrCtx(xmlGetProp(entry, attr->name));
        try
        {
            SQLite::Statement stmt(*base_->getDatabase(),
                                   std::format("UPDATE KanjiVG_stroke SET {}=? WHERE strokeID=?;",
                                               reinterpret_cast<const char *>(attr->name)));
            stmt.bind(1, attrCtx.str());
            stmt.bind(2, idstr);
            stmt.exec();
        }
        catch (const SQLite::Exception &e)
        {
            LOG_EXCEPTION("Exception", e);
            return;
        }
    }
}

void KanjiVgDictCompilerDom::handleKanjiGroup(xmlNode *entry, const std::string &namespaceURI)
{
    RECORD_CALL();
    for (xmlNode *cur_node = entry->children; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }

        // this is stroke SVG path entry
        if (!strcmp(_s(cur_node->name), "path"))
        {
            handleStrokeGroup(cur_node);
            continue;
        }

        // Skip everything but group entry
        if (strcmp(_s(cur_node->name), "g") != 0)
        {
            LOG_DEBUG("Skipping {}\n", _s(cur_node->name));
            continue;
        }

        xmlContent idAttr(xmlGetProp(cur_node, reinterpret_cast<const xmlChar *>("id")));
        if (idAttr.str().empty())
        {
            LOG_DEBUG("Failed to get the group ID\n");
            continue;
        }

        std::string idStr = idAttr.str();
        if (idStr.starts_with("kvg:"))
        {
            idStr = idStr.substr(4);
        }

        uint32_t groupNumber = getGroupID(idStr);
        std::string groupID = idStr.substr(0, idStr.find("-"));

        try
        {
            SQLite::Statement stmt(*base_->getDatabase(), "INSERT INTO KanjiVG_group (groupID,groupNUM) VALUES (?,?);");
            stmt.bind(1, groupID);
            stmt.bind(2, groupNumber);
            stmt.exec();
        }
        catch (const SQLite::Exception &e)
        {
            LOG_EXCEPTION("Exception", e);
            return;
        }

        for (xmlAttrPtr attr = cur_node->properties; nullptr != attr; attr = attr->next)
        {
            if (!strcmp(reinterpret_cast<const char *>(attr->name), "id"))
            {
                // We have already filled it
                continue;
            }
            xmlContent attrCtx(xmlGetProp(cur_node, attr->name));
            try
            {
                SQLite::Statement stmt(*base_->getDatabase(),
                                       std::format("UPDATE KanjiVG_group SET {}=? WHERE groupID=? AND groupNUM=?;",
                                                   reinterpret_cast<const char *>(attr->name)));
                stmt.bind(1, attrCtx.str());
                stmt.bind(2, groupID);
                stmt.bind(3, groupNumber);
                stmt.exec();
            }
            catch (const SQLite::Exception &e)
            {
                LOG_EXCEPTION("Exception", e);
                return;
            }
        }

        handleKanjiGroup(cur_node, namespaceURI);
    }
}

void KanjiVgDictCompilerDom::handleKanjiEntry(xmlNode *entry, const std::string &namespaceURI)
{
    RECORD_CALL();
    xmlContent id(xmlGetProp(entry, reinterpret_cast<const xmlChar *>("id")));
    std::string kanjiID = id.str();
    // Update kanji SVG
    updateGraphics(kanjiID);
    // Iterate groups
    for (xmlNode *cur_node = entry->children; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }

        if (!strcmp(_s(cur_node->name), "g"))
        {
            handleKanjiGroup(cur_node, namespaceURI);
        }
    }
}

/**
 * @brief Iterates through the XML document and processes KanjiVG entries.
 *
 * This function processes an XML document, specifically looking for "kanji" elements
 * within the document's root node. It counts the total number of "kanji" nodes,
 * logs progress as it processes each node, and handles each "kanji" entry using
 * the `handleKanjiEntry` method.
 *
 * @param doc Pointer to the XML document to be processed. If the document is null
 *            or has no root element, the function logs an appropriate message and returns.
 * @param namespaceURI The namespace URI to be used when processing the "kanji" entries.
 *
 * @note The function logs debug messages for various stages, including when the document
 *       is empty, when no "kanji" nodes are found, and the progress percentage during processing.
 */
void KanjiVgDictCompilerDom::iterateDoc(const xmlDoc *doc, const std::string &namespaceURI)
{
    RECORD_CALL();
    if (doc == nullptr)
    {
        LOG_DEBUG("Empty document passed\n");
        return;
    }

    xmlNodePtr root = xmlDocGetRootElement(doc);
    if (root == nullptr)
    {
        LOG_DEBUG("Empty document\n");
        return;
    }

    uint32_t totalNodesCtr = 0;

    for (xmlNode *cur_node = root->children; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type == XML_ELEMENT_NODE && !strcmp(reinterpret_cast<const char *>(cur_node->name), "kanji"))
        {
            totalNodesCtr++;
        }
    }

    if (!totalNodesCtr)
    {
        LOG_DEBUG("Nothing found in the KanjiVG XML\n");
        return;
    }

    LOG_DEBUG("Total nodes: {}\n", totalNodesCtr);

    uint32_t processedNodes = 0;
    uint32_t lastLoggedProgress = 0;

    for (xmlNode *cur_node = root->children; cur_node; cur_node = cur_node->next)
    {
        if (cur_node->type != XML_ELEMENT_NODE)
        {
            continue;
        }

        // KanjiVG kanji entry
        if (strcmp(NODENAME, "kanji") != 0)
        {
            continue;
        }

        handleKanjiEntry(cur_node, namespaceURI);

        processedNodes++;
        uint32_t progress = (processedNodes * 100) / totalNodesCtr;

        if (progress - lastLoggedProgress >= 1)
        {
            LOG_DEBUG("Progress: {}%\n", progress);
            lastLoggedProgress = progress;
        }
    }
}

bool KanjiVgDictCompilerDom::parseDictionary(const std::string &filename)
{
    RECORD_CALL();
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();

    LOG_DEBUG("Loading the archive {}\n", filename);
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
            (void)std::remove(unpackedFilename.c_str());
            throw XMLerror("Failed to parse XML");
        }
        LOG_DEBUG("Iterating the dict\n");

        const xmlNode *root = xmlDocGetRootElement(doc);
        if (xmlNsPtr *namespaces = xmlGetNsList(doc, root); namespaces)
        {
            for (xmlNsPtr *ns = namespaces; *ns; ns++)
            {
                if ((*ns)->prefix && !xmlStrcmp((*ns)->prefix, reinterpret_cast<const xmlChar *>("kvg")))
                {
                    auto namespaceURI = reinterpret_cast<const char *>((*ns)->href);
                    LOG_DEBUG("Found namespace: {}\n", namespaceURI);
                    iterateDoc(doc, namespaceURI);
                    break;
                }
            }
            xmlFree(static_cast<void *>(namespaces));
        }

        xmlFreeDoc(doc);
        (void)std::remove(unpackedFilename.c_str());
        auto end = std::chrono::steady_clock::now();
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
        LOG_DEBUG("Allocation exception: {0}\n", exception.what());
        (void)std::remove(unpackedFilename.c_str());
        return false;
    }
    catch (const XMLerror &e)
    {
        LOG_DEBUG("XML error: {0}\n", e.what());
        (void)std::remove(unpackedFilename.c_str());
        return false;
    }
    return true;
}

std::unique_ptr<KanjiVgDictCompilerDom> KanjiVgDictCompilerDom::KanjiVgDictCompilerPtr(const std::string &filename)
{
    RECORD_CALL();
    if (!filename.empty())
    {
        return std::make_unique<KanjiVgDictCompilerDom>(filename);
    }

    LOG_DEBUG("Filename is empty, using temporary filename\n");
    auto temp = getTempFileName();
    return std::make_unique<KanjiVgDictCompilerDom>(temp);
}

KanjiVgDictCompilerDom::KanjiVgDictCompilerDom(const std::string &filename) : BaseDictCompiler(filename)
{
    RECORD_CALL();
}

KanjiVgDictCompilerDom::~KanjiVgDictCompilerDom()
{
    RECORD_CALL();
    LOG_DEBUG("Closing the dictionary KanjiVG\n");
    (void)std::remove(getSelfFileNameRef().c_str());
}