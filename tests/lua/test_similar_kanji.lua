-- ============================================================================
-- test_similar_kanji.lua - SimilarKanji.find, the card's look-alikes for
-- scripts (spec 011 D001, spec 032 T045). Needs the corpus's KanjiVG tables.
-- ============================================================================
local lu = require('LuaUnit')

local function available()
    local found = SimilarKanji.find("待")
    return #found > 0
end

function test_WaitHasHoldAndSpecial()
    if not available() then
        print("SKIP: no KanjiVG decompositions in the corpus")
        return
    end
    local found = SimilarKanji.find("待", 8)
    local names = {}
    for i, entry in ipairs(found) do
        names[entry.kanji] = true
        if i > 1 then
            lu.assertTrue(found[i - 1].score >= entry.score, "most similar first")
        end
    end
    lu.assertTrue(names["持"], "待 and 持 differ only in the radical")
    lu.assertTrue(names["特"])
    lu.assertTrue(#found <= 8)
end

function test_DifferingParts()
    if not available() then
        return
    end
    for _, entry in ipairs(SimilarKanji.find("待")) do
        if entry.kanji == "持" then
            lu.assertEquals(entry.onlyHere[1], "彳")
            lu.assertEquals(entry.onlyThere, { "扌" })
            return
        end
    end
    lu.fail("持 not found")
end

function test_NotAKanjiHasNone()
    lu.assertEquals(#SimilarKanji.find("a"), 0)
    lu.assertEquals(#SimilarKanji.find(""), 0)
end

os.exit(lu.LuaUnit.run())
