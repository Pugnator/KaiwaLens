lu = require('LuaUnit')

function testRemoveAllWords()
    lu.assertIsNil(UserNotes.wordNotesClear(0))
    lu.assertIsNil(UserNotes.kanjiNotesClear(0))
    lu.assertIsNil(UserNotes.sentenceNotesClear(0))
end

function testAddRemove()
    local wordIndex = 1
    lu.assertIsTrue(UserNotes.addWord(wordIndex, 0))
    lu.assertIsTrue(UserNotes.isWordAdded(wordIndex, 0))
    lu.assertIsTrue(UserNotes.rmWord(wordIndex, 0))
    lu.assertIsFalse(UserNotes.isWordAdded(wordIndex, 0))

    
    lu.assertIsTrue(UserNotes.addWord(1, 0))
    lu.assertIsTrue(UserNotes.addWord(2, 0))
    lu.assertIsTrue(UserNotes.addWord(3, 0))
    lu.assertIsTrue(UserNotes.addWord(4, 0))
    local words = UserNotes.wordNotesList(0)
    local size = #words
    
    lu.assertEquals(size, 4)
    lu.assertIsNil(UserNotes.wordNotesClear(0))

    local kanjiIndex = 1
    lu.assertIsTrue(UserNotes.addKanji(kanjiIndex, 0))
    lu.assertIsTrue(UserNotes.isKanjiAdded(kanjiIndex, 0))
    lu.assertIsTrue(UserNotes.rmKanji(kanjiIndex, 0))
    lu.assertIsFalse(UserNotes.isKanjiAdded(kanjiIndex, 0))
    
    lu.assertIsTrue(UserNotes.addKanji(1, 0))
    lu.assertIsTrue(UserNotes.addKanji(2, 0))
    lu.assertIsTrue(UserNotes.addKanji(3, 0))
    lu.assertIsTrue(UserNotes.addKanji(4, 0))
    local kanjies = UserNotes.kanjiNotesList(0)
    size = #kanjies    
    lu.assertEquals(size, 4)
    lu.assertIsNil(UserNotes.kanjiNotesClear(0))

    local tatoebaIndex = 1
    lu.assertIsTrue(UserNotes.addSentence(tatoebaIndex, 0))
    lu.assertIsTrue(UserNotes.isSentenceAdded(tatoebaIndex, 0))
    lu.assertIsTrue(UserNotes.rmSentence(tatoebaIndex, 0))
    lu.assertIsFalse(UserNotes.isSentenceAdded(tatoebaIndex, 0))
    
    lu.assertIsTrue(UserNotes.addSentence(1, 0))
    lu.assertIsTrue(UserNotes.addSentence(2, 0))
    lu.assertIsTrue(UserNotes.addSentence(3, 0))
    lu.assertIsTrue(UserNotes.addSentence(4, 0))
    local sentencies = UserNotes.sentenceNotesList(0)
    size = #sentencies
    lu.assertEquals(size, 4)
    lu.assertIsNil(UserNotes.sentenceNotesClear(0))
end

os.exit(lu.LuaUnit.run())
