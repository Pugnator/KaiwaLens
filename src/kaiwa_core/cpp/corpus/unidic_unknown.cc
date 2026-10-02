/**
 * @file unidic_unknown.cc
 * @brief UniDic's unk.def into the corpus's UniDicUnknown (spec 034).
 */

#include "dicts/unidic_unknown.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include "logger/log.hpp"
#include "metrics/profiler.hh"

#include <charconv>

namespace DictManagement::UnknownWords
{
namespace
{
/// The comma-separated fields of @p line.
std::vector<std::string_view> fields(std::string_view line)
{
    std::vector<std::string_view> out;
    std::size_t start = 0;
    while (true)
    {
        const std::size_t comma = line.find(',', start);
        out.push_back(line.substr(start, comma == std::string_view::npos ? std::string_view::npos : comma - start));
        if (comma == std::string_view::npos)
        {
            return out;
        }
        start = comma + 1;
    }
}

bool toInt(std::string_view text, std::int32_t &value)
{
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    return ec == std::errc() && end == text.data() + text.size();
}
} // namespace

std::vector<Row> parse(std::string_view text, std::size_t *skipped)
{
    RECORD_CALL();
    std::vector<Row> rows;
    std::size_t bad = 0;
    std::size_t start = 0;
    while (start < text.size())
    {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos)
        {
            end = text.size();
        }
        std::string_view line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r')
        {
            line.remove_suffix(1);
        }
        if (line.empty() || line.front() == '#')
        {
            continue;
        }
        const auto f = fields(line);
        Row row;
        if (f.size() < 5 || f[0].empty() || !toInt(f[1], row.leftId) || !toInt(f[2], row.rightId) ||
            !toInt(f[3], row.cost))
        {
            ++bad;
            continue;
        }
        row.className = std::string(f[0]);
        for (std::size_t i = 4; i < f.size(); ++i)
        {
            if (f[i] == "*" || f[i].empty())
            {
                continue;
            }
            if (!row.pos.empty())
            {
                row.pos += '-';
            }
            row.pos += f[i];
        }
        rows.push_back(std::move(row));
    }
    if (skipped)
    {
        *skipped = bad;
    }
    return rows;
}

bool write(SQLite::Database &db, const std::vector<Row> &rows)
{
    RECORD_CALL();
    try
    {
        SQLite::Transaction transaction(db);
        db.exec("DROP TABLE IF EXISTS UniDicUnknown");
        db.exec("CREATE TABLE UniDicUnknown (class TEXT NOT NULL, left_id INTEGER NOT NULL, "
                "right_id INTEGER NOT NULL, cost INTEGER NOT NULL, pos TEXT NOT NULL)");
        SQLite::Statement insert(db, "INSERT INTO UniDicUnknown VALUES (?, ?, ?, ?, ?)");
        for (const Row &row : rows)
        {
            insert.bind(1, row.className);
            insert.bind(2, row.leftId);
            insert.bind(3, row.rightId);
            insert.bind(4, row.cost);
            insert.bind(5, row.pos);
            insert.exec();
            insert.reset();
        }
        transaction.commit();
        return true;
    }
    catch (const std::exception &e)
    {
        LOG_INFO("Unknown words: writing UniDicUnknown failed: {}\n", e.what());
        return false;
    }
}

std::vector<Row> read(SQLite::Database &db)
{
    RECORD_CALL();
    std::vector<Row> rows;
    try
    {
        if (!db.tableExists("UniDicUnknown"))
        {
            return rows;
        }
        SQLite::Statement select(db, "SELECT class, left_id, right_id, cost, pos FROM UniDicUnknown ORDER BY rowid");
        while (select.executeStep())
        {
            Row row;
            row.className = select.getColumn(0).getString();
            row.leftId = select.getColumn(1).getInt();
            row.rightId = select.getColumn(2).getInt();
            row.cost = select.getColumn(3).getInt();
            row.pos = select.getColumn(4).getString();
            rows.push_back(std::move(row));
        }
    }
    catch (const std::exception &e)
    {
        LOG_INFO("Unknown words: reading UniDicUnknown failed: {}\n", e.what());
        rows.clear();
    }
    return rows;
}
} // namespace DictManagement::UnknownWords
