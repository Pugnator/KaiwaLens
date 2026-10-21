/// @file telemetry.cc
/// @brief The sampling thread behind telemetry.hh.

#include "telemetry.hh"

#if defined(KAIWA_TELEMETRY)

#include "kaiwa/platform/telemetry.hh"
#include "logger/log.hpp"
#include "settings/manager.hh"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

namespace KaiwaUI::Telemetry
{

namespace
{

using Clock = std::chrono::steady_clock;
using Kaiwa::Platform::Telemetry::Sample;

constexpr auto kInterval = std::chrono::seconds(1);
constexpr int32_t kLogEvery = 30; ///< samples between summary lines

std::thread g_thread;
std::mutex g_mutex;
std::condition_variable g_wake;
bool g_stop = false;

double mb(int64_t bytes)
{
    return bytes < 0 ? -1.0 : static_cast<double>(bytes) / (1024.0 * 1024.0);
}

/// A CSV field: empty where the system gave no value.
std::string field(double value, const char *format)
{
    if (value < 0.0)
    {
        return {};
    }
    char text[32];
    (void)std::snprintf(text, sizeof(text), format, value);
    return text;
}

std::string field(int64_t value)
{
    return value < 0 ? std::string() : std::to_string(value);
}

void logLine(const char *what, const Sample &s)
{
    LOG_INFO("[telemetry] {}: CPU {:.1f}% (machine {:.1f}%), working set {:.0f} MB (peak {:.0f}), private {:.0f} MB, "
             "{} handles, {} threads, {} GDI, {} USER, GPU {:.1f}% with {:.0f} MB dedicated\n",
             what, s.cpu, s.systemCpu, mb(s.workingSet), mb(s.peakWorkingSet), mb(s.privateBytes), s.handles, s.threads,
             s.gdiObjects, s.userObjects, s.gpu, mb(s.gpuDedicated));
}

void run(std::string path)
{
    std::ofstream out(path, std::ios::trunc);
    out << "seconds,cpu_pct,machine_cpu_pct,working_set_mb,peak_working_set_mb,private_mb,handles,threads,gdi,user,"
           "io_bytes_per_s,page_faults_per_s,gpu_pct,gpu_dedicated_mb,gpu_shared_mb,machine_available_mb\n";
    const auto started = Clock::now();
    int32_t taken = 0;
    Sample peaks; // the largest of each count over the run
    std::unique_lock<std::mutex> lock(g_mutex);
    while (!g_stop)
    {
        lock.unlock();
        const auto s = Kaiwa::Platform::Telemetry::sample();
        if (!s.has_value() && taken == 0)
        {
            LOG_INFO("[telemetry] no counters on this system; nothing is sampled\n");
            break;
        }
        if (s.has_value())
        {
            ++taken;
            const double seconds = std::chrono::duration<double>(Clock::now() - started).count();
            out << field(seconds, "%.1f") << ',' << field(s->cpu, "%.2f") << ',' << field(s->systemCpu, "%.2f") << ','
                << field(mb(s->workingSet), "%.1f") << ',' << field(mb(s->peakWorkingSet), "%.1f") << ','
                << field(mb(s->privateBytes), "%.1f") << ',' << field(s->handles) << ',' << field(s->threads) << ','
                << field(s->gdiObjects) << ',' << field(s->userObjects) << ',' << field(s->ioBytesPerSec, "%.0f") << ','
                << field(s->pageFaultsPerSec, "%.0f") << ',' << field(s->gpu, "%.2f") << ','
                << field(mb(s->gpuDedicated), "%.1f") << ',' << field(mb(s->gpuShared), "%.1f") << ','
                << field(mb(s->systemAvailable), "%.0f") << '\n';
            out.flush(); // a crash keeps every line so far
            peaks.cpu = std::max(peaks.cpu, s->cpu);
            peaks.systemCpu = std::max(peaks.systemCpu, s->systemCpu);
            peaks.workingSet = std::max(peaks.workingSet, s->workingSet);
            peaks.peakWorkingSet = std::max(peaks.peakWorkingSet, s->peakWorkingSet);
            peaks.privateBytes = std::max(peaks.privateBytes, s->privateBytes);
            peaks.handles = std::max(peaks.handles, s->handles);
            peaks.threads = std::max(peaks.threads, s->threads);
            peaks.gdiObjects = std::max(peaks.gdiObjects, s->gdiObjects);
            peaks.userObjects = std::max(peaks.userObjects, s->userObjects);
            peaks.gpu = std::max(peaks.gpu, s->gpu);
            peaks.gpuDedicated = std::max(peaks.gpuDedicated, s->gpuDedicated);
            if (taken % kLogEvery == 0)
            {
                logLine("now", *s);
            }
        }
        lock.lock();
        g_wake.wait_for(lock, kInterval, [] { return g_stop; });
    }
    if (taken > 0)
    {
        logLine("peaks this run", peaks);
        LOG_INFO("[telemetry] {} sample(s) in {}\n", taken, path);
    }
    Kaiwa::Platform::Telemetry::close();
}

} // namespace

void start()
{
    if (g_thread.joinable())
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_stop = false;
    }
    g_thread = std::thread(run, Settings::getStatePath("telemetry.csv"));
}

void stop()
{
    if (!g_thread.joinable())
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_stop = true;
    }
    g_wake.notify_all();
    g_thread.join();
}

} // namespace KaiwaUI::Telemetry

#endif // KAIWA_TELEMETRY
