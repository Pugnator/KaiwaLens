local utf = require("UtfChars")
local lu = require('LuaUnit')
local num = require("LexiconNumerals")

function test_digits()
    lu.assertEquals(num:numberToKanjiString(0), "零")
    lu.assertEquals(num:numberToKanjiString(1), "一")
    lu.assertEquals(num:numberToKanjiString(2), "二")
    lu.assertEquals(num:numberToKanjiString(3), "三")
end

function test_numbers()
    lu.assertEquals(num:numberToKanjiString(2036521801), "二十億三千六百五十二万千八百一")
    lu.assertEquals(num:numberToKanjiString(9836703), "九百八十三万六千七百三")
    lu.assertEquals(num:numberToKanjiString(10000), "一万")
    lu.assertEquals(num:numberToKanjiString(2025), "二千二十五")
    lu.assertEquals(num:numberToKanjiString(469), "四百六十九")
    lu.assertEquals(num:numberToKanjiString(302), "三百二")
    lu.assertEquals(num:numberToKanjiString(151), "百五十一")
    lu.assertEquals(num:numberToKanjiString(17), "十七")
    lu.assertEquals(num:numberToKanjiString(11), "十一")
    lu.assertEquals(num:numberToKanjiString(10000000), "一千万")
    lu.assertEquals(num:numberToKanjiString(15000000), "千五百万")
    lu.assertEquals(num:numberToKanjiString(1500), "千五百")
    lu.assertEquals(num:numberToKanjiString(4002), "四千二")
end

os.exit(lu.LuaUnit.run())
