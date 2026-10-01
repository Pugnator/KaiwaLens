local utf = require("UtfChars")

GodanInflector = {}
GodanInflector.__index = GodanInflector

local irregularGodanList = {"事がある", "恩がある", "恩が有る", "気がある", "有る", "在る",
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
                            "旨い話には裏がある", "上手い話には裏がある", "察するに余りある",
                            "察するにあまりある", "背景にある", "一理ある"}

local irregularGodanMap = {}
for _, verb in ipairs(irregularGodanList) do
    irregularGodanMap[verb] = true
end

local godanEndings = {
    ["う"] = {
        a = "わ",
        i = "い",
        u = "う",
        e = "え",
        o = "お",
        te = "って",
        ta = "った"
    },
    ["く"] = {
        a = "か",
        i = "き",
        u = "く",
        e = "け",
        o = "こ",
        te = "いて",
        ta = "いた"
    },
    ["ぐ"] = {
        a = "が",
        i = "ぎ",
        u = "ぐ",
        e = "げ",
        o = "ご",
        te = "いで",
        ta = "いだ"
    },
    ["す"] = {
        a = "さ",
        i = "し",
        u = "す",
        e = "せ",
        o = "そ",
        te = "して",
        ta = "した"
    },
    ["つ"] = {
        a = "た",
        i = "ち",
        u = "つ",
        e = "て",
        o = "と",
        te = "って",
        ta = "った"
    },
    ["ぬ"] = {
        a = "な",
        i = "に",
        u = "ぬ",
        e = "ね",
        o = "の",
        te = "んで",
        ta = "んだ"
    },
    ["ぶ"] = {
        a = "ば",
        i = "び",
        u = "ぶ",
        e = "べ",
        o = "ぼ",
        te = "んで",
        ta = "んだ"
    },
    ["む"] = {
        a = "ま",
        i = "み",
        u = "む",
        e = "め",
        o = "も",
        te = "んで",
        ta = "んだ"
    },
    ["る"] = {
        a = "ら",
        i = "り",
        u = "る",
        e = "れ",
        o = "ろ",
        te = "って",
        ta = "った"
    }
}

-- The Iku/Yuku class takes って/った where く verbs take いて/いた: 行く and
-- every compound ending in it (出て行く, 持っていく). It was an exact match on
-- four spellings, so 出て行く conjugated as 出て行いて (review, 2026-10-01).
local IKU_TE_TA = {
    te = "って",
    ta = "った"
}
local ikuEndings = {"行く", "逝く", "往く", "ていく", "でいく"}

-- The -aru class (くださる, いらっしゃる, なさる, おっしゃる, ござる) takes い
-- where other る verbs take り: before ます, and as the imperative
-- (くださいます, ください). Its other forms are regular (なさりたい, くだされば).
local aruEndings = {"くださる", "下さる", "いらっしゃる", "なさる", "為さる", "おっしゃる", "仰る", "仰有る",
                    "ござる", "御座る"}

-- ある's plain negative is ない, not あらない: ある, 有る, 在る, and the
-- expressions ending in them (事がある -> 事がない).
local negativeAruEndings = {"ある", "有る", "在る"}

local function endsWithAny(word, endings)
    for _, ending in ipairs(endings) do
        if #word >= #ending and word:sub(-#ending) == ending then
            return ending
        end
    end
    return nil
end

--- JMdict's parts of speech for @p word: the entries spelled so, else the
--- entries read so. Empty without a dictionary.
local function dictionaryPos(word)
    local list = {}
    if type(JmdictSearch) ~= "table" then
        return list
    end
    for _, lookup in ipairs({"IDbyKanji", "IDbyReading"}) do
        local ok, ids = pcall(JmdictSearch[lookup], word)
        if ok and type(ids) == "table" and #ids > 0 then
            for _, id in ipairs(ids) do
                local okPos, posList = pcall(JmdictSearch.posByID, id)
                if okPos and type(posList) == "table" then
                    for _, pos in ipairs(posList) do
                        if type(pos) == "string" then
                            table.insert(list, pos)
                        end
                    end
                end
            end
            return list
        end
    end
    return list
