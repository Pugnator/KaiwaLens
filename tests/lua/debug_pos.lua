local words = {"楽しい", "楽しかった", "楽しくない", "高い", "静か", "便利", "きれい"}

for _, word in ipairs(words) do
    io.write(string.format("Word: %s\n", word))
    local ids = JmdictSearch.IDbyKanji(word)
    if not ids or #ids == 0 then
        ids = JmdictSearch.IDbyReading(word)
    end
    if ids and #ids > 0 then
        io.write("  JMdict IDs: " .. table.concat(ids, ", ") .. "\n")
        local pos = JmdictSearch.posByID(ids[1])
        if pos and #pos > 0 then
            io.write("  JMdict POS: " .. table.concat(pos, ", ") .. "\n")
        else
            io.write("  JMdict POS: (none)\n")
        end
    else
        io.write("  JMdict IDs: none\n")
    end

    local uids = UnidicSearch.IDbySurface(word)
    if not uids or #uids == 0 then
        uids = UnidicSearch.IDbyLemma(word)
    end
    if uids and #uids > 0 then
        io.write("  UniDic IDs: " .. table.concat(uids, ", ") .. "\n")
        local entry = UnidicSearch.getEntry(uids[1])
        if entry then
            io.write(string.format("  UniDic POS: %s\n", entry.pos1 or "(none)"))
            io.write(string.format("  UniDic Lemma: %s\n", entry.lemma or "(none)"))
        end
    else
        io.write("  UniDic IDs: none\n")
    end
    io.write("\n")
end
