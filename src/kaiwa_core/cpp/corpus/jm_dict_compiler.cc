#include <chrono>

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
  static const std::string DICT_NAME = "JMDICT";
}

const std::string JmdictCompiler::getSelfName() const
{
  RECORD_CALL();
  return DICT_NAME;
}

bool JmdictCompiler::createTables()
{
  RECORD_CALL();
  if (!drop())
    return false;

  std::string createTablesQ;
  for (const TableName &table : {TableName::KanjiElement, TableName::ReadElement, TableName::SenseElement, TableName::POS, TableName::GLOSS, TableName::MISC})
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
  LOG_DEBUG("Removing {}\n", DICT_NAME);
  base_->dropTable(SQLBuilder::TableNameToString(TableName::KanjiElement).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TableName::ReadElement).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TableName::SenseElement).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TableName::POS).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TableName::GLOSS).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TableName::MISC).c_str());
  return true;
}

void JmdictCompiler::senseNode(xmlNode *sense) const
{
  RECORD_CALL();
  std::initializer_list<std::string> senseElementsNames = {"stagk", "stagr", "xref", "field", "s_inf", "dial"};
  std::map<std::string, xmlContent> elementValues;

  for (xmlNode *cur_node = sense; cur_node; cur_node = cur_node->next)
  {
    if (cur_node->type != XML_ELEMENT_NODE)
    {
      continue;
    }
    for (auto const &name : senseElementsNames)
    {
      xmlContent tmp(cur_node, name);
      if (tmp)
      {
        elementValues[name] = xmlContent(cur_node, name);
      }
    }
    /*
      Within each sense will be one or more "glosses", i.e.
      target-language words or phrases which are equivalents to the
      Japanese word. This element would normally be present, however it
      may be omitted in entries which are purely for a cross-reference.
    */
    if (!strcmp(_s(cur_node->name), "gloss"))
    {
      std::map<std::string, xmlContent> glossValues;
      xmlContent lang(xmlNodeGetLang(cur_node));
      xmlContent content(xmlNodeGetContent(cur_node));
      xmlContent g_gend = xmlGetProp(cur_node, reinterpret_cast<const xmlChar *>("g_gend"));
      xmlContent g_type = xmlGetProp(cur_node, reinterpret_cast<const xmlChar *>("g_type"));
      glossValues["g_lang"] = lang ? lang : xmlContent("eng");
      glossValues["g_gend"] = g_gend ? g_gend : xmlContent("");
      glossValues["g_type"] = g_type ? g_type : xmlContent("");
      glossValues["gloss"] = content ? content : xmlContent("");
      std::string columns, values;
      for (auto const &g : glossValues)
      {
        std::string s = g.second;
        values += ('\'' + _q(s) + "\',");
        columns += (g.first + ',');
      }
      // Remove trailing column
      columns.pop_back();
      values.pop_back();
      try
      {
        SQLite::Statement glossStmt(*base_->getDatabase(), "INSERT INTO GLOSS(" + columns + ",entry_id) VALUES (" + values + ",?)");
        glossStmt.bind(1, entryID);
        glossStmt.exec();
      }
      catch (const SQLite::Exception &e)
      {
        LOG_EXCEPTION("Exception", e);
        return;
      }
    }

    /*
    This element records the information about the source
    language(s) of a loan-word/gairaigo. If the source language is other
    than English, the language is indicated by the xml:lang attribute.
    The element value (if any) is the source word or phrase.
   */
    else if (!strcmp(_s(cur_node->name), "lsource"))
    {
      xmlContent lang = xmlNodeGetLang(cur_node);
      xmlContent content = xmlNodeGetContent(cur_node);
      elementValues["ls_lang"] = lang ? lang : xmlContent("eng");
      elementValues["lsource"] = !content.str().empty() ? content : xmlContent("");
    }
    else if (!strcmp(_s(cur_node->name), "pos"))
    {
      xmlContent content = xmlNodeGetContent(cur_node);
      try
      {
        SQLite::Statement posStmt(*base_->getDatabase(), "INSERT INTO POS(pos, entry_id) VALUES (?,?)");
        posStmt.bind(1, content);
        posStmt.bind(2, entryID);
        posStmt.exec();
      }
      catch (const SQLite::Exception &e)
      {
        LOG_EXCEPTION("Exception", e);
        return;
      }
    }
    else if (!strcmp(_s(cur_node->name), "misc"))
    {
      xmlContent content = xmlNodeGetContent(cur_node);
      try
      {
        SQLite::Statement miscStmt(*base_->getDatabase(), "INSERT INTO MISC(misc, entry_id) VALUES (?,?)");
        miscStmt.bind(1, content);
        miscStmt.bind(2, entryID);
        miscStmt.exec();
      }
      catch (const SQLite::Exception &e)
      {
        LOG_EXCEPTION("Exception", e);
        return;
      }
    }
  }

  if (elementValues.empty())
  {
    return;
  }

  std::string columns, values;
  for (auto const &m : elementValues)
  {
    std::string s = m.second;
    values += ('\'' + _q(s) + "\',");
    columns += (m.first + ',');
  }
  // Remove trailing column
  columns.pop_back();
  values.pop_back();
  try
  {
    SQLite::Statement stmt(*base_->getDatabase(), "INSERT INTO SenseElement(" + columns + ",entry_id) VALUES (" + values + ",?)");
    stmt.bind(1, entryID);
    stmt.exec();
  }
  catch (const SQLite::Exception &e)
  {
    LOG_EXCEPTION("Exception", e);
    return;
  }
}

