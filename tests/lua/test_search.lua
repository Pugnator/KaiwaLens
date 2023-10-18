package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"

require("waka")
utf = require("UnicodeHelpers")
lu = require('luaunit')

local __words = require("JmdictSearch")
local words = __words:new()

local ids = words:possibleIDs('oral sex')
print('Printing the results')
for k, v in ipairs(ids) do
    glosses = words:glossByID(v)
    for k2, v2 in ipairs(glosses) do
        print(v2)
    end
end