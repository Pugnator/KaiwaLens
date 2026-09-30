--[[
    keiyō-dōshi (形容動詞) inflection module for Lua.
]] local utf = require("UtfChars")
local vowels = require("Vowels")

-- Local on purpose: adjective_i.lua names its table the same (see the note
-- there); as globals the two modules overwrote each other.
local AdjectiveInflector = {}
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
    if type(ids) ~= "table" then
        return false
    end

    local prefix = "adjectival nouns or quasi-adjectives (keiyodoshi)"
    local missingPosData = false
    for _, id in ipairs(ids) do
        local posList = JmdictSearch:posByID(id)

        if posList == nil then
            missingPosData = true
        elseif type(posList) == "table" then
            for __, pos in ipairs(posList) do
                if type(pos) == "string" and pos:sub(1, #prefix) == prefix then
                    return true
                end
            end
        elseif type(posList) == "string" then
            if posList:sub(1, #prefix) == prefix then
                return true
            end
        end
    end
    if missingPosData then
        return true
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

-- Alias: the C++ BaseInflector fluent API calls conjunctiveForm for te-forms.
function AdjectiveInflector:conjunctiveForm()
    return self:gerundForm()
end

-- The adverbial form: 静か -> 静かに (the i-adjective's is 高く).
function AdjectiveInflector:adverbialForm()
    return self.bareStem .. "に"
end

return AdjectiveInflector
