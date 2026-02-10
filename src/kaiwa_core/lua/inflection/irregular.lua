local utf = require("UtfChars")
local vowels = require("Vowels")

IrregularInflector = {}
IrregularInflector.__index = IrregularInflector

local irregularVerbs = {
    ["くる"] = {
        presentSimpleForm = "する",
        presentSimpleNegativeForm = "こない",
        presentPoliteForm = "きます",
        presentPoliteNegative = "きません",
        pastSimpleForm = "きた",
        pastSimpleNegativeForm = "きませんでした",
        pastPoliteForm = "きました",
        pastNegativePoliteForm = "きませんでした",
        gerundForm = "きて",
        gerundNegativeForm = "こなくて",
        imperativeForm = "こい",
        imperativeNegativeForm = "くるな",
        volitionalSuggestiveForm = "こよう",
        causativeForm = "こさせる",
        formalConjunctiveForm = "き",
        imperativePoliteForm = "こい",
        passiveForm = "こられる"
    },

    ["する"] = {
        presentSimpleForm = "する",
        presentSimpleNegativeForm = "しない",
        presentPoliteForm = "します",
        presentPoliteNegative = "しません",
        pastSimpleForm = "した",
        pastSimpleNegativeForm = "しませんでした",
        pastPoliteForm = "しました",
        pastNegativePoliteForm = "しませんでした",
        gerundForm = "して",
        gerundNegativeForm = "しなくて",
        imperativeForm = "しろ",
        imperativeNegativeForm = "するな",
        volitionalSuggestiveForm = "しよう",
        causativeForm = "させる",
        formalConjunctiveForm = "し",
        imperativePoliteForm = "しなさい",
        passiveForm = "される"
    },

    ["ある"] = {
        presentSimpleForm = "ある",
        presentSimpleNegativeForm = "ない",
        presentPoliteForm = "あります",
        presentPoliteNegative = "ありません",
        pastSimpleForm = "あった",
        pastSimpleNegativeForm = "ありませんでした",
        pastPoliteForm = "ありました",
        pastNegativePoliteForm = "ありませんでした",
        gerundForm = "あって",
        gerundNegativeForm = "なくて",
        imperativeForm = "あれ",
        imperativeNegativeForm = "あるな",
        volitionalSuggestiveForm = "あろう",
        causativeForm = "あらせる",
        formalConjunctiveForm = "ある",
        imperativePoliteForm = "ありなさい",
        passiveForm = "あられる"

    }

}

function IrregularInflector:new(inputWord)
    if not inputWord then
        return nil, "No input word provided."
    end
    local self = setmetatable({}, IrregularInflector)
    self.verb = inputWord
    self.conjugations = irregularVerbs[inputWord]

    if not self.conjugations then
        return nil, "The provided verb is not an irregular verb."
    end

    return self
end

function IrregularInflector:presentSimpleForm()
    return self.conjugations.presentSimpleForm
end

function IrregularInflector:presentSimpleNegativeForm()
    return self.conjugations.presentSimpleNegativeForm
end

function IrregularInflector:presentPoliteForm()
    return self.conjugations.presentPoliteForm
end

function IrregularInflector:presentNegativePoliteForm()
    return self.conjugations.presentPoliteNegative
end

-- Legacy aliases kept for backward compatibility with older Lua scripts.
function IrregularInflector:presentPolite()
    return self:presentPoliteForm()
end

function IrregularInflector:presentPoliteNegative()
    return self:presentNegativePoliteForm()
end

function IrregularInflector:pastSimpleForm()
    return self.conjugations.pastSimpleForm
end

function IrregularInflector:pastSimpleNegativeForm()
    return self.conjugations.pastSimpleNegativeForm
end

function IrregularInflector:pastPoliteForm()
    return self.conjugations.pastPoliteForm
end

function IrregularInflector:pastNegativePoliteForm()
    return self.conjugations.pastNegativePoliteForm
end

function IrregularInflector:gerundForm()
    return self.conjugations.gerundForm
end

function IrregularInflector:gerundNegativeForm()
    return self.conjugations.gerundNegativeForm
end

function IrregularInflector:imperativeForm()
    return self.conjugations.imperativeForm
end

function IrregularInflector:imperativeNegativeForm()
    return self.conjugations.imperativeNegativeForm
end

function IrregularInflector:volitionalSuggestiveForm()
    return self.conjugations.volitionalSuggestiveForm
end

function IrregularInflector:causativeForm()
    return self.conjugations.causativeForm
end

function IrregularInflector:formalConjunctiveForm()
    return self.conjugations.formalConjunctiveForm
end

function IrregularInflector:imperativePoliteForm()
    return self.conjugations.imperativePoliteForm
end

function IrregularInflector:passiveForm()
    return self.conjugations.passiveForm
end

return IrregularInflector
