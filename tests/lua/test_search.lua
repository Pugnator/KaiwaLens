package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"

require("waka")
utf = require("UnicodeHelpers")
lu = require('luaunit')

function example()
    local ids = JmdictSearch:search('oral sex')
    print('Printing the results')
    for k, v in ipairs(ids) do
        glosses = JmdictSearch:glossByID(v)
        for k2, v2 in ipairs(glosses) do
            print(v2)
        end
    end
end