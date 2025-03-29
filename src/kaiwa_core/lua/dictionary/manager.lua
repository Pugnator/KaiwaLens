
function updateDictionaries()
    print("Updating the dictionaries")
    result = updateDatabases()
    if result == true then
        print("Update complete")
    else
        print("Update failed")
    end
end

function checkAbsentAndUpdate()
    print("Checking if the dictionaries are empty")
    local result = isJLPTdictEmpty()
    if result == true then
        print("JLPT dictionary is empty, updating")
        updateJLPTdict()
    else
        print("JLPT dictionary is not empty")
    end

    result = isKanjiVGEmpty()
    if result == true then
        print("KANJIVG dictionary is empty, updating")
        updateKanjiVG()
    else
        print("KANJIVG dictionary is not empty")
    end

    result = isJmDictEmpty()
    if result == true then
        print("JMDICT dictionary is empty, updating")
        updateJmDict()
    else
        print("JMDICT dictionary is not empty")
    end

    result = isTatoebaDictEmpty()
    if result == true then
        print("Tatoeba dictionary is empty, updating")
        updateTatoebaDict()
    else
        print("Tatoeba dictionary is not empty")
    end

    print("Reindexing the databases")
    result = reindexDatabases()
    if result == true then
        print("Update complete")
    else
        print("Update failed")
    end
end