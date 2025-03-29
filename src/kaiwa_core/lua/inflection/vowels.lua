local utf = require("UtfChars")
local romanizationTypes = RomanizationTypes()

Vowels = {}

function Vowels.replaceLastVowelRomaji(inputWord, replacement)
    local vowels = {"a", "i", "u", "e", "o"}

    -- Find the last vowel's position
    local lastVowelPos = nil
    for i = #inputWord, 1, -1 do
        local char = string.sub(inputWord, i, i)
        for _, v in pairs(vowels) do
            if char == v then
                lastVowelPos = i
                break
            end
        end
        if lastVowelPos then
            break
        end
    end

    if lastVowelPos then
        local result = inputWord:sub(1, lastVowelPos - 1) .. replacement .. inputWord:sub(lastVowelPos + 1)
        return result
    else
        return nil
    end
end

function Vowels.replaceLastVowel(inputWord, replacement)
    local romaji = toRomaji(inputWord, romanizationTypes.Hepburn)
    local result = Vowels.replaceLastVowelRomaji(romaji, replacement)
    if result then
        return fromRomaji(result)
    end
    return nil
end

return Vowels
