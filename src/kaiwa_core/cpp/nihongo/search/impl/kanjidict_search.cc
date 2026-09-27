#include "kana_proc.hpp"
#include "nihongo/kanjidict_search.hpp"
#include "nihongo/unicode_convert.hpp"
#include "error.hpp"
#include "util/compiler.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"
#include <SQLiteCpp/SQLiteCpp.h>

#include <charconv> // std::from_chars — transitive on MinGW, not on libc++
#include <format>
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
        SQLite::Statement entryIDs(*base_->getDatabase(),
                                   std::format("SELECT ID FROM KanjiDict WHERE cp_value='{:x}'", ucs));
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
        static constexpr const char SQL[] = "SELECT cp_value FROM KanjiDict WHERE ID=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        if (stmt.executeStep())
        {
            uint32_t cp_value = 0;
            std::string cpString = stmt.getColumn("cp_value").getString();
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
        static constexpr const char SQL[] = "SELECT ID FROM KanjiDict WHERE literal=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, UnicodeConvert::toUTF8(lit32));
        while (stmt.executeStep())
        {
            id = stmt.getColumn("ID").getInt();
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
        SQLite::Statement entryIDs(*base_->getDatabase(),
                                   "SELECT ID FROM KanjiDict WHERE freq>=? ORDER BY freq ASC LIMIT ?;");
        entryIDs.bind(1, freq);
        entryIDs.bind(2, range);
        while (entryIDs.executeStep())
        {
            result.push_back(std::stoi(entryIDs.getColumn("ID")));
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_CALL("SQL exception: {} at {} {}:{}\n", e.what(), KAIWA_PRETTY_FUNCTION, __FILE__, __LINE__);
        return std::vector<std::uint32_t>{};
    }
    return result;
}

std::string KanjiDictSearch::literal(uint32_t id) const
{
    RECORD_CALL();
    try
    {
        static constexpr const char SQL[] = "SELECT literal FROM KanjiDict WHERE ID=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        if (stmt.executeStep())
        {
            return stmt.getColumn("literal").getString();
        }
        return std::string();
    }
    catch (const SQLite::Exception &)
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
        static constexpr const char SQL[] = "SELECT ID FROM KanjiDict WHERE literal=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, literal);
        if (stmt.executeStep())
        {
            id = stmt.getColumn("ID").getInt();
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

    if (auto hit = kunCache_.get(id))
    {
        return *hit;
    }

    std::vector<std::string> result;
    try
    {
        static constexpr const char SQL[] = "SELECT read FROM KanjiDictKun WHERE KanjiId=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn("read").getString());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<std::string>();
    }
    kunCache_.put(id, result);
    return result;
}

std::vector<std::string> KanjiDictSearch::on(uint32_t id) const
{
    RECORD_CALL();

    if (auto hit = onCache_.get(id))
    {
        return *hit;
    }

    std::vector<std::string> result;
    try
    {
        static constexpr const char SQL[] = "SELECT read FROM KanjiDictOn WHERE KanjiId=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn("read").getString());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<std::string>();
    }
    onCache_.put(id, result);
    return result;
}

std::vector<std::string> KanjiDictSearch::nanori(uint32_t id) const
{
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
        static constexpr const char SQL[] = "SELECT read FROM KanjiDictNanori WHERE KanjiId=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn("read").getString());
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

    if (auto hit = meaningCache_.get(id))
    {
        return *hit;
    }

    std::vector<std::string> result;
    try
    {
        // English only. KANJIDIC2 carries glosses in four languages and this
        // corpus tags them 'eng'/'fr'/'es'/'pt'; unfiltered, every fourth
        // meaning shown to the user was Spanish or Portuguese (#350 report).
        // A language-aware overload can come when a caller wants one - an
        // UNLABELLED mixed-language list is useless to every caller.
        static constexpr const char SQL[] =
            "SELECT translation FROM KanjiDictMeaning WHERE KanjiId=? AND m_lang='eng';";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn("translation").getString());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<std::string>();
    }
    meaningCache_.put(id, result);
    return result;
}

uint32_t KanjiDictSearch::strokes_number(uint32_t id) const
{
    RECORD_CALL();
    try
    {
        static constexpr const char SQL[] = "SELECT stroke_count FROM KanjiDict WHERE ID=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        if (stmt.executeStep())
        {
            return stmt.getColumn("stroke_count").getInt();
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
        static constexpr const char SQL[] = "SELECT jlpt FROM KanjiDict WHERE ID=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        if (stmt.executeStep())
        {
            return stmt.getColumn("jlpt").getInt();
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
        static constexpr const char SQL[] = "SELECT grade FROM KanjiDict WHERE ID=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        if (stmt.executeStep())
        {
            return stmt.getColumn("grade").getInt();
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
        static constexpr const char SQL[] = "SELECT freq FROM KanjiDict WHERE ID=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        if (stmt.executeStep())
        {
            return stmt.getColumn("freq").getInt();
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
} // namespace Search