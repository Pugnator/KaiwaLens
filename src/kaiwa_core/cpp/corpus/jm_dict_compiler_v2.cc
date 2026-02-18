#include "dicts/jm_dict_compiler_v2.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <stdexcept>

#include <SQLiteCpp/SQLiteCpp.h>
#include <libxml/xmlreader.h>

#include "dicts/jm_dict_compiler_common.hpp"
#include "dicts/sqlite_pragma_tuner.hpp"
#include "dicts/base_dict_compiler.hpp"
#include "corpus_base.hpp"
#include "dict_mgmt.hpp"
#include "error.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"
#include "settings/manager.hpp"
#include "dicts/unpacker.hpp"
#include "utils.hpp"

namespace
{
  const std::string DICT_NAME = "JMDICT";
  constexpr int XML_READER_FLAGS = XML_PARSE_HUGE | XML_PARSE_NONET | XML_PARSE_NOBLANKS | XML_PARSE_COMPACT | XML_PARSE_NOENT | XML_PARSE_DTDATTR;

  void bindOptional(SQLite::Statement &stmt, int index, const std::string &value)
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

  void appendOrAssign(std::string &target, const std::string &value)
  {
    if (target.empty())
    {
      target = value;
      return;
    }

    if (target == value)
    {
      return;
    }

    target.append("\n");
    target.append(value);
  }
}

struct JmdictCompilerV2::EntryData
{
  struct KanjiRow
  {
    std::string keb;
    std::string ke_inf;
    std::string ke_pri;
  };

  struct ReadRow
  {
    std::string reb;
    std::string re_nokanji;
    std::string re_restr;
    std::string re_inf;
    std::string re_pri;
  };

  struct SenseRow
  {
    std::string stagk;
    std::string stagr;
    std::string xref;
    std::string ant;
    std::string field;
    std::string s_inf;
    std::string lsource;
    std::string ls_lang;
    std::string ls_wasei;
    std::string ls_type;
    std::string dial;
  };

  struct GlossRow
  {
    std::string text;
    std::string lang;
    std::string gender;
    std::string type;
  };

  void reset()
  {
    entryId = 0;
    kanjiRows.clear();
    readRows.clear();
    senseRows.clear();
    glossRows.clear();
    posEntries.clear();
    miscEntries.clear();
  }

  uint32_t entryId{0};
  std::vector<KanjiRow> kanjiRows;
  std::vector<ReadRow> readRows;
  std::vector<SenseRow> senseRows;
  std::vector<GlossRow> glossRows;
  std::vector<std::string> posEntries;
  std::vector<std::string> miscEntries;
};

std::unique_ptr<JmdictCompilerV2> JmdictCompilerV2::Create(const std::string &filename)
{
  RECORD_CALL();
  if (filename.empty())
  {
    return std::unique_ptr<JmdictCompilerV2>(new JmdictCompilerV2(getTempFileName()));
  }

  return std::unique_ptr<JmdictCompilerV2>(new JmdictCompilerV2(filename));
}

JmdictCompilerV2::JmdictCompilerV2(const std::string &filename) : BaseDictCompiler(filename)
{
  RECORD_CALL();
}

JmdictCompilerV2::~JmdictCompilerV2()
{
  RECORD_CALL();
  std::remove(getSelfFileNameRef().c_str());
}

const std::string JmdictCompilerV2::getSelfName() const
{
  RECORD_CALL();
  return DICT_NAME;
}

bool JmdictCompilerV2::drop()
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

bool JmdictCompilerV2::createTables()
{
  RECORD_CALL();
  if (!drop())
  {
    return false;
  }

  try
  {
    std::string createTablesQ;
    for (const TableName &table : {TableName::KanjiElement, TableName::ReadElement, TableName::SenseElement, TableName::POS, TableName::GLOSS, TableName::MISC})
    {
      createTablesQ += SQLBuilder::CreateTableQuery(table) + '\n';
    }
    LOG_DEBUG("Creating tables\n{}\n", createTablesQ);
    base_->getDatabase()->exec(createTablesQ);
  }
  catch (const SQLite::Exception &e)
  {
    LOG_EXCEPTION("Exception", e);
    return false;
  }

  return true;
}

