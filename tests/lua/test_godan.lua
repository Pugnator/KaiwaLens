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

local function testGodanVerbForms(verb, forms)
    local inf = createInflector(verb)
    for formName, expectedValue in pairs(forms) do
        if inf[formName] then
            local result = inf[formName](inf)
            lu.assertEquals(result, expectedValue, "Failed on form: " .. formName)
        else
            lu.fail("Method not found for form: " .. formName)
        end
    end
end

local function verifyAllGodanMethodsTested()
    local inf = createInflector("書く") -- Use a representative verb
    for methodName, _ in pairs(getmetatable(inf).__index) do
        if type(inf[methodName]) == "function" then
            local isTested = false
            for _, forms in pairs(verbForms) do
                if forms[methodName] then
                    isTested = true
                    break
                end
            end
            lu.assertTrue(isTested, "Method not tested: " .. methodName)
        end
    end
end

function test_GodanVerbs()
    for verb, forms in pairs(verbForms) do
        testGodanVerbForms(verb, forms)
    end
end

local result = isJmDictEmpty()
if result == true then
    print("JMDICT dictionary is empty, updating")
    updateJmDict()
end
os.exit(lu.LuaUnit.run())
