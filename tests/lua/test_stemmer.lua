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

local stemmer = require("Stemmer")

JmdictSearch = JmdictSearch or {}
JmdictSearch.IDbyKanji = function()
    return {}
end
JmdictSearch.posByID = function()
    return {}
end

local function listContains(list, value)
    for _, item in ipairs(list) do
        if item == value then
            return true
        end
    end
    return false
end

local function findDetailEntry(details, base)
    for _, entry in ipairs(details) do
        if entry.base == base then
            return entry
        end
    end
    return nil
end

function test_IchidanStemmer()
    local cases = {{
        word = "食べます",
        base = "食べる",
        method = "presentPoliteForm"
    }, {
        word = "食べた",
        base = "食べる",
        method = "pastSimpleForm"
    }, {
        word = "食べない",
        base = "食べる",
        method = "presentSimpleNegativeForm"
    }, {
        word = "食べ",
        base = "食べる",
        method = "formalConjunctiveForm"
    }, {
        word = "見て",
        base = "見る",
        method = "conjunctiveForm"
    }, {
        word = "起きたい",
        base = "起きる",
        method = "desireForm"
    }}

    for _, caseInfo in ipairs(cases) do
        local results = stemmer.getPlainForms(caseInfo.word)
        lu.assertTrue(listContains(results.ichidan, caseInfo.base),
            "Expected ichidan base not found for " .. caseInfo.word)
        local entry = findDetailEntry(results.details.ichidan, caseInfo.base)
        lu.assertNotIsNil(entry, "Missing ichidan detail for base " .. caseInfo.base)
        lu.assertTrue(listContains(entry.matches, caseInfo.method),
            string.format("Ichidan match %s not recorded for %s", caseInfo.method, caseInfo.word))
    end
end

function test_GodanStemmer()
    local cases = {{
        word = "書いた",
        base = "書く",
        method = "pastSimpleForm"
    }, {
        word = "書いて",
        base = "書く",
        method = "conjunctiveForm"
    }, {
        word = "書いている",
        base = "書く",
        method = "presentContinuousForm"
    }, {
        word = "読んで",
        base = "読む",
        method = "conjunctiveForm"
    }, {
        word = "泳いだ",
        base = "泳ぐ",
        method = "pastSimpleForm"
    }, {
        word = "行った",
        base = "行く",
        method = "pastSimpleForm"
    }}

    for _, caseInfo in ipairs(cases) do
        local results = stemmer.getPlainForms(caseInfo.word)
        lu.assertTrue(listContains(results.godan, caseInfo.base), "Expected godan base not found for " .. caseInfo.word)
        local entry = findDetailEntry(results.details.godan, caseInfo.base)
        lu.assertNotIsNil(entry, "Missing godan detail for base " .. caseInfo.base)
        lu.assertTrue(listContains(entry.matches, caseInfo.method),
            string.format("Godan match %s not recorded for %s", caseInfo.method, caseInfo.word))
    end
end

function test_IrregularStemmer()
    local cases = {{
        word = "した",
        base = "する",
        method = "pastSimpleForm"
    }, {
        word = "しない",
        base = "する",
        method = "presentSimpleNegativeForm"
    }, {
        word = "こない",
        base = "くる",
        method = "presentSimpleNegativeForm"
    }, {
        word = "あった",
        base = "ある",
        method = "pastSimpleForm"
    }}

    for _, caseInfo in ipairs(cases) do
        local results = stemmer.getPlainForms(caseInfo.word)
        lu.assertTrue(listContains(results.irregular, caseInfo.base),
            "Expected irregular base not found for " .. caseInfo.word)
        local entry = findDetailEntry(results.details.irregular, caseInfo.base)
        lu.assertNotIsNil(entry, "Missing irregular detail for base " .. caseInfo.base)
        lu.assertTrue(listContains(entry.matches, caseInfo.method),
            string.format("Irregular match %s not recorded for %s", caseInfo.method, caseInfo.word))
    end
end

function test_AllListUniqueness()
    local results = stemmer.getPlainForms("書いている")
    lu.assertTrue(listContains(results.all, "書く"))

    local seen = {}
    for _, base in ipairs(results.all) do
        lu.assertNil(seen[base], "Duplicate base detected in combined list: " .. base)
        seen[base] = true
    end

    local mixed = stemmer.getPlainForms("した")
    lu.assertTrue(listContains(mixed.all, "する"))
    local seenMixed = {}
    for _, base in ipairs(mixed.all) do
        lu.assertNil(seenMixed[base], "Duplicate base detected in combined list: " .. base)
        seenMixed[base] = true
    end

    local noun = stemmer.getPlainForms("日本")
    lu.assertTrue(listContains(noun.all, "日本"))
    local seenNoun = {}
    for _, base in ipairs(noun.all) do
        lu.assertNil(seenNoun[base], "Duplicate base detected in combined list: " .. base)
        seenNoun[base] = true
    end
end

os.exit(lu.LuaUnit.run())
