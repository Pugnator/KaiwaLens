-- ============================================================================
-- test_word_joins.lua — the analyser reads verbs as verbs once it weighs how
-- words join (spec 033, US1, research R3).
--
-- Without UniDic's joining costs the analyser took 来た as the prefix 来 +
-- た, 飛んだ as 飛 + ん + だ, される as the particle さ + れる. With them, a
-- bare word reads as the book reads it. Four bare words do not, even with
-- UniDic's full table (せず, せん, 来させる, したり): their present reading
-- is asserted too, so a change to them is a decision someone records, not
-- a surprise. The card leads with the book's verb for them all the same
-- (spec 037): the grammar engine asks the analyser's near readings.
-- Corpus-backed; skips without UniDic or without the joining tables
-- (kaiwa_cli --derive-word-joins).
--
-- Run from the repository root: kaiwa_cli --script tests/lua/test_word_joins.lua
-- ============================================================================
local lu = require('LuaUnit')

package.preload["Stemmer"] = function()
    return dofile("src/kaiwa_core/lua/inflection/stemmer.lua")
end
package.preload["Inflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/main.lua")
end
package.preload["GodanInflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/godan.lua")
end
package.preload["IchidanInflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/ichidan.lua")
end
package.preload["IrregularInflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/irregular.lua")
end
package.preload["IAdjectiveInflector"] = function()
    return {}
end
package.preload["NaAdjectiveInflector"] = function()
    return {}
