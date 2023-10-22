package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"

require("waka")
utf = require("UnicodeHelpers")
lu = require('luaunit')

function test_CorupsErase()
    lu.assertIsTrue(removeDictionaries())
    
    lu.assertIsTrue(isKanjiEmpty())
    lu.assertIsTrue(isJmDictEmpty())
    lu.assertIsTrue(isTatoebaDictEmpty())
    lu.assertIsTrue(isJLPTdictEmpty())
end

function test_CorupsUpdate()
    lu.assertIsTrue(removeDictionaries())
    lu.assertIsTrue(updateJLPTdict(true))
    --lu.assertIsTrue(updateKanji(true))
    lu.assertIsTrue(updateJmDict(true))
    --lu.assertIsTrue(updateTatoebaDict(true))

    --lu.assertIsFalse(isKanjiEmpty())
    lu.assertIsFalse(isJmDictEmpty())
    --lu.assertIsFalse(isTatoebaDictEmpty())
    lu.assertIsFalse(isJLPTdictEmpty())

    lu.assertIsTrue(removeDictionaries())
    
    lu.assertIsTrue(isKanjiEmpty())
    lu.assertIsTrue(isJmDictEmpty())
    lu.assertIsTrue(isTatoebaDictEmpty())
    lu.assertIsTrue(isJLPTdictEmpty())
end

function test_CorupsReindex()
    lu.assertIsTrue(reindexDatabases())
end

os.exit(lu.LuaUnit.run())
