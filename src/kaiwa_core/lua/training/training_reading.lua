require("TableHelpers")
romanizationTypes = RomanizationTypes()

function JlptTraining:getWordReadings(word)
    if not word then
        return nil
    end

    local readings = {}
    local kanaOnly = false
    local ids = JmdictSearch:IDbyKanji(word)
    if not ids then
        -- kana only word?
        ids = JmdictSearch:IDbyReading(word)
        if not ids then
            return nil
        end
        kanaOnly = true
    end
    for _, id in ipairs(ids) do
        local read = JmdictSearch:readingByID(id)
        if read then
            for _, t in ipairs(read) do
                if t then
                    if kanaOnly then
                        t = toRomaji(t, romanizationTypes.Hepburn)
                    end
                    table.insert(readings, t)
                end
            end
        end
    end
    return readings
end

function JlptTraining:getRandomReading(number)
    print(type(number) .. "\n")
    local counter = 0
    local readings = {}
    while true do
        local word = self:getRandomWord(5)
        if not word then
            break
        end

        local trans = self:getWordReadings(word)
        if not trans then
            break
        end

        shuffleTable(trans)

        for _, reading in ipairs(trans) do
            if not containsValue(readings, reading) then
                table.insert(readings, reading)
                counter = counter + 1
                if counter >= number then
                    return readings
                end
                break
            end
        end
    end
    return readings
end

function JlptTraining:splitJapaneseWord(word)
    print("splitJapaneseWord: " .. word .. "\n")
    local result = {
        kanaBeginnings = "",
        kanaEndings = "",
        kanjiParts = ""
    }

    local i = 1
    while i <= #word do
        local char = word:sub(i, i)

        if isJKatakana(char) then
            result.kanaBeginnings = result.kanaBeginnings .. char
        elseif isJHiragana(char) then
            result.kanaBeginnings = result.kanaBeginnings .. char
        elseif isJKanji(char) then
            result.kanjiParts = result.kanjiParts .. char
        else
            break -- Stop analyzing on the first non-kana, non-kanji character
        end

        i = i + 1
    end

    result.kanaEndings = word:sub(i)
    return result
end

function JlptTraining:getRandomReadingLike(number)
    -- self:splitJapaneseWord(readingLike)
    local counter = 0
    local readingsSummary = {}
    while true do
        local word = self:getRandomWord(5)
        if not word then
            break
        end

        local readings = self:getWordReadings(word)
        if not readings then
            break
        end

        shuffleTable(readings)

        for _, reading in ipairs(readings) do
            if not containsValue(readingsSummary, reading) then
                print("Added reading: " .. reading .. "\n")
                table.insert(readingsSummary, reading)
                counter = counter + 1
                if counter == number then
                    return readingsSummary
                end
            end
        end
    end
    return readingsSummary
end

function JlptTraining:prepareQuizReadingsForWord(word, maxNumber)    
    local readings = {}
    local wordReadings = self:getWordReadings(word)
    if not wordReadings then
        return nil
    end

    local reading = wordReadings[1]

    local decoy = self:getRandomReading(maxNumber - 1)
    appendTable(readings, {wordReadings[1]})
    appendTable(readings, decoy)
    shuffleTable(readings)
    return readings
end
