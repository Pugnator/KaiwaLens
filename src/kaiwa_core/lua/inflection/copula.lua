--[[
    CopulaInflector — conjugation of the copula だ/です (issue #262:
    referenced by the C++ Copula facade but never registered).

    The same paradigm attaches to na-adjectives and nouns; the
    NaAdjectiveInflector composes it with a stem, this module conjugates
    the bare copula itself.
]] CopulaInflector = {}
CopulaInflector.__index = CopulaInflector

function CopulaInflector:new(inputWord)
    if inputWord ~= "だ" and inputWord ~= "です" then
        return nil, "The copula inflector accepts だ or です."
    end
    local self = setmetatable({}, CopulaInflector)
    self.polite = (inputWord == "です")
    return self
end

function CopulaInflector:presentSimpleForm()
    return "だ"
end

function CopulaInflector:presentPoliteForm()
    return "です"
end

function CopulaInflector:pastSimpleForm()
    return "だった"
end

function CopulaInflector:pastPoliteForm()
    return "でした"
end

function CopulaInflector:presentSimpleNegativeForm()
    return "ではない"
end

function CopulaInflector:presentSimpleNegativeCasualForm()
    return "じゃない"
end

function CopulaInflector:presentNegativePoliteForm()
    return "ではありません"
end

function CopulaInflector:pastSimpleNegativeForm()
    return "ではなかった"
end

function CopulaInflector:pastSimpleNegativeCasualForm()
    return "じゃなかった"
end

function CopulaInflector:pastNegativePoliteForm()
    return "ではありませんでした"
end

function CopulaInflector:conjunctiveForm()
    return "で"
end

function CopulaInflector:gerundForm()
    return "で"
end

function CopulaInflector:conditionalForm()
    return "なら"
end

function CopulaInflector:volitionalSuggestiveForm()
    return self.polite and "でしょう" or "だろう"
end

return CopulaInflector
