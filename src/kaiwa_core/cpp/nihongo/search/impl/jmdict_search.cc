#include "nihongo/jmdict_search.hpp"
#include "nihongo/nihongo.hpp"
#include "nihongo/unicode_convert.hpp"
#include "search_request.hpp"
#include "kana_proc.hpp"
#include "utils.hpp"
#include <format>
#include "logger/log.hpp"
#include <regex>
#include <iostream>
#include <set>
#include <SQLiteCpp/SQLiteCpp.h>
#include "metrics/profiler.hpp"

namespace JMdictSearchStrategies
{
  std::vector<uint32_t> ReadingStrategy::search(const Search::SearchRequest &request)
  {
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*db->getDatabase(),
                                 "SELECT entry_id FROM ReadElement WHERE reb LIKE ? ORDER BY reb ASC;");

      LOG_DEBUG("Is there a reading? '{}'\n", request.getStringToSearch());
      entryIDs.bind(1, request.getStringToSearch());
      LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());
      while (entryIDs.executeStep())
      {
        uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
        result.emplace_back(posid);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<uint32_t>();
    }
    return result;
  }

  std::vector<uint32_t> KanjiStrategy::search(const Search::SearchRequest &request)
  {
    RECORD_CALL();
    LOG_DEBUG("KanjiStrategy: {}\n", request.getStringToSearch());
    std::vector<uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*db->getDatabase(),
                                 "SELECT entry_id FROM KanjiElement WHERE keb LIKE ? ORDER BY keb ASC;");

      LOG_DEBUG("Is there a writing? '{}'\n", request.getStringToSearch());
      entryIDs.bind(1, request.getStringToSearch());
      LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());
      while (entryIDs.executeStep())
      {
        uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
        result.emplace_back(posid);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<uint32_t>();
    }
    return result;
  }

  std::vector<uint32_t> GlossaryStrategy::search(const Search::SearchRequest &request)
  {
    RECORD_CALL();
    LOG_DEBUG("GlossaryStrategy: {}\n", request.getStringToSearch());
    std::vector<uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*db->getDatabase(),
                                 "SELECT entry_id FROM GLOSS WHERE gloss LIKE ? AND g_lang=?");

      LOG_DEBUG("Is there a glossary? '{}'\n", request.getStringToSearch());
      entryIDs.bind(1, request.getStringToSearch());
      entryIDs.bind(2, request.getLanguage());
      LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());
      while (entryIDs.executeStep())
      {
        uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
        result.emplace_back(posid);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<uint32_t>();
    }
    return result;
  }

  std::vector<uint32_t> CompositeStrategy::search(const Search::SearchRequest &request)
  {
    RECORD_CALL();
    LOG_DEBUG("JM dict SearchRequest: {}\n", request.getStringToSearch());
    std::set<uint32_t> uniqueResults;
    for (const auto &strategy : strategies)
    {
      LOG_DEBUG("Strategy: {}\n", strategy->name());
      auto ids = strategy->search(request);
      uniqueResults.insert(ids.begin(), ids.end());
    }
    LOG_DEBUG("Unique results: {}\n", uniqueResults.size());
    return std::vector<uint32_t>(uniqueResults.begin(), uniqueResults.end());
  }
}

namespace Search
{
  std::vector<uint32_t> JmdictSearch::search(SearchRequest::Ptr request)
  {
    RECORD_CALL();
    std::vector<std::shared_ptr<SearchStrategy>> strategies;

    if (request->shouldSearchInReading())
    {
      strategies.push_back(std::make_shared<JMdictSearchStrategies::ReadingStrategy>(base_));
    }
    if (request->shouldSearchInKanji())
    {
      strategies.push_back(std::make_shared<JMdictSearchStrategies::KanjiStrategy>(base_));
    }
    if (request->shouldSearchInGlossary())
    {
      strategies.push_back(std::make_shared<JMdictSearchStrategies::GlossaryStrategy>(base_));
    }

    auto strategy = std::make_shared<JMdictSearchStrategies::CompositeStrategy>(strategies.begin(), strategies.end());
    return strategy->search(*request);
  }

