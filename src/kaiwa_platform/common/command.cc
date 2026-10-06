/// @file command.cc
/// @brief The command channel's grammar (spec 026,
/// contracts/command-channel.md).

#include "kaiwa/platform/instance.hh"

#include <cstdint>
#include <array>

namespace Kaiwa::Platform
{

namespace
{
constexpr std::size_t kMaxLine = 1024;
constexpr std::array<std::string_view, 5> kKnown = {"activate", "capture", "menu", "quit", "ping"};
} // namespace

std::optional<ParsedCommand> parseCommandLine(std::string_view line)
{
    if (line.size() > kMaxLine || line.empty() || line.back() != '\n')
    {
        return std::nullopt; // oversize, or a sender that died mid-line
    }
    line.remove_suffix(1);
    if (line.empty())
    {
        return std::nullopt;
    }
    for (const char c : line)
    {
        // One line per connection, and no control characters in it.
        if (static_cast<uint8_t>(c) < 0x20 || c == 0x7F)
        {
            return std::nullopt;
        }
    }

    ParsedCommand parsed;
    std::size_t start = 0;
    bool first = true;
    for (std::size_t i = 0; i <= line.size(); ++i)
    {
        if (i == line.size() || line[i] == ' ')
        {
            if (i > start)
            {
                const std::string word(line.substr(start, i - start));
                if (first)
                {
                    parsed.command = word;
                    first = false;
                }
                else
                {
                    parsed.args.push_back(word);
                }
            }
            start = i + 1;
        }
    }
    if (parsed.command.empty())
    {
        return std::nullopt;
    }
    return parsed;
}

bool isKnownCommand(std::string_view command)
{
    for (const auto known : kKnown)
    {
        if (command == known)
        {
            return true;
        }
    }
    return false;
}

} // namespace Kaiwa::Platform
