JlptTraining = {}
JlptTraining.__index = JlptTraining

require("TableHelpers")
require("TrainingReading")
require("TrainingExamples")
require("TrainingKana")
require("TrainingTranslation")
require("TrainingNumeral")
require("SearchRequest")

function JlptTraining:getRandomWord(level)
    if not level then
        return nil
    end
    local idList = JlptSearch:jlptWordList(level)
    if not idList or #idList == 0 then
        return nil
    end
    local randomID = idList[math.random(#idList)]
    return JlptSearch:jlptWordById(randomID)
end

function JlptTraining:getRandomVoicedWord(level)
    if not level then
        return nil
    end
    local idList = JlptSearch:jlptVoicedWordList(level)
    if not idList or #idList == 0 then
        return nil
    end
    local randomID = idList[math.random(#idList)]
    return JlptSearch:jlptWordById(randomID)
end

return JlptTraining
