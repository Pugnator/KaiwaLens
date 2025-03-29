local utf = require("UtfChars")
local vowels = require("Vowels")
local inf = require("Inflector")
require("TableHelpers")

---local ids = JmdictSearch:IDbyKanji("書かない")
function getAllIinflectionSuffixes()
    local suffixes = {}
    local ichsuf = inf.ichidan:getSuffixes()
    local godsuf = inf.godan:getSuffixes()
    suffixes["ichidan"] = ichsuf
    suffixes["godan"] = godsuf

    -- Removing empty strings from the tables
    for _, inflectionTable in pairs(suffixes) do
        for key, value in pairs(inflectionTable) do
            if string.len(value) == 0 then
                inflectionTable[key] = nil
            end
        end
    end
    return suffixes
end

function findMatchingSuffixes(inputWord)
    local suf = getAllIinflectionSuffixes()
    for _, inflectionTable in pairs(suf) do
        for _, value in pairs(inflectionTable) do
            if string.endswith(inputWord, value) then
                print(value)
            end
        end
    end    
end

findMatchingSuffixes("書かない")

