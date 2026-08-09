#if defined(__GNUC__) && (__GNUC__ >= 4)
#if not defined(_WIN32) and not defined(__MINGW32__) and not defined(__MINGW64__)
#include <dlfcn.h>
#include <libgen.h>
#include <string.h>
#include <unistd.h>
#endif
#endif

#include <luabind/lua_context.hpp>
#include "logger/log.hpp"

#if defined(__GNUC__) && (__GNUC__ >= 4)
#if not defined(_WIN32) and not defined(__MINGW32__) and not defined(__MINGW64__)
namespace
{
std::string getKaiwaLibPath()
{
    char exePath[PATH_MAX];
    ssize_t len = readlink("/proc/self/exe", exePath, sizeof(exePath) - 1);
    if (len == -1)
    {
        LOG_DEBUG("Error finding executable path\n");
        return std::string();
    }
    exePath[len] = '\0';
    char *exeDir = dirname(strdup(exePath));
    char libPath[PATH_MAX];
    snprintf(libPath, sizeof(libPath), "%s/kaiwa_core.so", exeDir);
    return libPath;
}
} // namespace
#endif
#endif

namespace LuaScripting
{
lua_State *LuaContextManager::getLuaState() const
{
    return L_;
}

LuaContextManager &LuaContextManager::getInstance()
{
    static LuaContextManager instance;
    return instance;
}

LuaContextManager::LuaContextManager()
{
    LOG_DEBUG("Creating Lua context\n");
    L_ = luaL_newstate();
    if (!L_)
    {
        throw LuaException("Failed to create a new Lua state");
    }

    luaL_openlibs(L_);

#if defined(__GNUC__) && (__GNUC__ >= 4)
#if not defined(_WIN32) and not defined(__MINGW32__) and not defined(__MINGW64__)
    std::string wakaPath = getKaiwaLibPath();
    LOG_DEBUG("Kaiwa library is located at {}\n", wakaPath);
    lua_getglobal(L_, "package");
    lua_getfield(L_, -1, "cpath");
    lua_pushfstring(L_, ";%s", wakaPath.c_str());
    lua_concat(L_, 2);
    lua_setfield(L_, -2, "cpath");
    lua_pop(L_, 1);
#endif
#endif

    // Verify require is available
    lua_getglobal(L_, "require");
    if (!lua_isfunction(L_, -1))
    {
        LOG_DEBUG("Error: 'require' function not available after luaL_openlibs\n");
        lua_pop(L_, 1);
        throw LuaException("Error: 'require' function not available");
    }

    lua_pushstring(L_, "kaiwa_core");
    if (lua_pcall(L_, 1, 1, 0) != 0)
    {
        LOG_DEBUG("Error requiring 'kaiwa_core': {}\n", lua_tostring(L_, -1));
        lua_pop(L_, 1);
        throw LuaException("Error requiring 'kaiwa_core'");
    }

    LOG_DEBUG("Lua context created\n");
}

LuaContextManager::~LuaContextManager()
{
    lua_close(L_);
}
} // namespace LuaScripting