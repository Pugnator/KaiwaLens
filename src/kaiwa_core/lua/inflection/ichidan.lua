local utf = require("UtfChars")
local vowels = require("Vowels")

IchidanInflector = {}
IchidanInflector.__index = IchidanInflector
local irregularIchidanRi = {"也", "然り", "爾り", "在り", "有り", "侍り", "在すがり", "坐すがり",
                            "在すかり", "坐すかり", "在そがり", "坐そがり", "在そかり",
                            "坐そかり"}

-- shimo-nidan
local irregularIchidanNu = {"死ぬ", "往ぬ", "去ぬ", "干死ぬ", "乾死ぬ"}

local inflectionSuffixes = {
    accidentalForm = "ちゃう", -- Accidental.
    attemptForm = "みる", -- Attempt.
    causativeForm = "させる", -- Causative.
    causativePassiveForm = "させられる", -- Causative passive.
    completedAndRemainsForm = "ある", -- Completed and remains.
    conditionalForm = "れば", -- Conditional.
    desireForm = "たい", -- Desire.
    difficultyOfActionForm = "難い", -- Difficulty of action.
    easeOfActionForm = "易い", -- Ease of action.
    emphatizedCompletedForm = "しまう", -- Emphatized completed.
    excessiveActionForm = "過ぎる", -- Excessive action.
    formalConjunctiveForm = "", -- Formal conjunctive, uses bare stem.
    conjunctiveForm = "て", -- Gerund/Te form.
    imperativeForm = "ろ", -- Imperative.
    passiveForm = "られる", -- Passive.
    pastNegativePoliteForm = "ませんでした", -- Polite past negative.
    pastPoliteForm = "ました", -- Polite past.
    pastSimpleForm = "た", -- Past tense.
    pastPresumptiveForm = "らしい", -- Past presumptive.
    pastSimpleNegativeForm = "なかった", -- Past negative.
    politeImperativeForm = "なさい", -- Polite imperative.
    potentialForm = "られる", -- Potential.
    preparednessForm = "おく", -- Preparedness.
    presentContinuousForm = "いる", -- Present continuous.
    presentContinuousNegativeForm = "いない", -- Present continuous negative.
    presentContinuousPoliteForm = "います", -- Polite present continuous (～ています).
    presentContinuousNegativePoliteForm = "いません", -- Polite negative continuous.
    pastContinuousForm = "いた", -- Past continuous (～ていた).
    pastContinuousPoliteForm = "いました", -- Polite past continuous (～ていました).
    presentContinuousCasualForm = "てる", -- Contracted continuous (い dropped).
    presentContinuousPoliteCasualForm = "てます", -- Contracted polite continuous.
    pastContinuousCasualForm = "てた", -- Contracted past continuous.
    presentNegativePoliteForm = "ません", -- Polite present negative.
    presentPoliteForm = "ます", -- Polite present.
    presentSimpleNegativeForm = "ない", -- Negative form.
    simultaneousActionForm = "ながら", -- Simultaneous action.
    volitionalSuggestiveForm = "よう", -- Volitional.
    presentSimpleForm = "る" -- Basic form.
}

function IchidanInflector:new(inputWord)
    if not inputWord then
        return nil, "No input word provided."
    end
    local self = setmetatable({}, IchidanInflector)
    self.bareStem = nil
    self.conjugatedForm = nil
    self.current = nil

    print("IchidanInflector:new() called with inputWord: " .. inputWord)

    -- Step 0. Check if the verb is irregular.
    if self:isIrregularIchidan(inputWord) then
        self.originalForm = inputWord
        self.bareStem = inputWord:sub(1, utf8.offset(inputWord, -1) - 1)
        self.current = self.bareStem
        return self
    end

    -- Step 1. Try to find the word in the dictionary.
    -- I assume the verb is given in a plain form.
    if self:isIchidanInDictionary(inputWord) then
        self.originalForm = inputWord
        self.bareStem = inputWord:sub(1, utf8.offset(inputWord, -1) - 1)
        self.current = self.bareStem
        return self
    end

    -- Step 2. Dictionary is not available, try to guess the type of the verb by ending.

    local lastChar = utf.getPostfix(inputWord)
    if lastChar and lastChar == "る" then
        self.originalForm = inputWord
        self.bareStem = inputWord:sub(1, utf8.offset(inputWord, -1) - 1)
        self.current = self.bareStem
        -- at least it looks like an ichidan verb
        return self
    end

    print("IchidanInflector:new() failed to find the verb in the dictionary.")
    -- it's definitely not an ichidan verb
    return nil, "The provided verb is not an ichidan verb."
