package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"
lu = require('luaunit')
require("waka")
inflector = require("GodanInflector").conjugate

-- Helper function to create inflectors
local function createInflector(verb)
    local inf, err = inflector:new(verb)
    lu.assertNotIsNil(inf)
    return inf
end

local verbForms = {
    ["書く"] = {
        presentPlain = "書く",
        presentPolite = "書きます",
        presentNegative = "書かない",
        presentNegativePolite = "書きません",
        pastPlain = "書いた",
        pastPlainPolite = "書きました",
        pastNegative = "書かなかった",
        pastNegativePolite = "書きませんでした",
        potential = "書ける",
        te = "書いて",
        imperative = "書け",
        volitional = "書こう",
        ba = "書けば",
        causative = "書かせる",
        passive = "書かれる",        
        causativePassive = "書かせられる",        
        iForm = "書き"
    },
    ["泳ぐ"] = {
        
    },    
}

function test_GodanPlainForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presentPlainForm()
        lu.assertEquals(result, forms.presentPlain)
    end
end

function test_GodanPresentNegativeForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presentNegativeForm()
        lu.assertEquals(result, forms.presentNegative)
    end
end

os.exit(lu.LuaUnit.run())
