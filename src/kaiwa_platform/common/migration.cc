/// @file migration.cc
/// @brief The move out of the old install folder: the plan, the careful
/// move of each file, and the record that lets a later start resume (spec
/// 027 T020, research R5, data-model.md "MoveRecord").

#include "kaiwa/platform/migration.hh"

#include <cstdint>
#include <nlohmann/json.hpp>
#include <picosha2/picosha2.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <format>
#include <fstream>
#include <optional>

namespace Kaiwa::Platform::Migration
{

namespace
{
namespace fs = std::filesystem;
using nlohmann::json;

/// "ppocrv5-mobile-r3" -> ("ppocrv5-mobile", 3).
std::optional<std::pair<std::string, uint32_t>> splitStamp(const std::string &stamp)
{
    const auto at = stamp.rfind("-r");
    if (at == std::string::npos || at + 2 >= stamp.size())
    {
        return std::nullopt;
    }
    uint32_t revision = 0;
    const char *first = stamp.data() + at + 2;
    const char *last = stamp.data() + stamp.size();
    const auto [end, error] = std::from_chars(first, last, revision);
    if (error != std::errc{} || end != last)
    {
        return std::nullopt;
    }
    return std::pair{stamp.substr(0, at), revision};
}

std::string firstLine(const fs::path &file)
{
    std::ifstream in(file);
    std::string line;
    std::getline(in, line);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
    {
        line.pop_back();
    }
    return line;
}

const char *roleName(LocationRole role)
{
    switch (role)
    {
    case LocationRole::Resources:
        return "Resources";
    case LocationRole::Config:
        return "Config";
    case LocationRole::Data:
        return "Data";
    case LocationRole::State:
        return "State";
    case LocationRole::Cache:
        return "Cache";
    case LocationRole::CrashDumps:
        return "CrashDumps";
    case LocationRole::Runtime:
        return "Runtime";
    }
    return "?";
}

std::string sha256(const fs::path &file)
{
    std::ifstream in(file, std::ios::binary);
    std::vector<uint8_t> hash(picosha2::k_digest_size);
    picosha2::hash256(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>(), hash.begin(), hash.end());
    return picosha2::bytes_to_hex_string(hash.begin(), hash.end());
}

/// The same bytes: the size first, which settles most differences at once.
bool sameContent(const fs::path &a, const fs::path &b)
{
    std::error_code ec;
    const auto sizeA = fs::file_size(a, ec);
    if (ec)
    {
        return false;
    }
    const auto sizeB = fs::file_size(b, ec);
    return !ec && sizeA == sizeB && sha256(a) == sha256(b);
}

/// Move @p source to @p target, which does not exist. A rename where the
/// system allows it; else copy beside the target, verify, rename, and only
/// then delete the source. The reason it did not finish, or nothing.
std::optional<std::string> moveOne(const fs::path &source, const fs::path &target)
{
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    if (ec)
    {
        return "cannot make " + target.parent_path().string() + ": " + ec.message();
    }
    std::error_code renamed;
    fs::rename(source, target, renamed);
    if (!renamed)
    {
        return std::nullopt;
    }
    // Another volume (a redirected profile), or a file held open.
    fs::path part = target;
    part += ".part";
    fs::copy_file(source, part, fs::copy_options::overwrite_existing, ec);
    if (ec)
    {
        fs::remove(part, ec);
        return "cannot move (" + renamed.message() + ") or copy it (" + ec.message() + ")";
    }
    if (!sameContent(source, part))
    {
        fs::remove(part, ec);
        return "its copy did not match the original";
    }
    fs::rename(part, target, ec);
    if (ec)
    {
        const std::string why = ec.message();
        fs::remove(part, ec);
        return "cannot put the copy in place: " + why;
    }
    fs::remove(source, ec);
    if (ec)
    {
        // The copy is in place and verified; the old one goes next time.
        return "copied, but the old copy cannot be removed yet: " + ec.message();
    }
    return std::nullopt;
}

/// A name beside @p target that nothing uses yet.
fs::path besideFreeName(const fs::path &target)
{
    std::error_code ec;
    fs::path candidate = target;
    candidate += ".from-old-install";
    for (int32_t n = 2; fs::exists(candidate, ec); ++n)
    {
        candidate = target;
        candidate += ".from-old-install-" + std::to_string(n);
    }
    return candidate;
}

json loadRecord(const fs::path &file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in)
    {
        return json::object();
    }
    json record = json::parse(in, nullptr, /*allow_exceptions=*/false);
    return record.is_object() ? record : json::object();
}

bool saveRecord(const fs::path &file, const json &record)
{
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path temp = file;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out)
        {
            return false;
        }
        out << record.dump(2) << '\n';
        if (!out)
        {
            return false;
        }
    }
    fs::rename(temp, file, ec);
    return !ec;
}
} // namespace

bool isNewerModelStamp(const std::string &candidate, const std::string &shipped)
{
    const auto a = splitStamp(candidate);
    const auto b = splitStamp(shipped);
    return a && b && a->first == b->first && a->second > b->second;
}

