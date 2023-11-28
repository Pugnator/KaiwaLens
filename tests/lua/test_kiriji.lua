local utf = require("UtfChars")
local lu = require('LuaUnit')

local function convertTwoWaysH(hiragana, expectedTransliterated)
    local kiriji = toKiriji(hiragana)
    local hiragana2 = fromKiriji(kiriji)
    lu.assertEquals(kiriji, expectedTransliterated)
    lu.assertEquals(hiragana2, hiragana)
end

function _test_SokuonHiraganaPolivanov()
    convertTwoWaysH("もっと", "мотто")
    convertTwoWaysH("ちょっと", "тётто")
    convertTwoWaysH("じっせん", "дзиссэн")
end

function test_SokuonKatakanaPolivanov()
    -- Pending implementation.
end

function test_ChouonHiraganaPolivanov()
    convertTwoWaysH("おかあさん", "ока:сан")
    convertTwoWaysH("おはよう", "охаё:")
    convertTwoWaysH("ねえさん", "нэ:сан")
    convertTwoWaysH("とうきょう", "то:кё:")
end

function _test_EdgeCases()
    convertTwoWaysH("", "")
    convertTwoWaysH("あ", "а")
    lu.assertError(toKiriji, "🙂")
    lu.assertError(fromKiriji, "123")
end

os.exit(lu.LuaUnit.run())
