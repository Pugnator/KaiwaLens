// hearing_probe: a console check of the hearing service (spec 065 T032).
//
//   hearing_probe ask                   ask the system for the permission hearing needs
//   hearing_probe where <x> <y>         the application under that screen point
//   hearing_probe hear <pid> <seconds> <out.wav>
//                                       hear that application and write 16-bit mono WAV
//
// Prints what the service reports: permission, the application, the sample
// rate, how many samples arrived and how loud they were. Built by hand
// against libkaiwa_platform (see specs/065-speech-subtitles/results/hearing.md).

#include "kaiwa/platform/hearing.hh"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace Kaiwa::Platform;

namespace
{
void putLe(std::FILE *f, unsigned value, int bytes)
{
    for (int i = 0; i < bytes; ++i)
    {
        std::fputc(static_cast<int>((value >> (8 * i)) & 0xff), f);
    }
}

void writeWav(const char *path, const std::vector<std::int16_t> &samples, int rate)
{
    std::FILE *f = std::fopen(path, "wb");
    if (f == nullptr)
    {
        return;
    }
    const unsigned bytes = static_cast<unsigned>(samples.size() * 2);
    std::fwrite("RIFF", 1, 4, f);
    putLe(f, 36 + bytes, 4);
    std::fwrite("WAVEfmt ", 1, 8, f);
    putLe(f, 16, 4);
    putLe(f, 1, 2);
    putLe(f, 1, 2);
    putLe(f, static_cast<unsigned>(rate), 4);
    putLe(f, static_cast<unsigned>(rate) * 2, 4);
    putLe(f, 2, 2);
    putLe(f, 16, 2);
    std::fwrite("data", 1, 4, f);
    putLe(f, bytes, 4);
    std::fwrite(samples.data(), 2, samples.size(), f);
    std::fclose(f);
}
} // namespace

int main(int argc, char **argv)
{
    std::printf("Screen Recording permitted: %s\n", Hearing::permitted() ? "yes" : "no");
    if (argc >= 2 && std::strcmp(argv[1], "ask") == 0)
    {
        Hearing::askPermission(); // macOS shows its prompt the first time only
        std::printf("asked; permitted now: %s\n",
                    Hearing::permitted() ? "yes" : "no (switch it on in System Settings)");
        return 0;
    }
    if (argc >= 4 && std::strcmp(argv[1], "where") == 0)
    {
        const Hearing::Source source = Hearing::sourceAt({std::atoi(argv[2]) - 5, std::atoi(argv[3]) - 5, 10, 10});
        std::printf("application under (%s,%s): pid %llu, '%s'\n", argv[2], argv[3],
                    static_cast<unsigned long long>(source.process), source.name.c_str());
        return source.process != 0 ? 0 : 1;
    }
    if (argc >= 5 && std::strcmp(argv[1], "hear") == 0)
    {
        std::mutex mutex;
        std::vector<std::int16_t> heard;
        int rate = 0;
        const Hearing::Source source{static_cast<std::uint64_t>(std::atoll(argv[2])), "target"};
        if (!Hearing::start(source,
                            [&](std::span<const std::int16_t> samples, int r)
                            {
                                const std::lock_guard<std::mutex> lock(mutex);
                                rate = r;
                                heard.insert(heard.end(), samples.begin(), samples.end());
                            }))
        {
            std::printf("start failed: %s\n", Hearing::lastError().c_str());
            return 2;
        }
        std::this_thread::sleep_for(std::chrono::seconds(std::atoi(argv[3])));
        Hearing::stop();
        const std::lock_guard<std::mutex> lock(mutex);
        double peak = 0, sum = 0;
        for (auto s : heard)
        {
            peak = std::max(peak, std::fabs(static_cast<double>(s)));
            sum += static_cast<double>(s) * s;
        }
        std::printf("heard %zu samples at %d Hz (%.2f s); peak %.0f; rms %.0f\n", heard.size(), rate,
                    rate ? static_cast<double>(heard.size()) / rate : 0.0, peak,
                    heard.empty() ? 0.0 : std::sqrt(sum / static_cast<double>(heard.size())));
        writeWav(argv[4], heard, rate > 0 ? rate : 16000);
        return heard.empty() ? 3 : 0;
    }
    std::fprintf(stderr, "usage: hearing_probe where <x> <y> | hear <pid> <seconds> <out.wav>\n");
    return 64;
}
