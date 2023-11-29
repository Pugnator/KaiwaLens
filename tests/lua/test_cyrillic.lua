package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"

require("waka")
utf = require("UnicodeHelpers")
lu = require('luaunit')

function convertH(hiragana, expectedTranslitered)    
    local transliteredResult = toKiriji(hiragana)    
    lu.assertEquals(transliteredResult, expectedTranslitered)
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
