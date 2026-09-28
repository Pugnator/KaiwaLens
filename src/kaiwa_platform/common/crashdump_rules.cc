/// @file crashdump_rules.cc
/// @brief Which crash dumps a folder keeps (spec 027 T016, research R4).

#include "kaiwa/platform/crashdump.hpp"

#include <algorithm>

namespace Kaiwa::Platform::CrashDump
{

std::vector<std::filesystem::path> surplus(std::vector<DumpFile> dumps, std::size_t keep)
{
    // Newest first; the name breaks a tie, so the answer never depends on
    // the order the folder was listed in.
    std::ranges::sort(dumps, [](const DumpFile &a, const DumpFile &b)
                      { return a.written != b.written ? a.written > b.written : a.path > b.path; });
    std::vector<std::filesystem::path> out;
    for (std::size_t i = keep; i < dumps.size(); ++i)
    {
        out.push_back(dumps[i].path);
    }
    return out;
}

void prune(const std::filesystem::path &folder, const std::string &appId, std::size_t keep)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<DumpFile> dumps;
    for (const auto &entry : fs::directory_iterator(folder, ec))
    {
        const std::string name = entry.path().filename().string();
        if (entry.is_regular_file(ec) && name.starts_with(appId + "-") && entry.path().extension() == ".dmp")
        {
            dumps.push_back({entry.path(), entry.last_write_time(ec)});
        }
    }
    for (const auto &old : surplus(std::move(dumps), keep))
    {
        fs::remove(old, ec);
    }
}

} // namespace Kaiwa::Platform::CrashDump
