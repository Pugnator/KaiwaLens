package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"
lu = require('luaunit')
require("waka")
inflector = require("IchidanInflectorMain").conjugate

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
        iForm = "考えり"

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

function test_IchidanPastPlainForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:pastPlainForm()
        lu.assertEquals(result, forms.pastPlain)
    end
end

function test_IchidanPastNegativeForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:pastNegativeForm()
        lu.assertEquals(result, forms.pastNegative)
    end
end

function test_IchidanPresumptiveVolitionalForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presumptiveVolitionalForm()
        lu.assertEquals(result, forms.volitional)
    end
end

function test_IchidanPastPresumptiveForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:pastPresumptiveForm()
        lu.assertEquals(result, forms.ba)
    end
end

function test_IchidanTeFormForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:teFormForm()
        lu.assertEquals(result, forms.te)
    end
end

function test_IchidanPassiveForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:passiveForm()
        lu.assertEquals(result, forms.passive)
    end
end

function test_IchidanPotentialForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:potentialForm()
        lu.assertEquals(result, forms.potential)
    end
end

function test_IchidanCausativeForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:causativeForm()
        lu.assertEquals(result, forms.causative)
    end
end

function test_IchidanCausativePassiveForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:causativePassiveForm()
        lu.assertEquals(result, forms.causativePassive)
    end
end

function test_IchidanIForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:iForm()
        lu.assertEquals(result, forms.iForm)
    end
end

function  test_IchidanImperativeForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:imperativeForm()
        lu.assertEquals(result, forms.imperative)
    end    
end

os.exit(lu.LuaUnit.run())
