#include "nihongo/unidic_search.hpp"
#include <SQLiteCpp/SQLiteCpp.h>
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

namespace Search
{
  // ========================================================================
  // Lookup Methods
  // ========================================================================

  std::vector<uint32_t> UniDicSearch::id_by_surface(const std::string &word)
  {
    RECORD_CALL();
    std::vector<uint32_t> result;

    if (word.empty()) return result;
    
    try
    {
      SQLite::Statement stmt(*base_->getDatabase(),
                             "SELECT ID FROM UniDic WHERE surface = ? ORDER BY ID ASC;");
      stmt.bind(1, word);
      
      LOG_DEBUG("UniDicSearch::id_by_surface - Looking up surface '{}'", word);
      
      while (stmt.executeStep())
      {
        uint32_t id = stmt.getColumn("ID").getInt();
        result.emplace_back(id);
      }
      
      LOG_DEBUG("UniDicSearch::id_by_surface - Found {} entries for '{}'", result.size(), word);
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::id_by_surface", e);
      return std::vector<uint32_t>();
    }
    
    return result;
  }

  std::vector<uint32_t> UniDicSearch::id_by_lemma(const std::string &lemma)
  {
    RECORD_CALL();
    std::vector<uint32_t> result;

    if (lemma.empty()) return result;
    
    try
    {
      SQLite::Statement stmt(*base_->getDatabase(),
                             "SELECT ID FROM UniDic WHERE lemma = ? ORDER BY ID ASC;");
      stmt.bind(1, lemma);
      
      LOG_DEBUG("UniDicSearch::id_by_lemma - Looking up lemma '{}'", lemma);
      
      while (stmt.executeStep())
      {
        uint32_t id = stmt.getColumn("ID").getInt();
        result.emplace_back(id);
      }
      
      LOG_DEBUG("UniDicSearch::id_by_lemma - Found {} entries for '{}'", result.size(), lemma);
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::id_by_lemma", e);
      return std::vector<uint32_t>();
    }
    
    return result;
  }

  std::vector<uint32_t> UniDicSearch::lookup(const std::string &word)
  {
    RECORD_CALL();
    std::vector<uint32_t> result;

    if (word.empty()) return result;
    
    try
    {
      // Search both surface and lemma columns (UNION for both inflected and dictionary forms)
      SQLite::Statement stmt(*base_->getDatabase(),
                             "SELECT ID FROM UniDic WHERE surface = ? OR lemma = ? ORDER BY ID ASC;");
      stmt.bind(1, word);
      stmt.bind(2, word);
      
      LOG_DEBUG("UniDicSearch::lookup - Looking up word '{}'", word);
      
      while (stmt.executeStep())
      {
        uint32_t id = stmt.getColumn("ID").getInt();
        result.emplace_back(id);
      }
      
      LOG_DEBUG("UniDicSearch::lookup - Found {} entries for '{}'", result.size(), word);
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::lookup", e);
      return std::vector<uint32_t>();
    }
    
    return result;
  }

  // ========================================================================
  // Data Accessors
  // ========================================================================

