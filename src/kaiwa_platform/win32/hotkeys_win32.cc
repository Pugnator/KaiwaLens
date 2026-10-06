/// @file hotkeys_win32.cc
/// @brief Global hotkeys on Windows: RegisterHotKey on a thread of its own,
/// moved from kaiwa_app's hotkeys.cc (spec 026 T014).
///
/// Windows ties a hotkey registered with no window to the thread that
/// registered it, and delivers WM_HOTKEY to that thread's queue. So one
/// listener thread owns every registration: bind, unbind and the dismiss
/// key are requests it carries out and answers, and each press is posted
/// as a HotkeyPressed event for the main thread - where hotkeys.cc used to
/// act on it on the listener itself.

#include "kaiwa/platform/hotkeys.hh"
#include "win32_internal.hh"

#include "logger/log.hpp"

#include <cstdint>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <future>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

namespace Kaiwa::Platform::Hotkeys
{

namespace
{
/// "Carry out the waiting requests": the listener's own message.
constexpr UINT kApply = WM_APP + 1;

struct Request
{
    enum Kind
    {
        Bind,
        Unbind
    } kind = Bind;
    int32_t id = 0;
    UINT modifiers = 0;
    UINT key = 0;
    std::promise<bool> done;
};

std::mutex g_mutex;
std::condition_variable g_readyCv;
std::deque<std::shared_ptr<Request>> g_requests;
std::atomic<bool> g_started{false};
std::atomic<DWORD> g_threadId{0};
std::atomic<bool> g_ready{false};
std::string g_lastRefusal;

UINT modifiersOf(std::uint8_t mods)
{
    UINT out = 0;
    out |= (mods & ModCtrl) ? MOD_CONTROL : 0;
    out |= (mods & ModAlt) ? MOD_ALT : 0;
    out |= (mods & ModShift) ? MOD_SHIFT : 0;
    out |= (mods & ModSuper) ? MOD_WIN : 0;
    return out;
}

void listen()
{
    MSG msg;
    // A thread has no message queue until it asks for one; make it now, so
    // no request posted after `ready` can be lost.
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    std::set<int32_t> registered;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_threadId.store(GetCurrentThreadId(), std::memory_order_release);
        g_ready.store(true, std::memory_order_release);
    }
    g_readyCv.notify_all();

    // Block until a message arrives - no periodic wake-ups.
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        if (msg.message == kApply)
        {
            std::deque<std::shared_ptr<Request>> work;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                work.swap(g_requests);
            }
            for (const auto &request : work)
            {
                bool ok = true;
                if (request->kind == Request::Bind)
                {
                    if (registered.count(request->id) != 0)
                    {
                        UnregisterHotKey(nullptr, request->id);
                        registered.erase(request->id);
                    }
                    ok = RegisterHotKey(nullptr, request->id, request->modifiers, request->key) != FALSE;
                    if (ok)
                    {
                        registered.insert(request->id);
                    }
                    else
                    {
                        std::lock_guard<std::mutex> lock(g_mutex);
                        g_lastRefusal = "RegisterHotKey refused it (error " + std::to_string(GetLastError()) + ")";
                    }
                }
                else if (registered.count(request->id) != 0)
                {
                    UnregisterHotKey(nullptr, request->id);
                    registered.erase(request->id);
                }
                request->done.set_value(ok);
            }
            continue;
        }
        if (msg.message == WM_HOTKEY)
        {
            post(HotkeyPressed{static_cast<int32_t>(msg.wParam), HotkeySource::Win32});
            continue;
        }
        DispatchMessageW(&msg);
    }

    for (int32_t id : registered)
    {
        UnregisterHotKey(nullptr, id);
    }
    LOG_DEBUG("Hotkey listener stopped\n");
    g_ready.store(false, std::memory_order_release);
}

/// Hand @p request to the listener and wait for its answer.
bool submit(const std::shared_ptr<Request> &request)
{
    if (!g_ready.load(std::memory_order_acquire))
    {
        return false;
    }
    auto answer = request->done.get_future();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_requests.push_back(request);
    }
    if (!PostThreadMessageW(g_threadId.load(std::memory_order_acquire), kApply, 0, 0))
    {
        return false;
    }
    // The listener only ever waits for messages, so an answer is prompt; a
    // second is the bound past which it has stopped [H].
    if (answer.wait_for(std::chrono::seconds(1)) != std::future_status::ready)
    {
        return false;
    }
    return answer.get();
}
} // namespace

void start()
{
    if (g_started.exchange(true))
    {
        return;
    }
    // Detached, as it always was: a joinable thread left for static
    // destruction is std::terminate, and stop() may never be reached on
    // the way out.
    std::thread(listen).detach();
    std::unique_lock<std::mutex> lock(g_mutex);
    g_readyCv.wait(lock, [] { return g_ready.load(std::memory_order_acquire); });
}

bool bind(int32_t id, const Combo &combo)
{
    auto request = std::make_shared<Request>();
    request->kind = Request::Bind;
    request->id = id;
    request->modifiers = modifiersOf(combo.modifiers);
    request->key = toWindowsVirtualKey(combo.key);
    if (request->key == 0)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_lastRefusal = "no Windows key for '" + combo.text + "'";
        return false;
    }
    return submit(request);
}

void unbind(int32_t id)
{
    auto request = std::make_shared<Request>();
    request->kind = Request::Unbind;
    request->id = id;
    submit(request);
}

void setDismissActive(bool active, int32_t id)
{
    if (active)
    {
        Combo escape;
        escape.key = Key::Escape;
        escape.text = "Escape";
        bind(id, escape);
    }
    else
    {
        unbind(id);
    }
}

std::string lastRefusal()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_lastRefusal;
}

ServiceState state()
{
    return g_ready.load(std::memory_order_acquire) ? ServiceState::Ready : ServiceState::Unavailable;
}

void stop()
{
    if (!g_ready.load(std::memory_order_acquire))
    {
        return;
    }
    PostThreadMessageW(g_threadId.load(std::memory_order_acquire), WM_QUIT, 0, 0);
    // Its keys are released before it says it has stopped; a second is
    // plenty for that [H].
    for (int32_t i = 0; i < 100 && g_ready.load(std::memory_order_acquire); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

} // namespace Kaiwa::Platform::Hotkeys