end

function IchidanInflector:isIrregularIchidan(inputWord)
    return self:isIrregularRi(inputWord) or self:isIrregularNu(inputWord)
end

function IchidanInflector:isIrregularRi(inputWord)
    for _, v in ipairs(irregularIchidanRi) do
        if inputWord == v then
            return true
        end
    end
    return false
end

function IchidanInflector:isIrregularNu(inputWord)
    for _, v in ipairs(irregularIchidanNu) do
        if inputWord == v then
            return true
        end
    end
    return false
end

function IchidanInflector:isIchidanInDictionary(inputWord)
    local ids = JmdictSearch:IDbyKanji(inputWord)

    if type(ids) ~= "table" then
        return false
    end

    local prefix = "Ichidan"
    for _, id in ipairs(ids) do
        local posList = JmdictSearch:posByID(id)
        if type(posList) == "table" then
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
    return false
end

-- NOMINALIZATION FORM

function nominalizationForm(self)
    return self.current .. "の"
end

function nominalizationForm2(self)
    return self.current .. "こと"
end

-- CONJUGATION FORMS

function IchidanInflector:reset()

end

function IchidanInflector:negativeForm()
    return self.current .. "ない"
end

function IchidanInflector:pastForm()
    local lastChar = utf.getPostfix(self.current)
    if lastChar == "い" then
        local verb = self.current:sub(1, utf8.offset(self.current, -1) - 1)
        return verb .. "かった"
    end
    return self.current .. "た"
end

function IchidanInflector:imperativeForm() -- "Eat!"
    return self.current .. inflectionSuffixes.imperativeForm
end

-- Imperfective (未然形) - incomplete form
function IchidanInflector:presentSimpleForm() -- "I eat."
    return self.current .. inflectionSuffixes.presentSimpleForm
end

function IchidanInflector:presentSimpleNegativeForm() -- "I don't eat."
    return self.current .. inflectionSuffixes.presentSimpleNegativeForm
end

function IchidanInflector:pastSimpleForm() -- "I ate."
    return self.current .. inflectionSuffixes.pastSimpleForm
end

function IchidanInflector:pastSimpleNegativeForm() -- "I didn't eat."
    return self.current .. inflectionSuffixes.pastSimpleNegativeForm
end

-- Gerund (連用形) - connective form

function IchidanInflector:presentContinuousForm() -- "I'm eating."
    return self.current .. inflectionSuffixes.conjunctiveForm .. inflectionSuffixes.presentContinuousForm
end

function IchidanInflector:presentContinuousNegativeForm() -- "I'm not eating eat."
    return self.current .. inflectionSuffixes.conjunctiveForm .. inflectionSuffixes.presentContinuousNegativeForm
end

function IchidanInflector:presentContinuousPoliteForm() -- "I am eating." (polite)
    return self.current .. inflectionSuffixes.conjunctiveForm .. inflectionSuffixes.presentContinuousPoliteForm
end

function IchidanInflector:presentContinuousNegativePoliteForm() -- "I am not eating." (polite)
    return self.current .. inflectionSuffixes.conjunctiveForm .. inflectionSuffixes.presentContinuousNegativePoliteForm
end

function IchidanInflector:pastContinuousForm() -- "I was eating."
    return self.current .. inflectionSuffixes.conjunctiveForm .. inflectionSuffixes.pastContinuousForm
end

function IchidanInflector:pastContinuousPoliteForm() -- "I was eating." (polite)
    return self.current .. inflectionSuffixes.conjunctiveForm .. inflectionSuffixes.pastContinuousPoliteForm
