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
        gerundForm = "見て",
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
    }
}

function test_IchidanPlain()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presentSimpleForm()
        lu.assertEquals(result, forms.presentSimpleForm)
    end
end

function test_IchidanPresentNegative()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presentSimpleNegativeForm()
        lu.assertEquals(result, forms.presentSimpleNegativeForm)
    end
end

function test_IchidanPastPlain()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:pastSimpleForm()
        lu.assertEquals(result, forms.pastSimpleForm)
    end
end

function test_IchidanPastNegative()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:pastSimpleNegativeForm()
        lu.assertEquals(result, forms.pastSimpleNegativeForm)
    end
end

function test_IchidanPresumptiveVolitional()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:volitionalSuggestiveForm()
        lu.assertEquals(result, forms.volitionalSuggestiveForm)
    end
end

function test_IchidanTeForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:gerundForm()
        lu.assertEquals(result, forms.gerundForm)
    end
end

function test_IchidanPassive()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:passiveForm()
        lu.assertEquals(result, forms.passiveForm)
    end
end

function test_IchidanPotential()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:potentialForm()
        lu.assertEquals(result, forms.potentialForm)
    end
end

function test_IchidanCausative()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:causativeForm()
        lu.assertEquals(result, forms.causativeForm)
    end
end

function test_IchidanCausativePassive()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:causativePassiveForm()
        lu.assertEquals(result, forms.causativePassiveForm)
    end
end

function test_IchidanI()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:formalConjunctiveForm()
        lu.assertEquals(result, forms.formalConjunctiveForm)
    end
end

function test_IchidanImperative()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:imperativeForm()
        lu.assertEquals(result, forms.imperativeForm)
    end
end

function test_IchidanPresentPolite()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presentPoliteForm()
        lu.assertEquals(result, forms.presentPoliteForm)
    end
end

function test_IchidanPresentNegativePolite()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presentNegativePoliteForm()
        lu.assertEquals(result, forms.presentNegativePoliteForm)
    end
end

function test_IchidanPastPolite()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:pastPoliteForm()
        lu.assertEquals(result, forms.pastPoliteForm)
    end
end

function test_IchidanPastNegativePolite()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:pastNegativePoliteForm()
        lu.assertEquals(result, forms.pastNegativePoliteForm)
    end
end

function test_IchidanDesireForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:desireForm()
        lu.assertEquals(result, forms.desireForm)
    end
end

function test_IchidanEaseOfActionForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:easeOfActionForm()
        lu.assertEquals(result, forms.easeOfActionForm)
    end
end

function test_IchidanDifficultyOfActionForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:difficultyOfActionForm()
        lu.assertEquals(result, forms.difficultyOfActionForm)
    end
end

function test_IchidanExcessiveActionForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:excessiveActionForm()
        lu.assertEquals(result, forms.excessiveActionForm)
    end
end

function test_IchidanSimultaneousActionForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:simultaneousActionForm()
        lu.assertEquals(result, forms.simultaneousActionForm)
    end
end

function test_IchidanConditionalForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:conditionalForm()
        lu.assertEquals(result, forms.conditionalForm)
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
