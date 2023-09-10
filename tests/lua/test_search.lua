package.path = package.path .. ";luaunit/?.lua"
package.path = package.path .. ";tests/luaunit/?.lua"
package.path = package.path .. ";lua/dictionary/?.lua"
package.path = package.path .. ";../waka.dll"

lu = require('luaunit')
require("waka")

local __words = require("wordsearch")
local words = __words:new()

local ids = words:possibleIDs('見る')
print('Printing the results')
for k, v in ipairs(ids) do
    glosses = words:glossByID(v)
    for k2, v2 in ipairs(glosses) do
        print(v2)
    end
end