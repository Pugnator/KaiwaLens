local utf = require("UtfChars")
local vowels = require("Vowels")

GodanInflector = {}
GodanInflector.__index = GodanInflector

local irregularGodanVerbs = {"事がある", "恩がある", "恩が有る", "気がある", "有る", "在る",
                             "遜色がある", "学がある", "学が有る", "一読の価値がある",
                             "一読の価値が有る", "得るところがある", "得る所が有る",
                             "甲斐がある", "甲斐が有る", "効がある", "効が有る",
                             "心当たりがある", "心当たりが有る", "序でがある", "序でが有る",
                             "野にある", "野に在る", "良い引きがある", "良い引きが有る",
                             "用がある", "用が有る", "花も実も有る", "花も実もある",
                             "恐れがある", "酷がある", "濃がある", "身に覚えがある",
                             "身に覚えが有る", "脚がある", "足がある", "思い当たるふしがある",
                             "思い当たる節がある", "脈がある", "脈が有る", "裏には裏がある",
                             "裏には裏が有る", "含むところがある", "含む所がある", "物がある",
                             "嫌いがある", "腕に覚えがある", "良くある", "気品がある",
                             "為れつつある", "上には上がある", "上には上が有る",
                             "二度あることは三度ある", "二度ある事は三度ある",
                             "余り物に福がある", "余り物に福が有る", "裏がある",
                             "綺麗な薔薇には棘がある", "綺麗な薔薇には刺がある",
                             "聞き覚えがある", "聞きおぼえがある", "残り物には福がある",
                             "品がある", "意味がある", "訳がある", "程がある", "程が有る",
                             "一癖も二癖もある", "一癖も二癖も有る", "言葉に鞘がある",
                             "骨折り甲斐がある", "骨折りがいがある", "語弊がある",
                             "人間は万物の尺度である", "残り物に福がある",
                             "明日という日もある", "人気がある", "思うところがある",
                             "思う所がある", "うまい話には裏がある", "甘い話には裏がある",
                             "旨い話には裏がある", "上手い話には裏がある",
                             "察するに余りある", "察するにあまりある", "背景にある",
                             "一理ある"}

local inflectionSuffixes = {
    presentSimpleForm = "", -- Basic form, no suffix.
    presentSimpleNegativeForm = "ない", -- Negative form.
    pastSimpleForm = "た", -- Past tense.
    pastSimpleNegativeForm = "なかった", -- Past negative.
    presentPoliteForm = "ます", -- Polite present.
    presentNegativePoliteForm = "ません", -- Polite present negative.
    pastPoliteForm = "ました", -- Polite past.
    pastNegativePoliteForm = "ませんでした", -- Polite past negative.
    potentialForm = "える", -- Potential.
    passiveForm = "れる", -- Passive.
    causativeForm = "せる", -- Causative.
    causativePassiveForm = "せられる", -- Causative passive.
    formalConjunctiveForm = "", -- Formal conjunctive, use stem form.
    gerundForm = "", -- Gerund form, depends on the last character.
    imperativeForm = "", -- Imperative form, depends on the last character.
    imperativePoliteForm = "なさい", -- Polite imperative.
    volitionalSuggestiveForm = "う", -- Volitional.
    tara = "たら", -- Conditional 'tara' form.
    ba = "ば", -- Conditional 'ba' form.
    eba = "" -- 'eba' form, not implemented.
}

function GodanInflector:new(inputWord)
    if not inputWord then
        return nil, "No input word provided."
    end
    local self = setmetatable({}, GodanInflector)
    self.stemForm = nil
    self.baseForm = nil

    -- Step 1. Try to find the word in the dictionary.
    -- I assume the verb is given in a plain form.
    if self:isGodanInDictionary(inputWord) then
        self.baseForm = inputWord
        self.stemForm = inputWord:sub(1, utf8.offset(inputWord, -1) - 1)
        return self
    end

    -- Step 2. Dictionary is not available, try to guess the type of the verb by ending.
    local godanEndings = {"う", "く", "ぐ", "す", "つ", "ぬ", "ぶ", "む", "る"}
    local lastChar = utf.getPostfix(inputWord)

    for _, v in pairs(godanEndings) do
        if lastChar and v == lastChar then
            self.baseForm = inputWord
            self.stemForm = inputWord:sub(1, utf8.offset(inputWord, -1) - 1)
            return self
        end
    end

    return nil, "The provided verb is not a godan verb."
