#pragma once
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "luabind/lua_context.hh"
#include "kaiwa_api.hh"
#include "logger/log.hpp"

namespace LuaScripting
{
using TableReference = int32_t;
class LuaTableFacade
{
  public:
    using Ptr = std::unique_ptr<LuaTableFacade>;

    // Exported per-member rather than at class level (#300 item 4): the
    // call surface is templates that must instantiate in the caller, and
    // marking the whole class would try to export those too. Only the
    // out-of-line members need to cross the boundary — without them the
    // facade was unreachable from the test binary, which is why #266's
    // crash path had no coverage.
    KAIWA_API explicit LuaTableFacade(const std::string &luaModule);
    KAIWA_API ~LuaTableFacade();

    LuaTableFacade(const LuaTableFacade &) = delete;
    LuaTableFacade &operator=(const LuaTableFacade &) = delete;

    template <typename Ret, typename... Args> Ret callMethod(const std::string &methodName, Args &&...args)
    {
        return callInternal<Ret>(CallMode::Method, methodName, std::forward<Args>(args)...);
    }

    template <typename Ret, typename... Args> Ret callFunction(const std::string &functionName, Args &&...args)
    {
        return callInternal<Ret>(CallMode::Function, functionName, std::forward<Args>(args)...);
    }

    KAIWA_API void newSelfInstance(int32_t newReference);

  private:
    enum class CallMode
    {
        Method,
        Function
    };

    lua_State *L_ = nullptr;
    int32_t tableRef_ = LUA_NOREF;

    template <typename Ret, typename... Args> Ret callInternal(CallMode mode, const std::string &name, Args &&...args)
    {
        // Held for the whole call, including reading the result back off the
        // stack. Locking only around lua_pcall would leave the pushes and the
        // result conversion racing (#329).
        LuaLock luaLock(LuaContextManager::getInstance().stateMutex());

        struct StackRestore
        {
            explicit StackRestore(lua_State *state) : L(state), top(lua_gettop(state))
            {
            }
            ~StackRestore()
            {
                lua_settop(L, top);
            }
            StackRestore(const StackRestore &) = delete;
            StackRestore &operator=(const StackRestore &) = delete;
            StackRestore(StackRestore &&) = delete;
            StackRestore &operator=(StackRestore &&) = delete;

            lua_State *L;
            int32_t top;
        };
        StackRestore restore(L_);

        lua_rawgeti(L_, LUA_REGISTRYINDEX, tableRef_);
        if (!lua_istable(L_, -1))
        {
            throw LuaException("Lua facade target is not a table");
        }

        lua_getfield(L_, -1, name.c_str());
        if (!lua_isfunction(L_, -1))
        {
            throw LuaException("Member '" + name + "' is not callable");
        }

        if (mode == CallMode::Method)
        {
            lua_pushvalue(L_, -2);
        }

        (luaPushArgs(std::forward<Args>(args)), ...);

        const int32_t argCount = static_cast<int32_t>(sizeof...(Args)) + (mode == CallMode::Method ? 1 : 0);
        if (const int32_t results = std::is_void_v<Ret> ? 0 : 1; lua_pcall(L_, argCount, results, 0) != LUA_OK)
        {
            std::string message;
            switch (const int32_t errorType = lua_type(L_, -1); errorType)
            {
            case LUA_TSTRING:
                message = lua_tostring(L_, -1);
                break;
            case LUA_TTABLE:
                lua_getfield(L_, -1, "message");
                if (lua_isstring(L_, -1))
                {
                    message = lua_tostring(L_, -1);
                }
                lua_pop(L_, 1);
                if (message.empty())
                {
                    message = "error table returned from Lua";
                }
                break;
            case LUA_TNUMBER:
                message = std::format("error number returned from Lua: {}", lua_tonumber(L_, -1));
                break;
            case LUA_TBOOLEAN:
                message = std::string("error boolean returned from Lua: ") + (lua_toboolean(L_, -1) ? "true" : "false");
                break;
            default:
                message = std::string("error value of type ") + lua_typename(L_, errorType);
                break;
            }

            luaL_traceback(L_, L_, message.c_str(), 1);
            const char *traceback = lua_tostring(L_, -1);
            std::string error = std::string("Error calling '") + name + "': " + (traceback ? traceback : message);
            lua_pop(L_, 1);
            lua_pop(L_, 1);
            throw LuaException(error);
        }

        if constexpr (std::is_void_v<Ret>)
        {
            return;
        }
        else
        {
            return getReturnValue<Ret>(-1);
        }
    }

