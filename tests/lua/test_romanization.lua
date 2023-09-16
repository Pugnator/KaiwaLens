package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"

require("waka")
utf = require("UnicodeHelpers")
lu = require('luaunit')

romanizationTypes = RomanizationTypes()

function conversionAndAssertionH(hiragana, expectedTranslitered)
    local input32 = utf.toString32(hiragana)
    local romaji32 = toRomaji(input32, romanizationTypes.Hepburn)
    local hiragana32 = fromRomaji(romaji32, false)
    local romaji8 = utf.fromString32(romaji32)
    local hiragana8 = utf.fromString32(hiragana32)
    lu.assertEquals(romaji8, expectedTranslitered)
    lu.assertEquals(hiragana8, hiragana)
end

function conversionAndAssertionK(katakana, expectedTranslitered)
    local input32 = utf.toString32(katakana)
    local romaji32 = toRomaji(input32, romanizationTypes.Hepburn)
    local katakana32 = fromRomaji(romaji32, true)
    local romaji8 = utf.fromString32(romaji32)
    local katakana8 = utf.fromString32(katakana32)
    lu.assertEquals(romaji8, expectedTranslitered)
    -- print("katakana32: " .. katakana8)
    -- lu.assertEquals(katakana8, katakana)
end

function test_MixedCharacters()
    conversionAndAssertionH("2ちょっと", "2chotto")
    conversionAndAssertionH("2ちょ13っと", "2cho13tto")
end

function test_HiraganaBasic()
    conversionAndAssertionH("じぇんこ", "jenko")
    conversionAndAssertionH("こんにち", "konnichi")
    conversionAndAssertionH("こんばん", "konban")
    conversionAndAssertionH("じゃっぷ", "jappu")
    conversionAndAssertionH("ぴよぴよ", "piyopiyo")
    conversionAndAssertionH("ひげ", "hige")
    conversionAndAssertionH("つじ", "tsuji")
end

function test_KatakanaBasic()
    conversionAndAssertionK("コンニチ", "konnichi")
    conversionAndAssertionK("コンバン", "konban")
    conversionAndAssertionK("ジャップ", "jappu")
    conversionAndAssertionK("ピヨピヨ", "piyopiyo")
    conversionAndAssertionK("ヂリマ", "jirima")
    conversionAndAssertionK("ヅツジ", "zutsuji")
    conversionAndAssertionK("ヒゲ", "hige")
    conversionAndAssertionK("ツジ", "tsuji")
    conversionAndAssertionK("ヅツ", "zutsu")
end

function test_SokuonHiraganaHepburn()
    conversionAndAssertionH("もっと", "motto")
    conversionAndAssertionH("ちょっと", "chotto")
    conversionAndAssertionH("おっと", "otto")
    conversionAndAssertionH("いったい", "ittai")
end

function test_SokuonKatakanaHepburn()
    conversionAndAssertionK("モット", "motto")
    conversionAndAssertionK("チョット", "chotto")
    conversionAndAssertionK("オット", "otto")
    conversionAndAssertionK("イッタイ", "ittai")
end

function test_ChouonHiraganaHepburn()
    conversionAndAssertionH("おかあ", "okā")
    conversionAndAssertionH("おはよう", "ohayō")
    conversionAndAssertionH("とうきょう", "tōkyō")
    conversionAndAssertionH("おとうさん", "otōsan")
    conversionAndAssertionH("おじいさん", "ojiisan")
end

function test_ChouonKatakanaHepburn()
    conversionAndAssertionK("オカア", "okā")
    conversionAndAssertionK("オハヨウ", "ohayō")
    conversionAndAssertionK("トウキョウ", "tōkyō")
    conversionAndAssertionK("オトウサン", "otōsan")
    conversionAndAssertionK("オジイサン", "ojiisan")
end

function test_YouonHiraganaHepburn()
    conversionAndAssertionH("きゃく", "kyaku")
    conversionAndAssertionH("しょう", "shō")
    conversionAndAssertionH("ちゅう", "chū")
end

function test_YouonKatakanaHepburn()
    conversionAndAssertionK("キャク", "kyaku")
    conversionAndAssertionK("ショウ", "shō")
    conversionAndAssertionK("チュウ", "chū")
end

function test_ChouonHiraganaHepburn()
    conversionAndAssertionH("おかあ", "okā")
    conversionAndAssertionH("おはよう", "ohayō")
    conversionAndAssertionH("とうきょう", "tōkyō")
end

function test_RomanizationPerformance()
    local test =
        "いろはにほへとちりぬるをわかよたれそつねならむうゐのおくやまけふこえてあさきゆめみしゑひもせすいろはにほへとちりぬるをわかよたれそつねならむうゐのおくやまけふこえてあさきゆめみしゑひもせす"
    local start = os.clock()
    for i = 1, 10000 do
        local result = utf.fromString32(toRomaji(utf.toString32(test), romanizationTypes.Hepburn))
    end
    local finish = os.clock()
    print("Conversion speed, Hepburn: " .. finish - start .. " seconds\n")
    -- lu.assertEvalToTrue(finish - start < 1.0)
end

os.exit(lu.LuaUnit.run())