end

function GodanInflector:isGodanInDictionary(inputWord)
    local ids = JmdictSearch:IDbyKanji(inputWord)

    if ids == nil then
        return false
    end

    for _, id in ipairs(ids) do
        local posList = JmdictSearch:posByID(id)
        local prefix = "Godan"
        for __, pos in ipairs(posList) do
            if pos:sub(1, #prefix) == prefix then
                return true
            end
        end
    end
    return false
end

function GodanInflector:presentSimpleForm() -- "I write."
    return self.baseForm -- same as dictionary form
end

function GodanInflector:presentSimpleNegativeForm() -- "I don't write."
    return vowels.replaceLastVowel(self.baseForm, "a") .. "ない"
end

function GodanInflector:pastSimpleForm() -- "I wrote."
    return self.stemForm .. "いた"
end

function GodanInflector:pastSimpleNegativeForm() -- "I didn't write."
    return vowels.replaceLastVowel(self.baseForm, "a") .. "なかった"
end

function GodanInflector:presentPoliteForm() -- "I write."
    return self:i() .. "ます"
end

function GodanInflector:presentNegativePoliteForm() -- "I don't write."
    return vowels.i() .. "ません"
end

function GodanInflector:pastPoliteForm() -- "I wrote."
    return self:i() .. "ました"
end

function GodanInflector:pastNegativePoliteForm() -- "I didn't write."
    return self.i() .. "ませんでした"
end

function GodanInflector:potentialForm() -- "I can write."
    return vowels.replaceLastVowel(self.baseForm, "e") .. "える"
end

function GodanInflector:passiveForm() -- "I am written."
    return vowels.replaceLastVowel(self.baseForm, "a") .. "れる" -- TODO: (or -rareru for some verbs).
end

function GodanInflector:causativeForm() -- "make to write."
    return vowels.replaceLastVowel(self.baseForm, "a") .. "せる" -- TODO: (or -saseru for some verbs).
end

function GodanInflector:causativePassiveForm() -- "is made to write."
    return vowels.replaceLastVowel(self.baseForm, "a") .. "せられる" -- TODO: (or -saserareru for some verbs).
end

function GodanInflector:formalConjunctiveForm() -- "write (and)."
    return vowels.replaceLastVowel(self.baseForm, "i")
end

function GodanInflector:gerundForm()
    local lastChar = utf.getPostfix(self.baseForm)
    -- 書く
    if lastChar == "く" then
        return self:i() .. "いて"
    end
    -- 泳ぐ
    if lastChar == "く" then
        return self.stemForm .. "いで"
    end
    -- 話す
    if lastChar == "す" then
        return self.stemForm .. "して"
    end
    -- 考える
    for _, v in pairs({"う", "つ", "る"}) do
        if v == lastChar then
            return self.stemForm .. "って"
        end
    end
    -- 飲む
    for _, v in pairs({"ぬ", "ぶ", "む"}) do
        if v == lastChar then
            return self.stemForm .. "んで"
        end
    end
    return nil
end

function GodanInflector:imperativeForm() -- "write!"
    return vowels.replaceLastVowel(self.baseForm, "e")
end

function GodanInflector:imperativePoliteForm() -- "write!"
    return vowels.replaceLastVowel(self.baseForm, "i") .. "なさい"
end

function GodanInflector:volitionalSuggestiveForm() -- "let's write."
    return vowels.replaceLastVowel(self.baseForm, "o") .. "う"
end

function GodanInflector:tara() -- "if I write."
    return self.stemForm .. "いたら"
end

function GodanInflector:ba()
    return vowels.replaceLastVowel(self.baseForm, "e") .. "ば"
end

function GodanInflector:eba()
    return nil
end

function GodanInflector:getSuffixes()
    return inflectionSuffixes
end

-- TODO: Honorific and Humble Forms
-- TODO: Provisional Negative (zu ni) Form

return GodanInflector
