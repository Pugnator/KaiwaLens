#include <chrono>
#include <memory>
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
  using enum TableName;
  if (!drop())
    return false;

  std::string createTablesQ;
  std::vector<TableName> tables = {TatoebaJPNExamples,
                                   TatoebaENGExamples,
                                   TatoebaRUSExamples,
                                   TatoebaJPNRUSLinks,
                                   TatoebaJPNENGLinks,
                                   TatoebaTranscriptions,
                                   TatoebaIndices};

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
  using enum TableName;
  base_->dropTable(SQLBuilder::TableNameToString(TatoebaJPNExamples).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TatoebaRUSExamples).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TatoebaENGExamples).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TatoebaJPNRUSLinks).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TatoebaJPNENGLinks).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TatoebaTranscriptions).c_str());
  base_->dropTable(SQLBuilder::TableNameToString(TatoebaIndices).c_str());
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
    return std::make_unique<TatoebaDictCompiler>(filename);
  }

  LOG_DEBUG("Filename is empty, using temporary filename\n");
  auto temp = getTempFileName();
  return std::make_unique<TatoebaDictCompiler>(temp);
}

TatoebaDictCompiler::~TatoebaDictCompiler()
{
  RECORD_CALL();
  LOG_DEBUG("Closing the dictionary Tatoeba\n");
  std::remove(getSelfFileNameRef().c_str());
}