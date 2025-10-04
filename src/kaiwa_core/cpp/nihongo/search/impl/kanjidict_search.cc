#include "kana_proc.hpp"
#include "nihongo/kanjidict_search.hpp"
#include "nihongo/unicode_convert.hpp"
#include "error.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"
#include <SQLiteCpp/SQLiteCpp.h>

#include <format>
#include <regex>
#include <iostream>

namespace Search
{
  uint32_t KanjiDictSearch::id_by_UCS(const uint32_t ucs) const
  {
    RECORD_CALL();
    uint32_t id = 0;
    uint32_t idCount = 0;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), std::format("SELECT ID FROM KanjiDict WHERE cp_value='{:x}'", ucs));
      while (entryIDs.executeStep())
      {
        id = std::stoi(entryIDs.getColumn("ID"));
        idCount++;
      }
      if (idCount > 1)
      {
        throw LexError(std::format("Kanji literal is not unique: {:x}", ucs));
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return 0;
    }
    return id;
  }

  uint32_t KanjiDictSearch::UCS_by_id(const uint32_t id) const
  {
    RECORD_CALL();
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT cp_value FROM KanjiDict WHERE ID=?;");
      entryIDs.bind(1, id);
      if (entryIDs.executeStep())
      {
        uint32_t cp_value = 0;
        std::string cpString = entryIDs.getColumn("cp_value").getString();
        std::from_chars(cpString.data(), cpString.data() + cpString.size(), cp_value, 16);
        return cp_value;
      }
      return 0;
    }
    catch (const SQLite::Exception &e)
    {
      LOG_DEBUG("Failed to find kanji {} with {}\r\n", id, e.what());
      return 0;
    }
  }

  uint32_t KanjiDictSearch::id_by_literal(const char32_t literal) const
  {
    RECORD_CALL();
    if (!KanaProc::isJKanji(literal))
    {
      throw LexError("Provided character is not a kanji");
    }
    uint32_t id = 0;
    uint32_t idCount = 0;
    std::u32string lit32;
    lit32.push_back(literal);
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT ID FROM KanjiDict WHERE literal=?;");
      entryIDs.bind(1, _U8(lit32));
      while (entryIDs.executeStep())
      {
        id = std::stoi(entryIDs.getColumn("ID"));
        idCount++;
      }
      if (idCount > 1)
      {
        throw LexError("Kanji literal is not unique");
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return 0;
    }
    return id;
  }

  std::vector<uint32_t> KanjiDictSearch::id_list_in_string(const std::string &word) const
  {
    RECORD_CALL();
    std::vector<uint32_t> result;
    const auto word32 = UnicodeConvert::toUTF32(word);
    if (word32.empty() && !word.empty())
    {
      LOG_DEBUG("Failed to decode UTF-8 word '{}' while collecting kanji IDs", word);
      return result;
    }

    for (const auto &l : word32)
    {
      if (KanaProc::isJKanji(l))
      {
        result.push_back(id_by_literal(l));
      }
    }
    return result;
  }

  std::vector<std::uint32_t> KanjiDictSearch::list_by_stroke_number(uint32_t strokes) const
  {
    RECORD_CALL();
    std::vector<std::uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT ID FROM KanjiDict WHERE stroke_count=?;");
      entryIDs.bind(1, strokes);
      while (entryIDs.executeStep())
      {
        result.push_back(std::stoi(entryIDs.getColumn("ID")));
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::uint32_t>{};
    }
    return result;
  }

  std::vector<std::uint32_t> KanjiDictSearch::list_by_jlpt(uint32_t jlpt) const
  {
    RECORD_CALL();
    std::vector<std::uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT ID FROM KanjiDict WHERE jlpt=?;");
      entryIDs.bind(1, jlpt);
      while (entryIDs.executeStep())
      {
        result.push_back(std::stoi(entryIDs.getColumn("ID")));
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::uint32_t>{};
    }
    return result;
  }

  std::vector<std::uint32_t> KanjiDictSearch::list_by_grade(uint32_t grade) const
  {
    RECORD_CALL();
    std::vector<std::uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT ID FROM KanjiDict WHERE grade=?;");
      entryIDs.bind(1, grade);
      while (entryIDs.executeStep())
      {
        result.push_back(std::stoi(entryIDs.getColumn("ID")));
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::uint32_t>{};
    }
    return result;
  }

  std::vector<std::uint32_t> KanjiDictSearch::list_by_freq(uint32_t freq, uint32_t range) const
  {
    RECORD_CALL();
    std::vector<std::uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT ID FROM KanjiDict WHERE CAST(freq as integer)>=? ORDER BY freq ASC LIMIT ?;");
      entryIDs.bind(1, freq);
      entryIDs.bind(2, range);
      while (entryIDs.executeStep())
      {
        result.push_back(std::stoi(entryIDs.getColumn("ID")));
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_CALL("SQL exception: {} at {} {}:{}\n", e.what(), __PRETTY_FUNCTION__, __FILE__, __LINE__);
      return std::vector<std::uint32_t>{};
    }
    return result;
  }

  std::string KanjiDictSearch::literal(uint32_t id) const
  {
    RECORD_CALL();
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT literal FROM KanjiDict WHERE ID=?;");
      entryIDs.bind(1, id);
      if (entryIDs.executeStep())
      {
        return entryIDs.getColumn("literal").getString();
      }
      return std::string();
    }
    catch (const SQLite::Exception &e)
    {
      return std::string();
    }
  }

  uint32_t KanjiDictSearch::id_by_literal(const std::string &literal) const
  {
    RECORD_CALL();
    uint32_t id = 0;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT ID FROM KanjiDict WHERE literal=?;");
      entryIDs.bind(1, literal);
      if (entryIDs.executeStep())
      {
        id = std::stoi(entryIDs.getColumn("ID"));
      }      
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return 0;
    }
    return id;
  }

  std::vector<std::string> KanjiDictSearch::kun(uint32_t id) const
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT read FROM KanjiDictKun WHERE KanjiId=?;");
      entryIDs.bind(1, id);
      while (entryIDs.executeStep())
      {
        std::string new_id = entryIDs.getColumn("read");
        result.emplace_back(new_id);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> KanjiDictSearch::on(uint32_t id) const
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT read FROM KanjiDictOn WHERE KanjiId=?;");
      entryIDs.bind(1, id);
      while (entryIDs.executeStep())
      {
        std::string new_id = entryIDs.getColumn("read");
        result.emplace_back(new_id);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> KanjiDictSearch::nanori(uint32_t id) const
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT read FROM KanjiDictNanori WHERE KanjiId=?;");
      entryIDs.bind(1, id);
      while (entryIDs.executeStep())
      {
        std::string new_id = entryIDs.getColumn("read");
        result.emplace_back(new_id);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> KanjiDictSearch::meaning(uint32_t id) const
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT translation FROM KanjiDictMeaning WHERE KanjiId=?;");
      entryIDs.bind(1, id);
      while (entryIDs.executeStep())
      {
        std::string new_id = entryIDs.getColumn("translation");
        result.emplace_back(new_id);
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::string>();
    }
    return result;
  }

  uint32_t KanjiDictSearch::strokes_number(uint32_t id) const
  {
    RECORD_CALL();
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT stroke_count FROM KanjiDict WHERE ID=?;");
      entryIDs.bind(1, id);
      if (entryIDs.executeStep())
      {
        return std::stoi(entryIDs.getColumn("stroke_count"));
      }
      return 0;
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return 0;
    }
  }

  uint32_t KanjiDictSearch::jlpt(uint32_t id) const
  {
    RECORD_CALL();
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT jlpt FROM KanjiDict WHERE ID=?;");
      entryIDs.bind(1, id);
      if (entryIDs.executeStep())
      {
        return std::stoi(entryIDs.getColumn("jlpt"));
      }
      return 0;
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return 0;
    }
  }

  uint32_t KanjiDictSearch::grade(uint32_t id) const
  {
    RECORD_CALL();
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT grade FROM KanjiDict WHERE ID=?;");
      entryIDs.bind(1, id);
      if (entryIDs.executeStep())
      {
        return std::stoi(entryIDs.getColumn("grade"));
      }
      return 0;
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return 0;
    }
  }

  uint32_t KanjiDictSearch::freq(uint32_t id) const
  {
    RECORD_CALL();
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT freq FROM KanjiDict WHERE ID=?;");
      entryIDs.bind(1, id);
      if (entryIDs.executeStep())
      {
        return std::stoi(entryIDs.getColumn("freq"));
      }
      return 0;
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return 0;
    }
  }

  std::vector<std::uint32_t> KanjiDictSearch::id_list() const
  {
    RECORD_CALL();
    std::vector<std::uint32_t> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT (ID) FROM KanjiDict ORDER BY stroke_count ASC;");
      while (entryIDs.executeStep())
      {
        result.push_back(std::stoi(entryIDs.getColumn("ID")));
      }
    }
    catch (const SQLite::Exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::uint32_t>{};
    }
    return result;
  }
}