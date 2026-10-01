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
        presentPoliteForm = "見ます",
        presentNegativePoliteForm = "見ません",
        pastPoliteForm = "見ました",
        pastNegativePoliteForm = "見ませんでした",
        desireForm = "見たい",
        easeOfActionForm = "見易い",
        difficultyOfActionForm = "見難い",
        excessiveActionForm = "見過ぎる",
        simultaneousActionForm = "見ながら",
        politeImperativeForm = "見なさい",
        preparednessForm = "見ておく",
        completedAndRemainsForm = "見てある",
        attemptForm = "見てみる",
        emphatizedCompletedForm = "見てしまう",
        accidentalForm = "見ちゃう"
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
    local inf = createInflector("見る")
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

-- The dictionary decides: a る verb it lists as godan is not ichidan
-- (分かる gave 分かない), and the classical nidan entries the inflector used
-- to accept (爾り, 往ぬ, 死ぬ - a godan verb) are gone (review, 2026-10-01).
function test_IchidanTheDictionaryDecides()
    lu.assertNotIsNil((inflector:new("考える")))
    lu.assertNotIsNil((inflector:new("見る")))
    lu.assertIsNil((inflector:new("分かる")))
    lu.assertIsNil((inflector:new("わかる")))
    lu.assertIsNil((inflector:new("帰る")))
    lu.assertIsNil((inflector:new("爾り")))
    lu.assertIsNil((inflector:new("死ぬ")))
    lu.assertIsNil((inflector:new("飲む")))
end

local result = isJmDictEmpty()
if result == true then
    print("JMDICT dictionary is empty, updating")
    updateJmDict()
end
os.exit(lu.LuaUnit.run())
