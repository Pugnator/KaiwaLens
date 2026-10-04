--[[
  Integration test for Grammar.analyzeWord() Lua binding
  Tests comprehensive word analysis including:
  - Ichidan verbs (食べた)
  - Godan verbs (書いた)
  - I-adjectives (楽しい)
  - Nouns (本)
  
  Validates result structure and field values
]] --
-- The embedded module is LuaUnit, and it sets no global: this suite died
-- here, unseen, until the runner reported a script's failure (spec 038).
local luaunit = require('LuaUnit')

TestWordInfo = {}

-- Ensure dictionaries are available before running tests
print("\n=== Checking dictionary status ===")
local jmdictEmpty = isJmDictEmpty()
local unidicEmpty = isUniDicEmpty()

if jmdictEmpty then
    print("JMdict is empty, updating...")
    local success = updateJmDict(true) -- Pass true to force update
    if not success then
        error("Failed to update JMdict - required for WordAnalyzer tests")
    end
    print("✓ JMdict updated successfully")
else
    print("✓ JMdict already available")
end

if unidicEmpty then
    print("UniDic is empty, updating...")
    local success = updateUniDic(true) -- Pass true to force update
    if not success then
        error("Failed to update UniDic - required for WordAnalyzer tests")
    end
    print("✓ UniDic updated successfully")
else
    print("✓ UniDic already available")
end

-- Helper function to print table structure for debugging
local function printTable(t, indent)
    indent = indent or ""
    for k, v in pairs(t) do
        if type(v) == "table" then
            print(indent .. tostring(k) .. ":")
            printTable(v, indent .. "  ")
        else
            print(indent .. tostring(k) .. ": " .. tostring(v))
        end
    end
end

-- Test basic analysis of ichidan verb in past tense
function TestWordInfo:testIchidanVerbPast()
    print("\n=== Testing Ichidan Verb: 食べた ===")
    local result = Grammar.analyzeWord("食べた")

    luaunit.assertNotNil(result, "Result should not be nil")

    -- Print full result for verification
    printTable(result)

    -- Verify basic fields
    luaunit.assertEquals(result.input, "食べた", "Input should match")
    luaunit.assertEquals(result.dictionary_form, "食べる", "Dictionary form should be 食べる")
    luaunit.assertEquals(result.pos, "Ichidan verb", "POS should be Ichidan verb")

    -- Verify conjugation info
    luaunit.assertNotNil(result.conjugation, "Conjugation should not be nil for verbs")
    luaunit.assertEquals(result.conjugation.tense, "past", "Tense should be past")
    luaunit.assertEquals(result.conjugation.polarity, "positive", "Polarity should be positive")
    luaunit.assertEquals(result.conjugation.formality, "plain", "Formality should be plain")

    -- Verify conjugation table exists and has entries
    luaunit.assertNotNil(result.conjugation_table, "Conjugation table should not be nil")
    luaunit.assertTrue(#result.conjugation_table >= 8,
        "Should have at least 8 conjugation forms, got " .. #result.conjugation_table)

    -- Verify conjugation table structure
    local firstForm = result.conjugation_table[1]
    luaunit.assertNotNil(firstForm.form, "Form label should exist")
    luaunit.assertNotNil(firstForm.conjugation, "Conjugation should exist")

    print("✓ Ichidan verb test passed")
end

-- Test godan verb analysis
function TestWordInfo:testGodanVerbPast()
    print("\n=== Testing Godan Verb: 書いた ===")
    local result = Grammar.analyzeWord("書いた")

    luaunit.assertNotNil(result, "Result should not be nil")
    printTable(result)

    luaunit.assertEquals(result.input, "書いた", "Input should match")
    luaunit.assertEquals(result.dictionary_form, "書く", "Dictionary form should be 書く")
    luaunit.assertEquals(result.pos, "Godan verb", "POS should be Godan verb")

    -- Verify conjugation info
    luaunit.assertNotNil(result.conjugation, "Conjugation should not be nil for verbs")
    luaunit.assertEquals(result.conjugation.tense, "past", "Tense should be past")

    -- Verify conjugation table
    luaunit.assertTrue(#result.conjugation_table >= 8,
        "Should have at least 8 conjugation forms, got " .. #result.conjugation_table)

    print("✓ Godan verb test passed")
end

-- Test i-adjective analysis
function TestWordInfo:testIAdjective()
    print("\n=== Testing I-Adjective: 楽しい ===")
    local result = Grammar.analyzeWord("楽しい")

    luaunit.assertNotNil(result, "Result should not be nil")
    printTable(result)

    luaunit.assertEquals(result.input, "楽しい", "Input should match")
    luaunit.assertEquals(result.dictionary_form, "楽しい", "Dictionary form should be 楽しい")
    luaunit.assertEquals(result.pos, "I-adjective", "POS should be I-adjective")

    -- Adjectives should have conjugation info
    luaunit.assertNotNil(result.conjugation, "Conjugation should not be nil for adjectives")

    -- Verify conjugation table (adjectives have fewer forms than verbs)
    luaunit.assertTrue(#result.conjugation_table >= 5,
        "Should have at least 5 conjugation forms for adjectives, got " .. #result.conjugation_table)

    print("✓ I-adjective test passed")
end

-- Test noun analysis (should have empty conjugation table)
function TestWordInfo:testNoun()
    print("\n=== Testing Noun: 本 ===")
    local result = Grammar.analyzeWord("本")

    luaunit.assertNotNil(result, "Result should not be nil")
    printTable(result)

    luaunit.assertEquals(result.input, "本", "Input should match")
    luaunit.assertEquals(result.pos, "Noun", "POS should be Noun")

    -- Nouns should not have conjugation info
    luaunit.assertNil(result.conjugation, "Conjugation should be nil for nouns")

    -- Nouns should have empty conjugation table
    luaunit.assertEquals(#result.conjugation_table, 0,
        "Nouns should have empty conjugation table, got " .. #result.conjugation_table)

    print("✓ Noun test passed")
end

-- Test dictionary form verb (present tense)
function TestWordInfo:testDictionaryForm()
    print("\n=== Testing Dictionary Form: 食べる ===")
    local result = Grammar.analyzeWord("食べる")

    luaunit.assertNotNil(result, "Result should not be nil")
    printTable(result)

    luaunit.assertEquals(result.input, "食べる", "Input should match")
    luaunit.assertEquals(result.dictionary_form, "食べる", "Dictionary form should be 食べる")

    -- Should still have conjugation table
    luaunit.assertTrue(#result.conjugation_table >= 8, "Dictionary form should still have conjugation table")

    print("✓ Dictionary form test passed")
end

-- Test unknown word handling
function TestWordInfo:testUnknownWord()
    print("\n=== Testing Unknown Word: でんでんむし ===")
    local result = Grammar.analyzeWord("でんでんむし")

    luaunit.assertNotNil(result, "Result should not be nil even for unknown words")
    printTable(result)

    luaunit.assertEquals(result.input, "でんでんむし", "Input should match")
    -- Unknown words may have empty dictionary_form or same as input
    -- Just verify we get a result without crashing

    print("✓ Unknown word test passed")
end

print("\n========================================")
print("Running Grammar.analyzeWord() Integration Tests")
print("========================================")

os.exit(luaunit.LuaUnit.run())
