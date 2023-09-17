package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"

require("waka")
utf = require("UnicodeHelpers")
lu = require('luaunit')

function convertH(hiragana, expectedTranslitered)
    local utf32String = utf.toString32(hiragana)
    local transliteredResult = toKiriji(utf32String)
    local result32 = utf.fromString32(transliteredResult)
    lu.assertEquals(result32, expectedTranslitered)
end

function test_SokuonHiraganaPolivanov()
    convertH("もっと", "мотто")
    convertH("ちょっと", "тётто")
    convertH("とうきょう", "то:кё:")
end

function test_SokuonKatakanaPolivanov()
end

function test_ChouonHiraganaPolivanov()
    convertH("おかあ", "ока:")
    convertH("おはよう", "охаё:")
    convertH("とうきょう", "то:кё:")
end

os.exit(lu.LuaUnit.run())
