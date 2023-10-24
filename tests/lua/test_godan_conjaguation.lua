package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"

lu = require('luaunit')

require("waka")

inflector = require("GodanInflectorMain").conjugate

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
        presentPlain = "泳ぐ",
        presentPolite = "泳ぎます",
        presentNegative = "泳がない",
        presentNegativePolite = "泳ぎません",
        pastPlain = "泳いだ",
        pastPlainPolite = "泳ぎました",
        pastNegative = "泳がなかった",
        pastNegativePolite = "泳ぎませんでした",
        potential = "泳げる",
        te = "泳いで",
        imperative = "泳げ",
        volitional = "泳ごう",
        ba = "泳げば",
        causative = "泳がせる",
        passive = "泳がれる",        
        causativePassive = "泳がせられる",        
        iForm = "泳ぎ"
    },
    ["話す"] = {
        presentPlain = "話す",
        presentPolite = "話します",
        presentNegative = "話さない",
        presentNegativePolite = "話しません",
        pastPlain = "話した",
        pastPlainPolite = "話しました",
        pastNegative = "話さなかった",
        pastNegativePolite = "話しませんでした",
        potential = "話せる",
        te = "話して",
        imperative = "話せ",
        volitional = "話そう",
        ba = "話せば",
        causative = "話させる",
        passive = "話される",        
        causativePassive = "話させられる",        
        iForm = "話し"
    },
    ["飲む"] = {
        presentPlain = "飲む",
        presentPolite = "飲みます",
        presentNegative = "飲まない",
        presentNegativePolite = "飲みません",
        pastPlain = "飲んだ",
        pastPlainPolite = "飲みました",
        pastNegative = "飲まなかった",
        pastNegativePolite = "飲みませんでした",
        potential = "飲める",
        te = "飲んで",
        imperative = "飲め",
        volitional = "飲もう",
        ba = "飲めば",
        causative = "飲ませる",
        passive = "飲まれる",        
        causativePassive = "飲ませられる",        
        iForm = "飲み"
        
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
