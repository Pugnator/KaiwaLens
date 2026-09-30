local utf = require("UtfChars")
local vowels = require("Vowels")

IrregularInflector = {}
IrregularInflector.__index = IrregularInflector

local irregularVerbs = {
    ["くる"] = {
        presentSimpleForm = "くる",
        presentSimpleNegativeForm = "こない",
        presentPoliteForm = "きます",
        presentPoliteNegative = "きません",
        pastSimpleForm = "きた",
        pastSimpleNegativeForm = "こなかった",
        pastPoliteForm = "きました",
        pastNegativePoliteForm = "きませんでした",
        gerundForm = "きて",
        gerundNegativeForm = "こなくて",
        imperativeForm = "こい",
        imperativeNegativeForm = "くるな",
        volitionalSuggestiveForm = "こよう",
        causativeForm = "こさせる",
        formalConjunctiveForm = "き",
        imperativePoliteForm = "きなさい",
        passiveForm = "こられる"
    },

    ["する"] = {
        presentSimpleForm = "する",
        presentSimpleNegativeForm = "しない",
        presentPoliteForm = "します",
        presentPoliteNegative = "しません",
        pastSimpleForm = "した",
        pastSimpleNegativeForm = "しなかった",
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
        pastSimpleNegativeForm = "なかった",
        pastPoliteForm = "ありました",
        pastNegativePoliteForm = "ありませんでした",
        gerundForm = "あって",
        gerundNegativeForm = "なくて",
        imperativeForm = "あれ",
        imperativeNegativeForm = "あるな",
        volitionalSuggestiveForm = "あろう",
        causativeForm = "あらせる",
        formalConjunctiveForm = "あり",
        imperativePoliteForm = "ありなさい",
        passiveForm = "あられる"

    }

}

-- The irregular verbs a compound ends in: 勉強する conjugates as する with
-- 勉強 before every form, やってくる as くる. ある is left out: a word that
-- merely ends in ある is not a compound of it.
local compoundBases = {"する", "くる"}

-- The forms of @p base with @p prefix before each.
local function prefixed(prefix, base)
    local forms = {}
    for name, form in pairs(irregularVerbs[base]) do
        forms[name] = prefix .. form
    end
    return forms
end

function IrregularInflector:new(inputWord)
    if not inputWord then
        return nil, "No input word provided."
    end
    local self = setmetatable({}, IrregularInflector)
    self.verb = inputWord
    self.conjugations = irregularVerbs[inputWord]

    if not self.conjugations then
        for _, base in ipairs(compoundBases) do
            if #inputWord > #base and inputWord:sub(-#base) == base then
                self.conjugations = prefixed(inputWord:sub(1, #inputWord - #base), base)
                break
            end
        end
    end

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

-- The te-form under the name the ichidan and godan classes give it, which
-- the analyzer's conjugation rows use (inflection/conjugation_tables.lua).
function IrregularInflector:conjunctiveForm()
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
