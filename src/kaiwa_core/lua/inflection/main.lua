Inflector = {}
Inflector.__index = Inflector

Inflector.ichidan = require("IchidanInflector")
Inflector.godan = require("GodanInflector")
Inflector.irregular = require("IrregularInflector")
Inflector.adji = require("IAdjectiveInflector")
Inflector.adjna = require("NaAdjectiveInflector")

local japaneseInflections = {
    causativeForm = "I make/made someone {verb}.",
    causativePassiveForm = "I am/was made to {verb} by someone.",
    desireForm = "I want to {verb}.",
    difficultyOfActionForm = "I can't easily {verb}.",
    easeOfActionForm = "I can easily {verb}.",
    excessiveActionForm = "I {verb} too much.",
    formalConjunctiveForm = "{verb} (and).",
    gerundForm = "Used in many contexts, e.g., while {verb}ing",
    gerundFormNegative = "Used in many contexts, e.g., while not {verb}ing",
    imperativeForm = "{Verb}!",
    imperativeNegativeForm = "Don't {verb}!",
    imperativePoliteForm = "Please, {Verb}!",
    passiveForm = "I am/was {verb}en by someone.",
    pastNegativePoliteForm = "I didn't {verb}.",
    pastPoliteForm = "I {verb}ed.",
    pastPresumptiveForm = "I think I {verb}ed.",
    pastSimpleForm = "I {verb}ed.",
    pastSimpleNegativeForm = "I didn't {verb}.",
    potentialForm = "I can {verb}.",
    presentContinuousNegativeForm = "I'm not {verb}ing.",
    presentNegativePoliteForm = "I don't {verb}.",
    presentPoliteForm = "I {verb}./I don't {verb}.",
    presentSimpleForm = "I {verb}.",
    presentSimpleNegativeForm = "I don't {verb}.",
    simultaneousActionForm = "While {verb}ing.",
    volitionalSuggestiveForm = "Let's {verb}.",
    volitionalSuggestiveNegativeForm = "Let's not {verb}.",
    preparednessForm = "I'll {verb}.",
    completedAndRemainsForm = "I have {verb}ed.",
    attemptForm = "I'll try to {verb}.",
    emphatizedCompletedForm = "I have {verb}ed.",
    accidentalForm = "I accidentally {verb}ed."
}

function Inflector:getInflectionDescription(inflection, verb)
    local verbCapitalized = verb:sub(1, 1):upper() .. verb:sub(2)
    local description = japaneseInflections[inflection] or ""
    description = description:gsub("{verb}", verb):gsub("{Verb}", verbCapitalized)
    return description
end

return Inflector
