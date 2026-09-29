utf = require("UtfChars")
lu = require('LuaUnit')

romanizationTypes = RomanizationTypes()

function convertH(hiragana, expectedTranslitered)
    local romaji = toRomaji(hiragana, romanizationTypes.Hepburn)
    lu.assertEquals(romaji, expectedTranslitered)
end

function convertK(katakana, expectedTranslitered)
    local romaji = toRomaji(katakana, romanizationTypes.Hepburn)
    lu.assertEquals(romaji, expectedTranslitered)
end

function convertTwoWaysH(hiragana, expectedTranslitered)
    local romaji = toRomaji(hiragana, romanizationTypes.Hepburn)
    local hiraganaConverted = fromRomaji(romaji, false)
    lu.assertEquals(romaji, expectedTranslitered)
    lu.assertEquals(hiraganaConverted, hiragana)
end

function convertTwoWaysK(katakana, expectedTranslitered)
    local romaji = toRomaji(katakana, romanizationTypes.Hepburn)
    local katakanaConverted = fromRomaji(romaji, true)
    lu.assertEquals(romaji, expectedTranslitered)
    lu.assertEquals(katakanaConverted, katakana)
end

function test_MixedCharacters()
    convertTwoWaysH("2ちょっと", "2chotto")
    convertTwoWaysH("2ちょ13っと", "2cho13tto")
end

function test_HiraganaBasic()
    convertTwoWaysH("じぇんこ", "jenko")
    convertTwoWaysH("こんにち", "konnichi")
    convertTwoWaysH("こんばん", "konban")
    convertTwoWaysH("じゃっぷ", "jappu")
    convertTwoWaysH("ぴよぴよ", "piyopiyo")
    convertTwoWaysH("ひげ", "hige")
    convertTwoWaysH("つじ", "tsuji")
    convertTwoWaysH("ばしょ", "basho")
    convertTwoWaysH("かびん", "kabin")
    convertTwoWaysH("みかん", "mikan")
    convertTwoWaysH("せんぱい", "senpai")
    convertTwoWaysH("もんもん", "monmon")
    convertTwoWaysH("がっこう", "gakkō")
    convertTwoWaysH("りんご", "ringo")
    convertTwoWaysH("ぎんこう", "ginkō")
    convertTwoWaysH("きぎょう", "kigyō")
    convertTwoWaysH("ほん", "hon")
    convertTwoWaysH("はは", "haha")
    convertTwoWaysH("やくしゃ", "yakusha")
    convertTwoWaysH("ゆず", "yuzu")
    convertTwoWaysH("くる", "kuru")
    convertTwoWaysH("はっき", "hakki")
    convertTwoWaysH("きょうかい", "kyōkai")
    convertTwoWaysH("けっきょく", "kekkyoku")
    convertTwoWaysH("みかん", "mikan")
    convertTwoWaysH("せんぱい", "senpai")
    convertTwoWaysH("もんもん", "monmon")
    convertTwoWaysH("みゃく", "myaku")
    convertTwoWaysH("なっとう", "nattō")
    convertTwoWaysH("かんたん", "kantan")
    convertTwoWaysH("にわ", "niwa")
    convertTwoWaysH("こんにゃく", "konnyaku")
    convertTwoWaysH("きんちょう", "kinchō")
    convertTwoWaysH("りんご", "ringo")
    convertTwoWaysH("なんきょく", "nankyoku")
    convertTwoWaysH("にほん", "nihon")
    convertTwoWaysH("たんぽぽ", "tanpopo")
    convertTwoWaysH("はっぴょう", "happyō")
    convertTwoWaysH("ろく", "roku")
    convertTwoWaysH("そら", "sora")
    convertTwoWaysH("りょうり", "ryōri")
    convertTwoWaysH("する", "suru")
    convertTwoWaysH("さっそう", "sassō")
    convertTwoWaysH("たべる", "taberu")
    convertTwoWaysH("とって", "totte")
    convertTwoWaysH("ちかい", "chikai")
    -- convertTwoWaysH("けっちゃく", "ketchaku")
    convertTwoWaysH("つなみ", "tsunami")
    -- convertTwoWaysH("いっつい", "ittsui")
    convertTwoWaysH("わさび", "wasabi")
    convertH("ふんいき", "fun'iki")
    convertTwoWaysH("でんわ", "denwa")
    convertTwoWaysH("あんしん", "anshin")
    convertTwoWaysH("ざぜん", "zazen")
    convertTwoWaysH("みじかい", "mijikai")
    convertTwoWaysH("じょじょ", "jojo")
    convertTwoWaysH("あつ!", "atsu!")
end

function test_KatakanaBasic()
    convertTwoWaysK("コンニチ", "konnichi")
    convertTwoWaysK("コンバン", "konban")
    convertTwoWaysK("ジャップ", "jappu")
    convertTwoWaysK("ピヨピヨ", "piyopiyo")
    convertK("ヂリマ", "jirima")
    -- One way only: ヅ and ズ are both "zu", and the way back gives the ざ
    -- row's ズ (kana/reverse_match.hh). Two ways, this passed by the hash
    -- map's order, and failed on macOS.
    convertK("ヅツジ", "zutsuji")
    convertTwoWaysK("ズツジ", "zutsuji")
    convertTwoWaysK("ヒゲ", "hige")
    convertTwoWaysK("ツジ", "tsuji")
    convertK("ヅツ", "zutsu") -- one way: see ヅツジ above
    convertTwoWaysK("パン", "pan")
end

function test_SokuonHiragana()
    convertTwoWaysH("もっと", "motto")
    convertTwoWaysH("ちょっと", "chotto")
    convertTwoWaysH("おっと", "otto")
    convertTwoWaysH("いったい", "ittai")
end

function test_SokuonKatakana()
    convertTwoWaysK("モット", "motto")
    convertTwoWaysK("チョット", "chotto")
    convertTwoWaysK("オット", "otto")
    convertTwoWaysK("イッタイ", "ittai")
end

-- A second test_ChouonHiragana used to be declared further down with three
-- of these seven lines. Lua's second declaration simply replaced this one,
-- so おとうさん, おじいさん, どうも and ねえさん were never converted by
-- anything - four cases that looked like coverage and were not (#379).
function test_ChouonHiragana()
    convertTwoWaysH("おかあ", "okā")
    convertTwoWaysH("おはよう", "ohayō")
    convertTwoWaysH("とうきょう", "tōkyō")
    convertTwoWaysH("おとうさん", "otōsan")
    convertTwoWaysH("おじいさん", "ojīsan")
    convertTwoWaysH("どうも", "dōmo")
    convertTwoWaysH("ねえさん", "nēsan")
end

function test_ChouonKatakana()
    convertTwoWaysK("オカー", "okā")
    convertTwoWaysK("キャー", "kyā")
    convertTwoWaysK("オハヨー", "ohayō")
    convertTwoWaysK("トーキョー", "tōkyō")
    convertTwoWaysK("オトーサン", "otōsan")
    convertTwoWaysK("オジーサン", "ojīsan")
    convertTwoWaysK("ヴァージョン", "vājon")
end

function test_YouonHiragana()
    convertTwoWaysH("きゃく", "kyaku")
    convertTwoWaysH("しょう", "shō")
    convertTwoWaysH("ちゅう", "chū")
end

function test_YouonKatakana()
    convertTwoWaysK("キャク", "kyaku")
    convertK("ショウ", "shō")
    convertK("チュウ", "chū")
end

function test_MixedKana()
    convertH("おオ", "ō")
end

os.exit(lu.LuaUnit.run())
