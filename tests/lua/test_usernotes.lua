lu = require('LuaUnit')

-- Keep this suite away from the learner's notes and other parallel suites.
local testUserId = 930007

function testRemoveAllWords()
    lu.assertIsNil(UserNotes.wordNotesClear(testUserId))
    lu.assertIsNil(UserNotes.kanjiNotesClear(testUserId))
    lu.assertIsNil(UserNotes.sentenceNotesClear(testUserId))
end

function testAddRemove()
    testRemoveAllWords() -- each test starts clean, regardless of execution order
    local wordIndex = 1
    lu.assertIsTrue(UserNotes.addWord(wordIndex, testUserId))
    lu.assertIsTrue(UserNotes.isWordAdded(wordIndex, testUserId))
    lu.assertIsTrue(UserNotes.rmWord(wordIndex, testUserId))
    lu.assertIsFalse(UserNotes.isWordAdded(wordIndex, testUserId))

    lu.assertIsTrue(UserNotes.addWord(1, testUserId))
    lu.assertIsTrue(UserNotes.addWord(2, testUserId))
    lu.assertIsTrue(UserNotes.addWord(3, testUserId))
    lu.assertIsTrue(UserNotes.addWord(4, testUserId))
    local words = UserNotes.wordNotesList(testUserId)
    local size = #words

    lu.assertEquals(size, 4)
    lu.assertIsNil(UserNotes.wordNotesClear(testUserId))

    local kanjiIndex = 1
    lu.assertIsTrue(UserNotes.addKanji(kanjiIndex, testUserId))
    lu.assertIsTrue(UserNotes.isKanjiAdded(kanjiIndex, testUserId))
    lu.assertIsTrue(UserNotes.rmKanji(kanjiIndex, testUserId))
    lu.assertIsFalse(UserNotes.isKanjiAdded(kanjiIndex, testUserId))

    lu.assertIsTrue(UserNotes.addKanji(1, testUserId))
    lu.assertIsTrue(UserNotes.addKanji(2, testUserId))
    lu.assertIsTrue(UserNotes.addKanji(3, testUserId))
    lu.assertIsTrue(UserNotes.addKanji(4, testUserId))
    local kanjies = UserNotes.kanjiNotesList(testUserId)
    size = #kanjies
    lu.assertEquals(size, 4)
    lu.assertIsNil(UserNotes.kanjiNotesClear(testUserId))

    local tatoebaIndex = 1
    lu.assertIsTrue(UserNotes.addSentence(tatoebaIndex, testUserId))
    lu.assertIsTrue(UserNotes.isSentenceAdded(tatoebaIndex, testUserId))
    lu.assertIsTrue(UserNotes.rmSentence(tatoebaIndex, testUserId))
    lu.assertIsFalse(UserNotes.isSentenceAdded(tatoebaIndex, testUserId))

    lu.assertIsTrue(UserNotes.addSentence(1, testUserId))
    lu.assertIsTrue(UserNotes.addSentence(2, testUserId))
    lu.assertIsTrue(UserNotes.addSentence(3, testUserId))
    lu.assertIsTrue(UserNotes.addSentence(4, testUserId))
    local sentencies = UserNotes.sentenceNotesList(testUserId)
    size = #sentencies
    lu.assertEquals(size, 4)
    lu.assertIsNil(UserNotes.sentenceNotesClear(testUserId))
end

os.exit(lu.LuaUnit.run())
