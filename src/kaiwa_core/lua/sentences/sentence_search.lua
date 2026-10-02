--[[
    SentenceSearch — example sentences at the learner's level (spec 012
    B003, B004, C003; spec 032 T058).

    A sentence is easiest to learn from when the learner knows almost every
    word in it: i+1, exactly one word new. This module decides, for a
    sentence's words and the set of words the learner knows (KnownWords:
    their Anki study items and their KaiwaLens word list), which words count,
    what share of them is known, whether the sentence is i+1, and in what
    order to offer a list of sentences.

    A word is a table {plain_form, reading, entry?}: TatoebaIndices' columns
    (TatoebaSearch.wordsOfSentence), or the card's own tokens. `entry =
    false` marks a word with no JMdict entry (a name, an unknown), which is
    not counted.

    tests/lua/test_sentence_search.lua proves each rule by a case.
]]

local Particles = require("LexiconParticles")

local SentenceSearch = {}

--- [H] The known share a sentence is ranked closest to, after i+1.
SentenceSearch.target = 0.9

local uncounted = {}
for _, word in ipairs(Particles.uncounted) do
    uncounted[word] = true
end

--- Whether @p text holds a kana or kanji character: punctuation, digits and
--- latin are not words a learner learns from a sentence.
local function isJapanese(text)
    for _, cp in utf8.codes(text) do
        if (cp >= 0x3041 and cp <= 0x30FF and cp ~= 0x30FB) or (cp >= 0x4E00 and cp <= 0x9FFF) or cp == 0x3005 then
            return true
        end
    end
    return false
end

--- Whether @p word counts toward a sentence's known share.
function SentenceSearch.counted(word)
    if type(word) ~= "table" or type(word.plain_form) ~= "string" or word.plain_form == "" then
        return false
    end
    if word.entry == false or uncounted[word.plain_form] then
        return false
    end
    local ok, japanese = pcall(isJapanese, word.plain_form)
    return ok and japanese
end

--- For each of @p words, whether it counts: what C++ asks for a whole
--- sentence at once (nihongo/sentence_search.hh).
function SentenceSearch.countedList(words)
    local out = {}
    for i, word in ipairs(words or {}) do
        out[i] = SentenceSearch.counted(word)
    end
    return out
end

--- Whether the learner knows @p word: its dictionary form or its reading is
--- in @p known (a set: known[word] = true), or, with no set given, in the
--- learner's KnownWords.
function SentenceSearch.isKnown(word, known)
    local reading = type(word.reading) == "string" and word.reading ~= "" and word.reading or nil
    if known == nil then
        if not KnownWords then
            return false
        end
        return KnownWords.contains(word.plain_form) or (reading ~= nil and KnownWords.contains(reading))
    end
    return known[word.plain_form] == true or (reading ~= nil and known[reading] == true)
end

--- The share of a sentence's counted words the learner knows.
--- @return number share 0..1 (1 when nothing counts), integer counted,
---         integer unknown, string|nil the first unknown word's plain form
function SentenceSearch.knownShare(words, known)
    local counted, unknown, firstUnknown = 0, 0, nil
    for _, word in ipairs(words or {}) do
        if SentenceSearch.counted(word) then
            counted = counted + 1
            if not SentenceSearch.isKnown(word, known) then
                unknown = unknown + 1
                firstUnknown = firstUnknown or word.plain_form
            end
        end
    end
    if counted == 0 then
        return 1, 0, 0, nil
    end
    return (counted - unknown) / counted, counted, unknown, firstUnknown
end

--- Whether exactly one of the sentence's counted words is new.
function SentenceSearch.iPlusOne(words, known)
    local _, _, unknown = SentenceSearch.knownShare(words, known)
    return unknown == 1
end

--- @p candidates ordered for the learner: i+1 sentences first; then the
--- known share closest to @p target; then shorter first; then a sentence
--- whose new word is at or below the learner's JLPT level (`jlpt = true`);
--- then by id, so the order is the same every time.
--- @param candidates table[] {id, words, length, jlpt?}
--- @return table[] the same candidates, ordered (a new list)
function SentenceSearch.rank(candidates, known, target)
    target = target or SentenceSearch.target
    local keyed = {}
    for _, candidate in ipairs(candidates or {}) do
        local share, _, unknown = SentenceSearch.knownShare(candidate.words, known)
        keyed[#keyed + 1] = {
            candidate = candidate,
            iPlusOne = unknown == 1,
            distance = math.abs(share - target),
            length = candidate.length or 0,
            jlpt = candidate.jlpt == true,
            id = candidate.id or 0
        }
    end
    table.sort(keyed, function(a, b)
        if a.iPlusOne ~= b.iPlusOne then
            return a.iPlusOne
        end
        if a.distance ~= b.distance then
            return a.distance < b.distance
        end
        if a.length ~= b.length then
            return a.length < b.length
        end
        if a.jlpt ~= b.jlpt then
            return a.jlpt
        end
        return a.id < b.id
    end)
    local ordered = {}
    for i, entry in ipairs(keyed) do
        ordered[i] = entry.candidate
    end
    return ordered
end

--- Up to @p limit corpus sentences with exactly one new word, for scripts
--- and the CLI: the sentences in @p ids, or every sentence in id order.
--- @param known table the known set; KnownWords' when absent
--- @return table[] {id, japanese, unknown}
function SentenceSearch.i_plus_one(limit, known, ids)
    known = known or (KnownWords and KnownWords.set and KnownWords.set()) or {}
    ids = ids or TatoebaSearch.sentenceIds()
    local found = {}
    for _, id in ipairs(ids) do
        if #found >= (limit or 10) then
            break
        end
        local words = TatoebaSearch.wordsOfSentence(id)
        local _, _, unknown, word = SentenceSearch.knownShare(words, known)
        if unknown == 1 then
            found[#found + 1] = {id = id, japanese = TatoebaSearch.exampleById(id), unknown = word}
        end
    end
    return found
end

return SentenceSearch
