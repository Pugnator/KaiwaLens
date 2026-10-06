/**
 * @file constructions.cc
 * @brief Bridge to the Lua Constructions catalogue (issue #271).
 */

#include "nihongo/grammar/constructions.hh"

#include "luabind/lua_context.hh"
#include "luabind/lua_facade.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include <cstdint>

namespace Grammar
{
namespace
{
std::string readStringField(lua_State *L, int32_t tableIndex, const char *field)
{
    std::string result;
    lua_getfield(L, tableIndex, field);
    if (lua_isstring(L, -1))
    {
        size_t len = 0;
        const char *value = lua_tolstring(L, -1, &len);
        result.assign(value, len);
    }
    lua_pop(L, 1);
    return result;
}

std::size_t readSizeField(lua_State *L, int32_t tableIndex, const char *field)
{
    std::size_t result = 0;
    lua_getfield(L, tableIndex, field);
    if (lua_isinteger(L, -1))
    {
        const lua_Integer value = lua_tointeger(L, -1);
        if (value > 0)
        {
            result = static_cast<std::size_t>(value);
        }
    }
    lua_pop(L, 1);
    return result;
}
} // namespace

class ConstructionFinder::Impl
{
  public:
    std::vector<ConstructionMatch> find(const std::string &utf8) const
    {
        RECORD_CALL();

        std::vector<ConstructionMatch> matches;
        if (utf8.empty())
        {
            return matches;
        }

        // The whole sequence, not the call alone: find() returns a registry
        // reference that is walked below, and another thread inside the state
        // between the two would be reading a stack it does not own (#329).
        // The facade re-enters this lock; it is recursive for that reason.
        LuaScripting::LuaLock luaLock(LuaScripting::LuaContextManager::getInstance().stateMutex());

        auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
        LuaScripting::TableReference tableRef = LUA_NOREF;
        try
        {
            tableRef = facade_->callFunction<LuaScripting::TableReference>("find", utf8);

            lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
            const int32_t listIndex = lua_gettop(L);
            lua_pushnil(L);
            while (lua_next(L, listIndex) != 0)
            {
                if (lua_istable(L, -1))
                {
                    const int32_t entryIndex = lua_absindex(L, -1);
                    ConstructionMatch match;
                    match.surface = readStringField(L, entryIndex, "surface");
                    match.id = readStringField(L, entryIndex, "id");
                    match.name = readStringField(L, entryIndex, "name");
                    match.meaning = readStringField(L, entryIndex, "meaning");
                    match.from = readSizeField(L, entryIndex, "from");
                    match.to = readSizeField(L, entryIndex, "to");
                    if (!match.surface.empty() && !match.name.empty())
                    {
                        matches.push_back(std::move(match));
                    }
                }
                lua_pop(L, 1);
            }
            lua_pop(L, 1);
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_DEBUG("ConstructionFinder Lua exception: {}\n", e.what());
            matches.clear();
        }

        if (tableRef != LUA_NOREF)
        {
            luaL_unref(L, LUA_REGISTRYINDEX, tableRef);
        }
        return matches;
    }

  private:
    LuaScripting::LuaTableFacade::Ptr facade_ = std::make_unique<LuaScripting::LuaTableFacade>("Constructions");
};

ConstructionFinder::ConstructionFinder() : pimpl_(std::make_unique<Impl>())
{
}

ConstructionFinder::~ConstructionFinder() = default;

std::vector<ConstructionMatch> ConstructionFinder::find(const std::string &utf8) const
{
    return pimpl_->find(utf8);
}
} // namespace Grammar