    template <typename T> void luaPushArgs(const T &value)
    {
        using Arg = std::decay_t<T>;

        if constexpr (std::is_integral_v<Arg>)
        {
            lua_pushinteger(L_, static_cast<lua_Integer>(value));
        }
        else if constexpr (std::is_floating_point_v<Arg>)
        {
            lua_pushnumber(L_, static_cast<lua_Number>(value));
        }
        else if constexpr (std::is_same_v<Arg, const char *>)
        {
            lua_pushstring(L_, value);
        }
        else if constexpr (std::is_same_v<Arg, std::string>)
        {
            lua_pushstring(L_, value.c_str());
        }
        else
        {
            static_assert(std::is_integral_v<Arg> || std::is_floating_point_v<Arg> ||
                              std::is_same_v<Arg, const char *> || std::is_same_v<Arg, std::string>,
                          "Unsupported argument type for luaPushArgs");
        }
    }

    /// Throw (do not raise a Lua error) when @p index is not a table.
    ///
    /// luaL_checktype raises a raw Lua error, and these conversions run
    /// AFTER the surrounding lua_pcall has returned — so there is no
    /// protected frame to catch it. The error would longjmp across C++
    /// frames, skipping every destructor on the way out (StackRestore
    /// among them) and usually aborting the process. A Lua module whose
    /// return type drifted took the app down instead of raising something
    /// the caller could handle (#266).
    void requireTable(int32_t index)
    {
        if (!lua_istable(L_, index))
        {
            throw LuaException(std::string("Expected a table return value, got ") + luaL_typename(L_, index));
        }
    }

    template <typename T> T getReturnValue(int32_t index)
    {
        if (lua_isnil(L_, index))
        {
            return T();
        }

        if constexpr (std::is_same_v<T, std::string>)
        {
            // lua_tolstring returns nullptr for values that are neither string nor
            // number — constructing std::string from it is UB (#266).
            size_t len = 0;
            const char *cstr = lua_tolstring(L_, index, &len);
            if (cstr == nullptr)
            {
                throw LuaException(std::string("Expected a string return value, got ") + luaL_typename(L_, index));
            }
            return std::string(cstr, len);
        }
        else if constexpr (std::is_same_v<T, std::vector<std::string>>)
        {
            requireTable(index);

            std::vector<std::string> result;
            lua_pushnil(L_);
            while (lua_next(L_, index - 1) != 0)
            {
                // lua_tostring would CONVERT a number in place, replacing the
                // key's value slot mid-traversal and confusing the next
                // lua_next. Copy only genuine strings; numbers are read
                // through a separate conversion below.
                if (lua_type(L_, -1) == LUA_TSTRING)
                {
                    size_t len = 0;
                    const char *cstr = lua_tolstring(L_, -1, &len);
                    result.emplace_back(cstr, len);
                }
                else if (lua_isnumber(L_, -1))
                {
                    result.emplace_back(std::to_string(lua_tonumber(L_, -1)));
                }
                lua_pop(L_, 1);
            }

            return result;
        }
        else if constexpr (std::is_same_v<T, std::vector<uint32_t>>)
        {
            requireTable(index);

            std::vector<uint32_t> result;
            lua_pushnil(L_);
            while (lua_next(L_, index - 1) != 0)
            {
                // Accept any number, not only lua_isinteger: Lua arithmetic
                // yields floats readily (a count divided by something), and
                // silently dropping those produced short lists with no error
                // anywhere.
                if (lua_isnumber(L_, -1))
                {
                    const lua_Number value = lua_tonumber(L_, -1);
                    if (value >= 0 && value <= static_cast<lua_Number>(std::numeric_limits<uint32_t>::max()))
                    {
                        result.emplace_back(static_cast<uint32_t>(value));
                    }
                }
                lua_pop(L_, 1);
            }

            return result;
        }
        else if constexpr (std::is_same_v<T, TableReference>)
        {
            lua_pushvalue(L_, index);
            int32_t ref = luaL_ref(L_, LUA_REGISTRYINDEX);
            return static_cast<T>(ref);
        }
        // bool is integral in C++, but Lua booleans are not integers.
        else if constexpr (std::is_same_v<T, bool>)
        {
            return lua_toboolean(L_, index) != 0;
        }
        else if constexpr (std::is_integral_v<T>)
        {
            return static_cast<T>(lua_tointeger(L_, index));
        }
        else if constexpr (std::is_floating_point_v<T>)
        {
            return static_cast<T>(lua_tonumber(L_, index));
        }
        else
        {
            // Reject at compile time rather than falling off the end of a
            // value-returning function at run time, which is UB (#266). The old
            // code placed a throw after the if-constexpr chain, but for any type
            // that matched a branch the throw was unreachable, and for types that
            // matched none the compiler still had to instantiate a path with no
            // return.
            static_assert(sizeof(T) == 0, "LuaTableFacade::getReturnValue: unsupported return type. "
                                          "Supported: std::string, std::vector<std::string>, "
                                          "std::vector<unsigned>, TableReference, integral, "
                                          "floating point, bool, void.");
        }
    }

    bool checkLuaTable(lua_State *L, int32_t tableRef);
};
} // namespace LuaScripting
