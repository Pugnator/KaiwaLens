local inflector = require("IchidanInflector")
local lu = require('LuaUnit')

local function createInflector(verb)
    local inf, err = inflector:new(verb)
    lu.assertNotIsNil(inf)
    return inf
end
local verbForms = {
    ["見る"] = {
        presentSimpleForm = "見る",
        presentSimpleNegativeForm = "見ない",
        pastSimpleForm = "見た",
        pastSimpleNegativeForm = "見なかった",
        volitionalSuggestiveForm = "見よう",
        conditionalForm = "見れば",
        conjunctiveForm = "見て",
        passiveForm = "見られる",
        potentialForm = "見られる",
        causativeForm = "見させる",
        causativePassiveForm = "見させられる",
        formalConjunctiveForm = "見",
        imperativeForm = "見ろ",
        presentPoliteForm = "見ます", -- Placeholder, update with correct form
        presentNegativePoliteForm = "見ません", -- Placeholder
        pastPoliteForm = "見ました", -- Placeholder
        pastNegativePoliteForm = "見ませんでした", -- Placeholder
        desireForm = "見たい", -- Placeholder
        easeOfActionForm = "見易い",
        difficultyOfActionForm = "見難い",
        excessiveActionForm = "見過ぎる",
        simultaneousActionForm = "見ながら",
        politeImperativeForm = "見なさい",
        preparednessForm = "見ておく",
        completedAndRemainsForm = "見てある",
        attemptForm = "見てみる",
        emphatizedCompletedForm = "見てしまう",
        accidentalForm = "見ちゃう",
    }
}

local function testVerbForms(verb, forms)
    local inf = createInflector(verb)
    for formName, expectedValue in pairs(forms) do
        print("Testing form: " .. formName)
        if inf[formName] then
            local result = inf[formName](inf)
            lu.assertEquals(result, expectedValue, "Failed on form: " .. formName)
        else
            lu.fail("Method not found for form: " .. formName)
        end
    end
end

local function verifyAllMethodsTested()
    local inf = createInflector("見る") -- Use a dummy verb
    for methodName, _ in pairs(getmetatable(inf).__index) do
        if type(inf[methodName]) == "function" then
            local isTested = false
            for _, forms in pairs(verbForms) do
                if forms[methodName] then
                    isTested = true
                    break
                end
            end
            lu.assertTrue(isTested, "Method not tested: " .. methodName)
        end
    end
end

function test_IchidanVerbs()
    for verb, forms in pairs(verbForms) do
        testVerbForms(verb, forms)
    end
end

function test_IchidanIrregular()
    local inf, err = inflector:new("考える")
    lu.assertNotIsNil(inf)
    inf, err = inflector:new("爾り")
    lu.assertNotIsNil(inf)
    inf, err = inflector:new("往ぬ")
    lu.assertNotIsNil(inf)
    inf, err = inflector:new("飲む")
    lu.assertIsNil(inf)
end

local result = isJmDictEmpty()
if result == true then
    print("JMDICT dictionary is empty, updating")
    updateJmDict()
end
os.exit(lu.LuaUnit.run())