  std::vector<uint32_t> JmdictSearch::cross_refs_by_id(uint32_t origId)
  {
    RECORD_CALL();
    std::vector<uint32_t> result;

    try
    {
      SQLite::Statement xrefList(*base_->getDatabase(), "SELECT xref FROM SenseElement WHERE entry_id=? COLLATE NOCASE;");
      xrefList.bind(1, origId);

      while (xrefList.executeStep())
      {
        uint32_t targetId = xrefList.getColumn("xref").getInt();
        result.emplace_back(targetId);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<uint32_t>();
    }

    return result;
  }

  std::vector<std::string> JmdictSearch::gloss_by_id(uint32_t id)
  {
    RECORD_CALL();
    std::vector<std::string> result;
    // TODO: add language support
    const std::string lang = "eng";
    try
    {
      SQLite::Statement glossList(*base_->getDatabase(), "SELECT DISTINCT gloss FROM GLOSS WHERE entry_id=? AND g_lang=? ORDER BY gloss COLLATE NOCASE ASC;");
      glossList.bind(1, id);
      glossList.bind(2, lang);
      while (glossList.executeStep())
      {
        std::string gloss = glossList.getColumn("gloss");
        result.emplace_back(gloss);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> JmdictSearch::kanji_by_id(uint32_t id)
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT keb FROM KanjiElement WHERE entry_id=? COLLATE NOCASE;");
      entryIDs.bind(1, id);
      while (entryIDs.executeStep())
      {
        std::string id = entryIDs.getColumn("keb");
        result.emplace_back(id);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> JmdictSearch::read_by_id(uint32_t id)
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT reb FROM ReadElement WHERE entry_id=? COLLATE NOCASE;");
      entryIDs.bind(1, id);
      while (entryIDs.executeStep())
      {
        std::string id = entryIDs.getColumn("reb");
        result.emplace_back(id);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> JmdictSearch::misc_by_id(uint32_t id)
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT misc FROM MISC WHERE entry_id=? ORDER BY misc ASC;");
      entryIDs.bind(1, id);
      while (entryIDs.executeStep())
      {
        std::string id = entryIDs.getColumn("misc");
        result.emplace_back(id);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> JmdictSearch::pos_by_id(uint32_t id)
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT DISTINCT pos FROM POS WHERE entry_id=? ORDER BY pos ASC;");
      entryIDs.bind(1, id);
      while (entryIDs.executeStep())
      {
        std::string id = entryIDs.getColumn("pos");
        result.emplace_back(id);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    // std::sort(result.begin(), result.end());
    // result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
  }

  std::vector<std::string> JmdictSearch::sense_info_by_id(uint32_t id)
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT s_inf FROM SenseElement WHERE entry_id=? ORDER BY s_inf ASC;");
      entryIDs.bind(1, id);
      while (entryIDs.executeStep())
      {
        std::string id = entryIDs.getColumn("s_inf");
        result.emplace_back(id);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> JmdictSearch::misc_list()
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement misclist(*base_->getDatabase(), "SELECT DISTINCT misc FROM MISC WHERE misc != \"\" ORDER BY misc ASC;");
      while (misclist.executeStep())
      {
        std::string misc = misclist.getColumn("misc");
        result.emplace_back(misc);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> JmdictSearch::pos_list()
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement poslist(*base_->getDatabase(), "SELECT DISTINCT pos FROM POS WHERE pos != \"\" ORDER BY pos ASC;");
      while (poslist.executeStep())
      {
        std::string pos = poslist.getColumn("pos");
        result.emplace_back(pos);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> JmdictSearch::fields_list()
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement fieldlist(*base_->getDatabase(),
                                  "SELECT DISTINCT field FROM SenseElement WHERE field != \"\" ORDER BY field ASC;");
      while (fieldlist.executeStep())
      {
        std::string field = fieldlist.getColumn("field");
        result.emplace_back(field);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> JmdictSearch::dialect_list()
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement diallist(*base_->getDatabase(),
                                 "SELECT DISTINCT dial FROM SenseElement WHERE dial != \"\" ORDER BY dial ASC;");
      while (diallist.executeStep())
      {
        std::string dial = diallist.getColumn("dial");
        result.emplace_back(dial);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<uint32_t> JmdictSearch::id_by_field(const std::string &field)
  {
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT entry_id FROM SenseElement WHERE field=? COLLATE NOCASE;");

      // entryIDs.bind(1, field);
      entryIDs.bind(1, field);

      while (entryIDs.executeStep())
      {
        uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
        result.emplace_back(posid);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<uint32_t>();
    }
    return result;
  }

  std::vector<uint32_t> JmdictSearch::id_by_pos(const std::string &field)
  {
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT entry_id FROM POS WHERE pos=? COLLATE NOCASE;");
      entryIDs.bind(1, field);

      while (entryIDs.executeStep())
      {
        uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
        result.emplace_back(posid);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<uint32_t>();
    }
    return result;
  }

  std::vector<uint32_t> JmdictSearch::id_by_kanji(const std::string &word)
  {
    RECORD_CALL();
    LOG_DEBUG("Kanji search: {}\n", word);
    std::vector<uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT entry_id FROM KanjiElement WHERE keb=? COLLATE NOCASE;");
      entryIDs.bind(1, word);            
      while (entryIDs.executeStep())
      {
        uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
        result.emplace_back(posid);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<uint32_t>();
    }
    return result;
  }

  std::vector<uint32_t> JmdictSearch::id_by_reading(const std::string &word)
  {
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT entry_id FROM ReadElement WHERE reb=? COLLATE NOCASE;");
      entryIDs.bind(1, word);      

      while (entryIDs.executeStep())
      {
        uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
        result.emplace_back(posid);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<uint32_t>();
    }
    return result;
  }

  std::vector<uint32_t> JmdictSearch::id_by_glossary(const std::string &word)
  {
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT entry_id FROM GLOSS WHERE gloss=? AND g_lang=? COLLATE NOCASE;");
      entryIDs.bind(1, word);
      entryIDs.bind(2, "eng");      

      while (entryIDs.executeStep())
      {
        uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
        result.emplace_back(posid);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<uint32_t>();
    }
    return result;
  }

  std::vector<uint32_t> JmdictSearch::id_by_misc(const std::string &misc)
  {
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT entry_id FROM MISC WHERE misc=? COLLATE NOCASE;");
      entryIDs.bind(1, misc);

      while (entryIDs.executeStep())
      {
        uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
        result.emplace_back(posid);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<uint32_t>();
    }
    return result;
  }

  std::vector<uint32_t> JmdictSearch::id_by_dialect(const std::string &dial)
  {
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT entry_id FROM SenseElement WHERE dial=? COLLATE NOCASE;");
      entryIDs.bind(1, dial);

      while (entryIDs.executeStep())
      {
        uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
        result.emplace_back(posid);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<uint32_t>();
    }
    return result;
  }
}