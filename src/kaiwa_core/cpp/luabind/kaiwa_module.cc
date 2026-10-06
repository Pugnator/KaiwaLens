#include <cstdint>
#include <cstdio>
#include <lua.hpp>
#include <luabind/lua_bind.hh>
#include "logger/log.hpp"
#include "kaiwa_api.hh"
#include "settings/manager.hh"
#include <luabind/module_config.hh>
#include <luabind/lua_context.hh>

/// Lua's `print`, routed to the logger *and* stdout (issue #303).
///
/// Logging alone was not enough: LuaUnit writes its progress dots through
/// io.stdout but its failure report through print, so a failing Lua suite
/// emitted dots and an exit code and nothing else. CI could say a Lua test
/// broke but never which one, and the detail that would have named the
/// culprit went to a log file nobody reads.
static int32_t lua_print(lua_State *L)
{
    int32_t nargs = lua_gettop(L);
    for (int32_t i = 1; i <= nargs; i++)
    {
        if (lua_isstring(L, i))
        {
            auto str = lua_tostring(L, i);
            if (str)
            {
                LOG_INFO("{}", str);
                (void)std::fputs(str, stdout);
            }
        }

        if (i < nargs)
        {
            LOG_INFO("\t");
            (void)std::fputc('\t', stdout);
        }
    }
    LOG_INFO("\n");
    (void)std::fputc('\n', stdout);
    // Scripts commonly end via os.exit(), which does not drain stdio, so a
    // buffered final report would be lost exactly when it matters most.
    (void)std::fflush(stdout);
    return 0;
}

extern "C" KAIWA_API int32_t luaopen_kaiwa_core(lua_State *L)
{
    LOG_DEBUG("Loading Kaiwa module\n");

    // Note: luaL_openlibs should already be called by the Lua state creator
    // Don't call it again here as it's wasteful and can cause issues

    // Logging from Lua function
    lua_pushcfunction(L, lua_print);
    lua_setglobal(L, "print");

    LOG_DEBUG("Registering DictManagement\n");
    LuaScripting::registerDictManagement(L);
    LOG_DEBUG("Registering KanaProcessor\n");
    LuaScripting::registerKanaProcessor(L);
    LOG_DEBUG("Registering DictSearch\n");
    LuaScripting::registerDictSearch(L);
    LOG_DEBUG("Registering UserNotes\n");
    LuaScripting::registerUserNotes(L);
    LOG_DEBUG("Registering Notes\n");
    LuaScripting::registerNotes(L);
    LOG_DEBUG("Registering Settings\n");
    LuaScripting::registerSettings(L);
    LOG_DEBUG("Registering Unicode\n");
    LuaScripting::registerUnicode(L);
    LOG_DEBUG("Registering Grammar\n");
    LuaScripting::registerGrammar(L);
    LOG_DEBUG("Registering ScriptUtilities\n");
    LuaScripting::registerScriptUtilities(L);
    LOG_DEBUG("Registering SpeechHost\n");
    LuaScripting::registerSpeechHost(L);
    LOG_DEBUG("Registering SimilarKanji\n");
    LuaScripting::registerSimilarKanji(L);
    LOG_DEBUG("Registering KnownWords\n");
    LuaScripting::registerKnownWords(L);

    for (const auto &moduleName : modulesToPreload)
    {
        if (!LuaScripting::preloadModule(L, moduleName))
        {
            LOG_DEBUG("Could not preload module {}\n", moduleName);
            return 0;
        }
    }

    // Seed the random generator
    lua_getglobal(L, "os");
    lua_getfield(L, -1, "time");
    if (lua_pcall(L, 0, 1, 0) != LUA_OK)
    {
        LOG_DEBUG("Error calling os.time: {}\n", lua_tostring(L, -1));
        return 0;
    }

    lua_getglobal(L, "math");
    lua_getfield(L, -1, "randomseed");
    lua_pushvalue(L, -3);

    if (lua_pcall(L, 1, 0, 0) != LUA_OK)
    {
        LOG_DEBUG("Error calling math.randomseed: {}\n", lua_tostring(L, -1));
        return 0;
    }

    LOG_DEBUG("Waka module loaded\n");
    return 1;
}