end
package.preload["JapaneseTransforms"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/transforms_ja.lua")
end
package.preload["Deinflector"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/main.lua")
end
local stemmer = require("Stemmer")

local function ready()
    local ok, ids = pcall(function()
        return JmdictSearch.IDbyKanji("食べる")
    end)
    if not (ok and type(ids) == "table" and #ids > 0 and type(Morph) == "table") then
        print("SKIP: the dictionaries are not available")
        return false
    end
    if not Morph.hasJoins() then
        print("SKIP: this corpus has no joining tables; run kaiwa_cli --derive-word-joins")
        return false
    end
    return true
end

--- The analyser's units for @p word, as "surface(lemma)" pieces.
local function units(word)
    local out = {}
    for _, morpheme in ipairs(Morph.analyze(word)) do
        out[#out + 1] = morpheme.surface .. "(" .. morpheme.lemma .. ")"
    end
    return table.concat(out, " + ")
end

-- The book's reading, unit by unit (research R3).
local AS_THE_BOOK = {
    {"来た", "来(来る) + た(た)"},
    {"来て", "来(来る) + て(て)"},
    {"来たら", "来(来る) + たら(た)"},
    {"来たり", "来(来る) + たり(たり)"},
    {"飛んだ", "飛ん(飛ぶ) + だ(た)"},
    {"曲がった", "曲がっ(曲がる) + た(た)"},
    {"高さ", "高(高い) + さ(さ)"},
    {"される", "さ(為る) + れる(れる)"},
}

-- Not fixed by joining costs: UniDic's own preference for the bare word.
-- What they read as today (2026-10-02), so that a change is seen.
local NOT_BY_JOINS = {
    {"せず", "せ(せる) + ず(ず)"},
    {"せん", "せ(せる) + ん(んー)"},
    {"来させる", "来さ(来す) + せる(せる)"},
    {"したり", "し(き) + たり(たり)"},
}

function test_VerbsReadAsTheBookReadsThem()
    if not ready() then
        return
    end
    for _, case in ipairs(AS_THE_BOOK) do
        lu.assertEquals(units(case[1]), case[2], case[1])
    end
end

function test_TheBareWordCasesAreAsRecorded()
    if not ready() then
        return
    end
    for _, case in ipairs(NOT_BY_JOINS) do
        lu.assertEquals(units(case[1]), case[2], case[1] ..
            " reads differently now: if it is the book's reading, move it to AS_THE_BOOK and record it")
    end
end

-- The analysis spells its input (spec 034 R2): a character no row has as
-- its surface was answered by a row whose lemma it is, and that row's own
-- surface came back - チ as 池, 抑 as そもそも, 漫 as すずろ.
function test_TheAnalysisSpellsItsInput()
    if not ready() then
        return
    end
    for _, line in ipairs({"パク・チウォン代表は", "抑", "漫画と漫", "チーム"}) do
        local spelled = {}
        for _, morpheme in ipairs(Morph.analyze(line)) do
            spelled[#spelled + 1] = morpheme.surface
        end
        lu.assertEquals(table.concat(spelled), line, line .. " was analysed as " .. table.concat(spelled, "|"))
    end
end

-- The analyser's near readings (spec 037): the first is analyze()'s path,
-- each costs no less than the one before, and せず's reading as 為る's form
-- is among them within the stemmer's margin.
function test_TheNearReadingsHoldTheBooksReading()
    if not ready() then
        return
    end
    local readings = Morph.readings("せず", stemmer.readingMargin)
    lu.assertTrue(#readings >= 2)
    local first = {}
    for _, morpheme in ipairs(readings[1].morphemes) do
        first[#first + 1] = morpheme.surface .. "(" .. morpheme.lemma .. ")"
    end
    lu.assertEquals(table.concat(first, " + "), units("せず"))
    local verb = false
    for index, reading in ipairs(readings) do
        if index > 1 then
            lu.assertTrue(reading.cost >= readings[index - 1].cost)
        end
        lu.assertTrue(reading.cost - readings[1].cost <= stemmer.readingMargin)
        verb = verb or (reading.morphemes[1].lemma == "為る" and reading.morphemes[1].pos == "動詞")
    end
    lu.assertTrue(verb, "せず has no reading as a form of 為る within the margin")
end

-- 来させる matches the ichidan endings as 来 + させる, but JMdict files 来る
-- as a kuru verb: it is listed as irregular, the class the card weighs it in
-- (spec 037). 出来る, an ichidan verb that ends in 来る, is not.
function test_ADictionaryKuruVerbIsIrregular()
    if not ready() then
        return
    end
    local function irregular(word, base)
        for _, listed in ipairs(stemmer.getPlainForms(word).irregular) do
            if listed == base then
                return true
            end
        end
        return false
    end
    lu.assertTrue(irregular("来させる", "来る"))
    lu.assertTrue(irregular("来させられる", "来る"))
    lu.assertFalse(irregular("出来た", "出来る"))
end

-- Among the readings the dictionary confirms, the one the analyser reads
-- the word as wins: いました is 居る's (not 忌む's short causative), 呼ばれ
-- 呼ぶ's passive stem (not 呼ばる's imperative), され する's (not 去る's);
-- 信じた stays 信じる, the book's twin of UniDic's 信ずる.
function test_TheAnalysersReadingChoosesAmongValidatedOnes()
    if not ready() then
        return
    end
    for _, case in ipairs({{"いました", "いる"}, {"呼ばれ", "呼ぶ"}, {"され", "する"}, {"信じた", "信じる"},
                           {"行った", "行く"}, {"待たされる", "待つ"}, {"みて", "みる"}, {"モメてる", "モメる"},
                           {"持ち続けて", "持ち続ける"}, {"向いています", "向いている"},
                           {"分かりやすくて", "分かりやすい"}, {"可愛がられている", "可愛がる"}}) do
        lu.assertEquals(stemmer.getBestPlainForm(case[1]), case[2], case[1])
    end
end

-- The book's reading of a headword carries to its voice forms: 打たれる leads
-- with 打つ (T045), so 打たれた does; された is する's, 行われた 行う's.
function test_TheBooksReadingCarriesToTheForms()
    if not ready() then
        return
    end
    for _, case in ipairs({{"された", "する"}, {"行われた", "行う"}, {"知らせない", "知る"}, {"打たれた", "打つ"},
                           {"食べられます", "食べる"}, {"思えない", "思う"}, {"出てきた", "出てくる"}}) do
        lu.assertEquals(stemmer.getBestPlainForm(case[1]), case[2], case[1])
    end
end

-- A compound JMdict lacks is read by the analyser in its parts, and its
-- chain validates by the last part's class: 闘い抜いた had no dictionary
-- form at all.
function test_ACompoundTheDictionaryLacksIsRead()
    if not ready() then
        return
    end
    for _, case in ipairs({{"闘い抜いた", "闘い抜く"}, {"訴え続けて", "訴え続ける"}, {"追加編制された", "追加編制する"},
                           {"お悔やみ申し上げます", "お悔やみ申し上げる"}, {"口コミしちゃいます", "口コミする"},
                           {"伝えきれていない", "伝えきる"}}) do
        lu.assertEquals(stemmer.getBestPlainForm(case[1]), case[2], case[1])
    end
    -- A guess the chains make of the same word is not a compound: 闘い抜いる
    -- (抜い + る), 赤いる (赤 + 居る), 実施さる (実施 + 去る), 併記す (併 + 記す).
    lu.assertNil(stemmer.getBestPlainForm("闘い抜いる"))
    lu.assertEquals(stemmer.getBestPlainForm("赤い"), "赤い")
    lu.assertEquals(stemmer.getBestPlainForm("実施される"), "実施する")
    lu.assertEquals(stemmer.getBestPlainForm("併記していた"), "併記する")
    lu.assertEquals(stemmer.getBestPlainForm("リンクしており"), "リンクする")
end

-- A word the chains reach only as a bare stem (したり as したる's) does not
-- beat a chain that reads it as a form: したり is する's ～たり, 来たり 来る's.
-- Where no such chain exists the stem's verb stands (話し, 読み).
function test_ABareStemDoesNotBeatAForm()
    if not ready() then
        return
    end
    for _, case in ipairs({{"したり", "する"}, {"来たり", "来る"}, {"見られ", "見る"}, {"話し", "話す"},
                           {"読み", "読む"}}) do
        lu.assertEquals(stemmer.getBestPlainForm(case[1]), case[2], case[1])
    end
end

-- What the word card leads with (the stemmer's answer, which reads the
-- analyser through the by-the-book check). The bare words lead with the
-- book's verb through the near readings (せず, せずに, せん) and through
-- JMdict's class for 来る (来させる), spec 037.
function test_TheCardLeadsWithTheVerb()
    if not ready() then
        return
    end
    for _, case in ipairs({{"来た", "来る"}, {"飛んだ", "飛ぶ"}, {"曲がった", "曲がる"}, {"される", "する"},
                           {"せず", "する"}, {"せずに", "する"}, {"せん", "する"}, {"したり", "する"},
                           {"したがる", "する"}, {"来させる", "来る"}, {"来させられる", "来る"}, {"来たり", "来る"}}) do
        local book = stemmer.bookLemma(case[1])
        local lemma = book ~= "" and book or stemmer.getBestPlainForm(case[1])
        lu.assertEquals(lemma, case[2], case[1])
    end
end

os.exit(lu.LuaUnit.run())
