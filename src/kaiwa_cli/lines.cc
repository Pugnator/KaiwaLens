/**
 * @file lines.cc
 * @brief Lines in and out for kaiwa_cli (spec 038).
 */

#include "lines.hh"

#include <cstdint>
#include <cstdio>
#include <istream>
#include <ostream>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace KaiwaCli
{
void binaryStandardStreams()
{
#ifdef _WIN32
    (void)_setmode(_fileno(stdin), _O_BINARY);
    (void)_setmode(_fileno(stdout), _O_BINARY);
#endif
}

LineReader::LineReader(std::istream &in, std::size_t maxBytes, bool lastLineWithoutNewline)
    : in_(in), maxBytes_(maxBytes), lastLineWithoutNewline_(lastLineWithoutNewline)
{
}

LineReader::Status LineReader::next(std::string &line)
{
    line.clear();
    bool tooLong = false;
    for (;;)
    {
        const int32_t c = in_.get();
        if (c == std::char_traits<char>::eof())
        {
            if (lastLineWithoutNewline_ && (!line.empty() || tooLong))
            {
                break; // the end of a file: its last line, answered
            }
            // A last line without its newline was never finished: no line.
            line.clear();
            return Status::End;
        }
        if (c == '\n')
        {
            break;
        }
        if (tooLong)
        {
            continue;
        }
        line.push_back(static_cast<char>(c));
        if (line.size() > maxBytes_)
        {
            tooLong = true;
            line.clear();
        }
    }
    if (tooLong)
    {
        atStart_ = false;
        return Status::TooLong;
    }
    if (!line.empty() && line.back() == '\r')
    {
        line.pop_back();
    }
    if (atStart_)
    {
        atStart_ = false;
        // Every mark there: Windows PowerShell 5.1 writes two when it pipes
        // UTF-8 to a program (spec 038 quickstart).
        constexpr std::string_view kBom = "\xEF\xBB\xBF";
        while (line.starts_with(kBom))
        {
            line.erase(0, kBom.size());
        }
    }
    return Status::Line;
}

void writeLine(std::ostream &out, std::string_view line)
{
    out.write(line.data(), static_cast<std::streamsize>(line.size()));
    out.flush();
}
} // namespace KaiwaCli
