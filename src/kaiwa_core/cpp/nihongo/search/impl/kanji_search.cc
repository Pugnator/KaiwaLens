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
#include <locale>
#include <codecvt>

namespace Search
{
  uint32_t KanjiSearch::id_by_UCS(const uint32_t ucs)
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
    catch (const std::exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return 0;
    }
    return id;
  }

  uint32_t KanjiSearch::UCS_by_id(const uint32_t id)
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
        auto [ptr, ec] { std::from_chars(cpString.data(), cpString.data() + cpString.size(), cp_value, 16) };
        return cp_value;
      }
      return 0;
    }
    catch (const std::exception &e)
    {
      return 0;
    }
  }

  uint32_t KanjiSearch::id_by_literal(const char32_t literal)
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
      // LOG_DEBUG("Expanded: {}\r\n", entryIDs.getExpandedSQL());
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
    catch (const std::exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return 0;
    }
    return id;
  }

  std::vector<std::uint32_t> KanjiSearch::id_list_in_string(const std::string &word)
  {
    RECORD_CALL();
    std::vector<std::uint32_t> result;
    std::wstring_convert<std::codecvt_utf8<char32_t>, char32_t> convert;
    std::u32string word32 = convert.from_bytes(word);
    for (const auto &l : word32)
    {
      if (KanaProc::isJKanji(l))
      {
        result.push_back(id_by_literal(l));
      }
    }
    return result;
  }

  std::vector<std::uint32_t> KanjiSearch::list_by_stroke_number(uint32_t strokes)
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
    catch (const std::exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::uint32_t>{};
    }
    return result;
  }

  std::vector<std::uint32_t> KanjiSearch::list_by_jlpt(uint32_t jlpt)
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
    catch (const std::exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::uint32_t>{};
    }
    return result;
  }

  std::vector<std::uint32_t> KanjiSearch::list_by_grade(uint32_t grade)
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
    catch (const std::exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::uint32_t>{};
    }
    return result;
  }

  std::vector<std::uint32_t> KanjiSearch::list_by_freq(uint32_t freq, uint32_t range)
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
    catch (const std::exception &e)
    {
      LOG_CALL("SQL exception: {} at {} {}:{}\n", e.what(), __PRETTY_FUNCTION__, __FILE__, __LINE__);
      return std::vector<std::uint32_t>{};
    }
    return result;
  }

  std::string KanjiSearch::literal(uint32_t id)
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
    catch (const std::exception &e)
    {
      return std::string();
    }
  }

  uint32_t KanjiSearch::id_by_literal(const std::string &literal)
  {
    RECORD_CALL();
    uint32_t id = 0;
    uint32_t idCount = 0;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT ID FROM KanjiDict WHERE literal=?;");
      entryIDs.bind(1, literal);
      if (entryIDs.executeStep())
      {
        id = std::stoi(entryIDs.getColumn("ID"));
        idCount++;
      }
      if (idCount > 1)
      {
        throw LexError("Kanji literal is not unique");
      }
    }
    catch (const std::exception &e)
    {
      LOG_DEBUG("Failed to find kanji {} with {}\r\n", literal, e.what());
      return 0;
    }
    return id;
  }

  std::vector<std::string> KanjiSearch::kun(uint32_t id)
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT read FROM KanjiDictKun WHERE KanjiId=?;");
      entryIDs.bind(1, id);
      while (entryIDs.executeStep())
      {
        std::string id = entryIDs.getColumn("read");
        result.emplace_back(id);
      }
    }
    catch (const std::exception &e)
    {
      LOG_DEBUG("kun exception: {0}\r\n", e.what());
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> KanjiSearch::on(uint32_t id)
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT read FROM KanjiDictOn WHERE KanjiId=?;");
      entryIDs.bind(1, id);
      while (entryIDs.executeStep())
      {
        std::string id = entryIDs.getColumn("read");
        result.emplace_back(id);
      }
    }
    catch (const std::exception &e)
    {
      LOG_CALL("on exception: {0}\r\n", e.what());
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> KanjiSearch::nanori(uint32_t id)
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT read FROM KanjiDictNanori WHERE KanjiId=?;");
      entryIDs.bind(1, id);
      while (entryIDs.executeStep())
      {
        std::string id = entryIDs.getColumn("read");
        result.emplace_back(id);
      }
    }
    catch (const std::exception &e)
    {
      LOG_DEBUG("nanori exception: {0}\r\n", e.what());
      return std::vector<std::string>();
    }
    return result;
  }

  std::vector<std::string> KanjiSearch::meaning(uint32_t id)
  {
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
      SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT translation FROM KanjiDictMeaning WHERE KanjiId=?;");
      entryIDs.bind(1, id);
      while (entryIDs.executeStep())
      {
        std::string id = entryIDs.getColumn("translation");
        result.emplace_back(id);
      }
    }
    catch (const std::exception &e)
    {
      LOG_DEBUG("meaning exception: {0}\r\n", e.what());
      return std::vector<std::string>();
    }
    return result;
  }

  uint32_t KanjiSearch::strokes_number(uint32_t id)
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
    catch (const std::exception &e)
    {
      return 0;
    }
  }

  uint32_t KanjiSearch::jlpt(uint32_t id)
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
    catch (const std::exception &e)
    {
      return 0;
    }
  }

  uint32_t KanjiSearch::grade(uint32_t id)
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
    catch (const std::exception &e)
    {
      return 0;
    }
  }

  uint32_t KanjiSearch::freq(uint32_t id)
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
    catch (const std::exception &e)
    {
      return 0;
    }
  }

  std::vector<std::uint32_t> KanjiSearch::id_list()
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
    catch (const std::exception &e)
    {
      LOG_EXCEPTION("Exception", e);
      return std::vector<std::uint32_t>{};
    }
    return result;
  }
}