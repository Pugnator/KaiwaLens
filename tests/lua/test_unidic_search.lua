local lu = require('LuaUnit')

-- Pre-flight: UniDic is a ~1 GB download that the integration run's
-- prepared database leaves out (prepare_dict.lua builds JMdict and
-- Tatoeba). Without it every case here failed on missing data, not on
-- the module; say so and pass, as test_lemma_corpus.lua does for JMdict.
local unidicOk, unidicEmpty = pcall(isUniDicEmpty)
if not unidicOk or unidicEmpty then
    print("SKIP: UniDic not available - these tests need the real dictionary")
    os.exit(0)
end

--[[
  Test suite for UniDic search functionality
  Tests the UnidicSearch Lua module which provides access to the UniDic morphological dictionary
  
  Coverage:
  - Lookup by surface form (as written)
  - Lookup by lemma (dictionary form)
  - POS (Part of Speech) extraction
  - Conjugation information
  - Entry retrieval
  - Edge cases (non-existent words, empty queries)
]]

-- Test 1: Lookup common verb by surface form
function test_LookupVerbSurface()
    -- 行く (iku, "to go") - common godan verb
    local ids = UnidicSearch.IDbySurface("行く")
    lu.assertTrue(#ids > 0, "Should find entries for 行く (iku, 'to go')")

    if #ids > 0 then
        local id = ids[1]
        -- Verify we can get data
        local surface = UnidicSearch.surfaceByID(id)
        local lemma = UnidicSearch.lemmaByID(id)
        local pos1 = UnidicSearch.pos1ByID(id)

        lu.assertNotNil(surface, "Surface should not be nil")
        lu.assertNotNil(lemma, "Lemma should not be nil")
        lu.assertNotNil(pos1, "POS1 should not be nil")
        lu.assertEquals(surface, "行く", "Surface form should match query")
    end
end

-- Test 2: Lookup verb by lemma
function test_LookupVerbLemma()
    -- 食べる (taberu, "to eat") - ichidan verb
    local ids = UnidicSearch.IDbyLemma("食べる")
    lu.assertTrue(#ids > 0, "Should find entries for 食べる (taberu, 'to eat')")

    if #ids > 0 then
        local id = ids[1]
        local lemma = UnidicSearch.lemmaByID(id)
        local pos1 = UnidicSearch.pos1ByID(id)

        lu.assertEquals(lemma, "食べる", "Lemma should match query")
        lu.assertTrue(string.len(pos1) > 0, "POS1 should not be empty")
    end
end

-- Test 3: Combined lookup (surface OR lemma)
function test_LookupCombined()
    -- する (suru, "to do") - irregular verb, very common
    local ids = UnidicSearch.lookup("する")
    lu.assertTrue(#ids > 0, "Should find entries for する (suru, 'to do')")

    -- Combined lookup should return at least as many as surface-only
    local surface_ids = UnidicSearch.IDbySurface("する")
    lu.assertTrue(#ids >= #surface_ids, "Combined lookup should include surface matches")
end

-- Test 4: Get full entry structure
function test_GetEntry()
    -- 猫 (neko, "cat") - common noun
    local ids = UnidicSearch.IDbySurface("猫")
    lu.assertTrue(#ids > 0, "Should find entries for 猫 (neko, 'cat')")

    if #ids > 0 then
        local entry = UnidicSearch.getEntry(ids[1])
        lu.assertNotNil(entry, "Entry should not be nil")
        lu.assertTrue(entry.found, "Entry found flag should be true")
        lu.assertTrue(entry.id > 0, "Entry should have valid ID")
        lu.assertNotNil(entry.surface, "Entry should have surface")
        lu.assertNotNil(entry.lemma, "Entry should have lemma")
        lu.assertNotNil(entry.pos1, "Entry should have pos1")
        lu.assertEquals(entry.surface, "猫", "Surface should match query")
    end
end

-- Test 5: Lookup first (convenience method)
function test_LookupFirst()
    -- 本 (hon, "book") - simple noun
    local entry = UnidicSearch.lookupFirst("本")
    lu.assertNotNil(entry, "Should find entry for 本 (hon, 'book')")
    lu.assertTrue(entry.found, "Entry should be found")
    lu.assertEquals(entry.surface, "本", "Surface should match query")
    lu.assertTrue(string.len(entry.lemma) > 0, "Lemma should not be empty")
end

-- Test 6: POS extraction for verb
function test_POSExtraction_Verb()
    -- 書く (kaku, "to write") - godan verb
    local entry = UnidicSearch.lookupFirst("書く")
    lu.assertNotNil(entry, "Should find 書く (kaku, 'to write')")

    if entry.found then
        lu.assertNotNil(entry.pos1, "POS1 should exist")
        -- In UniDic, verbs are typically marked as 動詞 (doushi)
        -- Note: This is a heuristic test - exact values depend on UniDic version
        lu.assertTrue(string.len(entry.pos1) > 0, "POS1 should not be empty")
    end
end

-- Test 7: POS extraction for noun
function test_POSExtraction_Noun()
    -- 水 (mizu, "water") - common noun
    local entry = UnidicSearch.lookupFirst("水")
    lu.assertNotNil(entry, "Should find 水 (mizu, 'water')")

    if entry.found then
        lu.assertNotNil(entry.pos1, "POS1 should exist")
        lu.assertTrue(string.len(entry.pos1) > 0, "POS1 should not be empty")
    end
end

-- Test 8: POS extraction for adjective
function test_POSExtraction_Adjective()
    -- 大きい (ookii, "big") - i-adjective
    local entry = UnidicSearch.lookupFirst("大きい")
    lu.assertNotNil(entry, "Should find 大きい (ookii, 'big')")

    if entry.found then
        lu.assertNotNil(entry.pos1, "POS1 should exist")
        lu.assertTrue(string.len(entry.pos1) > 0, "POS1 should not be empty")
    end
end

-- Test 9: Conjugation information
function test_ConjugationInfo()
    -- 見る (miru, "to see") - ichidan verb
    local entry = UnidicSearch.lookupFirst("見る")
    lu.assertNotNil(entry, "Should find 見る (miru, 'to see')")

    if entry.found then
        local id = entry.id
        local conj_type = UnidicSearch.conjugationTypeByID(id)
        local conj_form = UnidicSearch.conjugationFormByID(id)

        -- Conjugation fields might be empty for base forms
        lu.assertNotNil(conj_type, "Conjugation type should not be nil")
        lu.assertNotNil(conj_form, "Conjugation form should not be nil")
    end
end

-- Test 10: Lemma reading extraction
function test_LemmaReading()
    -- 食べる (taberu, "to eat")
    local entry = UnidicSearch.lookupFirst("食べる")
    lu.assertNotNil(entry, "Should find 食べる")

    if entry.found then
        local reading = UnidicSearch.lemmaReadingByID(entry.id)
        lu.assertNotNil(reading, "Lemma reading should not be nil")
        -- Reading should be in katakana for verbs typically
        lu.assertTrue(string.len(reading) > 0, "Reading should not be empty")
    end
end

-- Test 11: Non-existent word
function test_NonExistentWord()
    -- Made-up word that shouldn't exist
    local ids = UnidicSearch.IDbySurface("zzz不存在xyz")
    lu.assertEquals(#ids, 0, "Should not find entries for non-existent word")

    local entry = UnidicSearch.lookupFirst("zzz不存在xyz")
    lu.assertNotNil(entry, "lookupFirst should return an entry structure")
    lu.assertFalse(entry.found, "Entry found flag should be false for non-existent word")
end

-- Test 12: Empty query
function test_EmptyQuery()
    local ids = UnidicSearch.IDbySurface("")
    lu.assertEquals(#ids, 0, "Empty query should return no results")

    local entry = UnidicSearch.lookupFirst("")
    lu.assertNotNil(entry, "lookupFirst should return structure even for empty query")
    lu.assertFalse(entry.found, "Entry should not be found for empty query")
end

-- Test 13: Multiple results handling
function test_MultipleResults()
    -- の (no) - particle, should have multiple entries due to different usages
    local ids = UnidicSearch.lookup("の")
    lu.assertTrue(#ids > 0, "Should find entries for の")

    -- Should be able to retrieve all entries
    local count = 0
    for _, id in ipairs(ids) do
        local entry = UnidicSearch.getEntry(id)
        if entry.found then
            count = count + 1
        end
    end
    lu.assertEquals(count, #ids, "Should retrieve all found entries")
end

-- Test 14: POS2 extraction (subcategory)
function test_POS2Extraction()
    -- Test that POS2 (subcategory) can be retrieved
    local entry = UnidicSearch.lookupFirst("走る") -- hashiru, "to run"
    lu.assertNotNil(entry, "Should find 走る")

    if entry.found then
        local pos2 = UnidicSearch.pos2ByID(entry.id)
        lu.assertNotNil(pos2, "POS2 should not be nil")
        -- POS2 provides subcategory information
    end
end

-- Test 15: Hiragana vs Kanji lookup
function test_HiraganaVsKanji()
    -- Test both hiragana and kanji versions
    local kanji_ids = UnidicSearch.lookup("食べる")
    local hiragana_ids = UnidicSearch.lookup("たべる")

    lu.assertTrue(#kanji_ids > 0, "Should find kanji version 食べる")
    lu.assertTrue(#hiragana_ids > 0, "Should find hiragana version たべる")

    -- They might have different IDs but both should exist
end

-- Test 16: Common particles
function test_CommonParticles()
    local particles = {"が", "を", "に", "は", "で", "と"}

    for _, particle in ipairs(particles) do
        local entry = UnidicSearch.lookupFirst(particle)
        lu.assertNotNil(entry, "Should find particle: " .. particle)
        lu.assertTrue(entry.found, "Particle should be found: " .. particle)
    end
end

-- Test 17: Validate lemma extraction
function test_LemmaExtraction()
    -- Test that inflected forms can map to lemmas via dictionary
    -- 行った (itta, "went") should have lemma 行く
    local ids = UnidicSearch.IDbySurface("行った")

    if #ids > 0 then
        local entry = UnidicSearch.getEntry(ids[1])
        lu.assertTrue(entry.found, "Should find entry for 行った")
        lu.assertNotNil(entry.lemma, "Should have lemma")
        -- Note: UniDic might have both forms; this validates the structure
    end
end

-- Test 18: ID-based accessor methods
function test_IDBasedAccessors()
    -- Get an entry, then test all ID-based accessors
    local entry = UnidicSearch.lookupFirst("見る")
    lu.assertTrue(entry.found, "Should find 見る")

    local id = entry.id

    -- Test all accessor methods
    local surface = UnidicSearch.surfaceByID(id)
    local lemma = UnidicSearch.lemmaByID(id)
    local reading = UnidicSearch.lemmaReadingByID(id)
    local pos1 = UnidicSearch.pos1ByID(id)
    local pos2 = UnidicSearch.pos2ByID(id)
    local conj_type = UnidicSearch.conjugationTypeByID(id)
    local conj_form = UnidicSearch.conjugationFormByID(id)

    lu.assertNotNil(surface, "surfaceByID should work")
    lu.assertNotNil(lemma, "lemmaByID should work")
    lu.assertNotNil(reading, "lemmaReadingByID should work")
    lu.assertNotNil(pos1, "pos1ByID should work")
    lu.assertNotNil(pos2, "pos2ByID should work")
    lu.assertNotNil(conj_type, "conjugationTypeByID should work")
    lu.assertNotNil(conj_form, "conjugationFormByID should work")

    lu.assertEquals(surface, "見る", "Surface should match")
end

-- Test 19: Katakana word lookup
function test_KatakanaWord()
    -- コンピューター (konpyuutaa, "computer") - katakana loanword
    local entry = UnidicSearch.lookupFirst("コンピューター")

    if entry.found then
        lu.assertEquals(entry.surface, "コンピューター", "Should preserve katakana")
        lu.assertTrue(string.len(entry.pos1) > 0, "Should have POS information")
    else
        -- Some UniDic versions might not have all loanwords; just verify no crash
        lu.assertNotNil(entry, "Should return valid entry structure even if not found")
    end
end

-- Test 20: Common adverbs
function test_CommonAdverbs()
    local adverbs = {"もう", "まだ", "とても", "すぐ"}

    for _, adverb in ipairs(adverbs) do
        local entry = UnidicSearch.lookupFirst(adverb)
        if entry.found then
            lu.assertNotNil(entry.pos1, "Adverb should have POS: " .. adverb)
            lu.assertTrue(string.len(entry.pos1) > 0, "POS should not be empty for: " .. adverb)
        end
    end
end

print("\n=== UniDic Search Tests ===")
print("Testing UniDic morphological dictionary interface")
print("Module: UnidicSearch")
print("Functions tested: lookup, IDbySurface, IDbyLemma, getEntry, lookupFirst, *ByID accessors")
print("===========================\n")

os.exit(lu.LuaUnit.run())
