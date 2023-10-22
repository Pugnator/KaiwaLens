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
    ["考える"] = {
        presentPlain = "考える",
        presentPolite = "考えます",
        presentNegative = "考えない",
        presentNegativePolite = "考えません",
        pastPlain = "考えた",
        pastPlainPolite = "考えました",
        pastNegative = "考えなかった",
        pastNegativePolite = "考えませんでした",
        potential = "考えられる",
        te = "考えて",
        imperative = "考えろ",
        volitional = "考えよう",
        ba = "考えれば",
        causative = "考えさせる",
        passive = "考えられる",
        causativePassive = "考えさせられる",
        iForm = "考え"

    }
}

function test_IchidanPlainForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presentPlainForm()
        lu.assertEquals(result, forms.presentPlain)
    end
end

function test_IchidanPresentNegativeForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presentNegativeForm()
        lu.assertEquals(result, forms.presentNegative)
    end
end

os.exit(lu.LuaUnit.run())
