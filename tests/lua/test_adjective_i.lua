local lu = require('LuaUnit')
local adjectiveInflector = require("IAdjectiveInflector")

local function createAdjectiveInflector(adjective)
    local inf, err = adjectiveInflector:new(adjective)
    lu.assertNotIsNil(inf)
    return inf
end

local adjectiveForms = {
    ["高い"] = {
        presentSimpleForm = "高い",
        presentPoliteForm = "高いです",
        pastSimpleForm = "高かった",
        pastPoliteForm = "高かったです",
        presentSimpleNegativeForm = "高くない",
        presentNegativePoliteForm = "高くありません",
        pastSimpleNegativeForm = "高くなかった",
        pastNegativePoliteForm = "高くなかったです",
        gerundForm = "高くて"
    }
}

-- JMdict's yoi/ii class conjugates on よ: いい and the adjectives ending in
-- it (格好いい gave 格好いかった), found by reading when written in kana
-- (かっこいい was refused). かわいい ends in いい and is regular (review,
-- 2026-10-01).
function test_YoiIiClass()
    local cases = {
        ["いい"] = {"よかった", "よくない"},
        ["格好いい"] = {"格好よかった", "格好よくない"},
        ["かっこいい"] = {"かっこよかった", "かっこよくない"},
        ["頭がいい"] = {"頭がよかった", "頭がよくない"},
        ["かわいい"] = {"かわいかった", "かわいくない"}
    }
    for adjective, forms in pairs(cases) do
        local inf = createAdjectiveInflector(adjective)
        lu.assertEquals(inf:pastSimpleForm(), forms[1], adjective)
        lu.assertEquals(inf:presentSimpleNegativeForm(), forms[2], adjective)
    end
end

function test_AdjectivePresentPlain()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:presentSimpleForm()
        lu.assertEquals(result, forms.presentSimpleForm)
    end
end

function test_AdjectivePresentPolite()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:presentPoliteForm()
        lu.assertEquals(result, forms.presentPoliteForm)
    end
end

function test_AdjectivePastPlain()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:pastSimpleForm()
        lu.assertEquals(result, forms.pastSimpleForm)
    end
end

function test_AdjectivePastPolite()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:pastPoliteForm()
        lu.assertEquals(result, forms.pastPoliteForm)
    end
end

function test_AdjectiveNegativePresentPlain()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:presentSimpleNegativeForm()
        lu.assertEquals(result, forms.presentSimpleNegativeForm)
    end
end

function test_AdjectiveNegativePresentPolite()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:presentNegativePoliteForm()
        lu.assertEquals(result, forms.presentNegativePoliteForm)
    end
end

function test_AdjectiveNegativePastPlain()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:pastSimpleNegativeForm()
        lu.assertEquals(result, forms.pastSimpleNegativeForm)
    end
end

function test_AdjectiveNegativePastPolite()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:pastNegativePoliteForm()
        lu.assertEquals(result, forms.pastNegativePoliteForm)
    end
end

function test_AdjectiveGerund()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:gerundForm()
        lu.assertEquals(result, forms.gerundForm)
    end
end

local result = isJmDictEmpty()
if result == true then
    print("JMDICT dictionary is empty, updating")
    updateJmDict()
end
os.exit(lu.LuaUnit.run())
