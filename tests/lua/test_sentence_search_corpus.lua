--[[
    SentenceSearch against the corpus (spec 012 E003, C003; spec 032 T058):
    a kanji filter returns only sentences with the kanji, and i_plus_one
    returns sentences with exactly one word the learner does not know.

    Run: KAIWA_CLI script tests/lua/test_sentence_search_corpus.lua
]]

local lu = require('LuaUnit')
local SentenceSearch = require("SentenceSearch")

local function available()
    return #TatoebaSearch.exampleForWriting("食べる") > 0
end

function test_E003_AKanjiFilterReturnsOnlySentencesWithIt()
    if not available() then
        print("SKIP: no Tatoeba in the corpus")
        return
    end
    -- examplesContaining is the filter (kaiwa_cli tools find-sentences
    -- --containing does the same in SQL); a sentence found through 猫's
    -- index rows may write it ねこ, so that is not the filter.
    local ids = TatoebaSearch.examplesContaining("猫", 50)
    lu.assertTrue(#ids > 0)
    for i = 1, #ids do
        local text = TatoebaSearch.exampleById(ids[i])
        lu.assertNotNil(text:find("猫", 1, true), "sentence " .. ids[i] .. " has no 猫: " .. text)
    end
end

function test_WordsOfASentenceAreItsIndexRows()
    if not available() then
        return
    end
    local id = TatoebaSearch.exampleForWriting("食べる")[1]
    local words = TatoebaSearch.wordsOfSentence(id)
    lu.assertTrue(#words > 0)
    local hasEat = false
    for _, word in ipairs(words) do
        hasEat = hasEat or word.plain_form == "食べる"
    end
    lu.assertTrue(hasEat, "sentence " .. id .. " is indexed under 食べる but does not list it")
end

function test_C003_IPlusOneReturnsSentencesWithOneNewWord()
    if not available() then
        return
    end
    -- Know every counted word of a sentence but one: it is i+1, and so is
    -- anything else i_plus_one returns from the same ids.
    local ids = TatoebaSearch.exampleForWriting("食べる")
    local target = nil
    local known = {}
    for _, id in ipairs(ids) do
        local words = TatoebaSearch.wordsOfSentence(id)
        local counted = {}
        for _, word in ipairs(words) do
            if SentenceSearch.counted(word) then
                counted[#counted + 1] = word
            end
        end
        if #counted >= 3 then
            for i = 2, #counted do
                known[counted[i].plain_form] = true
            end
            target = { id = id, unknown = counted[1].plain_form }
            break
        end
    end
    lu.assertNotNil(target, "no sentence with three counted words")
    local found = SentenceSearch.i_plus_one(20, known, ids)
    local sawTarget = false
    for _, sentence in ipairs(found) do
        lu.assertTrue(SentenceSearch.iPlusOne(TatoebaSearch.wordsOfSentence(sentence.id), known))
        lu.assertNotNil(sentence.japanese)
        if sentence.id == target.id then
            sawTarget = true
            lu.assertEquals(sentence.unknown, target.unknown)
        end
    end
    lu.assertTrue(sawTarget, "sentence " .. target.id .. " was not returned")
end

os.exit(lu.LuaUnit.run())
