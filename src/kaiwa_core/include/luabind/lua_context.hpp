#pragma once
#include <mutex>
#include <stdexcept>
#include <lua.hpp>

#include "kaiwa_api.hpp"

#include "luabind/lua_bind.hpp"
#include "luabind/module_config.hpp"

namespace LuaScripting
{
class LuaException : public std::runtime_error
{
  public:
    explicit LuaException(const std::string &message) : std::runtime_error("LuaException: " + message)
    {
    }
};

class LuaContextManager
{
  public:
    /// Owner of the process-wide lua_State.
    ///
    /// Threading: entry is serialised by stateMutex() (#329). A lua_State
    /// carries its own value stack, GC state and interned-string table, and
    /// two threads inside one corrupts all three — the failure is heap
    /// corruption surfacing later somewhere unrelated, not a wrong answer.
    /// The snippet worker reaches Lua through Grammar::Stemmer while the UI
    /// thread does the same from the grammar window, so this is not
    /// theoretical.
    ///
    /// Every path that touches the state must hold the lock for as long as it
    /// is inside Lua — not merely while fetching the pointer. LuaTableFacade
    /// does this for its whole surface; direct users take a LuaLock.
    ///
    /// The mutex is RECURSIVE on purpose. Lua calls back into registered C
    /// functions, and those may re-enter through another facade on the same
    /// thread; a plain mutex would deadlock on the way in rather than race.
    ///
    /// Serialising rather than giving the worker its own state is deliberate:
    /// the worker exists to keep the render loop off SQLite I/O, not to run
    /// Lua in parallel, and a second state means a second copy of every
    /// embedded module.
    ///
    /// Lifetime: function-local static; the lua_State outlives every facade
    /// that borrows it.
    // Exported because the facade's call templates instantiate in the
    // caller and reference these; without it the test binary cannot link
    // anything that enters Lua (#300 item 4).
    KAIWA_API static LuaContextManager &getInstance();

    /// Raw state. Only valid while holding stateMutex().
    KAIWA_API lua_State *getLuaState() const;

    /// Guards every entry into the state. See the class comment for why it is
    /// recursive.
    std::recursive_mutex &stateMutex()
    {
        return stateMutex_;
    }

  private:
    LuaContextManager();
    ~LuaContextManager();

    lua_State *L_ = nullptr;
    std::recursive_mutex stateMutex_;
    LuaContextManager(const LuaContextManager &) = delete;
    LuaContextManager &operator=(const LuaContextManager &) = delete;
};
/// Scoped hold on the Lua state. Take this before touching the state and
/// keep it for the whole interaction, including reading results back off the
/// stack (#329).
using LuaLock = std::lock_guard<std::recursive_mutex>;

} // namespace LuaScripting
