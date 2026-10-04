/**
 * @file lines.hh
 * @brief Lines in and out for kaiwa_cli (spec 038, contracts/protocol.md):
 * a verb reading its text from the standard input and serve read the same
 * way, and every answer is written as one flushed line.
 */

#pragma once

#include <cstddef>
#include <iosfwd>
#include <string>
#include <string_view>

namespace KaiwaCli
{
/// Puts the standard input and output in binary mode on Windows, so no CR
/// LF translation happens either way and UTF-8 passes byte for byte;
/// nothing elsewhere. The console's code page is left alone.
void binaryStandardStreams();

/// Reads lines: a line ends in \n, with one \r before it dropped; the
/// byte-order marks at the very start of the input are skipped; a line longer
/// than the limit is skipped to its end and reported. A last line without a
/// newline is not a line for serve (contracts/protocol.md: the client died
/// writing it); a verb reading a file answers it (@p lastLineWithoutNewline).
class LineReader
{
  public:
    enum class Status
    {
        Line,    ///< a line was read
        TooLong, ///< a line over the limit was skipped
        End,     ///< the input ended
    };

    explicit LineReader(std::istream &in, std::size_t maxBytes = std::size_t{1} << 20,
                        bool lastLineWithoutNewline = false);

    /// The next line into @p line, without its line end.
    Status next(std::string &line);

  private:
    std::istream &in_;
    std::size_t maxBytes_;
    bool lastLineWithoutNewline_;
    bool atStart_ = true;
};

/// Writes @p line (which ends in its own \n) and flushes, so a reader on
/// the other end of a pipe has each answer as soon as it is made.
void writeLine(std::ostream &out, std::string_view line);
} // namespace KaiwaCli
