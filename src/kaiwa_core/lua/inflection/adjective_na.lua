--[[
    keiyō-dōshi (形容動詞) inflection module for Lua.
]] 

local utf = require("UtfChars")
local vowels = require("Vowels")

AdjectiveInflector = {}
AdjectiveInflector.__index = AdjectiveInflector

function AdjectiveInflector:new(inputWord)
    if not inputWord then
        return nil, "No input word provided."
    end
    local self = setmetatable({}, AdjectiveInflector)
    -- Check the type of the word in dictionary
    if self:isAdjectiveInDictionary(inputWord) then
        self.bareStem = inputWord
        return self
    end
    return nil, "The provided word is not a keiyodoshi adjective."
end

function AdjectiveInflector:isAdjectiveInDictionary(inputWord)
    local ids = JmdictSearch:IDbyKanji(inputWord)
    if ids == nil then
        return false
    end

    for _, id in ipairs(ids) do
        local posList = JmdictSearch:posByID(id)
        local prefix = "adjectival nouns or quasi-adjectives (keiyodoshi)"
        for __, pos in ipairs(posList) do
            if pos:sub(1, #prefix) == prefix then
                return true
            end
        end
    end
    return false
end

function AdjectiveInflector:presentSimpleForm()
    return self.bareStem .. "だ"
end

function AdjectiveInflector:presentPoliteForm()
    return self.bareStem .. "です"
end

function AdjectiveInflector:pastSimpleForm()
    return self.bareStem .. "だった"
end

function AdjectiveInflector:pastPoliteForm()
    return self.bareStem .. "でした"
end

function AdjectiveInflector:presentSimpleNegativeForm()
    return self.bareStem .. "ではない"
end

function AdjectiveInflector:presentSimpleNegativeForm2()
    return self.bareStem .. "ではないです"
end

function AdjectiveInflector:presentNegativePoliteForm()
    return self.bareStem .. "ではありません"
end

function AdjectiveInflector:pastSimpleNegativeForm()
    return self.bareStem .. "ではなかった"
end

function AdjectiveInflector:pastNegativePoliteForm()
    return self.bareStem .. "ではありませんでした"
end

function AdjectiveInflector:pastNegativePoliteForm2()
    return self.bareStem .. "ではなかったです"
end

function AdjectiveInflector:gerundForm()
    return self.bareStem .. "で"
end

return AdjectiveInflector
