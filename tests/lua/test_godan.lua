local lu = require('LuaUnit')

package.preload["GodanInflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/godan.lua")
end

local inflector = require("GodanInflector")

JmdictSearch = JmdictSearch or {}
JmdictSearch.IDbyKanji = function()
    return {}
end
-- The scan's own lookups too (spec 038): nothing validates here.
JmdictSearch.idsOfSpelling = function()
    return {}, {}
end
JmdictSearch.idsOfPrefixes = function()
    return {}
end
JmdictSearch.posByID = function()
    return {}
end

local function createInflector(verb)
    local inf, err = inflector:new(verb)
    lu.assertNotIsNil(inf)
    return inf
end

local verbForms = {
    ["書く"] = {
        presentSimpleForm = "書く",
        presentSimpleNegativeForm = "書かない",
        negativeForm = "書かない",
        pastSimpleForm = "書いた",
        pastForm = "書いた",
        pastSimpleNegativeForm = "書かなかった",
        presentPoliteForm = "書きます",
        presentNegativePoliteForm = "書きません",
        pastPoliteForm = "書きました",
        pastNegativePoliteForm = "書きませんでした",
        potentialForm = "書ける",
        passiveForm = "書かれる",
        causativeForm = "書かせる",
        causativePassiveForm = "書かせられる",
        formalConjunctiveForm = "書き",
        conjunctiveForm = "書いて",
        gerundForm = "書いて",
        preparednessForm = "書いておく",
        completedAndRemainsForm = "書いてある",
        attemptForm = "書いてみる",
        emphatizedCompletedForm = "書いてしまう",
        accidentalForm = "書いちゃう",
        volitionalSuggestiveForm = "書こう",
        imperativeForm = "書け",
        politeImperativeForm = "書きなさい",
        desireForm = "書きたい",
        easeOfActionForm = "書き易い",
        difficultyOfActionForm = "書き難い",
        excessiveActionForm = "書き過ぎる",
        simultaneousActionForm = "書きながら",
        conditionalForm = "書けば",
        presentContinuousForm = "書いている",
        presentContinuousNegativeForm = "書いていない",
        -- Continuous family (#267/#271). Every one of these is the te-form
        -- plus a fixed tail, so they are derived from 書いて rather than
        -- copied from the implementation's output.
        presentContinuousPoliteForm = "書いています",
        presentContinuousNegativePoliteForm = "書いていません",
        pastContinuousForm = "書いていた",
        pastContinuousPoliteForm = "書いていました",
        presentContinuousCasualForm = "書いてる",
        presentContinuousPoliteCasualForm = "書いてます",
        pastContinuousCasualForm = "書いてた",
        pastPresumptiveForm = "書いたらしい"
    },
    ["泳ぐ"] = {
        presentSimpleForm = "泳ぐ",
        conjunctiveForm = "泳いで",
        pastSimpleForm = "泳いだ",
        accidentalForm = "泳いじゃう",
        presentContinuousForm = "泳いでいる",
        pastContinuousForm = "泳いでいた",
        presentContinuousCasualForm = "泳いでる",
        pastContinuousCasualForm = "泳いでた",
    },
    ["遊ぶ"] = {
        presentSimpleForm = "遊ぶ",
        conjunctiveForm = "遊んで",
        pastSimpleForm = "遊んだ",
        accidentalForm = "遊んじゃう",
        presentContinuousForm = "遊んでいる",
        pastContinuousForm = "遊んでいた",
        presentContinuousCasualForm = "遊んでる",
        pastContinuousCasualForm = "遊んでた",
    },
    ["読む"] = {
        presentSimpleForm = "読む",
        conjunctiveForm = "読んで",
        pastSimpleForm = "読んだ",
        accidentalForm = "読んじゃう",
        presentContinuousForm = "読んでいる",
        pastContinuousForm = "読んでいた",
        presentContinuousCasualForm = "読んでる",
        pastContinuousCasualForm = "読んでた",
    },
    ["話す"] = {
        presentSimpleForm = "話す",
        conjunctiveForm = "話して",
        pastSimpleForm = "話した",
        accidentalForm = "話しちゃう",
        presentContinuousForm = "話している",
        pastContinuousForm = "話していた",
        presentContinuousCasualForm = "話してる",
        pastContinuousCasualForm = "話してた",
    },
    ["行く"] = {
        presentSimpleForm = "行く",
        conjunctiveForm = "行って",
        pastSimpleForm = "行った",
        accidentalForm = "行っちゃう",
        presentContinuousForm = "行っている",
        pastContinuousForm = "行っていた",
        presentContinuousCasualForm = "行ってる",
        pastContinuousCasualForm = "行ってた",
    },
    -- The special classes (review, 2026-10-01), here by spelling: this
    -- file stands JMdict in with nothing, so the dictionary's class names
    -- (irregular verb, -aru special class, Iku/Yuku special class) are not
    -- what decides. ある's negative is ない (it gave あらない).
    ["ある"] = {
        presentSimpleNegativeForm = "ない",
        pastSimpleNegativeForm = "なかった",
        presentPoliteForm = "あります",
        presentNegativePoliteForm = "ありません",
        pastSimpleForm = "あった",
    },
    ["事がある"] = {
        presentSimpleNegativeForm = "事がない",
        pastSimpleNegativeForm = "事がなかった",
        pastSimpleForm = "事があった",
    },
    -- The -aru class: い before ます and as the imperative (くださります).
    ["くださる"] = {
        presentPoliteForm = "くださいます",
        pastPoliteForm = "くださいました",
        imperativeForm = "ください",
        presentSimpleNegativeForm = "くださらない",
        desireForm = "くださりたい",
        conditionalForm = "くだされば",
    },
    ["いらっしゃる"] = {
        presentPoliteForm = "いらっしゃいます",
        imperativeForm = "いらっしゃい",
    },
    -- 行く's compounds take って/った (出て行いて).
    ["出て行く"] = {
        conjunctiveForm = "出て行って",
        pastSimpleForm = "出て行った",
    },
    ["持っていく"] = {
        conjunctiveForm = "持っていって",
        pastSimpleForm = "持っていった",
    }
}

local verbsUnderTest = {"書く", "泳ぐ", "遊ぶ", "読む", "話す", "行く", "ある", "事がある", "くださる", "いらっしゃる",
                        "出て行く", "持っていく"}

local ignoredMethods = {
    new = true,
    getSuffixes = true,
    getTeForm = true,
    getTaForm = true
}

local function collectTestedMethods()
    local tested = {}
    for _, forms in pairs(verbForms) do
        for methodName, _ in pairs(forms) do
            tested[methodName] = true
        end
    end
    return tested
end

local function testGodanVerbForms(verb, forms)
    local ok, infOrErr = xpcall(createInflector, debug.traceback, verb)
    lu.assertTrue(ok, string.format("Failed to create inflector for %s: %s", verb, infOrErr))
    local inf = infOrErr
    for formName, expectedValue in pairs(forms) do
        if inf[formName] then
            local ok, result = pcall(inf[formName], inf)
            lu.assertTrue(ok, string.format("Error while computing %s for verb %s: %s", formName, verb, result))
            lu.assertEquals(result, expectedValue, string.format("Mismatch on form %s for verb %s", formName, verb))
        else
            lu.fail("Method not found for form: " .. formName)
        end
    end
end

local function verifyAllGodanMethodsTested()
    local inf = createInflector("書く") -- Use a representative verb
    local testedMethods = collectTestedMethods()
    for methodName, method in pairs(getmetatable(inf).__index) do
        if type(method) == "function" and not ignoredMethods[methodName] then
            lu.assertTrue(testedMethods[methodName], "Method not tested: " .. methodName)
        end
    end
end

function test_GodanVerbs()
    for _, verb in ipairs(verbsUnderTest) do
        testGodanVerbForms(verb, verbForms[verb])
    end
    local ok, err = pcall(verifyAllGodanMethodsTested)
    lu.assertTrue(ok, err)
end

local result = isJmDictEmpty()
if result == true then
    print("JMDICT dictionary is empty, updating")
    updateJmDict()
end
os.exit(lu.LuaUnit.run())
