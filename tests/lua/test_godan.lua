local lu = require('LuaUnit')
local inflector = require("GodanInflector")

local function createInflector(verb)
    local inf, err = inflector:new(verb)
    lu.assertNotIsNil(inf)
    return inf
end

local verbForms = {
    ["書く"] = {
        presentSimpleForm = "書く",
        presentSimpleNegativeForm = "書かない"
    }
}

function test_GodanPlainForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presentSimpleForm()
        lu.assertEquals(result, forms.presentSimpleForm)
    end
end

function test_GodanPresentNegativeForm()
    for verb, forms in pairs(verbForms) do
        local inf = createInflector(verb)
        local result = inf:presentSimpleNegativeForm()
        lu.assertEquals(result, forms.presentSimpleNegativeForm)
    end
end

local result = isJmDictEmpty()
if result == true then
    print("JMDICT dictionary is empty, updating")
    updateJmDict()
end
os.exit(lu.LuaUnit.run())
