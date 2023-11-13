package.path = package.path .. ";tests/luaunit/?.lua;../tests/luaunit/?.lua"

require("waka")
utf = require("UnicodeHelpers")
lu = require('luaunit')

function testRemoveAllWords()
    lu.assertIsNil(UserNotes:wordNotesClear())
    lu.assertIsNil(UserNotes:kanjiNotesClear())
    lu.assertIsNil(UserNotes:sentenceNotesClear())
end

function testAddRemove()
    local wordIndex = 1
    lu.assertIsTrue(UserNotes:addWord(wordIndex))
    lu.assertIsTrue(UserNotes:isWordAdded(wordIndex))
    lu.assertIsTrue(UserNotes:rmWord(wordIndex))
    lu.assertIsFalse(UserNotes:isWordAdded(wordIndex))

    local size = 0
    lu.assertIsTrue(UserNotes:addWord(1))
    lu.assertIsTrue(UserNotes:addWord(2))
    lu.assertIsTrue(UserNotes:addWord(3))
    lu.assertIsTrue(UserNotes:addWord(4))
    local words = UserNotes:wordNotesList()
    for _ in pairs(words) do
        size = size + 1
    end
    lu.assertEquals(size, 4)
    lu.assertIsNil(UserNotes:wordNotesClear())

    local kanjiIndex = 1
    lu.assertIsTrue(UserNotes:addKanji(kanjiIndex))
    lu.assertIsTrue(UserNotes:isKanjiAdded(kanjiIndex))
    lu.assertIsTrue(UserNotes:rmKanji(kanjiIndex))
    lu.assertIsFalse(UserNotes:isKanjiAdded(kanjiIndex))

    size = 0
    lu.assertIsTrue(UserNotes:addKanji(1))
    lu.assertIsTrue(UserNotes:addKanji(2))
    lu.assertIsTrue(UserNotes:addKanji(3))
    lu.assertIsTrue(UserNotes:addKanji(4))
    local kanjies = UserNotes:kanjiNotesList()
    for _ in pairs(kanjies) do
        size = size + 1
    end
    lu.assertEquals(size, 4)
    lu.assertIsNil(UserNotes:kanjiNotesClear())

    local tatoebaIndex = 1
    lu.assertIsTrue(UserNotes:addSentence(tatoebaIndex))
    lu.assertIsTrue(UserNotes:isSentenceAdded(tatoebaIndex))
    lu.assertIsTrue(UserNotes:rmSentence(tatoebaIndex))
    lu.assertIsFalse(UserNotes:isSentenceAdded(tatoebaIndex))

    size = 0
    lu.assertIsTrue(UserNotes:addSentence(1))
    lu.assertIsTrue(UserNotes:addSentence(2))
    lu.assertIsTrue(UserNotes:addSentence(3))
    lu.assertIsTrue(UserNotes:addSentence(4))
    local sentencies = UserNotes:sentenceNotesList()
    for _ in pairs(sentencies) do
        size = size + 1
    end
    lu.assertEquals(size, 4)
    lu.assertIsNil(UserNotes:sentenceNotesClear())
end

os.exit(lu.LuaUnit.run())
