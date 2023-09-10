package.path = package.path .. ";tests/luaunit/?.lua"
package.path = package.path .. ";lua/dictionary/?.lua"
package.path = package.path .. ";../waka.dll"

lu = require('luaunit')
require("waka")

notes = UserNotesBase()

function testRemoveAllWords()
    lu.assertIsNil(notes:wordNotesClear())
    lu.assertIsNil(notes:kanjiNotesClear())
    lu.assertIsNil(notes:sentenceNotesClear())
end

function testAddRemove()
    local wordIndex = 1
    lu.assertIsTrue(notes:addWord(wordIndex))
    lu.assertIsTrue(notes:isWordAdded(wordIndex))
    lu.assertIsTrue(notes:rmWord(wordIndex))
    lu.assertIsFalse(notes:isWordAdded(wordIndex))

    local size = 0
    lu.assertIsTrue(notes:addWord(1))
    lu.assertIsTrue(notes:addWord(2))
    lu.assertIsTrue(notes:addWord(3))
    lu.assertIsTrue(notes:addWord(4))
    local words = notes:wordNotesList()
    for _ in pairs(words) do
        size = size + 1
    end
    lu.assertEquals(size, 4)
    lu.assertIsNil(notes:wordNotesClear())

    local kanjiIndex = 1
    lu.assertIsTrue(notes:addKanji(kanjiIndex))
    lu.assertIsTrue(notes:isKanjiAdded(kanjiIndex))
    lu.assertIsTrue(notes:rmKanji(kanjiIndex))
    lu.assertIsFalse(notes:isKanjiAdded(kanjiIndex))

    size = 0
    lu.assertIsTrue(notes:addKanji(1))
    lu.assertIsTrue(notes:addKanji(2))
    lu.assertIsTrue(notes:addKanji(3))
    lu.assertIsTrue(notes:addKanji(4))
    local kanjies = notes:kanjiNotesList()
    for _ in pairs(kanjies) do
        size = size + 1
    end
    lu.assertEquals(size, 4)
    lu.assertIsNil(notes:kanjiNotesClear())

    local tatoebaIndex = 1
    lu.assertIsTrue(notes:addSentence(tatoebaIndex))
    lu.assertIsTrue(notes:isSentenceAdded(tatoebaIndex))
    lu.assertIsTrue(notes:rmSentence(tatoebaIndex))
    lu.assertIsFalse(notes:isSentenceAdded(tatoebaIndex))

    size = 0
    lu.assertIsTrue(notes:addSentence(1))
    lu.assertIsTrue(notes:addSentence(2))
    lu.assertIsTrue(notes:addSentence(3))
    lu.assertIsTrue(notes:addSentence(4))
    local sentencies = notes:sentenceNotesList()
    for _ in pairs(sentencies) do
        size = size + 1
    end
    lu.assertEquals(size, 4)
    lu.assertIsNil(notes:sentenceNotesClear())
end

os.exit(lu.LuaUnit.run())
