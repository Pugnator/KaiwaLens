package.path = package.path .. ";tests/luaunit/?.lua"

unicode = require("utf8")
lu = require('luaunit')
require("waka")

function test_isJCommonKanji()
    lu.assertTrue(isJCommonKanji(unicode.codepoint("人")))
    lu.assertFalse(isJCommonKanji(unicode.codepoint("A")))
end

function test_isJRareKanji()
    lu.assertTrue(isJRareKanji(unicode.codepoint("㐁")))
    lu.assertFalse(isJRareKanji(unicode.codepoint("A")))
end

function test_isJKanji()
    lu.assertTrue(isJKanji(unicode.codepoint("山")))
    lu.assertFalse(isJKanji(unicode.codepoint("A")))
end

function test_isJKatakana()
    lu.assertTrue(isJKatakana(unicode.codepoint("カ")))
    lu.assertFalse(isJKatakana(unicode.codepoint("A")))
end

function test_isJHiragana()
    lu.assertTrue(isJHiragana(unicode.codepoint("ひ")))
    lu.assertFalse(isJHiragana(unicode.codepoint("A")))
end

function test_isJPunctuation()
    lu.assertTrue(isJPunctuation(unicode.codepoint("、")))
    lu.assertFalse(isJPunctuation(unicode.codepoint("A")))
end

function test_isCyrillic()
    lu.assertTrue(isCyrillic(unicode.codepoint("т")))
    lu.assertFalse(isCyrillic(unicode.codepoint("A")))
end

function test_isLatin()
    lu.assertTrue(isLatin(unicode.codepoint("h")))
    lu.assertFalse(isLatin(unicode.codepoint("П")))
end

function test_isEndsWithA()
    lu.assertTrue(isEndsWithA(unicode.codepoint("な")))
    lu.assertFalse(isEndsWithA(unicode.codepoint("る")))
end

function test_isEndsWithI()
    lu.assertTrue(isEndsWithI(unicode.codepoint("し")))
    lu.assertFalse(isEndsWithI(unicode.codepoint("る")))
end

function test_isEndsWithU()
    lu.assertTrue(isEndsWithU(unicode.codepoint("す")))
    lu.assertFalse(isEndsWithU(unicode.codepoint("あ")))
end

function test_isEndsWithE()
    lu.assertTrue(isEndsWithE(unicode.codepoint("け")))
    lu.assertFalse(isEndsWithE(unicode.codepoint("む")))
end

function test_isEndsWithO()
    lu.assertTrue(isEndsWithO(unicode.codepoint("ど")))
    lu.assertFalse(isEndsWithO(unicode.codepoint("ぶ")))
end

-- Run the tests
os.exit(lu.LuaUnit.run())