Plan plan(const std::filesystem::path &legacyDir, const Targets &to, const std::string &shippedModelStamp)
{
    Plan out{legacyDir, {}};
    std::error_code ec;
    if (legacyDir.empty() || !fs::is_directory(legacyDir, ec))
    {
        return out;
    }
    const auto add = [&](const fs::path &relative, LocationRole role)
    {
        const fs::path target = to(role) / relative;
        std::error_code same;
        if (fs::equivalent(legacyDir / relative, target, same))
        {
            return; // already where it belongs: the settings, usually
        }
        out.items.push_back({relative, role, target});
    };
    const auto tree = [&](const fs::path &folder)
    {
        std::error_code walk;
        if (!fs::is_directory(legacyDir / folder, walk))
        {
            return;
        }
        for (auto it = fs::recursive_directory_iterator(legacyDir / folder, walk);
             !walk && it != fs::recursive_directory_iterator(); it.increment(walk))
        {
            if (it->is_regular_file(walk))
            {
                add(it->path().lexically_relative(legacyDir), LocationRole::Data);
            }
        }
    };
    tree("db");
    tree("matchlog");
    for (const char *name : {"learn_progress.txt", "imgui.ini"})
    {
        if (fs::is_regular_file(legacyDir / name, ec))
        {
            add(name, LocationRole::Data);
        }
    }
    if (fs::is_regular_file(legacyDir / "config.yml", ec))
    {
        add("config.yml", LocationRole::Config);
    }
    if (isNewerModelStamp(firstLine(legacyDir / "models" / "ppocr" / "models_version.txt"), shippedModelStamp))
    {
        tree("models");
    }
    std::ranges::sort(out.items, [](const Item &a, const Item &b) { return a.relative < b.relative; });
    return out;
}

Result run(const Plan &plan, const std::filesystem::path &record)
{
    Result result;
    json rec = loadRecord(record);
    if (plan.items.empty() && rec.empty())
    {
        return result; // nothing was ever to move
    }
    if (rec.empty())
    {
        rec = {{"version", 1},
               {"from", plan.from.generic_string()},
               {"started",
                std::format("{:%FT%TZ}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()))},
               {"state", "pending"},
               {"announced", false},
               {"files", json::array()}};
    }
    json &files = rec["files"];
    const auto entry = [&](const std::string &path) -> json &
    {
        for (auto &file : files)
        {
            if (file.value("path", "") == path)
            {
                return file;
            }
        }
        files.push_back({{"path", path}});
        return files.back();
    };

    for (const Item &item : plan.items)
    {
        const fs::path source = plan.from / item.relative;
        const std::string name = item.relative.generic_string();
        std::error_code ec;
        const bool sourceThere = fs::exists(source, ec);
        const auto size = sourceThere ? fs::file_size(source, ec) : 0;
        std::optional<std::string> why;
        std::string done = "moved";
        if (!sourceThere)
        {
            if (!fs::exists(item.target, ec))
            {
                continue; // gone from both: nothing to do, nothing lost
            }
        }
        else if (fs::exists(item.target, ec))
        {
            if (sameContent(source, item.target))
            {
                // An earlier run put the copy in place; the old one goes now.
                fs::remove(source, ec);
                if (ec)
                {
                    why = "copied, but the old copy cannot be removed yet: " + ec.message();
                }
            }
            else
            {
                // A different file is already there: the newer version's.
                // Neither is thrown away; the old one moves in beside it.
                const fs::path beside = besideFreeName(item.target);
                why = moveOne(source, beside);
                done = "kept beside it as " + beside.filename().string();
            }
        }
        else
        {
            why = moveOne(source, item.target);
        }

        json &file = entry(name);
        file["role"] = roleName(item.role);
        file["size"] = size;
        if (why)
        {
            file["state"] = "pending";
            file["reason"] = *why;
            ++result.pending;
            result.pendingFiles.push_back(item.relative);
            result.reasons.push_back(name + ": " + *why);
            result.steps.push_back("Migration: " + plan.from.string() + " -> " + item.target.string() + ": " + name +
                                   " pending (" + *why + ")");
        }
        else
        {
            file["state"] = "moved";
            file["reason"] = "";
            ++result.moved;
            result.steps.push_back("Migration: " + plan.from.string() + " -> " + item.target.string() + ": " + name +
                                   " " + done);
        }
    }

    result.finished = result.pending == 0;
    const bool movedAny = std::ranges::any_of(files, [](const json &f) { return f.value("state", "") == "moved"; });
    rec["state"] = result.finished ? "done" : "pending";
    if (result.finished && movedAny && !rec.value("announced", false))
    {
        result.announce = true;
        rec["announced"] = true; //-V601 a JSON boolean, as meant
    }
    if (!saveRecord(record, rec))
    {
        result.steps.push_back("Migration: the record " + record.string() + " could not be written");
    }
    return result;
}

Result runAtStart(const std::string &appId)
{
    if (!Locations::keepsFilesApart())
    {
        return {}; // a build tree has no old install
    }
    const fs::path from = legacyDir(appId);
    if (from.empty())
    {
        return {};
    }
    const std::string shipped =
        firstLine(Locations::get(LocationRole::Resources) / "models" / "ppocr" / "models_version.txt");
    const Plan moves = plan(from, [](LocationRole role) { return Locations::get(role); }, shipped);
    Result result = run(moves, Locations::get(LocationRole::Data) / "migration.json");
    Locations::setPending(from, result.pendingFiles);
    return result;
}

} // namespace Kaiwa::Platform::Migration
