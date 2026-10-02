--[[
    SentenceSearch without a corpus (spec 012 E001, E002; spec 032 T058):
    what counts, the known share, i+1, and the order sentences are offered in.

    Run: KAIWA_CLI --script tests/lua/test_sentence_search.lua
]]

local lu = require('LuaUnit')
local SentenceSearch = require("SentenceSearch")

local function w(plain, reading, entry)
    return { plain_form = plain, reading = reading or "", entry = entry }
end

-- 私は猫が好きです: 私, 猫, 好き count; は, が, です do not.
local SENTENCE = { w("私", "わたし"), w("は"), w("猫", "ねこ"), w("が"), w("好き", "すき"), w("です") }

function test_Counted_LeavesOutParticlesCopulaPunctuationAndNames()
    lu.assertTrue(SentenceSearch.counted(w("猫")))
    lu.assertTrue(SentenceSearch.counted(w("する")))
    lu.assertTrue(SentenceSearch.counted(w("コーヒー")))
    lu.assertFalse(SentenceSearch.counted(w("は")))
    lu.assertFalse(SentenceSearch.counted(w("から")))
    lu.assertFalse(SentenceSearch.counted(w("です")))
    lu.assertFalse(SentenceSearch.counted(w("だ")))
    lu.assertFalse(SentenceSearch.counted(w("。")))
    lu.assertFalse(SentenceSearch.counted(w("・")))
    lu.assertFalse(SentenceSearch.counted(w("2024")))
    lu.assertFalse(SentenceSearch.counted(w("Tom")))
    lu.assertFalse(SentenceSearch.counted(w("田中", "たなか", false))) -- no JMdict entry
    lu.assertFalse(SentenceSearch.counted(w("")))
    lu.assertFalse(SentenceSearch.counted(nil))
end

function test_IsKnown_ByDictionaryFormOrReading()
    local known = { ["猫"] = true, ["すき"] = true }
    lu.assertTrue(SentenceSearch.isKnown(w("猫", "ねこ"), known))
    lu.assertTrue(SentenceSearch.isKnown(w("好き", "すき"), known))
    lu.assertFalse(SentenceSearch.isKnown(w("私", "わたし"), known))
    -- An empty reading is not a match for anything.
    lu.assertFalse(SentenceSearch.isKnown(w("犬", ""), { [""] = true }))
end

function test_CountedList_IsCountedPerWord()
    lu.assertEquals(SentenceSearch.countedList(SENTENCE), { true, false, true, false, true, false })
    lu.assertEquals(SentenceSearch.countedList({}), {})
end

function test_E001_KnownShare()
    local share, counted, unknown, first = SentenceSearch.knownShare(SENTENCE, { ["私"] = true, ["猫"] = true })
    lu.assertEquals(counted, 3)
    lu.assertEquals(unknown, 1)
    lu.assertAlmostEquals(share, 2 / 3, 1e-9)
    lu.assertEquals(first, "好き")
    -- Nothing known.
    share, counted, unknown = SentenceSearch.knownShare(SENTENCE, {})
    lu.assertEquals(share, 0)
    lu.assertEquals(unknown, 3)
    -- Nothing counted: share 1, nothing unknown.
    share, counted, unknown = SentenceSearch.knownShare({ w("は"), w("。") }, {})
    lu.assertEquals(share, 1)
    lu.assertEquals(counted, 0)
    lu.assertEquals(unknown, 0)
end

function test_E002_IPlusOneIsExactlyOneNewWord()
    lu.assertTrue(SentenceSearch.iPlusOne(SENTENCE, { ["私"] = true, ["猫"] = true }))
    lu.assertFalse(SentenceSearch.iPlusOne(SENTENCE, { ["私"] = true }))                                  -- two new
    lu.assertFalse(SentenceSearch.iPlusOne(SENTENCE, { ["私"] = true, ["猫"] = true, ["好き"] = true }))  -- none new
    lu.assertFalse(SentenceSearch.iPlusOne({ w("は") }, {}))                                              -- nothing counted
end

function test_Rank_IPlusOneThenShareThenLengthThenLevelThenId()
    local known = { ["私"] = true, ["猫"] = true, ["犬"] = true }
    local candidates = {
        { id = 1, length = 10, words = { w("鳥"), w("魚") } },               -- share 0
        { id = 2, length = 20, words = { w("私"), w("猫"), w("好き") } },    -- i+1, long
        { id = 3, length = 8, words = { w("私"), w("犬"), w("走る") } },     -- i+1, short
        { id = 4, length = 5, words = { w("私"), w("猫"), w("犬") } },       -- share 1
        { id = 5, length = 8, words = { w("私"), w("猫"), w("泳ぐ") }, jlpt = true }, -- i+1, short, at level
    }
    local ids = {}
    for i, c in ipairs(SentenceSearch.rank(candidates, known)) do
        ids[i] = c.id
    end
    -- i+1 first (5 and 3 as short as each other: the one at the learner's
    -- level first; then 2); then share closest to 0.9: 1.0 (4) before 0 (1).
    lu.assertEquals(ids, { 5, 3, 2, 4, 1 })
end

function test_Rank_TargetMoves()
    local known = { ["私"] = true }
    local half = { id = 1, length = 5, words = { w("私"), w("猫"), w("鳥") } } -- share 1/3, two new
    local none = { id = 2, length = 5, words = { w("鳥"), w("魚"), w("犬") } } -- share 0
    lu.assertEquals(SentenceSearch.rank({ none, half }, known)[1].id, 1)
    lu.assertEquals(SentenceSearch.rank({ half, none }, known, 0.0)[1].id, 2)
end

os.exit(lu.LuaUnit.run())