bool JmdictCompilerV2::prepareStatements()
{
  RECORD_CALL();
  try
  {
    auto &db = *base_->getDatabase();
    insertKanjiStmt_ = std::make_unique<SQLite::Statement>(db, "INSERT INTO KanjiElement(entry_id,keb,ke_inf,ke_pri) VALUES (?,?,?,?)");
    insertReadStmt_ = std::make_unique<SQLite::Statement>(db, "INSERT INTO ReadElement(entry_id,reb,re_nokanji,re_restr,re_inf,re_pri) VALUES (?,?,?,?,?,?)");
    insertSenseStmt_ = std::make_unique<SQLite::Statement>(db, "INSERT INTO SenseElement(entry_id,stagk,stagr,xref,ant,field,s_inf,lsource,ls_lang,ls_wasei,ls_type,dial) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)");
    insertGlossStmt_ = std::make_unique<SQLite::Statement>(db, "INSERT INTO GLOSS(entry_id,gloss,g_lang,g_gend,g_type) VALUES (?,?,?,?,?)");
    insertPosStmt_ = std::make_unique<SQLite::Statement>(db, "INSERT INTO POS(pos,entry_id) VALUES (?,?)");
    insertMiscStmt_ = std::make_unique<SQLite::Statement>(db, "INSERT INTO MISC(misc,entry_id) VALUES (?,?)");
  }
  catch (const SQLite::Exception &e)
  {
    LOG_EXCEPTION("Exception", e);
    clearStatements();
    return false;
  }

  return true;
}

void JmdictCompilerV2::clearStatements()
{
  RECORD_CALL();
  insertKanjiStmt_.reset();
  insertReadStmt_.reset();
  insertSenseStmt_.reset();
  insertGlossStmt_.reset();
  insertPosStmt_.reset();
  insertMiscStmt_.reset();
}

void JmdictCompilerV2::flushEntry(const EntryData &entry)
{
  RECORD_CALL();
  if (entry.entryId == 0)
  {
    return;
  }

  try
  {
    for (const auto &row : entry.kanjiRows)
    {
      insertKanjiStmt_->clearBindings();
      insertKanjiStmt_->bind(1, entry.entryId);
      bindOptional(*insertKanjiStmt_, 2, row.keb);
      bindOptional(*insertKanjiStmt_, 3, row.ke_inf);
      bindOptional(*insertKanjiStmt_, 4, row.ke_pri);
      insertKanjiStmt_->exec();
      insertKanjiStmt_->reset();
    }

    for (const auto &row : entry.readRows)
    {
      insertReadStmt_->clearBindings();
      insertReadStmt_->bind(1, entry.entryId);
      bindOptional(*insertReadStmt_, 2, row.reb);
      bindOptional(*insertReadStmt_, 3, row.re_nokanji);
      bindOptional(*insertReadStmt_, 4, row.re_restr);
      bindOptional(*insertReadStmt_, 5, row.re_inf);
      bindOptional(*insertReadStmt_, 6, row.re_pri);
      insertReadStmt_->exec();
      insertReadStmt_->reset();
    }

    for (const auto &row : entry.senseRows)
    {
      insertSenseStmt_->clearBindings();
      insertSenseStmt_->bind(1, entry.entryId);
      bindOptional(*insertSenseStmt_, 2, row.stagk);
      bindOptional(*insertSenseStmt_, 3, row.stagr);
      bindOptional(*insertSenseStmt_, 4, row.xref);
      bindOptional(*insertSenseStmt_, 5, row.ant);
      bindOptional(*insertSenseStmt_, 6, row.field);
      bindOptional(*insertSenseStmt_, 7, row.s_inf);
      bindOptional(*insertSenseStmt_, 8, row.lsource);
      bindOptional(*insertSenseStmt_, 9, row.ls_lang);
      bindOptional(*insertSenseStmt_, 10, row.ls_wasei);
      bindOptional(*insertSenseStmt_, 11, row.ls_type);
      bindOptional(*insertSenseStmt_, 12, row.dial);
      insertSenseStmt_->exec();
      insertSenseStmt_->reset();
    }

    for (const auto &row : entry.glossRows)
    {
      insertGlossStmt_->clearBindings();
      insertGlossStmt_->bind(1, entry.entryId);
      bindOptional(*insertGlossStmt_, 2, row.text);
      const std::string lang = row.lang.empty() ? "eng" : row.lang;
      insertGlossStmt_->bind(3, lang);
      bindOptional(*insertGlossStmt_, 4, row.gender);
      bindOptional(*insertGlossStmt_, 5, row.type);
      insertGlossStmt_->exec();
      insertGlossStmt_->reset();
    }

    for (const auto &pos : entry.posEntries)
    {
      insertPosStmt_->clearBindings();
      bindOptional(*insertPosStmt_, 1, pos);
      insertPosStmt_->bind(2, entry.entryId);
      insertPosStmt_->exec();
      insertPosStmt_->reset();
    }

    for (const auto &misc : entry.miscEntries)
    {
      insertMiscStmt_->clearBindings();
      bindOptional(*insertMiscStmt_, 1, misc);
      insertMiscStmt_->bind(2, entry.entryId);
      insertMiscStmt_->exec();
      insertMiscStmt_->reset();
    }
  }
  catch (const SQLite::Exception &e)
  {
    LOG_EXCEPTION("Exception", e);
    throw;
  }
}

