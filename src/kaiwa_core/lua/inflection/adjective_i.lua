--[[
keiyoushi (adjective) inflection
]] local utf = require("UtfChars")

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
    if utf.getPostfix(inputWord) ~= "い" or utf.getPostfix(inputWord, 2) == "えい" then
        return nil, "The provided word is not a keiyoushi adjective."
    end

    -- The dictionary's entries for the word: spelled so, else read so (a
    -- kana adjective such as かっこいい is only a reading; it was asked
    -- by headword alone and refused).
    local pos, found = self:dictionaryPos(inputWord)

    -- The yoi/ii class conjugates on よ: いい, and every adjective ending in
    -- it (格好いい -> 格好よかった, 頭がいい -> 頭がよくない). Asked of the
    -- dictionary: かわいい ends in いい too and is regular. Without a
    -- dictionary only いい itself is known.
    local yoiIi = inputWord == "いい"
    for _, entry in ipairs(pos) do
        yoiIi = yoiIi or entry:find("yoi/ii class", 1, true) ~= nil
    end
    if yoiIi and #inputWord >= #"いい" and inputWord:sub(-#"いい") == "いい" then
        self.terminalForm = inputWord
        self.bareStem = inputWord:sub(1, #inputWord - #"いい") .. "よ"
        return self
    end

    local prefix = "adjective (keiyoushi)"
    local adjective = found and #pos == 0 -- an entry without its parts of speech: as before, taken
    for _, entry in ipairs(pos) do
        adjective = adjective or entry:sub(1, #prefix) == prefix
    end
    if adjective then
        self.terminalForm = inputWord
        self.bareStem = inputWord:sub(1, utf8.offset(inputWord, -1) - 1)
        return self
    end
    return nil, "The provided word is not a keiyoushi adjective."
end

--- JMdict's parts of speech for @p word, by headword then by reading, and
--- whether any entry was found at all.
function AdjectiveInflector:dictionaryPos(word)
    local list = {}
    if type(JmdictSearch) ~= "table" then
        return list, false
    end
    for _, lookup in ipairs({"IDbyKanji", "IDbyReading"}) do
        local ok, ids = pcall(JmdictSearch[lookup], word)
        if ok and type(ids) == "table" and #ids > 0 then
            for _, id in ipairs(ids) do
                local okPos, posList = pcall(JmdictSearch.posByID, id)
                if okPos and type(posList) == "table" then
                    for _, entry in ipairs(posList) do
                        if type(entry) == "string" then
                            table.insert(list, entry)
                        end
                    end
                elseif okPos and type(posList) == "string" then
                    table.insert(list, posList)
                end
            end
            return list, true
        end
    end
    return list, false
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
