#include <chrono>
#include <regex>
#include <format>

#include "tatoeba_dict_compiler.hpp"
#include <curl/curl.h>

#include "utils.hpp"
#include "dict_mgmt.hpp"
#include <dicts/unpacker.hpp>
#include <SQLiteCpp/SQLiteCpp.h>
#include "settings/manager.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

bool TatoebaDictCompiler::createTables()
{
  RECORD_CALL();
  if (!drop())
    return false;

  std::string createTablesQ;
  std::vector<TableName> tables = {TableName::TatoebaJPNExamples,
                                   TableName::TatoebaENGExamples,
                                   TableName::TatoebaRUSExamples,
                                   TableName::TatoebaJPNRUSLinks,
                                   TableName::TatoebaJPNENGLinks,
                                   TableName::TatoebaTranscriptions,
                                   TableName::TatoebaIndices};

  for (const TableName &table : tables)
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

bool TatoebaDictCompiler::drop()
{
  RECORD_CALL();
  base_->dropTable(SQLBuilder::TableNameToString(TableName::TatoebaJPNExamples).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TableName::TatoebaRUSExamples).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TableName::TatoebaENGExamples).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TableName::TatoebaJPNRUSLinks).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TableName::TatoebaJPNENGLinks).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TableName::TatoebaTranscriptions).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TableName::TatoebaIndices).c_str());
  return true;
}

TatoebaDictCompiler::TatoebaDictCompiler(const std::string &filename) : BaseDictCompiler(filename)
{
  RECORD_CALL();
}

std::unique_ptr<TatoebaDictCompiler> TatoebaDictCompiler::TatoebaCompilerPtr(const std::string &filename)
{
  RECORD_CALL();
  if (!filename.empty())
  {
    return std::unique_ptr<TatoebaDictCompiler>(new TatoebaDictCompiler(filename));
  }

  LOG_DEBUG("Filename is empty, using temporary filename\n");
  auto temp = getTempFileName();
  return std::unique_ptr<TatoebaDictCompiler>(new TatoebaDictCompiler(temp));
}

TatoebaDictCompiler::~TatoebaDictCompiler()
{
  RECORD_CALL();
  LOG_DEBUG("Closing the dictionary Tatoeba\n");
  std::remove(getSelfFileNameRef().c_str());
}