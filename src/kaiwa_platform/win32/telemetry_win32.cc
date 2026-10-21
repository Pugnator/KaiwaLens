/// @file telemetry_win32.cc
/// @brief This process's counters through PDH (Performance Data Helper), as
/// Performance Monitor reads them. Debug builds only (KAIWA_TELEMETRY).
///
/// The Process counters are read for every instance and this process picked
/// out by its "ID Process": an instance name is the executable's name, and a
/// second process of the same name renumbers the others ("kaiwa_lens#1"), so
/// a counter added by name could start describing another process. English
/// counter names, so a Russian or Japanese Windows reads the same paths.

#include "kaiwa/platform/telemetry.hh"

#if defined(KAIWA_TELEMETRY)

#include "win32_internal.hh"

#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace Kaiwa::Platform::Telemetry
{

namespace
{

struct Counters
{
    PDH_HQUERY query = nullptr;
    // Over \Process(*): one value per process, in the same order.
    PDH_HCOUNTER pid = nullptr;
    PDH_HCOUNTER cpu = nullptr;
    PDH_HCOUNTER workingSet = nullptr;
    PDH_HCOUNTER privateBytes = nullptr;
    PDH_HCOUNTER handles = nullptr;
    PDH_HCOUNTER threads = nullptr;
    PDH_HCOUNTER io = nullptr;
    PDH_HCOUNTER faults = nullptr;
    // The machine.
    PDH_HCOUNTER systemCpu = nullptr;
    PDH_HCOUNTER available = nullptr;
    // Over every GPU engine and every process's GPU memory; ours by "pid_N_".
    PDH_HCOUNTER gpuEngine = nullptr;
    PDH_HCOUNTER gpuDedicated = nullptr;
    PDH_HCOUNTER gpuShared = nullptr;
};

Counters g;

PDH_HCOUNTER add(const wchar_t *path)
{
    PDH_HCOUNTER counter = nullptr;
    // A counter the system lacks (GPU counters before WDDM 2.4) stays
    // nullptr and reads as -1; the others still work.
    return PdhAddEnglishCounterW(g.query, path, 0, &counter) == ERROR_SUCCESS ? counter : nullptr;
}

bool open()
{
    if (PdhOpenQueryW(nullptr, 0, &g.query) != ERROR_SUCCESS)
    {
        g.query = nullptr;
        return false;
    }
    g.pid = add(L"\\Process(*)\\ID Process");
    g.cpu = add(L"\\Process(*)\\% Processor Time");
    g.workingSet = add(L"\\Process(*)\\Working Set");
    g.privateBytes = add(L"\\Process(*)\\Private Bytes");
    g.handles = add(L"\\Process(*)\\Handle Count");
    g.threads = add(L"\\Process(*)\\Thread Count");
    g.io = add(L"\\Process(*)\\IO Data Bytes/sec");
    g.faults = add(L"\\Process(*)\\Page Faults/sec");
    g.systemCpu = add(L"\\Processor(_Total)\\% Processor Time");
    g.available = add(L"\\Memory\\Available Bytes");
    g.gpuEngine = add(L"\\GPU Engine(*)\\Utilization Percentage");
    g.gpuDedicated = add(L"\\GPU Process Memory(*)\\Dedicated Usage");
    g.gpuShared = add(L"\\GPU Process Memory(*)\\Shared Usage");
    return g.pid != nullptr;
}

struct Item
{
    std::wstring name;
    double value = -1.0; ///< -1 where this collection gave no valid value
};

/// Every instance of @p counter, in the order PDH lists them.
std::vector<Item> items(PDH_HCOUNTER counter)
{
    if (counter == nullptr)
    {
        return {};
    }
    constexpr DWORD kFormat = PDH_FMT_DOUBLE | PDH_FMT_NOCAP100;
    DWORD bytes = 0;
    DWORD count = 0;
    if (PdhGetFormattedCounterArrayW(counter, kFormat, &bytes, &count, nullptr) !=
        static_cast<PDH_STATUS>(PDH_MORE_DATA))
    {
        return {};
    }
    std::vector<unsigned char> buffer(bytes);
    auto *raw = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(buffer.data());
    if (PdhGetFormattedCounterArrayW(counter, kFormat, &bytes, &count, raw) != ERROR_SUCCESS)
    {
        return {};
    }
    std::vector<Item> out;
    out.reserve(count);
    for (DWORD i = 0; i < count; ++i)
    {
        const bool valid =
            raw[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA || raw[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA;
        out.push_back({raw[i].szName != nullptr ? raw[i].szName : L"", valid ? raw[i].FmtValue.doubleValue : -1.0});
    }
    return out;
}

double single(PDH_HCOUNTER counter)
{
    if (counter == nullptr)
    {
        return -1.0;
    }
    PDH_FMT_COUNTERVALUE value{};
    if (PdhGetFormattedCounterValue(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &value) != ERROR_SUCCESS)
    {
        return -1.0;
    }
    const bool valid = value.CStatus == PDH_CSTATUS_VALID_DATA || value.CStatus == PDH_CSTATUS_NEW_DATA;
    return valid ? value.doubleValue : -1.0;
}

/// This process's value in a \Process(*) array: the same position as its
/// id in @p ids, which one collection lists in one order for every counter
/// of the object. By name when the lengths differ (a process came or went
/// between the two lists).
double ours(const std::vector<Item> &ids, std::size_t at, PDH_HCOUNTER counter)
{
    const std::vector<Item> values = items(counter);
    if (values.size() == ids.size())
    {
        return values[at].value;
    }
    const auto found =
        std::find_if(values.begin(), values.end(), [&](const Item &item) { return item.name == ids[at].name; });
    return found != values.end() ? found->value : -1.0;
}

int64_t whole(double value)
{
    return value < 0.0 ? -1 : static_cast<int64_t>(value + 0.5);
}

} // namespace

std::optional<Sample> sample()
{
    if (g.query == nullptr && !open())
    {
        close();
        return std::nullopt;
    }
    if (PdhCollectQueryData(g.query) != ERROR_SUCCESS)
    {
        return std::nullopt;
    }
    Sample s;
    const DWORD pid = GetCurrentProcessId();
    const std::vector<Item> ids = items(g.pid);
    const auto self = std::find_if(ids.begin(), ids.end(),
                                   [&](const Item &item) { return whole(item.value) == static_cast<int64_t>(pid); });
    if (self != ids.end())
    {
        const auto at = static_cast<std::size_t>(self - ids.begin());
        // % Processor Time counts one core as 100.
        const double cores = std::max<DWORD>(1, GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
        const double cpu = ours(ids, at, g.cpu);
        s.cpu = cpu < 0.0 ? -1.0 : cpu / cores;
        s.workingSet = whole(ours(ids, at, g.workingSet));
        s.privateBytes = whole(ours(ids, at, g.privateBytes));
        s.handles = whole(ours(ids, at, g.handles));
        s.threads = whole(ours(ids, at, g.threads));
        s.ioBytesPerSec = ours(ids, at, g.io);
        s.pageFaultsPerSec = ours(ids, at, g.faults);
    }
    s.systemCpu = single(g.systemCpu);
    s.systemAvailable = whole(single(g.available));

    // GPU: instance names begin "pid_N_"; engines are summed per engine type
    // ("engtype_3D", "engtype_Compute", ...) and the busiest type reported,
    // as Task Manager does.
    const std::wstring prefix = L"pid_" + std::to_wstring(pid) + L"_";
    const auto mine = [&](const Item &item) { return item.name.rfind(prefix, 0) == 0 && item.value >= 0.0; };
    if (g.gpuEngine != nullptr)
    {
        std::map<std::wstring, double> byType;
        for (const Item &item : items(g.gpuEngine))
        {
            if (mine(item))
            {
                const std::size_t type = item.name.find(L"engtype_");
                byType[type == std::wstring::npos ? L"" : item.name.substr(type)] += item.value;
            }
        }
        s.gpu = 0.0;
        for (const auto &[type, busy] : byType)
        {
            s.gpu = std::max(s.gpu, busy);
        }
    }
    const auto gpuMemory = [&](PDH_HCOUNTER counter) -> int64_t
    {
        if (counter == nullptr)
        {
            return -1;
        }
        double sum = 0.0;
        for (const Item &item : items(counter))
        {
            sum += mine(item) ? item.value : 0.0;
        }
        return whole(sum);
    };
    s.gpuDedicated = gpuMemory(g.gpuDedicated);
    s.gpuShared = gpuMemory(g.gpuShared);

    // Not in PDH: the window objects, and the peak working set.
    s.gdiObjects = static_cast<int64_t>(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS));
    s.userObjects = static_cast<int64_t>(GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS));
    PROCESS_MEMORY_COUNTERS memory{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory)))
    {
        s.peakWorkingSet = static_cast<int64_t>(memory.PeakWorkingSetSize);
    }
    return s;
}

void close()
{
    if (g.query != nullptr)
    {
        PdhCloseQuery(g.query);
    }
    g = Counters{};
}

} // namespace Kaiwa::Platform::Telemetry

#endif // KAIWA_TELEMETRY
