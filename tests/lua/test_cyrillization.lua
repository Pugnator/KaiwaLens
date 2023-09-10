package.path = package.path .. ";tests/luaunit/?.lua"

utf = require("utf_helpers")
lu = require('luaunit')
require("waka")

cyrillizationTypes = CyrillizationTypes()

function conversionAndAssertion(hiragana, expectedTranslitered, cyrillizationType)
    local utf32String = utf.toString32(hiragana)
    local transliteredResult = toKiriji(utf32String, cyrillizationType)
    local result32 = utf.fromString32(transliteredResult)

    lu.assertEquals(result32, expectedTranslitered)
end

function test_SokuonHiraganaPolivanov()
    conversionAndAssertion("もっと", "мотто", cyrillizationTypes.Polivanov)
    conversionAndAssertion("ちょっと", "тётто", cyrillizationTypes.Polivanov)
    conversionAndAssertion("とうきょう", "то:кё:", cyrillizationTypes.Polivanov)
end

function test_SokuonKatakanaPolivanov()
end

function test_ChouonHiraganaPolivanov()
    conversionAndAssertion("おかあ", "ока:", cyrillizationTypes.Polivanov)
    conversionAndAssertion("おはよう", "охаё:", cyrillizationTypes.Polivanov)
    conversionAndAssertion("とうきょう", "то:кё:", cyrillizationTypes.Polivanov)
end

function test_ChouonKatakanaWaapuro()
end

function test_RomajiAndBackWaapuro()
    local hiragana =
        "いろはにほへとちりぬるをわかよたれそつねならむうゐのおくやまけふこえてあさきゆめみしゑひもせす"
    local romaji = "irohanihohetotirinuruwokawayotaresotsunenaramuwinookuyamakehukoe"

    local hiragana = "あいこうしゃ"
    local romaji = "айко:ся"
    local result = utf.fromString32(toKiriji(utf.toString32(hiragana)), cyrillizationTypes.Polivanov)
    lu.assertEquals(result, romaji)
end

os.exit(lu.LuaUnit.run())
