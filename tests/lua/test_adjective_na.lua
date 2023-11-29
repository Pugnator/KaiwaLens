local lu = require('LuaUnit')
local adjectiveInflector = require("NaAdjectiveInflector")

local function createAdjectiveInflector(adjective)
    local inf, err = adjectiveInflector:new(adjective)
    lu.assertNotIsNil(inf)
    return inf
end

local adjectiveForms = {
    ["静か"] = {
        presentPlain = "静かだ",
        presentPolite = "静かです",
        pastPlain = "静かだった",
        pastPolite = "静かでした",
        negativePresentPlain = "静かではない", -- or "静かじゃない"
        negativePresentPolite = "静かではありません", -- or "静かじゃありません"
        negativePastPlain = "静かではなかった", -- or "静かじゃなかった"
        negativePastPolite = "静かではありませんでした", -- or "静かじゃありませんでした"
        teForm = "静かで"
    },
    ["綺麗"] = {
        presentPlain = "綺麗だ",
        presentPolite = "綺麗です",
        pastPlain = "綺麗だった",
        pastPolite = "綺麗でした",
        negativePresentPlain = "綺麗ではない",
        negativePresentPolite = "綺麗ではありません",
        negativePastPlain = "綺麗ではなかった",
        negativePastPolite = "綺麗ではありませんでした",
        teForm = "綺麗で"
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
