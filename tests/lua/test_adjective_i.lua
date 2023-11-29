local lu = require('LuaUnit')
local adjectiveInflector = require("IAdjectiveInflector")

local function createAdjectiveInflector(adjective)
    local inf, err = adjectiveInflector:new(adjective)
    lu.assertNotIsNil(inf)
    return inf
end

local adjectiveForms = {
    ["高い"] = {
        presentPlain = "高い",
        presentPolite = "高いです",
        pastPlain = "高かった",
        pastPolite = "高かったです",
        negativePresentPlain = "高くない",
        negativePresentPolite = "高くないです",
        negativePastPlain = "高くなかった",
        negativePastPolite = "高くなかったです",
        teForm = "高くて"
    }
}

function test_AdjectivePresentPlain()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:presentPlain()
        lu.assertEquals(result, forms.presentPlain)
    end
end

function test_AdjectivePresentPolite()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:presentPolite()
        lu.assertEquals(result, forms.presentPolite)
    end
end

function test_AdjectivePastPlain()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:pastPlain()
        lu.assertEquals(result, forms.pastPlain)
    end
end

function test_AdjectivePastPolite()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:pastPolite()
        lu.assertEquals(result, forms.pastPolite)
    end
end

function test_AdjectiveNegativePresentPlain()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:negativePresentPlain()
        lu.assertEquals(result, forms.negativePresentPlain)
    end
end

function test_AdjectiveNegativePresentPolite()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:negativePresentPolite()
        lu.assertEquals(result, forms.negativePresentPolite)
    end
end

function test_AdjectiveNegativePastPlain()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:negativePastPlain()
        lu.assertEquals(result, forms.negativePastPlain)
    end
end

function test_AdjectiveNegativePastPolite()
    for adjective, forms in pairs(adjectiveForms) do
        local inf = createAdjectiveInflector(adjective)
        local result = inf:negativePastPolite()
        lu.assertEquals(result, forms.negativePastPolite)
    end
end

local result = isJmDictEmpty()
if result == true then
	print("JMDICT dictionary is empty, updating")
	updateJmDict()
end
os.exit(lu.LuaUnit.run())
