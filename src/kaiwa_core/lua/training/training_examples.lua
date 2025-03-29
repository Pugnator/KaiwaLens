function JlptTraining:getRandomExampleForWord(word)
    if not word then
        return nil
    end
    local idList = TatoebaSearch:exampleForWriting(word)
    if not idList or #idList == 0 then
        return nil
    end
    return idList[math.random(#idList)]
end

function JlptTraining:getRandomAudioExampleForWord(word)
    if not word then
        return nil
    end
    
    local idList = TatoebaSearch:audioExampleForWriting(word)
    if not idList or #idList == 0 then
        return nil
    end
    return idList[math.random(#idList)]
end

function JlptTraining:getExamplesForWord(word)
    if not word then
        return nil
    end
    local idList = TatoebaSearch:exampleForWriting(word)
    if not idList or #idList == 0 then
        return nil
    end
    local examples = {}
    for _, id in ipairs(idList) do
        local example = TatoebaSearch:exampleById(id)
        if example then
            table.insert(examples, example)
        end
    end
    return examples
end

function JlptTraining:getRandomExampleIDForLevel(level)
    if not level then
        return nil
    end
    return self:getRandomExampleForWord(self:getRandomWord(level))
end

function JlptTraining:getRandomAudioExampleIDForLevel(level)
    if not level then
        return nil
    end
    return self:getRandomAudioExampleForWord(self:getRandomVoicedWord(level))
end
