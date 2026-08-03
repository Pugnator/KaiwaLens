--[[
    AdjectiveInflector — the backend the C++ Adjective facade looks up
    (issue #262: it was referenced but never registered).

    Dispatches to the concrete adjective classes: keiyoushi (i-adjective,
    〜い) first, then keiyodoshi (na-adjective). Both concrete modules
    return nil for words outside their class, so the first successful
    constructor wins and its instance is handed back to the facade.
]] local iAdjective = require("IAdjectiveInflector")
local naAdjective = require("NaAdjectiveInflector")

local AdjectiveDispatch = {}

function AdjectiveDispatch:new(inputWord)
    if not inputWord then
        return nil, "No input word provided."
    end

    local instance = iAdjective:new(inputWord)
    if instance then
        return instance
    end

    return naAdjective:new(inputWord)
end

return AdjectiveDispatch
