local utf = require("UtfChars")
local lu = require('LuaUnit')

local function convertTwoWaysH(hiragana, expectedTransliterated)
    local kiriji = toKiriji(hiragana)
    local hiragana2 = fromKiriji(kiriji)
    lu.assertEquals(kiriji, expectedTransliterated)
    lu.assertEquals(hiragana2, hiragana)
end

function test_SokuonHiraganaPolivanov()
    convertTwoWaysH("もっと", "мотто")
    convertTwoWaysH("ちょっと", "тётто")
    convertTwoWaysH("じっせん", "дзиссэн")
    convertTwoWaysH("でんしこうがく", "дэнсико:гаку")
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

function test_EdgeCases()
    convertTwoWaysH("", "")
    convertTwoWaysH("あ", "а")
    lu.assertNotEquals(toKiriji, "🙂")
    lu.assertNotEquals(fromKiriji, "123")
end

os.exit(lu.LuaUnit.run())
