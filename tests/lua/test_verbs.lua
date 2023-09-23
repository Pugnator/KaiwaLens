package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"
lu = require('luaunit')

require("waka")
inflector = require("GodanInflector")

function test_GodanIndicativeForm()
    local verb, err = inflector:new("書く")
    lu.assertNotIsNil(verb)

    print(verb:presentIndicativeForm())
end

os.exit(lu.LuaUnit.run())