namespace
{
  struct TableValidationRule
  {
    const char *tableName;
    const char *columnName;
    bool requireNonEmptyText;
  };
}

bool JmdictCompilerV2::validatePopulatedTables() const
{
  RECORD_CALL();
  static constexpr std::array<TableValidationRule, 6> kValidationRules = {
      TableValidationRule{"KanjiElement", "keb", true},
      TableValidationRule{"ReadElement", "reb", true},
      TableValidationRule{"SenseElement", "entry_id", false},
      TableValidationRule{"GLOSS", "gloss", true},
      TableValidationRule{"POS", "pos", true},
      TableValidationRule{"MISC", "misc", true}};

  try
  {
    auto &database = *base_->getDatabase();
    for (const auto &rule : kValidationRules)
    {
      std::string query = "SELECT COUNT(*) FROM ";
      query.append(rule.tableName);
      if (rule.requireNonEmptyText)
      {
        query.append(" WHERE ");
        query.append(rule.columnName);
        query.append(" IS NOT NULL AND LENGTH(TRIM(");
        query.append(rule.columnName);
        query.append(")) > 0");
      }

      SQLite::Statement statement(database, query);
      if (!statement.executeStep())
      {
        Log::get().log(TraceSeverity::error, "JMdict validation query failed for table {}", rule.tableName);
        return false;
      }

      const auto count = statement.getColumn(0).getInt64();
      if (count == 0)
      {
        Log::get().log(TraceSeverity::error, "JMdict validation failed: column {} in table {} is empty", rule.columnName, rule.tableName);
        return false;
      }
    }
  }
  catch (const SQLite::Exception &e)
  {
    LOG_EXCEPTION("Exception", e);
    return false;
  }

  return true;
}

void JmdictCompilerV2::logProgress(uint32_t entriesProcessed, uint32_t totalEstimate) const
{
  if (entriesProcessed == 0)
  {
    return;
  }

  if (totalEstimate == 0)
  {
    if (entriesProcessed % 1000 == 0)
    {
      LOG_DEBUG("Processed {} JMdict entries\n", entriesProcessed);
    }
    return;
  }

  const uint32_t progress = static_cast<uint32_t>((entriesProcessed * 100ULL) / totalEstimate);
  static uint32_t lastLogged = 0;
  if (progress != lastLogged)
  {
    lastLogged = progress;
    LOG_DEBUG("Progress: {}%\n", progress);
  }
}

namespace
{
  uint32_t countEntries(const std::string &unpackedFilename)
  {
    xmlTextReaderPtr reader = xmlReaderForFile(unpackedFilename.c_str(), "UTF-8", XML_READER_FLAGS);
    if (!reader)
    {
      return 0;
    }

    uint32_t total = 0;
    int ret = xmlTextReaderRead(reader);
    while (ret == 1)
    {
      if (Jmdict::isStart(reader, "entry"))
      {
        ++total;
      }
      ret = xmlTextReaderRead(reader);
    }
    xmlFreeTextReader(reader);
    return total;
  }
}

