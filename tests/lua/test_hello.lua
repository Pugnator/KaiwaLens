require('luaunit')

TestHello = {}

function TestHello:testHelloWorld()
    luaunit.assertEquals(1 + 1, 2)
end

os.exit(luaunit.LuaUnit.run())
