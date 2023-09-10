package.path = package.path .. ";luaunit/?.lua"
package.path = package.path .. ";tests/luaunit/?.lua"
package.path = package.path .. ";lua/dictionary/?.lua"
package.path = package.path .. ";../waka.dll"

lu = require('luaunit')
require("waka")

function testCorupsErase()
    lu.assertIsTrue(removeJLPTdict())
    lu.assertIsTrue(removeTatoebaDict())
    lu.assertIsTrue(removeJmDict())
    lu.assertIsTrue(removeKanjiVG())
    lu.assertIsTrue(removeKanji())

    lu.assertIsTrue(isKanjiEmpty())
    lu.assertIsTrue(isKanjiVGEmpty())
    lu.assertIsTrue(isJmDictEmpty())
    lu.assertIsTrue(isTatoebaDict())
    lu.assertIsTrue(isJLPTdictEmpty())
end

function testCorupsUpdate()
    lu.assertIsTrue(removeJLPTdict())
    lu.assertIsTrue(removeTatoebaDict())
    lu.assertIsTrue(removeJmDict())
    lu.assertIsTrue(removeKanjiVG())
    lu.assertIsTrue(removeKanji())
    
    lu.assertIsTrue(updateJLPTdict())
    lu.assertIsTrue(updateKanji())
    lu.assertIsTrue(updateJmDict())
    lu.assertIsTrue(updateTatoebaDict())
    lu.assertIsTrue(updateKanjiVG())

    lu.assertIsFalse(isKanjiEmpty())
    lu.assertIsFalse(isKanjiVGEmpty())
    lu.assertIsFalse(isJmDictEmpty())
    lu.assertIsFalse(isTatoebaDict())
    lu.assertIsFalse(isJLPTdictEmpty())
end

function testCorupsReindex()    
    lu.assertIsTrue(reindexDatabases())
end

os.exit(lu.LuaUnit.run())
--[[
    LUA_REGISTER_FUNCTION(ctx, "updateDatabases", DictMgmt_updateDatabases);
    LUA_REGISTER_FUNCTION(ctx, "reindexDatabases", DictMgmt_reindexDatabases);
    LUA_REGISTER_FUNCTION(ctx, "updateKanjiVG", DictMgmt_updateKanjiVG);
    LUA_REGISTER_FUNCTION(ctx, "updateJmDict", DictMgmt_updateJmDict);
    LUA_REGISTER_FUNCTION(ctx, "updateTatoebaDict", DictMgmt_updateTatoebaDict);
    LUA_REGISTER_FUNCTION(ctx, "updateJLPTdict", DictMgmt_updateJLPTdict);
    LUA_REGISTER_FUNCTION(ctx, "removeJLPTdict", DictMgmt_removeJLPTdict);
    LUA_REGISTER_FUNCTION(ctx, "removeTatoebaDict", DictMgmt_removeTatoebaDict);
    LUA_REGISTER_FUNCTION(ctx, "removeJmDict", DictMgmt_removeJmDict);
    LUA_REGISTER_FUNCTION(ctx, "removeKanjiVG", DictMgmt_removeKanjiVG);
    LUA_REGISTER_FUNCTION(ctx, "isKanjiVGEmpty", DictMgmt_isKanjiVGEmpty);
    LUA_REGISTER_FUNCTION(ctx, "isJmDictEmptyEmpty", DictMgmt_isJmDictEmptyEmpty);
    LUA_REGISTER_FUNCTION(ctx, "isTatoebaDictEmpty", DictMgmt_isTatoebaDictEmpty);
    LUA_REGISTER_FUNCTION(ctx, "isJLPTdictEmpty", DictMgmt_isJLPTdictEmpty);
]] -- 
