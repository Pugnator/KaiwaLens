-- ============================================================================
-- test_unknown_words.lua - words the dictionary does not have (spec 034, US2).
--
-- The character classes (src/kaiwa_core/lua/analysis/char_classes.lua):
-- the table loads, its check refuses a broken copy, and one character of
-- each class is classed as UniDic classes it. Then the analyser: a run of
-- unknown katakana, Latin letters or digits is one word, and a dictionary
-- word beside it keeps its own reading. The analyser cases need the
-- corpus's unknown-word table and skip without the dictionaries.
--
-- Run from the repository root: kaiwa_cli script tests/lua/test_unknown_words.lua
-- ============================================================================
local lu = require('LuaUnit')

local classes = dofile("src/kaiwa_core/lua/analysis/char_classes.lua")

local function copy(list)
    local out = {}
    for index, item in ipairs(list) do
        local entry = {}
        for key, value in pairs(item) do
            entry[key] = value
        end
        out[index] = entry
    end
    return out
end

function test_TheTableIsUniDics()
    lu.assertEquals(#classes.classes, 11)
    local katakana = classes.flags("KATAKANA")
    lu.assertEquals({katakana.invoke, katakana.group, katakana.length}, {true, true, 2})
    local kanji = classes.flags("KANJI")
    lu.assertEquals({kanji.invoke, kanji.group, kanji.length}, {false, false, 2})
    lu.assertTrue(classes.check(classes.classes, classes.ranges))
end

function test_ABrokenTableIsRefused()
    local overlapping = copy(classes.ranges)
    table.insert(overlapping, 2, {overlapping[1][1], overlapping[1][2], "SYMBOL"})
    local ok, err = pcall(classes.check, classes.classes, overlapping)
    lu.assertFalse(ok)
    lu.assertStrContains(err, "overlaps")

    local noFlag = copy(classes.classes)
    noFlag[3].group = nil
    ok, err = pcall(classes.check, noFlag, classes.ranges)
    lu.assertFalse(ok)
    lu.assertStrContains(err, "invoke and group")

    local undeclared = copy(classes.ranges)
    undeclared[1][3] = "EMOJI"
    ok, err = pcall(classes.check, classes.classes, undeclared)
    lu.assertFalse(ok)
    lu.assertStrContains(err, "not declared")
end

function test_EachClassAsUniDicClassesIt()
    local cases = {
        {"ポ", "KATAKANA"}, {"ー", "KATAKANA"}, {"ｶ", "KATAKANA"}, {"A", "ALPHA"}, {"ｚ", "ALPHA"},
        {"é", "ALPHA"}, {"2", "NUMERIC"}, {"３", "NUMERIC"}, {"Ω", "GREEK"}, {"П", "CYRILLIC"},
        {"漢", "KANJI"}, {"あ", "HIRAGANA"}, {" ", "SPACE"}, {"！", "SYMBOL"}, {"、", "SYMBOL"},
        {"々", "SYMBOL"}, {"😀", "DEFAULT"},
    }
    for _, case in ipairs(cases) do
        lu.assertEquals((classes.classOf(utf8.codepoint(case[1]))), case[2], case[1])
    end
    local name, also = classes.classOf(utf8.codepoint("〇"))
    lu.assertEquals({name, also}, {"SYMBOL", {"KANJINUMERIC"}})
    name, also = classes.classOf(utf8.codepoint("一"))
    lu.assertEquals({name, also}, {"KANJINUMERIC", {"KANJI"}})
end

-- The analyser, on the corpus.
local function ready()
    local ok, ids = pcall(function()
        return JmdictSearch.IDbyKanji("食べる")
    end)
    if not (ok and type(ids) == "table" and #ids > 0 and type(Morph) == "table") then
        print("SKIP: the dictionaries are not available")
        return false
    end
    return true
end

local function units(text)
    local out = {}
    for _, morpheme in ipairs(Morph.analyze(text)) do
        out[#out + 1] = morpheme.surface
    end
    return table.concat(out, "|")
end

-- Words of the reference test text that MeCab keeps whole and the analyser cut a
-- character at a time before (spec 034 T004), each in a short phrase, with
-- MeCab's own split of that phrase (fugashi, UniDic 3.1.0, 2026-10-02).
-- MeCab is not right by definition: where it cuts a made-up name into words
-- it knows (ポポロン as ポポ|ロン, ボルバキア as ボルバ|キア), the case is
-- left out rather than asking for more than UniDic's own rules give.
local AS_MECAB = {
    {"デドフスクの町", "デドフスク|の|町"},
    {"そのモサは今", "その|モサ|は|今"},
    {"グレズリーが来た", "グレズリー|が|来|た"},
    {"アグリゲータを使う", "アグリゲータ|を|使う"},
    {"SAGAWAの荷物", "SAGAWA|の|荷物"},
    {"AdPlannerも", "AdPlanner|も"},
    {"USBメモリ", "USB|メモリ"},
    {"第3章", "第|3|章"},
}

-- Where the analyser still parts from MeCab: ストラスバーグ's parts are
-- words of their own (ス, トラス, バーグ), and the reduced joining costs
-- (spec 033) do not tip this short phrase to the unknown run as MeCab's
-- full table does. What it reads as today (2026-10-02), so that a change is
-- seen.
local NOT_AS_MECAB = {
    {"ストラスバーグと言われた", "ス|トラス|バーグ|と|言わ|れ|た"},
}

function test_AnUnknownRunIsOneWord()
    if not ready() then
        return
    end
    for _, case in ipairs(AS_MECAB) do
        lu.assertEquals(units(case[1]), case[2], case[1])
    end
end

function test_TheDifferencesFromMeCabAreAsRecorded()
    if not ready() then
        return
    end
    for _, case in ipairs(NOT_AS_MECAB) do
        lu.assertEquals(units(case[1]), case[2],
            case[1] .. " reads differently now: if it is MeCab's reading, move it to AS_MECAB")
    end
end

-- KaiwaLens's one change to UniDic's classes (char_classes.lua M.changed):
-- an unknown hiragana run does not group, or the run after an unwordable
-- small kana swallows the line, as it does in MeCab.
function test_AHiraganaRunDoesNotSwallowTheLine()
    lu.assertFalse(classes.flags("HIRAGANA").group)
    lu.assertEquals(classes.flags("HIRAGANA").length, 2)
    if not ready() then
        return
    end
    local line = "はしゃぐことがあることがあるだろうよ"
    for _, morpheme in ipairs(Morph.analyze(line)) do
        lu.assertTrue(morpheme.found or utf8.len(morpheme.surface) <= 2,
            morpheme.surface .. " was read as one word the dictionary lacks")
    end
end

-- Spec 037: a run of digits is one number; separators and counters are
-- words of their own, as the reference text has them.
function test_ANumberIsOneWord()
    lu.assertTrue(classes.flags("NUMERIC").whole)
    local ok, err = pcall(classes.check, (function()
        local copy = {}
        for i, c in ipairs(classes.classes) do
            copy[i] = {name = c.name, invoke = c.invoke, group = c.group, length = c.length, whole = c.whole}
        end
        copy[5].whole = "yes"
        return copy
    end)(), classes.ranges)
    lu.assertFalse(ok)
    lu.assertStrContains(err, "whole must be a boolean")
    if not ready() then
        return
    end
    lu.assertEquals(units("2010年に"), "2010|年|に")
    lu.assertEquals(units("２０１０年"), "２０１０|年")
    lu.assertEquals(units("1.5キロ"), "1|.|5|キロ")
    lu.assertEquals(units("2,300円"), "2|,|300|円")
end

-- A surface neither the dictionary nor the stemmer knows - a lone small
-- kana at the start of a cut line - is answered, not recursed into: the
-- analyser's fallback asked the stemmer, which asked the analyser, until
-- the C stack ended (0.80.2).
function test_AnUnknownKanaFragmentDoesNotRecurse()
    if not ready() then
        return
    end
    for _, text in ipairs({"ゃ", "ゃべりしていた。", "っ", "ぁぃぅ"}) do
        local morphemes = Morph.analyze(text)
        lu.assertTrue(#morphemes >= 1, text)
        lu.assertTrue(#Morph.readings(text, 8000) >= 1, text)
    end
    local stemmer = require("Stemmer")
    lu.assertNil(stemmer.getBestPlainForm("ゃ"))
    lu.assertEquals(stemmer.bookLemma("ゃ"), "")
end

-- A run of Latin letters is one word (2026-10-03): SMBC, not S, M, B, C.
function test_ALatinRunIsOneWord()
    lu.assertTrue(classes.flags("ALPHA").whole)
    if not ready() then
        return
    end
    lu.assertEquals(units("SMBC日興証券は"), "SMBC|日興|証券|は")
    lu.assertEquals(units("GCIキャピタル"), "GCI|キャピタル")
    lu.assertEquals(units("AdPlannerも"), "AdPlanner|も")
end

function test_ADictionaryWordBesideItKeepsItsReading()
    if not ready() then
        return
    end
    lu.assertEquals(units("ポケモンセンター"), "ポケモン|センター")
    for _, morpheme in ipairs(Morph.analyze("グレズリーが来た")) do
        if morpheme.surface == "来" then
            lu.assertEquals(morpheme.lemma, "来る")
        end
        if morpheme.surface == "グレズリー" then
            lu.assertFalse(morpheme.found, "an unknown word says the dictionary does not have it")
        end
    end
end

os.exit(lu.LuaUnit.run())
