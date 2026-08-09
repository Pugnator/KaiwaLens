#pragma once

#include <unordered_map>
#include <string>
#include <iostream>
#include <stack>
#include <mutex>
#include <random>
#include <sstream>
#include <fstream>
#include <algorithm>
#include <chrono>
#include <vector>
#include <util/string_hash.hpp>

class Timer;

struct ProfileInfo
{
    unsigned int count = 0;
    long long duration = 0;
};

/// @brief A profiler class that records the number of calls to a function/method
/// and the time spent in a function/method
class Profiler
{
    friend class Timer;

  public:
    static Profiler &getInstance()
    {
        return instance_;
    }

    void recordTimeAndCalls(const std::string &functionName, const std::string &fileName, int lineNo,
                            long long duration)
    {
        std::scoped_lock lock(mtx);
        std::stringstream ss;
        ss << fileName << ":" << lineNo << ":" << functionName;
        std::string funcIdentifier = ss.str();
        ProfileInfo &info = profileData[funcIdentifier];
        info.count++;
        info.duration += duration;
    }

    void dumpTextReport(const std::string &filename) const
    {
        std::vector<std::pair<std::string, ProfileInfo>> entries;
        {
            std::scoped_lock lock(mtx);
            if (profileData.empty())
            {
                return;
            }
            entries.assign(profileData.begin(), profileData.end());
        }

        std::ofstream outFile(filename);
        if (!outFile.is_open())
        {
            std::cerr << "Failed to open file for writing: " << filename << std::endl;
            return;
        }
        std::sort(entries.begin(), entries.end(),
                  [](const std::pair<std::string, ProfileInfo> &a, const std::pair<std::string, ProfileInfo> &b)
                  {
                      if (a.second.duration != b.second.duration)
                      {
                          return a.second.duration > b.second.duration;
                      }
                      return a.second.count > b.second.count;
                  });

        // Write out the sorted data
        outFile << "===== Profiling Report =====\n";
        for (const auto &[name, info] : entries)
        {
            outFile << name << ": " << info.duration << " us, " << info.count << " calls\n";
        }

        outFile.close();
    }

  private:
    Profiler() = default;
    Profiler(Profiler const &) = delete;
    Profiler(Profiler &&) = delete;
    void operator=(Profiler const &) = delete;
    void operator=(Profiler &&) = delete;

    static Profiler instance_;
    mutable std::mutex mtx;
    std::unordered_map<std::string, ProfileInfo, StringHash, std::equal_to<>> profileData;
};

// Out-of-class definition required because Profiler is incomplete inside its own body
inline Profiler Profiler::instance_{};

/// @brief A timer class that records the time spent in a function/method
/// and reports it to the profiler
class Timer
{
  public:
    Timer(const std::string &functionName, const std::string &fileName, int lineNo, Profiler &profiler)
        : lineNo(lineNo), funcName(functionName), fileName(fileName), refProfiler(profiler)
    {
    }

    ~Timer() noexcept
    {
        try
        {
            auto end = std::chrono::high_resolution_clock::now();
            auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start).count();
            refProfiler.recordTimeAndCalls(funcName, fileName, lineNo, duration);
        }
        catch (const std::exception &e) // NOSONAR — destructor must not propagate exceptions
        {
            (void)e;
        }
    }

    Timer(const Timer &) = delete;
    Timer &operator=(const Timer &) = delete;
    Timer(Timer &&) = delete;
    Timer &operator=(Timer &&) = delete;

  private:
    size_t lineNo;

    std::string funcName;
    std::string fileName;

    Profiler &refProfiler;
    std::chrono::time_point<std::chrono::high_resolution_clock> start = std::chrono::high_resolution_clock::now();
};

#if defined(PROFILER_ENABLED)
#define RECORD_CALL() Timer timer##__LINE__(__FUNCTION__, __FILE__, __LINE__, Profiler::getInstance())
#else
#define RECORD_CALL()
#endif
