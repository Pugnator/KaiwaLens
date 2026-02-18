require("TableHelpers")

function JlptTraining:getWordTranslations(word)
    if not word then
        return nil
    end

    local translations = {}
    local ids = JmdictSearch:IDbyKanji(word)
    if not ids then
        -- kana only word?
        ids = JmdictSearch:IDbyReading(word)
        if not ids then
            return nil
        end
    end
    for _, id in ipairs(ids) do
        local translation = JmdictSearch:glossByID(id)
        if translation then
            for _, t in ipairs(translation) do
                if t then
                    table.insert(translations, t)
                end
            end
        end
    end
    return translations
end

function JlptTraining:getRandomTranslation(number)
    local counter = 0
    local translations = {}
    while true do
        local word = self:getRandomWord(5)
        if not word then
            break
        end

        local trans = self:getWordTranslations(word)
        if not trans then
            break
        end

        shuffleTable(trans)

        for _, translation in ipairs(trans) do
            if not containsValue(translations, translation) then
                table.insert(translations, translation)
                counter = counter + 1
                if counter >= number then
                    return translations
                end
                break
            end
        end
    end
    return translations
end

function JlptTraining:prepareQuizTranslationsForWord(word, maxNumber)
    local translations = {}
    local wordReading = self:getWordTranslations(word)
    if not wordReading then
        return nil
    end

    local decoy = self:getRandomTranslation(maxNumber - 1)
    -- there is at least one translation in the table
    appendTable(translations, {wordReading[1]})
    appendTable(translations, decoy)
    shuffleTable(translations)
    return translations
end
