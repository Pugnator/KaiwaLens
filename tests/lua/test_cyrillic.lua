package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"

local waka = require("waka")
local utf = require("UnicodeHelpers")
local lu = require('luaunit')

-- Utility function to perform conversion and verification for both directions.
local function convertAndAssert(hiragana, expectedTransliterated)
    local kiriji = waka.toKiriji(hiragana)
    local hiragana2 = waka.fromKiriji(kiriji)
    lu.assertEquals(kiriji, expectedTransliterated)
    lu.assertEquals(hiragana2, hiragana)
end

-- Testing Hiragana with sokuon (consonant doubling).
function test_SokuonHiraganaPolivanov()
    convertAndAssert("もっと", "мотто")
    convertAndAssert("ちょっと", "тётто")
    convertAndAssert("じっせん", "дзиссэн")
end

-- Test cases for Katakana with sokuon should go here when they're defined.
function test_SokuonKatakanaPolivanov()
    -- Pending implementation.
end

-- Testing Hiragana with chouon (long vowels).
function test_ChouonHiraganaPolivanov()
    convertAndAssert("おかあさん", "ока:сан")
    convertAndAssert("おはよう", "охаё:")
    convertAndAssert("ねえさん", "нэ:сан")
	convertAndAssert("とうきょう", "то:кё:")
end

-- Edge cases and additional tests can be added here.
-- Examples:
function test_EdgeCases()
    -- Testing empty strings.
    convertAndAssert("", "")
    -- Testing single characters.
    convertAndAssert("あ", "а")
    -- Testing invalid characters (assuming your functions should handle them).
    lu.assertError(waka.toKiriji, "🙂")
    lu.assertError(waka.fromKiriji, "123")
end

-- Running all the tests.
os.exit(lu.LuaUnit.run())
