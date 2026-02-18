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
