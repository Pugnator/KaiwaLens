/**
 * @file known_words.cc
 * @brief The learner's known words, from Anki and the word list (spec 032 T059).
 */

#include "known_words.hh"

#include "dict_search.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "settings/manager.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>

namespace Notes
{
namespace
{
KnownWords::Sources withDefaults(KnownWords::Sources sources)
{
    if (sources.ankiDatabase.empty())
    {
        sources.ankiDatabase =
            (std::filesystem::path(Settings::getMainDatabasePath()).parent_path() / "ankiconnect.db3").string();
    }
    if (sources.userDatabase.empty())
    {
        sources.userDatabase = Settings::getUserDatabasePath();
    }
    return sources;
}

/// Rows of @p sql's first columns from @p path, or nothing when the file or
/// the table is not there: a list never made is an empty list.
template <typename Row> void readRows(const std::string &path, const char *sql, Row &&row)
{
    std::error_code ec;
    if (path.empty() || !std::filesystem::exists(path, ec))
    {
        return;
    }
    try
    {
        SQLite::Database db(path, SQLite::OPEN_READONLY);
        SQLite::Statement query(db, sql);
        while (query.executeStep())
        {
            row(query);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_DEBUG("KnownWords: {} not read ({})\n", path, e.what());
    }
}
} // namespace

KnownWords &KnownWords::shared()
{
    static KnownWords set;
    return set;
}

void KnownWords::build(const Sources &sources)
{
    RECORD_CALL();
    const Sources from = withDefaults(sources);
    std::vector<std::pair<std::string, std::string>> ankiItems;
    readRows(from.ankiDatabase, "SELECT surface, reading FROM study_items;", [&ankiItems](SQLite::Statement &q)
             { ankiItems.emplace_back(q.getColumn(0).getString(), q.getColumn(1).getString()); });
    std::vector<uint32_t> listed;
    readRows(
        from.userDatabase, "SELECT jmid FROM WordList;", [&listed](SQLite::Statement &q)
        { listed.push_back(static_cast<uint32_t>(std::strtoul(q.getColumn(0).getString().c_str(), nullptr, 10))); });
    buildFromLists(ankiItems, listed);
    std::lock_guard lock(mutex_);
    sources_ = sources;
}

void KnownWords::buildFromLists(const std::vector<std::pair<std::string, std::string>> &ankiItems,
                                const std::vector<uint32_t> &listed)
{
    RECORD_CALL();
    std::unordered_set<std::string> words;
    const auto add = [&words](const std::string &word)
    {
        if (!word.empty())
        {
            words.insert(word);
        }
    };
    for (const auto &[surface, reading] : ankiItems)
    {
        add(surface);
        add(reading);
    }
    if (!listed.empty())
    {
        const auto search = Search::DictSearch::sharedInstance();
        if (search && search->jmdict)
        {
            for (const uint32_t id : listed)
            {
                for (const auto &kanji : search->jmdict->kanji_by_id(id))
                {
                    add(kanji);
                }
                for (const auto &reading : search->jmdict->reading_by_id(id))
                {
                    add(reading);
                }
            }
        }
    }
    LOG_INFO("KnownWords: {} words from {} Anki items and {} listed entries\n", words.size(), ankiItems.size(),
             listed.size());
    std::lock_guard lock(mutex_);
    words_ = std::move(words);
    built_ = true;
    ++generation_;
}

void KnownWords::refresh()
{
    Sources sources;
    {
        std::lock_guard lock(mutex_);
        sources = sources_;
    }
    build(sources);
}

void KnownWords::ensureBuilt()
{
    bool built = false;
    {
        std::lock_guard lock(mutex_);
        built = built_;
    }
    if (!built)
    {
        build();
    }
}

bool KnownWords::contains(const std::string &word) const
{
    const_cast<KnownWords *>(this)->ensureBuilt();
    std::lock_guard lock(mutex_);
    return words_.contains(word);
}

std::vector<std::string> KnownWords::words() const
{
    const_cast<KnownWords *>(this)->ensureBuilt();
    std::lock_guard lock(mutex_);
    std::vector<std::string> out(words_.begin(), words_.end());
    std::ranges::sort(out);
    return out;
}

std::size_t KnownWords::size() const
{
    const_cast<KnownWords *>(this)->ensureBuilt();
    std::lock_guard lock(mutex_);
    return words_.size();
}

bool KnownWords::empty() const
{
    return size() == 0;
}

bool KnownWords::built() const
{
    std::lock_guard lock(mutex_);
    return built_;
}

uint64_t KnownWords::generation() const
{
    const_cast<KnownWords *>(this)->ensureBuilt();
    std::lock_guard lock(mutex_);
    return generation_;
}
} // namespace Notes