end

local function hasPos(posList, marker)
    for _, pos in ipairs(posList) do
        if pos:find(marker, 1, true) then
            return true
        end
    end
    return false
end

local function splitLastCharacter(str)
    local lastOffset = utf8.offset(str, -1)
    if not lastOffset then
        return "", str
    end
    return str:sub(1, lastOffset - 1), str:sub(lastOffset)
end

local function buildAccidentalSuffix(teSuffix)
    local body, lastChar = splitLastCharacter(teSuffix)
    if lastChar == "て" then
        return body .. "ちゃう"
    elseif lastChar == "で" then
        return body .. "じゃう"
    end
    return teSuffix .. "ちゃう"
end

local function buildSuffixes(rules, class)
    local overrides = class.iku and IKU_TE_TA
    local teSuffix = overrides and overrides.te or rules.te
    local taSuffix = overrides and overrides.ta or rules.ta
    -- The -aru class: い before ます and as the imperative.
    local masuStem = class.aru and "い" or rules.i

    return {
        presentSimpleForm = rules.u,
        presentSimpleNegativeForm = rules.a .. "ない",
        pastSimpleForm = taSuffix,
        pastSimpleNegativeForm = rules.a .. "なかった",
        presentPoliteForm = masuStem .. "ます",
        presentNegativePoliteForm = masuStem .. "ません",
        pastPoliteForm = masuStem .. "ました",
        pastNegativePoliteForm = masuStem .. "ませんでした",
        potentialForm = rules.e .. "る",
        passiveForm = rules.a .. "れる",
        causativeForm = rules.a .. "せる",
        causativePassiveForm = rules.a .. "せられる",
        formalConjunctiveForm = rules.i,
        conjunctiveForm = teSuffix,
        conditionalForm = rules.e .. "ば",
        desireForm = rules.i .. "たい",
        easeOfActionForm = rules.i .. "易い",
        difficultyOfActionForm = rules.i .. "難い",
        excessiveActionForm = rules.i .. "過ぎる",
        simultaneousActionForm = rules.i .. "ながら",
        imperativeForm = class.aru and "い" or rules.e,
        politeImperativeForm = rules.i .. "なさい",
        volitionalSuggestiveForm = rules.o .. "う",
        preparednessForm = teSuffix .. "おく",
        completedAndRemainsForm = teSuffix .. "ある",
        attemptForm = teSuffix .. "みる",
        emphatizedCompletedForm = teSuffix .. "しまう",
        presentContinuousForm = teSuffix .. "いる",
        presentContinuousNegativeForm = teSuffix .. "いない",
        presentContinuousPoliteForm = teSuffix .. "います",
        presentContinuousNegativePoliteForm = teSuffix .. "いません",
        pastContinuousForm = teSuffix .. "いた",
        pastContinuousPoliteForm = teSuffix .. "いました",
        -- Speech contractions: the い of ～ている is dropped (向いてる/向いてます).
        presentContinuousCasualForm = teSuffix .. "る",
        presentContinuousPoliteCasualForm = teSuffix .. "ます",
        pastContinuousCasualForm = teSuffix .. "た",
        accidentalForm = buildAccidentalSuffix(teSuffix),
        pastPresumptiveForm = taSuffix .. "らしい"
    }
end

