#pragma once
#include <cstdint>
#include <lua.hpp>

#include "kaiwa_api.hh"

namespace LuaScripting
{
class ScriptExecutor
{
  public:
    ScriptExecutor();

    bool loadScriptFromString(const char *script);
    bool loadScriptFromTextFile(const char *fileName);
    bool loadScriptFromBinaryFile(const char *fileName);
    void loadScriptFromResource(const uint8_t *start, const uint8_t *end);
    /// Runs what was loaded; false, with the error logged, when it fails.
    bool execute();

  private:
    bool isFuncExists(const char *funcName);
    lua_State *luactx;
};
} // namespace LuaScripting

KAIWA_API bool runScriptFromTextFile(const char *fileName);
