function JlptTraining:getRandomKanaWord(len, hiraganaPercentage)
    local word = generateKanaString(len, hiraganaPercentage)
    return word
end

function JlptTraining:getRandomRomajiWord(len)
    local word = generateRomajiString(len)
    return word
end

function JlptTraining:getRandomKirijiWord(len)
    local word = generateKirijiString(len)
    return word
end
