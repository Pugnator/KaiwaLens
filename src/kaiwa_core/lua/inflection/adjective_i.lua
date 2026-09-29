--[[
keiyoushi (adjective) inflection
]] local utf = require("UtfChars")
local vowels = require("Vowels")

-- Local on purpose: adjective_na.lua names its table the same, and while
-- both were globals the later-loaded module's methods replaced this one's
-- at call time (`new` looked the name up when called), so an i-adjective
-- built through IAdjectiveInflector conjugated as a な-adjective (いい ->
-- よだ, よだった). Found by the corpus case generator, spec 030.
local AdjectiveInflector = {}
AdjectiveInflector.__index = AdjectiveInflector

function AdjectiveInflector:new(inputWord)
    if not inputWord then
        return nil, "No input word provided."
    end
    local self = setmetatable({}, AdjectiveInflector)

    -- check if the word ends with い but not with えい
    local postfix = utf.getPostfix(inputWord, 2)
    if utf.getPostfix(inputWord) ~= "い" or utf.getPostfix(inputWord, 2) == "えい" then
        return nil, "The provided word is not a keiyoushi adjective."
    end

    -- is it いい/よい?
    if inputWord == "いい" then
        self.terminalForm = inputWord
        self.bareStem = "よ"
        return self
    end

    -- Check the type of the word in dictionary
    if self:isAdjectiveInDictionary(inputWord) then
        self.terminalForm = inputWord
        self.bareStem = inputWord:sub(1, utf8.offset(inputWord, -1) - 1)
        return self
    end
    return nil, "The provided word is not a keiyoushi adjective."
end

function AdjectiveInflector:isAdjectiveInDictionary(inputWord)
    local ids = JmdictSearch:IDbyKanji(inputWord)
    if type(ids) ~= "table" then
        return false
    end

    local prefix = "adjective (keiyoushi)"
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
    return self.terminalForm
end

function AdjectiveInflector:presentPoliteForm()
    return self.terminalForm .. "です"
end

function AdjectiveInflector:pastSimpleForm()
    return self.bareStem .. "かった"
end

function AdjectiveInflector:pastPoliteForm()
    return self.bareStem .. "かったです"
end

function AdjectiveInflector:presentSimpleNegativeForm()
    return self.bareStem .. "く" .. "ない"
end

function AdjectiveInflector:presentSimpleNegativeForm2()
    return self.bareStem .. "く" .. "ないです"
end

function AdjectiveInflector:presentNegativePoliteForm()
    return self.bareStem .. "く" .. "ありません"
end

function AdjectiveInflector:pastSimpleNegativeForm()
    return self.bareStem .. "く" .. "なかった"
end

function AdjectiveInflector:pastNegativePoliteForm()
    return self.bareStem .. "く" .. "なかったです"
end

function AdjectiveInflector:pastNegativePoliteForm2()
    return self.bareStem .. "く" .. "ありませんでした"
end

function AdjectiveInflector:gerundForm()
    return self.bareStem .. "く" .. "て"
end

-- Alias: the C++ BaseInflector fluent API calls conjunctiveForm for te-forms.
function AdjectiveInflector:conjunctiveForm()
    return self:gerundForm()
end

function AdjectiveInflector:adverbialForm()
    return self.bareStem .. "く"
end

return AdjectiveInflector