  std::string UniDicSearch::surface_by_id(uint32_t id)
  {
    RECORD_CALL();
    
    try
    {
      SQLite::Statement stmt(*base_->getDatabase(),
                             "SELECT surface FROM UniDic WHERE ID = ?;");
      stmt.bind(1, id);
      
      if (stmt.executeStep())
      {
        return stmt.getColumn("surface").getString();
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::surface_by_id", e);
    }
    
    return "";  // Empty string if not found
  }

  std::string UniDicSearch::lemma_by_id(uint32_t id)
  {
    RECORD_CALL();
    
    try
    {
      SQLite::Statement stmt(*base_->getDatabase(),
                             "SELECT lemma FROM UniDic WHERE ID = ?;");
      stmt.bind(1, id);
      
      if (stmt.executeStep())
      {
        return stmt.getColumn("lemma").getString();
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::lemma_by_id", e);
    }
    
    return "";  // Empty string if not found
  }

  std::string UniDicSearch::lemma_reading_by_id(uint32_t id)
  {
    RECORD_CALL();
    
    try
    {
      SQLite::Statement stmt(*base_->getDatabase(),
                             "SELECT lemma_reading FROM UniDic WHERE ID = ?;");
      stmt.bind(1, id);
      
      if (stmt.executeStep())
      {
        return stmt.getColumn("lemma_reading").getString();
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::lemma_reading_by_id", e);
    }
    
    return "";  // Empty string if not found
  }

  std::string UniDicSearch::pos1_by_id(uint32_t id)
  {
    RECORD_CALL();
    
    try
    {
      SQLite::Statement stmt(*base_->getDatabase(),
                             "SELECT POS1 FROM UniDic WHERE ID = ?;");
      stmt.bind(1, id);
      
      if (stmt.executeStep())
      {
        return stmt.getColumn("POS1").getString();
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::pos1_by_id", e);
    }
    
    return "";  // Empty string if not found
  }

  std::string UniDicSearch::pos2_by_id(uint32_t id)
  {
    RECORD_CALL();
    
    try
    {
      SQLite::Statement stmt(*base_->getDatabase(),
                             "SELECT POS2 FROM UniDic WHERE ID = ?;");
      stmt.bind(1, id);
      
      if (stmt.executeStep())
      {
        return stmt.getColumn("POS2").getString();
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::pos2_by_id", e);
    }
    
    return "";  // Empty string if not found
  }

  std::string UniDicSearch::pos3_by_id(uint32_t id)
  {
    RECORD_CALL();
    
    try
    {
      SQLite::Statement stmt(*base_->getDatabase(),
                             "SELECT POS3 FROM UniDic WHERE ID = ?;");
      stmt.bind(1, id);
      
      if (stmt.executeStep())
      {
        return stmt.getColumn("POS3").getString();
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::pos3_by_id", e);
    }
    
    return "";  // Empty string if not found
  }

  std::string UniDicSearch::pos4_by_id(uint32_t id)
  {
    RECORD_CALL();
    
    try
    {
      SQLite::Statement stmt(*base_->getDatabase(),
                             "SELECT POS4 FROM UniDic WHERE ID = ?;");
      stmt.bind(1, id);
      
      if (stmt.executeStep())
      {
        return stmt.getColumn("POS4").getString();
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::pos4_by_id", e);
    }
    
    return "";  // Empty string if not found
  }

  std::string UniDicSearch::conjugation_type_by_id(uint32_t id)
  {
    RECORD_CALL();
    
    try
    {
      SQLite::Statement stmt(*base_->getDatabase(),
                             "SELECT conjugation_type FROM UniDic WHERE ID = ?;");
      stmt.bind(1, id);
      
      if (stmt.executeStep())
      {
        return stmt.getColumn("conjugation_type").getString();
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::conjugation_type_by_id", e);
    }
    
    return "";  // Empty string if not found
  }

  std::string UniDicSearch::conjugation_form_by_id(uint32_t id)
  {
    RECORD_CALL();
    
    try
    {
      SQLite::Statement stmt(*base_->getDatabase(),
                             "SELECT conjugation_form FROM UniDic WHERE ID = ?;");
      stmt.bind(1, id);
      
      if (stmt.executeStep())
      {
        return stmt.getColumn("conjugation_form").getString();
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::conjugation_form_by_id", e);
    }
    
    return "";  // Empty string if not found
  }

  // ========================================================================
  // Convenience Methods
  // ========================================================================

  UniDicEntry UniDicSearch::get_entry(uint32_t id)
  {
    RECORD_CALL();
    
    UniDicEntry entry{};
    entry.id = id;
    entry.found = false;
    
    try
    {
      // Retrieve all relevant fields in a single query for efficiency
      SQLite::Statement stmt(*base_->getDatabase(),
                             "SELECT surface, lemma, lemma_reading, POS1, POS2, POS3, POS4, "
                             "conjugation_type, conjugation_form FROM UniDic WHERE ID = ?;");
      stmt.bind(1, id);
      
      if (stmt.executeStep())
      {
        entry.surface = stmt.getColumn("surface").getString();
        entry.lemma = stmt.getColumn("lemma").getString();
        entry.lemma_reading = stmt.getColumn("lemma_reading").getString();
        entry.pos1 = stmt.getColumn("POS1").getString();
        entry.pos2 = stmt.getColumn("POS2").getString();
        entry.pos3 = stmt.getColumn("POS3").getString();
        entry.pos4 = stmt.getColumn("POS4").getString();
        entry.conjugation_type = stmt.getColumn("conjugation_type").getString();
        entry.conjugation_form = stmt.getColumn("conjugation_form").getString();
        entry.found = true;
        
        LOG_DEBUG("UniDicSearch::get_entry - Found entry {} - surface='{}', lemma='{}', POS1='{}'", 
                  id, entry.surface, entry.lemma, entry.pos1);
      }
      else
      {
        LOG_DEBUG("UniDicSearch::get_entry - Entry {} not found", id);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::get_entry", e);
    }
    
    return entry;
  }

  UniDicEntry UniDicSearch::lookup_first(const std::string &word)
  {
    RECORD_CALL();
    
    LOG_DEBUG("UniDicSearch::lookup_first - Looking up '{}'", word);
    
    UniDicEntry entry{};
    entry.found = false;

    if (word.empty()) return entry;
    
    try
    {
      // Prefer the entry whose surface matches the lookup word (dictionary form).
      // When searching for "走る", many rows share lemma="走る" but only a few
      // have surface="走る".  ORDER BY the surface-match flag DESC so an exact
      // surface hit comes first; fall back to the lowest ID otherwise.
      SQLite::Statement stmt(*base_->getDatabase(),
        "SELECT ID, surface, lemma, lemma_reading, POS1, POS2, POS3, POS4, "
        "conjugation_type, conjugation_form "
        "FROM UniDic WHERE surface = ? OR lemma = ? "
        "ORDER BY (surface = ?) DESC, ID ASC LIMIT 1;");
      stmt.bind(1, word);
      stmt.bind(2, word);
      stmt.bind(3, word);
      
      if (stmt.executeStep())
      {
        entry.id = stmt.getColumn("ID").getInt();
        entry.surface = stmt.getColumn("surface").getString();
        entry.lemma = stmt.getColumn("lemma").getString();
        entry.lemma_reading = stmt.getColumn("lemma_reading").getString();
        entry.pos1 = stmt.getColumn("POS1").getString();
        entry.pos2 = stmt.getColumn("POS2").getString();
        entry.pos3 = stmt.getColumn("POS3").getString();
        entry.pos4 = stmt.getColumn("POS4").getString();
        entry.conjugation_type = stmt.getColumn("conjugation_type").getString();
        entry.conjugation_form = stmt.getColumn("conjugation_form").getString();
        entry.found = true;
        
        LOG_DEBUG("UniDicSearch::lookup_first - Found entry (ID={}) surface='{}', lemma='{}', POS1='{}'",
                  entry.id, entry.surface, entry.lemma, entry.pos1);
      }
      else
      {
        LOG_DEBUG("UniDicSearch::lookup_first - No entries found for '{}'", word);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("UniDicSearch::lookup_first", e);
    }
    
    return entry;
  }

}  // namespace Search

