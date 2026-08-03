--[[
    AdverbInflector — backend for the C++ Adverb facade (issue #262:
    referenced but never registered).

    Japanese adverbs do not conjugate; this module exists so the API
    surface matches reality instead of throwing "module not found".
    The only form is the word itself.
]] AdverbInflector = {}
AdverbInflector.__index = AdverbInflector

function AdverbInflector:new(inputWord)
    if not inputWord then
        return nil, "No input word provided."
    end
    local self = setmetatable({}, AdverbInflector)
    self.word = inputWord
    return self
end

function AdverbInflector:presentSimpleForm()
    return self.word
end

return AdverbInflector
