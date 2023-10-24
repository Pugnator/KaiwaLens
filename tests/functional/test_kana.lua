package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"

require("waka")
utf = require("UnicodeHelpers")
lu = require('luaunit')
romanizationTypes = RomanizationTypes()

local __words = require("JmdictSearch")
local createSearchRequest = require("SearchRequest")
local words = __words:new()

function test_AllKnownKanaCombinations()
    lu.assertIsTrue(updateJLPTdict(true))
    local request = createSearchRequest()
    request.stringToSearch = "*"
    request.searchInReading = true
    local ids = words:search(request)
    lu.assertNotEquals(#ids, 0)

    local totalIds = #ids
    print('Iterating through all reading in the database, total entries:', totalIds)

    local lastProgressPercent = 0

    for k, v in ipairs(ids) do
        local hiragana = words:readingByID(v)
        for k2, v2 in ipairs(hiragana) do
            local romaji = toRomaji(v2, romanizationTypes.Hepburn)
            local hiraganaResult = fromRomaji(romaji, false)
            lu.assertNotEquals(hiraganaResult, hiragana)
        end
        
        local progressPercent = math.floor((k / totalIds) * 100)
        if progressPercent > lastProgressPercent then
            print(string.format("Progress: %d%%", progressPercent))
            lastProgressPercent = progressPercent
        end
    end
end



os.exit(lu.LuaUnit.run())