void JmdictCompiler::readNode(xmlNode *read) const
{
  RECORD_CALL();
  xmlNode *cur_node = nullptr;
  std::initializer_list<std::string> readElementsNames = {"reb", "re_nokanji", "re_restr", "re_inf", "re_pri"};
  std::string columns, values;
  bool empty = true;
  for (cur_node = read; cur_node; cur_node = cur_node->next)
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
        values += ('\'' + _q(content) + "\',");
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
    SQLite::Statement stmt(*base_->getDatabase(), "INSERT INTO ReadElement(" + columns + ",entry_id) VALUES (" + values + ",?)");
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
  std::string columns, values;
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
        values += ('\'' + _q(content) + "\',");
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
    SQLite::Statement stmt(*base_->getDatabase(), "INSERT INTO KanjiElement(" + columns + ",entry_id) VALUES (" + values + ",?)");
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
      entryID = atoi(reinterpret_cast<char *>(value));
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
    auto extractor = std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::GZ, filename);
    if (!extractor->extract(unpackedFilename))
    {
      LOG_DEBUG("Could not extract file {}\n", filename);
      return false;
    }

    xmlDocPtr doc = xmlReadFile(unpackedFilename.c_str(), "UTF-8", XML_PARSE_HUGE | XML_PARSE_NONET | XML_PARSE_NOBLANKS | XML_PARSE_COMPACT);

    if (doc == nullptr)
    {
      throw XMLerror("Failed to parse XML\n");
      std::remove(unpackedFilename.c_str());
    }
    LOG_DEBUG("Opening the XML DOM\n");
    iterateXmlDoc(doc);
    xmlFreeDoc(doc);
    std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
    LOG_DEBUG("Operation took {0}s\n", std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
  }
  catch (const std::runtime_error &e)
  {
    LOG_DEBUG("Decompression failed: {}\n", e.what());
    std::remove(unpackedFilename.c_str());
    return false;
  }
  catch (std::bad_alloc &exception)
  {
    std::remove(unpackedFilename.c_str());
    LOG_DEBUG("Memory exception: {0}\n", exception.what());
    return false;
  }
  catch (const XMLerror &e)
  {
    std::remove(unpackedFilename.c_str());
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
  LOG_DEBUG("Current dictionary's date: {}", ctime(&dictTime));
  if (dictTime)
  {
    const time_t serverTime = urlGetDatetime(url);
    LOG_DEBUG("Server dictionary's date: {}", ctime(&serverTime));
    if (!force && dictTime <= serverTime)
    {
      LOG_DEBUG("Up to date\n");
      return UpdateResult::NoUpdateRequired;
    }
  }

  LOG_DEBUG("Opening the dictionary {} as {}\n", DICT_NAME, getSelfFileNameRef());
  base_ = Nihongo::CorpusBaseFactory::create(getSelfFileNameRef());
  if (!createTables())
    return UpdateResult::SQLerror;

  auto dictFile = downloadURL(url, getTempFileName(), true);
  if (dictFile.empty())
  {
    std::remove(dictFile.c_str());
    return UpdateResult::NetworkError;
  }

  SQLite::Transaction transaction(*base_->getDatabase());

  if (!parseDictionary(dictFile))
  {
    transaction.rollback();
    return UpdateResult::ParseError;
  }

  transaction.commit();
  std::remove(dictFile.c_str());
  return UpdateResult::Success;
}

std::unique_ptr<JmdictCompiler> JmdictCompiler::JmdictCompilerPtr(const std::string &filename)
{
  RECORD_CALL();
  if (!filename.empty())
  {
    return std::unique_ptr<JmdictCompiler>(new JmdictCompiler(filename));
  }

  LOG_DEBUG("Filename is empty, using temporary filename\n");
  auto temp = getTempFileName();
  return std::unique_ptr<JmdictCompiler>(new JmdictCompiler(temp));
}

JmdictCompiler::JmdictCompiler(const std::string &filename) : BaseDictCompiler(filename), entryID(0)
{
  RECORD_CALL();
}

JmdictCompiler::~JmdictCompiler()
{
  RECORD_CALL();
  LOG_DEBUG("Closing the dictionary JMDict\n");
  std::remove(getSelfFileNameRef().c_str());
}