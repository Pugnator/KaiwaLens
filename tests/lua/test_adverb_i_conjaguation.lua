package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"
lu = require('luaunit')
require("waka")
inflector = require("IAdverbInflectorMain").conjugate

local function createInflector(verb)
    local inf, err = inflector:new(verb)
    lu.assertNotIsNil(inf)
    return inf
end

local verbForms = {
    ["青い"] = {
        presentPlain = "青い",
        Imperfective = "青かろ",
        Continuative = "青く",
        Terminal = "青い",
        Attributive = "青い",
        Hypothetical = "青けれ",
        Imperative = "青かれ",
    },  
}

function test_IAdverbPlainForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presentPlainForm()
        lu.assertEquals(result, forms.presentPlain)
    end
end