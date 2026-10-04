--[[
  Minimal integration test for Grammar.analyzeWord() Lua binding
  Assumes dictionaries are already initialized
]] --
-- The embedded module is LuaUnit, and it sets no global: this suite died
-- here, unseen, until the runner reported a script's failure (spec 038).
local luaunit = require('LuaUnit')

TestWordInfo = {}

-- Test basic analysis of a simple noun
function TestWordInfo:testSimpleNoun()
    local result = Grammar.analyzeWord("本")

    luaunit.assertNotNil(result, "Result should not be nil")
    luaunit.assertEquals(result.input, "本", "Input should match")
    luaunit.assertEquals(result.pos, "Noun", "POS should be Noun")
    luaunit.assertNil(result.conjugation, "Conjugation should be nil for nouns")
    luaunit.assertEquals(#result.conjugation_table, 0, "Nouns should have empty conjugation table")
end

-- Test ichidan verb
function TestWordInfo:testIchidanVerb()
    local result = Grammar.analyzeWord("食べた")

    luaunit.assertNotNil(result, "Result should not be nil")
    luaunit.assertEquals(result.input, "食べた", "Input should match")
    luaunit.assertEquals(result.dictionary_form, "食べる", "Dictionary form should be 食べる")
    luaunit.assertEquals(result.pos, "Ichidan verb", "POS should be Ichidan verb")
    luaunit.assertNotNil(result.conjugation, "Conjugation should not be nil for verbs")
    luaunit.assertTrue(#result.conjugation_table >= 8, "Should have at least 8 conjugation forms")
end

os.exit(luaunit.LuaUnit.run())
