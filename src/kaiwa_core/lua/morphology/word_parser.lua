function parseWordMorphologically(word)
    local result = {
        prefix = "",
        root = "",
        suffix = ""
    }
    local currentPart = result.prefix
    for _, codepoint in utf8.codes(word) do
        if isJKatakana(codepoint) then
            print("Katakana:", utf8.char(codepoint))
        end
        if isJHiragana(codepoint) then
            print("Hiragana:", utf8.char(codepoint))
        end
        if isJKanji(codepoint) then
            print("Kanji:", utf8.char(codepoint))
        end
    end
    return result
end

local word = "おもしろい"
getRoot(word)
