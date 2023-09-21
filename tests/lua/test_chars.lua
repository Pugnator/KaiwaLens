package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"

require("waka")
utf = require("UnicodeHelpers")
lu = require('luaunit')

function test_isJCommonKanji()
    lu.assertTrue(isJCommonKanji(utf8.codepoint("人")))
    lu.assertFalse(isJCommonKanji(utf8.codepoint("A")))
end

function test_isJRareKanji()
    lu.assertTrue(isJRareKanji(utf8.codepoint("㐁")))
    lu.assertFalse(isJRareKanji(utf8.codepoint("A")))
end

function test_isJKanji()
    lu.assertTrue(isJKanji(utf8.codepoint("山")))
    lu.assertFalse(isJKanji(utf8.codepoint("A")))
end

function test_isJKatakana()
    lu.assertTrue(isJKatakana(utf8.codepoint("カ")))
    lu.assertFalse(isJKatakana(utf8.codepoint("A")))
end

function test_isJHiragana()
    lu.assertTrue(isJHiragana(utf8.codepoint("ひ")))
    lu.assertFalse(isJHiragana(utf8.codepoint("A")))
end

function test_isJPunctuation()
    lu.assertTrue(isJPunctuation(utf8.codepoint("、")))
    lu.assertFalse(isJPunctuation(utf8.codepoint("A")))
end

function test_isCyrillic()
    lu.assertTrue(isCyrillic(utf8.codepoint("т")))
    lu.assertFalse(isCyrillic(utf8.codepoint("A")))
end

function test_isLatin()
    lu.assertTrue(isLatin(utf8.codepoint("h")))
    lu.assertFalse(isLatin(utf8.codepoint("П")))
end

function test_isEndsWithA()
    lu.assertTrue(isEndsWithA(utf8.codepoint("な")))
    lu.assertFalse(isEndsWithA(utf8.codepoint("る")))
end

function test_isEndsWithI()
    lu.assertTrue(isEndsWithI(utf8.codepoint("し")))
    lu.assertFalse(isEndsWithI(utf8.codepoint("る")))
end

function test_isEndsWithU()
    lu.assertTrue(isEndsWithU(utf8.codepoint("す")))
    lu.assertFalse(isEndsWithU(utf8.codepoint("あ")))
end

function test_isEndsWithE()
    lu.assertTrue(isEndsWithE(utf8.codepoint("け")))
    lu.assertFalse(isEndsWithE(utf8.codepoint("む")))
end

function test_isEndsWithO()
    lu.assertTrue(isEndsWithO(utf8.codepoint("ど")))
    lu.assertFalse(isEndsWithO(utf8.codepoint("ぶ")))
end

-- Run the tests
os.exit(lu.LuaUnit.run())
