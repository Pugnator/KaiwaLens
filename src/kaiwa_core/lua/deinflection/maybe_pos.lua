local utf = require("UtfChars")

MayBePosDeinflector = {}
MayBePosDeinflector.__index = MayBePosDeinflector

function MayBePosDeinflector:new(inputWord)
    if not inputWord then
        return nil, "No input word provided."
    end
    local self = setmetatable({}, MayBePosDeinflector)
    self.bareStem = nil
    self.terminalForm = nil
    self.current = nil
    self.original = nil
    self.possiblePos = {}
    self.stemCandidates = {}

    print("MaybePOS inputWord: " .. inputWord)
    self:reset(inputWord)
    return self
end

function MayBePosDeinflector:reset(inputWord)
    if inputWord then
        self.original = inputWord
        self.current = inputWord
    end

    local bareStem = self:deriveBareStem(self.current)
    self.bareStem = bareStem
    self.terminalForm = self.current

    self.stemCandidates = {}
    if bareStem and bareStem ~= "" then
        table.insert(self.stemCandidates, bareStem)
    end

    self.possiblePos = self.possiblePos or {}

    return true
end

function MayBePosDeinflector:setCurrent(inputWord)
    return self:reset(inputWord)
end

function MayBePosDeinflector:getBareStem()
    return self.bareStem or ""
end

function MayBePosDeinflector:getTerminalForm()
    return self.terminalForm or ""
end

function MayBePosDeinflector:getStems()
    return self.stemCandidates or {}
end

function MayBePosDeinflector:getPossiblePos()
    return self.possiblePos or {}
end

function MayBePosDeinflector:deriveBareStem(word)
    if not word then
        return ""
    end
    return word
end

return MayBePosDeinflector
