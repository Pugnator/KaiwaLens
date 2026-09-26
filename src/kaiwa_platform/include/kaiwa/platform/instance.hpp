/// @file instance.hpp
/// @brief One running copy per session, and the command channel a second
/// start forwards to (spec 026 contracts/command-channel.md).
#pragma once

#include "kaiwa/platform/events.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Kaiwa::Platform
{

/// A command line from the channel: "capture", "menu", "activate", "quit",
/// "ping", with arguments. Nothing when the line is malformed.
struct ParsedCommand
{
    std::string command;
    std::vector<std::string> args;
};

/// The channel's grammar (common/, unit-tested): one UTF-8 line, at most
/// 1 KiB, ending in a newline; words separated by single spaces.
std::optional<ParsedCommand> parseCommandLine(std::string_view line);

/// Whether @p command is one the channel accepts.
bool isKnownCommand(std::string_view command);

namespace Instance
{

/// Become the one running copy of @p appId in this session. False: another
/// copy holds it.
bool acquire(const std::string &appId);

/// Send @p command to the running copy; its one-line reply, or "" when it
/// did not answer within @p timeoutMs.
std::string send(const std::string &appId, const std::string &command, int timeoutMs = 2000);

/// Accepted commands arrive as InstanceCommand events once this is on.
void listen();

void release();

} // namespace Instance

} // namespace Kaiwa::Platform