bool JmdictCompilerV2::parseDictionary(const std::string &filename)
{
  RECORD_CALL();
  LOG_DEBUG("Opening {} for parsing\n", filename.c_str());
  std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();

  std::string unpackedFilename = filename + ".unpacked";

  try
  {
    LOG_DEBUG("Loading the archive\n");
    auto extractor = std::make_unique<DictManagement::ArchiveExtractor>(DictManagement::ArchiveFormat::GZ, filename);
    if (!extractor->extract(unpackedFilename))
    {
      LOG_DEBUG("Could not extract file {}\n", filename);
      return false;
    }

    const uint32_t totalEstimate = countEntries(unpackedFilename);

    xmlTextReaderPtr reader = xmlReaderForFile(unpackedFilename.c_str(), "UTF-8", XML_READER_FLAGS);
    if (!reader)
    {
      std::remove(unpackedFilename.c_str());
      throw XMLerror("Failed to create XML reader");
    }

    EntryData entry;
    EntryData::KanjiRow currentKanji;
    EntryData::ReadRow currentRead;
    EntryData::SenseRow currentSense;
    EntryData::GlossRow currentGloss;

    bool inEntry = false;
    bool inKanji = false;
    bool inReading = false;
    bool inSense = false;
    bool inGloss = false;

    std::vector<std::string> elementStack;
    elementStack.reserve(16);

    uint32_t processedEntries = 0;

    auto handleEndElement = [&](const std::string &name)
    {
      if (name == "gloss" && inGloss)
      {
        entry.glossRows.push_back(currentGloss);
        inGloss = false;
      }
      else if (name == "sense" && inSense)
      {
        entry.senseRows.push_back(currentSense);
        inSense = false;
      }
      else if (name == "k_ele" && inKanji)
      {
        entry.kanjiRows.push_back(currentKanji);
        inKanji = false;
      }
      else if (name == "r_ele" && inReading)
      {
        entry.readRows.push_back(currentRead);
        inReading = false;
      }
      else if (name == "entry" && inEntry)
      {
        flushEntry(entry);
        ++processedEntries;
        logProgress(processedEntries, totalEstimate);
        inEntry = false;
        entry.reset();
      }

      if (!elementStack.empty())
      {
        elementStack.pop_back();
      }
    };

    int ret = xmlTextReaderRead(reader);
    while (ret == 1)
    {
      const int nodeType = xmlTextReaderNodeType(reader);

      if (nodeType == XML_READER_TYPE_ELEMENT)
      {
        std::string name(Jmdict::getLocalName(reader));
        elementStack.emplace_back(name);

        if (name == "entry")
        {
          inEntry = true;
          entry.reset();
        }
        else if (name == "k_ele")
        {
          inKanji = true;
          currentKanji = {};
        }
        else if (name == "r_ele")
        {
          inReading = true;
          currentRead = {};
        }
        else if (name == "sense")
        {
          inSense = true;
          currentSense = {};
        }
        else if (name == "gloss")
        {
          inGloss = true;
          currentGloss = {};
          currentGloss.lang = Jmdict::getAttribute(reader, "xml:lang");
          currentGloss.gender = Jmdict::getAttribute(reader, "g_gend");
          currentGloss.type = Jmdict::getAttribute(reader, "g_type");
          if (currentGloss.lang.empty())
          {
            currentGloss.lang = "eng";
          }
        }

        if (inSense && name == "lsource")
        {
          currentSense.ls_lang = Jmdict::getAttribute(reader, "xml:lang");
          if (currentSense.ls_lang.empty())
          {
            currentSense.ls_lang = "eng";
          }
          currentSense.ls_type = Jmdict::getAttribute(reader, "ls_type");
          currentSense.ls_wasei = Jmdict::getAttribute(reader, "ls_wasei");
        }

        if (xmlTextReaderIsEmptyElement(reader))
        {
          handleEndElement(name);
        }
      }
      else if (nodeType == XML_READER_TYPE_END_ELEMENT)
      {
        std::string name(Jmdict::getLocalName(reader));
        handleEndElement(name);
      }
      else if (nodeType == XML_READER_TYPE_TEXT || nodeType == XML_READER_TYPE_SIGNIFICANT_WHITESPACE || nodeType == XML_READER_TYPE_ENTITY_REFERENCE)
      {
        if (elementStack.empty())
        {
          ret = xmlTextReaderRead(reader);
          continue;
        }

        const std::string &currentElement = elementStack.back();
        std::string value = Jmdict::getNodeValue(reader);
        if (value.empty())
        {
          ret = xmlTextReaderRead(reader);
          continue;
        }

        if (inGloss && currentElement == "gloss")
        {
          currentGloss.text = value;
        }
        else if (inSense)
        {
          if (currentElement == "stagk")
          {
            appendOrAssign(currentSense.stagk, value);
          }
          else if (currentElement == "stagr")
          {
            appendOrAssign(currentSense.stagr, value);
          }
          else if (currentElement == "xref")
          {
            appendOrAssign(currentSense.xref, value);
          }
          else if (currentElement == "ant")
          {
            appendOrAssign(currentSense.ant, value);
          }
          else if (currentElement == "field")
          {
            appendOrAssign(currentSense.field, value);
          }
          else if (currentElement == "s_inf")
          {
            appendOrAssign(currentSense.s_inf, value);
          }
          else if (currentElement == "dial")
          {
            appendOrAssign(currentSense.dial, value);
          }
          else if (currentElement == "lsource")
          {
            appendOrAssign(currentSense.lsource, value);
          }
          else if (currentElement == "pos")
          {
            entry.posEntries.push_back(value);
          }
          else if (currentElement == "misc")
          {
            entry.miscEntries.push_back(value);
          }
        }
        else if (inKanji)
        {
          if (currentElement == "keb")
          {
            appendOrAssign(currentKanji.keb, value);
          }
          else if (currentElement == "ke_inf")
          {
            appendOrAssign(currentKanji.ke_inf, value);
          }
          else if (currentElement == "ke_pri")
          {
            appendOrAssign(currentKanji.ke_pri, value);
          }
        }
        else if (inReading)
        {
          if (currentElement == "reb")
          {
            appendOrAssign(currentRead.reb, value);
          }
          else if (currentElement == "re_nokanji")
          {
            appendOrAssign(currentRead.re_nokanji, value);
          }
          else if (currentElement == "re_restr")
          {
            appendOrAssign(currentRead.re_restr, value);
          }
          else if (currentElement == "re_inf")
          {
            appendOrAssign(currentRead.re_inf, value);
          }
          else if (currentElement == "re_pri")
          {
            appendOrAssign(currentRead.re_pri, value);
          }
        }
        else if (inEntry && currentElement == "ent_seq")
        {
          entry.entryId = static_cast<uint32_t>(std::strtoul(value.c_str(), nullptr, 10));
        }
      }

      ret = xmlTextReaderRead(reader);
    }

    if (ret < 0)
    {
      xmlFreeTextReader(reader);
      std::remove(unpackedFilename.c_str());
      throw XMLerror("Failed to parse XML stream");
    }

    xmlFreeTextReader(reader);
    std::remove(unpackedFilename.c_str());

    std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
    LOG_DEBUG("Operation took {}s\n", std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
  }
  catch (const SQLite::Exception &e)
  {
    LOG_EXCEPTION("Exception", e);
    return false;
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
    LOG_DEBUG("Memory exception: {}\n", exception.what());
    return false;
  }
  catch (const XMLerror &e)
  {
    LOG_DEBUG("XML error: {}\n", e.what());
    std::remove(unpackedFilename.c_str());
    return false;
  }

  return true;
}

UpdateResult JmdictCompilerV2::compile(bool force)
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
  const auto dictTime = dict.last_update;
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
  {
    return UpdateResult::SQLerror;
  }

  if (!prepareStatements())
  {
    return UpdateResult::SQLerror;
  }

  SqlitePragmaTuner pragmaTuner(*base_->getDatabase());

  auto dictFile = downloadURL(url, getTempFileName(), true);
  if (dictFile.empty())
  {
    std::remove(dictFile.c_str());
    clearStatements();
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
    else if (!validatePopulatedTables())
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
  std::remove(dictFile.c_str());
  return result;
}