local inflector = require("IchidanInflector")
local lu = require('LuaUnit')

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

    },
    ["手控える"] = {
        presentPlain = "手控える",
        presentPolite = "手控えます",
        presentNegative = "手控えない",
        presentNegativePolite = "手控えません",
        pastPlain = "手控えた",
        pastPlainPolite = "手控えました",
        pastNegative = "手控えなかった",
        pastNegativePolite = "手控えませんでした",
        potential = "手控えられる",
        te = "手控えて",
        imperative = "手控えろ",
        volitional = "手控えよう",
        ba = "手控えれば",
        causative = "手控えさせる",
        passive = "手控えられる",
        causativePassive = "手控えさせられる",
        iForm = "手控えり"
    },
    ["魘れる"] = {
        presentPlain = "魘れる",
        presentPolite = "魘れます",
        presentNegative = "魘れない",
        presentNegativePolite = "魘れません",
        pastPlain = "魘れた",
        pastPlainPolite = "魘れました",
        pastNegative = "魘れなかった",
        pastNegativePolite = "魘れませんでした",
        potential = "魘れられる",
        te = "魘れて",
        imperative = "魘れろ",
        volitional = "魘れよう",
        ba = "魘れれば",
        causative = "魘れさせる",
        passive = "魘れられる",
        causativePassive = "魘れさせられる",
        iForm = "魘れり"
    }
}

function test_IchidanPlain()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presentPlain()
        lu.assertEquals(result, forms.presentPlain)
    end
end

function test_IchidanPresentNegative()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presentNegative()
        lu.assertEquals(result, forms.presentNegative)
    end
end

function test_IchidanPastPlain()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:pastPlain()
        lu.assertEquals(result, forms.pastPlain)
    end
end

function test_IchidanPastNegative()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:pastNegative()
        lu.assertEquals(result, forms.pastNegative)
    end
end

function test_IchidanPresumptiveVolitional()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presumptiveVolitional()
        lu.assertEquals(result, forms.volitional)
    end
end

function test_IchidanPastPresumptive()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:pastPresumptive()
        lu.assertEquals(result, forms.ba)
    end
end

function test_IchidanTeForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:te()
        lu.assertEquals(result, forms.te)
    end
end

function test_IchidanPassive()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:passive()
        lu.assertEquals(result, forms.passive)
    end
end

function test_IchidanPotential()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:potential()
        lu.assertEquals(result, forms.potential)
    end
end

function test_IchidanCausative()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:causative()
        lu.assertEquals(result, forms.causative)
    end
end

function test_IchidanCausativePassive()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:causativePassive()
        lu.assertEquals(result, forms.causativePassive)
    end
end

function test_IchidanI()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:i()
        lu.assertEquals(result, forms.iForm)
    end
end

function test_IchidanImperative()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:imperative()
        lu.assertEquals(result, forms.imperative)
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
