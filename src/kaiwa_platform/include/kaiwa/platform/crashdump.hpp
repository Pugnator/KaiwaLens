/// @file crashdump.hpp
/// @brief The program writes its own crash dump (spec 027 T016, research
/// R4): into the CrashDumps folder, in either install mode, where Windows
/// Error Reporting needed an administrator to register under HKLM.
#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace Kaiwa::Platform::CrashDump
{

/// How many dumps a folder keeps, as WER's DumpCount=3 did.
inline constexpr std::size_t kKept = 3;

/// From here on, a crash writes @p folder/<appId>-<version>-<time>.dmp.
/// Also trims the folder to the newest kKept of this application's dumps.
/// Windows only; elsewhere the system's own core dumps stay.
void install(const std::filesystem::path &folder, const std::string &appId, const std::string &version);

/// Write a dump of the process as it is now, without crashing: for an
/// error that ends the program another way (Fatal). Nothing when install()
/// was not called, or on Linux.
void writeNow();

/// Crash on purpose, through the same path a real crash takes
/// (`--test-crash`, quickstart §2).
[[noreturn]] void crashNow();

/// One dump file and when it was written.
struct DumpFile
{
    std::filesystem::path path;
    std::filesystem::file_time_type written;
};

/// The rule, pure: which of @p dumps to delete so the newest @p keep stay.
std::vector<std::filesystem::path> surplus(std::vector<DumpFile> dumps, std::size_t keep);

/// @p appId's dumps in @p folder, trimmed to the newest @p keep.
void prune(const std::filesystem::path &folder, const std::string &appId, std::size_t keep);

} // namespace Kaiwa::Platform::CrashDump