end

-- Speech contractions: the い of ～ている is dropped (食べてる/食べてます/食べてた).
function IchidanInflector:presentContinuousCasualForm()
    return self.current .. inflectionSuffixes.presentContinuousCasualForm
end

function IchidanInflector:presentContinuousPoliteCasualForm()
    return self.current .. inflectionSuffixes.presentContinuousPoliteCasualForm
end

function IchidanInflector:pastContinuousCasualForm()
    return self.current .. inflectionSuffixes.pastContinuousCasualForm
end

function IchidanInflector:preparednessForm()
    return self.current .. inflectionSuffixes.conjunctiveForm .. inflectionSuffixes.preparednessForm
end

function IchidanInflector:completedAndRemainsForm()
    return self.current .. inflectionSuffixes.conjunctiveForm .. inflectionSuffixes.completedAndRemainsForm
end

function IchidanInflector:attemptForm()
    return self.current .. inflectionSuffixes.conjunctiveForm .. inflectionSuffixes.attemptForm
end

function IchidanInflector:emphatizedCompletedForm()
    return self.current .. inflectionSuffixes.conjunctiveForm .. inflectionSuffixes.emphatizedCompletedForm
end

function IchidanInflector:accidentalForm()
    return self.current .. inflectionSuffixes.accidentalForm
end

function IchidanInflector:volitionalSuggestiveForm() -- "I think I'll eat." or "Let's eat."
    return self.current .. inflectionSuffixes.volitionalSuggestiveForm
end

function IchidanInflector:conjunctiveForm() -- Used in many contexts e.g., "while eating"
    return self.current .. inflectionSuffixes.conjunctiveForm
end

function IchidanInflector:conditionalForm() -- "If I eat."
    return self.current .. inflectionSuffixes.conditionalForm
end

function IchidanInflector:passiveForm() -- "I am/was eaten by someone."
    return self.current .. inflectionSuffixes.passiveForm
end

function IchidanInflector:potentialForm() -- "I can eat."
    return self.current .. inflectionSuffixes.potentialForm
end

function IchidanInflector:causativeForm() -- "I make/made someone eat."
    return self.current .. inflectionSuffixes.causativeForm
end

function IchidanInflector:causativePassiveForm() -- "I am/was made to eat by someone."
    return self.current .. inflectionSuffixes.causativePassiveForm
end

function IchidanInflector:formalConjunctiveForm() -- "Eat, and..."
    return self.bareStem
end

function IchidanInflector:presentPoliteForm()
    return self.current .. inflectionSuffixes.presentPoliteForm
end

function IchidanInflector:presentNegativePoliteForm()
    return self.current .. inflectionSuffixes.presentNegativePoliteForm
end

function IchidanInflector:pastPoliteForm() -- "I ate."
    return self.current .. inflectionSuffixes.pastPoliteForm
end

function IchidanInflector:pastPresumptiveForm() -- "I probably ate."
    return self.current .. inflectionSuffixes.pastPresumptiveForm
end

function IchidanInflector:pastNegativePoliteForm() -- "I didn't eat."
    return self.current .. inflectionSuffixes.pastNegativePoliteForm
end

function IchidanInflector:desireForm() -- "I want to eat."
    return self.current .. inflectionSuffixes.desireForm
end

function IchidanInflector:easeOfActionForm() -- "I can easily eat."
    return self.current .. inflectionSuffixes.easeOfActionForm
end

function IchidanInflector:difficultyOfActionForm() -- "I can't easily eat."
    return self.current .. inflectionSuffixes.difficultyOfActionForm
end

function IchidanInflector:excessiveActionForm() -- "I eat too much."
    return self.current .. inflectionSuffixes.excessiveActionForm
end

function IchidanInflector:simultaneousActionForm() -- "I eat and sleep."
    return self.current .. inflectionSuffixes.simultaneousActionForm
end

function IchidanInflector:politeImperativeForm() -- "Please eat."
    return self.current .. inflectionSuffixes.politeImperativeForm
end

function IchidanInflector:getSuffixes()
    return inflectionSuffixes
end

return IchidanInflector
