package.path = package.path .. ";tests/luaunit/?.lua"

require("waka")
utf = require("UnicodeHelpers")
lu = require('luaunit')

romanizationTypes = RomanizationTypes()

function conversionAndAssertionH(hiragana, expectedTranslitered, romanizationType)
    local input32 = utf.toString32(hiragana)
    local romaji32 = toRomaji(input32, romanizationType)
    local hiragana32 = fromRomaji(romaji32, false)
    local romaji8 = utf.fromString32(romaji32)
    local hiragana8 = utf.fromString32(hiragana32)
    lu.assertEquals(romaji8, expectedTranslitered)
    -- print("hiragana32: " .. hiragana8)
    lu.assertEquals(hiragana8, hiragana)
end

function conversionAndAssertionK(katakana, expectedTranslitered, romanizationType)
    local input32 = utf.toString32(katakana)
    local romaji32 = toRomaji(input32, romanizationType)
    local katakana32 = fromRomaji(romaji32, true)
    local romaji8 = utf.fromString32(romaji32)
    local katakana8 = utf.fromString32(katakana32)
    lu.assertEquals(romaji8, expectedTranslitered)
    -- print("katakana32: " .. katakana8)
    lu.assertEquals(katakana8, katakana)
end

function test_MixedCharacters()
    conversionAndAssertionH("2ちょっと", "2chotto", romanizationTypes.Hepburn)
    conversionAndAssertionH("2ちょ13っと", "2cho13tto", romanizationTypes.Hepburn)
end

function test_HiraganaBasic()
    conversionAndAssertionH("じぇんこ", "jenko", romanizationTypes.Hepburn)
    conversionAndAssertionH("こんにち", "konnichi", romanizationTypes.Hepburn)
    conversionAndAssertionH("こんばん", "konban", romanizationTypes.Hepburn)
    conversionAndAssertionH("じゃっぷ", "jappu", romanizationTypes.Hepburn)
    conversionAndAssertionH("ぴよぴよ", "piyopiyo", romanizationTypes.Hepburn)
    conversionAndAssertionH("ぢりま", "jirima", romanizationTypes.Hepburn)
    conversionAndAssertionH("づつじ", "zutsuji", romanizationTypes.Hepburn)
    conversionAndAssertionH("ひげ", "hige", romanizationTypes.Hepburn)
    conversionAndAssertionH("つじ", "tsuji", romanizationTypes.Hepburn)
    conversionAndAssertionH("づつ", "zutsu", romanizationTypes.Hepburn)
end

function test_KatakanaBasic()
    conversionAndAssertionK("コンニチ", "konnichi", romanizationTypes.Hepburn)
    conversionAndAssertionK("コンバン", "konban", romanizationTypes.Hepburn)
    conversionAndAssertionK("ジャップ", "jappu", romanizationTypes.Hepburn)
    conversionAndAssertionK("ピヨピヨ", "piyopiyo", romanizationTypes.Hepburn)
    conversionAndAssertionK("ヂリマ", "jirima", romanizationTypes.Hepburn)
    conversionAndAssertionK("ヅツジ", "zutsuji", romanizationTypes.Hepburn)
    conversionAndAssertionK("ヒゲ", "hige", romanizationTypes.Hepburn)
    conversionAndAssertionK("ツジ", "tsuji", romanizationTypes.Hepburn)
    conversionAndAssertionK("ヅツ", "zutsu", romanizationTypes.Hepburn)
end

function test_SokuonHiraganaHepburn()
    conversionAndAssertionH("もっと", "motto", romanizationTypes.Hepburn)
    conversionAndAssertionH("ちょっと", "chotto", romanizationTypes.Hepburn)
    conversionAndAssertionH("おっと", "otto", romanizationTypes.Hepburn)
    conversionAndAssertionH("いったい", "ittai", romanizationTypes.Hepburn)
end

function test_SokuonKatakanaHepburn()
    conversionAndAssertionK("モット", "motto", romanizationTypes.Hepburn)
    conversionAndAssertionK("チョット", "chotto", romanizationTypes.Hepburn)
    conversionAndAssertionK("オット", "otto", romanizationTypes.Hepburn)
    conversionAndAssertionK("イッタイ", "ittai", romanizationTypes.Hepburn)
end

function test_ChouonHiraganaHepburn()
    conversionAndAssertionH("おかあ", "okā", romanizationTypes.Hepburn)
    conversionAndAssertionH("おはよう", "ohayō", romanizationTypes.Hepburn)
    conversionAndAssertionH("とうきょう", "tōkyō", romanizationTypes.Hepburn)
    conversionAndAssertionH("おとうさん", "otōsan", romanizationTypes.Hepburn)
    conversionAndAssertionH("おじいさん", "ojiisan", romanizationTypes.Hepburn)
end

function test_ChouonKatakanaHepburn()
    conversionAndAssertionK("オカア", "okā", romanizationTypes.Hepburn)
    conversionAndAssertionK("オハヨウ", "ohayō", romanizationTypes.Hepburn)
    conversionAndAssertionK("トウキョウ", "tōkyō", romanizationTypes.Hepburn)
    conversionAndAssertionK("オトウサン", "otōsan", romanizationTypes.Hepburn)
    conversionAndAssertionK("オジイサン", "ojiisan", romanizationTypes.Hepburn)
end

function test_YouonHiraganaHepburn()
    conversionAndAssertionH("きゃく", "kyaku", romanizationTypes.Hepburn)
    conversionAndAssertionH("しょう", "shō", romanizationTypes.Hepburn)
    conversionAndAssertionH("ちゅう", "chū", romanizationTypes.Hepburn)
end

function test_YouonKatakanaHepburn()
    conversionAndAssertionK("キャク", "kyaku", romanizationTypes.Hepburn)
    conversionAndAssertionK("ショウ", "shō", romanizationTypes.Hepburn)
    conversionAndAssertionK("チュウ", "chū", romanizationTypes.Hepburn)
end

-- Hepburn

function test_ChouonHiraganaHepburn()
    conversionAndAssertionH("おかあ", "okā", romanizationTypes.Hepburn)
    conversionAndAssertionH("おはよう", "ohayō", romanizationTypes.Hepburn)
    conversionAndAssertionH("とうきょう", "tōkyō", romanizationTypes.Hepburn)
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
