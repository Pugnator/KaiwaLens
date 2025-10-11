local lu = require('LuaUnit')

-- Test 1: Search for "cat" in English
function test_SearchCat()
    local cat_ids = TatoebaSearch.exampleByEnglishText("cat", 5)
    lu.assertTrue(#cat_ids > 0, "Should find examples containing 'cat'")
    lu.assertTrue(#cat_ids <= 5, "Should respect limit of 5")
    
    -- Verify we can retrieve the examples
    if #cat_ids > 0 then
        local id = cat_ids[1]
        local japanese = TatoebaSearch.exampleById(id)
        local english = TatoebaSearch.engTranslationByID(id)
        lu.assertNotNil(japanese, "Should retrieve Japanese text")
        lu.assertTrue(#japanese > 0, "Japanese text should not be empty")
    end
end

-- Test 2: Search for "beautiful" in English
function test_SearchBeautiful()
    local beautiful_ids = TatoebaSearch.exampleByEnglishText("beautiful", 5)
    lu.assertTrue(#beautiful_ids > 0, "Should find examples containing 'beautiful'")
    lu.assertTrue(#beautiful_ids <= 5, "Should respect limit of 5")
end

-- Test 3: Search for "breakfast" in English
function test_SearchBreakfast()
    local breakfast_ids = TatoebaSearch.exampleByEnglishText("breakfast", 3)
    lu.assertTrue(#breakfast_ids > 0, "Should find examples containing 'breakfast'")
    lu.assertTrue(#breakfast_ids <= 3, "Should respect limit of 3")
end

-- Test 4: Search with no limit (should return many results)
function test_SearchNoLimit()
    local the_ids = TatoebaSearch.exampleByEnglishText("the")
    lu.assertTrue(#the_ids > 100, "Common word 'the' should return many results")
end

-- Test 5: Case insensitivity test
function test_CaseInsensitivity()
    local upper_ids = TatoebaSearch.exampleByEnglishText("CAT", 10)
    local lower_ids = TatoebaSearch.exampleByEnglishText("cat", 10)
    
    lu.assertTrue(#upper_ids > 0, "Should find results for 'CAT'")
    lu.assertTrue(#lower_ids > 0, "Should find results for 'cat'")
    lu.assertEquals(#upper_ids, #lower_ids, "Case-insensitive search should return same count")
end

-- Test 6: Search for phrase
function test_SearchPhrase()
    local thanks_ids = TatoebaSearch.exampleByEnglishText("thank you", 5)
    lu.assertTrue(#thanks_ids > 0, "Should find examples containing 'thank you' phrase")
    lu.assertTrue(#thanks_ids <= 5, "Should respect limit of 5")
end

-- Test 7: Empty query (edge case)
function test_EmptyQuery()
    local empty_ids = TatoebaSearch.exampleByEnglishText("", 5)
    lu.assertEquals(#empty_ids, 0, "Empty query should return no results")
end

-- Test 8: Non-existent word
function test_NonExistentWord()
    local nonsense_ids = TatoebaSearch.exampleByEnglishText("xyzabc123", 5)
    lu.assertEquals(#nonsense_ids, 0, "Non-existent word should return no results")
end

-- Test 9: Backward compatibility - Japanese search still works
function test_BackwardCompatibility()
    local jpn_ids = TatoebaSearch.exampleForWriting("猫")
    lu.assertTrue(#jpn_ids > 0, "Japanese search should still work (backward compatible)")
    
    -- Verify we can retrieve the examples
    if #jpn_ids > 0 then
        local id = jpn_ids[1]
        local japanese = TatoebaSearch.exampleById(id)
        lu.assertNotNil(japanese, "Should retrieve Japanese text")
        lu.assertTrue(#japanese > 0, "Japanese text should not be empty")
    end
end

-- Test 10: Limit parameter works correctly
function test_LimitParameter()
    local limit3 = TatoebaSearch.exampleByEnglishText("eat", 3)
    local limit10 = TatoebaSearch.exampleByEnglishText("eat", 10)
    
    lu.assertTrue(#limit3 > 0, "Should find results with limit=3")
    lu.assertTrue(#limit10 > 0, "Should find results with limit=10")
    lu.assertTrue(#limit3 <= 3, "Should respect limit of 3")
    lu.assertTrue(#limit10 <= 10, "Should respect limit of 10")
    lu.assertTrue(#limit10 >= #limit3, "Larger limit should return same or more results")
end

os.exit(lu.LuaUnit.run())
