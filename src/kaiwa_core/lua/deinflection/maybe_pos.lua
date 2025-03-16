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

    print("MaybePOS inputWord: " .. inputWord)
    return self
end

return MayBePosDeinflector