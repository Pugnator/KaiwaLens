package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"

require("waka")
utf = require("UnicodeHelpers")
lu = require('luaunit')

function conversionAndAssertion(latin, expectedKana)
    local utf32String = utf.toString32(latin)    
    local kana = fromRomaji(utf32String)
    local result32 = utf.fromString32(kana)

    lu.assertEquals(result32, expectedKana)    
end

function test_RomajiToHiragana()
    conversionAndAssertion("motto", "もっと")    
    conversionAndAssertion("chotto", "ちょっと")
    conversionAndAssertion("toukyou", "とうきょう")
    conversionAndAssertion("okaa", "おかあ")
    conversionAndAssertion("ohayou", "おはよう")    
end

os.exit(lu.LuaUnit.run())