function GodanInflector:new(inputWord)
    if not inputWord then
        return nil, "No input word provided."
    end

    local lastChar = utf.getPostfix(inputWord)
    local rules = lastChar and godanEndings[lastChar]
    if not rules then
        return nil, "The provided verb is not a godan verb."
    end

    -- The special classes, by JMdict's name for each, or by the spellings
    -- above when there is no dictionary.
    local pos = dictionaryPos(inputWord)
    local class = {
        iku = lastChar == "く" and (hasPos(pos, "Iku/Yuku special class") or inputWord == "いく" or
                  endsWithAny(inputWord, ikuEndings) ~= nil),
        aru = lastChar == "る" and (hasPos(pos, "-aru special class") or endsWithAny(inputWord, aruEndings) ~= nil)
    }
    local isIrregular = irregularGodanMap[inputWord] or inputWord == "ある" or
                            (lastChar == "る" and hasPos(pos, "(irregular verb)")) or false
    local aruEnding = isIrregular and endsWithAny(inputWord, negativeAruEndings)

    local prefixEnd = utf8.offset(inputWord, -1)
    if not prefixEnd then
        return nil, "Unable to determine verb stem."
    end

    local stem = inputWord:sub(1, prefixEnd - 1)
    local self = setmetatable({}, GodanInflector)
    self.originalForm = inputWord
    self.baseForm = inputWord
    self.stem = stem
    self.lastKana = lastChar
    self.rules = rules
    self.inflectionSuffixes = buildSuffixes(rules, class)
    self.current = stem
    self.isIrregular = isIrregular
    -- What ない and なかった follow for ある: what comes before it.
    self.negativeStem = aruEnding and inputWord:sub(1, #inputWord - #aruEnding) or nil

    return self
end

function GodanInflector:isGodanInDictionary(inputWord)
    local ids = JmdictSearch:IDbyKanji(inputWord)
    if ids == nil then
        return false
    end

    if type(ids) ~= "table" then
        return false
    end

    local prefix = "Godan"
    for _, id in ipairs(ids) do
        local posList = JmdictSearch:posByID(id)
        if type(posList) == "table" then
            for __, pos in ipairs(posList) do
                if type(pos) == "string" and pos:sub(1, #prefix) == prefix then
                    return true
                end
            end
        elseif type(posList) == "string" and posList:sub(1, #prefix) == prefix then
            return true
        end
    end
    return false
end

function GodanInflector:isIrregularGodan(inputWord)
    return irregularGodanMap[inputWord] or false
end

function GodanInflector:getStem(vowel)
    local target = self.rules and self.rules[vowel]
    if not target then
        return self.baseForm
    end
    return self.stem .. target
end

function GodanInflector:getTeForm()
    local suffix = self.inflectionSuffixes.conjunctiveForm
    return self.current .. suffix
end

function GodanInflector:getTaForm()
    local suffix = self.inflectionSuffixes.pastSimpleForm
    return self.current .. suffix
end

function GodanInflector:negativeForm()
    if self.negativeStem then
        return self.negativeStem .. "ない"
    end
    return self.current .. self.inflectionSuffixes.presentSimpleNegativeForm
end

function GodanInflector:pastForm()
    return self.current .. self.inflectionSuffixes.pastSimpleForm
end

function GodanInflector:presentSimpleForm()
    return self.current .. self.inflectionSuffixes.presentSimpleForm
end

function GodanInflector:presentSimpleNegativeForm()
    return self:negativeForm()
end

function GodanInflector:pastSimpleForm()
    return self:pastForm()
end

function GodanInflector:pastSimpleNegativeForm()
    if self.negativeStem then
        return self.negativeStem .. "なかった"
    end
    return self.current .. self.inflectionSuffixes.pastSimpleNegativeForm
end

function GodanInflector:presentPoliteForm()
    return self.current .. self.inflectionSuffixes.presentPoliteForm
end

function GodanInflector:presentNegativePoliteForm()
    return self.current .. self.inflectionSuffixes.presentNegativePoliteForm
end

function GodanInflector:pastPoliteForm()
    return self.current .. self.inflectionSuffixes.pastPoliteForm
end

function GodanInflector:pastNegativePoliteForm()
    return self.current .. self.inflectionSuffixes.pastNegativePoliteForm
end

function GodanInflector:potentialForm()
    return self.current .. self.inflectionSuffixes.potentialForm
end

function GodanInflector:passiveForm()
    return self.current .. self.inflectionSuffixes.passiveForm
end

function GodanInflector:causativeForm()
    return self.current .. self.inflectionSuffixes.causativeForm
end

function GodanInflector:causativePassiveForm()
    return self.current .. self.inflectionSuffixes.causativePassiveForm
end

function GodanInflector:formalConjunctiveForm()
    return self.current .. self.inflectionSuffixes.formalConjunctiveForm
end

function GodanInflector:conjunctiveForm()
    return self:getTeForm()
end

function GodanInflector:gerundForm()
    return self:conjunctiveForm()
end

function GodanInflector:conditionalForm()
    return self.current .. self.inflectionSuffixes.conditionalForm
end

function GodanInflector:desireForm()
    return self.current .. self.inflectionSuffixes.desireForm
end

function GodanInflector:easeOfActionForm()
    return self.current .. self.inflectionSuffixes.easeOfActionForm
end

function GodanInflector:difficultyOfActionForm()
    return self.current .. self.inflectionSuffixes.difficultyOfActionForm
end

function GodanInflector:excessiveActionForm()
    return self.current .. self.inflectionSuffixes.excessiveActionForm
end

function GodanInflector:simultaneousActionForm()
    return self.current .. self.inflectionSuffixes.simultaneousActionForm
end

function GodanInflector:preparednessForm()
    return self.current .. self.inflectionSuffixes.preparednessForm
end

function GodanInflector:completedAndRemainsForm()
    return self.current .. self.inflectionSuffixes.completedAndRemainsForm
end

function GodanInflector:attemptForm()
    return self.current .. self.inflectionSuffixes.attemptForm
end

function GodanInflector:emphatizedCompletedForm()
    return self.current .. self.inflectionSuffixes.emphatizedCompletedForm
end

function GodanInflector:accidentalForm()
    return self.current .. self.inflectionSuffixes.accidentalForm
end

function GodanInflector:presentContinuousForm()
    return self.current .. self.inflectionSuffixes.presentContinuousForm
end

function GodanInflector:presentContinuousNegativeForm()
    return self.current .. self.inflectionSuffixes.presentContinuousNegativeForm
end

function GodanInflector:presentContinuousPoliteForm()
    return self.current .. self.inflectionSuffixes.presentContinuousPoliteForm
end

function GodanInflector:presentContinuousNegativePoliteForm()
    return self.current .. self.inflectionSuffixes.presentContinuousNegativePoliteForm
end

function GodanInflector:pastContinuousForm()
    return self.current .. self.inflectionSuffixes.pastContinuousForm
end

function GodanInflector:pastContinuousPoliteForm()
    return self.current .. self.inflectionSuffixes.pastContinuousPoliteForm
end

function GodanInflector:presentContinuousCasualForm()
    return self.current .. self.inflectionSuffixes.presentContinuousCasualForm
end

function GodanInflector:presentContinuousPoliteCasualForm()
    return self.current .. self.inflectionSuffixes.presentContinuousPoliteCasualForm
end

function GodanInflector:pastContinuousCasualForm()
    return self.current .. self.inflectionSuffixes.pastContinuousCasualForm
end

function GodanInflector:imperativeForm()
    return self.current .. self.inflectionSuffixes.imperativeForm
end

function GodanInflector:politeImperativeForm()
    return self.current .. self.inflectionSuffixes.politeImperativeForm
end

function GodanInflector:volitionalSuggestiveForm()
    return self.current .. self.inflectionSuffixes.volitionalSuggestiveForm
end

function GodanInflector:pastPresumptiveForm()
    return self.current .. self.inflectionSuffixes.pastPresumptiveForm
end

function GodanInflector:getSuffixes()
    return self.inflectionSuffixes
end

return GodanInflector
