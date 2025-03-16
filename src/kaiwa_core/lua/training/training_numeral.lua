require("TableHelpers")
local numProcessor = require("LexiconNumerals")

function formatNumberWithSpaces(num)
    local str = tostring(num)
    local formatted = str:reverse():gsub("(%d%d%d)", "%1 "):reverse()
    return formatted:match("^%s*(.-)%s*$")
end

function JlptTraining:getRandomCounterSuffix()
    local counters = JmdictSearch:IDbyPOS("counter")
    return counters[math.random(#counters)]
end

function JlptTraining:getCounterDescription(id)
    local meanings = JmdictSearch:glossByID(id)
    local counterSubstring = "counter for"
    local counterMeanings = {}

    for _, value in ipairs(meanings) do
        if value:sub(1, #counterSubstring) == counterSubstring then
            table.insert(counterMeanings, value)
        end
    end

    return counterMeanings
end

function JlptTraining:getNumberString(num)
    return numProcessor:numberToKanjiString(num)
end

function JlptTraining:getNumberFromKanjiString(string)
    return 0
end

function JlptTraining:getRandomNumber()
    return math.random(0, 999999)
end
