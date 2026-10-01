local utf = require("UtfChars")

IchidanInflector = {}
IchidanInflector.__index = IchidanInflector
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
    pastPresumptiveForm = "たらしい", -- Past presumptive (食べたらしい; it was "らしい", which gave 食べらしい - spec 030 cases).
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

function IchidanInflector:new(inputWord)
    if not inputWord then
        return nil, "No input word provided."
    end
    if utf.getPostfix(inputWord) ~= "る" then
        return nil, "The provided verb is not an ichidan verb."
    end

    -- The dictionary decides when every verb class it gives the word is
    -- godan: 分かる, which the ending alone took for ichidan (分かない;
    -- review, 2026-10-01). 来る is also きたる, a godan verb, and its くる
    -- (Kuru verb) is written like an ichidan verb, so it stays. A word the
    -- dictionary does not know is guessed from its る.
    local pos = dictionaryPos(inputWord)
    local godan, other = false, false
    for _, entry in ipairs(pos) do
        godan = godan or entry:sub(1, #"Godan") == "Godan"
        other = other or entry:sub(1, #"Ichidan") == "Ichidan" or entry:sub(1, #"Kuru verb") == "Kuru verb"
    end
    if godan and not other then
        return nil, "The dictionary lists the verb as godan."
    end

    local self = setmetatable({}, IchidanInflector)
    self.originalForm = inputWord
    self.bareStem = inputWord:sub(1, utf8.offset(inputWord, -1) - 1)
    self.current = self.bareStem
    self.conjugatedForm = nil
    return self
end

-- CONJUGATION FORMS

-- negativeForm and pastForm are the analyzer's other names for the plain
-- negative and past (inflection/forms.lua). pastForm applied the adjective
-- rule to a stem ending in い: 用いる gave 用かった (review, 2026-10-01).
function IchidanInflector:negativeForm()
    return self:presentSimpleNegativeForm()
end

function IchidanInflector:pastForm()
    return self:pastSimpleForm()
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
