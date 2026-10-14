/**
 * @file fake_asr.cc
 * @brief The speech helper as tst_watch_hearing.cc needs it, on every system:
 * what kaiwa_asr says in a stream, with nothing recognised (spec 065, 066).
 *
 * It says ready, an unfinished line, a final line and a skip at once, reads
 * its input until that ends, then says one last line. Its arguments are
 * ignored; the lines are kaiwa_asr's JSON lines (contracts/kaiwa-asr.md).
 */

#include <cstdio>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace
{
void say(const char *line)
{
    std::fputs(line, stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}
} // namespace

int main()
{
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    say(R"({"v":1,"ok":true,"result":{"event":"ready","model":"fake"}})");
    say(R"({"v":1,"ok":true,"result":{"event":"line","t0":0.1,"t1":1,"text":"部分","final":false}})");
    say(R"({"v":1,"ok":true,"result":{"event":"line","t0":0.1,"t1":1,"text":"今日はいい天気ですね","final":true}})");
    say(R"({"v":1,"ok":true,"result":{"event":"dropped","seconds":1.5}})");
    char buffer[4096];
    while (std::fread(buffer, 1, sizeof buffer, stdin) > 0)
    {
    }
    say(R"({"v":1,"ok":true,"result":{"event":"line","t0":2,"t1":3,"text":"最後の行","final":true}})");
    return 0;
}
