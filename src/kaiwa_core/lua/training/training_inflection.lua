require("TableHelpers")

function JlptTraining:getInflectedWord(word)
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
