-- ============================================================================
-- test_scan_segment.lua - how the overlay splits a line into words, and what
-- a click on one looks up (Stemmer.segment, Stemmer.scanPrefix).
--
-- The scan takes, at each position, the longest prefix that is a dictionary
-- word or deinflects to one, with one guard: a word does not end inside a
-- UniDic morpheme when a shorter one ends on a boundary. Reported
-- 2026-09-30: 柿を3～4個食べたら胃は大丈夫？ was shown as 個食 | べ | たら,
-- because 個食 ("eating alone") is a word and the plain longest match took it.
--
-- Needs no corpus: JmdictSearch and Morph are stood in by a dozen words and
-- the segmentations UniDic gives these lines, so each case says exactly
-- which dictionary facts it rests on.
-- ============================================================================
local lu = require('LuaUnit')

-- The source, not the embedded bytecode: this suite checks the file.
package.loaded["Stemmer"] = nil
package.preload["Stemmer"] = function()
    return dofile("src/kaiwa_core/lua/inflection/stemmer.lua")
end

-- JMdict, as far as these lines need it. べ is in on purpose: JMdict can
-- read べ as a word (a dialect auxiliary), so the fix must not rest on べ
-- being left over.
local entries = {
    ["柿"] = "noun (common) (futsuumeishi)",
    ["を"] = "particle",
    ["個"] = "counter",
    ["個食"] = "noun (common) (futsuumeishi)",
    ["食"] = "noun (common) (futsuumeishi)",
    ["食べる"] = "Ichidan verb",
    ["たら"] = "particle",
    ["べ"] = "auxiliary",
    ["胃"] = "noun (common) (futsuumeishi)",
    ["は"] = "particle",
    ["大丈夫"] = "adjectival nouns or quasi-adjectives (keiyodoshi)",
    ["元気"] = "adjectival nouns or quasi-adjectives (keiyodoshi)",
    ["元"] = "noun (common) (futsuumeishi)",
    ["に"] = "particle",
    ["なる"] = "Godan verb with 'ru' ending",
    ["所"] = "noun (common) (futsuumeishi)",
    ["所で"] = "conjunction",
    ["です"] = "auxiliary verb",
    ["す"] = "noun (common) (futsuumeishi)",
    -- JLPTで「0点」になることがある？ (reported 2026-10-01): なるこ is 鳴子,
    -- "clapper", and the plain longest match took it, stranding と.
    ["で"] = "particle",
    ["点"] = "noun (common) (futsuumeishi)",
    ["なるこ"] = "noun (common) (futsuumeishi)",
    ["こと"] = "noun (common) (futsuumeishi)",
    ["が"] = "particle",
    ["ある"] = "Godan verb with 'ru' ending (irregular verb)",
    ["ことがある"] = "expressions (phrases, clauses, etc.)",
    -- A サ変 compound: JMdict lists the noun, never 勉強する.
    ["勉強"] = "noun or participle which takes the aux. verb suru",
    ["ながい"] = "adjective (keiyoushi)",
    ["すごい"] = "adjective (keiyoushi)",
    ["だめ"] = "adjectival nouns or quasi-adjectives (keiyodoshi)",
    ["𠮟る"] = "Godan verb with 'ru' ending"
}
local ids, posById = {}, {}
do
    local id = 900000
    for word, pos in pairs(entries) do
        id = id + 1
        ids[word] = {id}
        posById[id] = {pos}
    end
end
-- Called as JmdictSearch.IDbyKanji(w) and JmdictSearch:IDbyKanji(w): the
-- word is the last argument either way.
local function last(...)
    return (select(select("#", ...), ...))
end
-- Every lookup the stemmer makes is stood in for: one left to the real
-- binding (through __index) would answer from the real dictionary.
local realJmdict = JmdictSearch
JmdictSearch = setmetatable({
    IDbyKanji = function(...)
        return ids[last(...)] or {}
    end,
    IDbyReading = function(...)
        return ids[last(...)] or {}
    end,
    -- A spelling's ids as a headword and as a reading, in one call.
    idsOfSpelling = function(...)
        return ids[last(...)] or {}, {}
    end,
    -- Every prefix of the text, up to `most` codepoints, that is a word.
    idsOfPrefixes = function(text, most)
        local found, count = {}, 0
        for at in utf8.codes(text) do
            count = count + 1
            if count > most then
                break
            end
            local stop = utf8.offset(text, count + 1)
            local prefix = text:sub(1, (stop or (#text + 1)) - 1)
            if ids[prefix] then
                found[count] = {kanji = ids[prefix], reading = {}}
            end
        end
        return found
    end,
    posByID = function(...)
        return posById[last(...)]
    end
}, {__index = realJmdict})

-- UniDic's best segmentation of each run these cases scan; any other run
-- comes back one codepoint per morpheme, as it does with no UniDic data.
local morphemes = {
    ["柿を"] = {"柿", "を"},
    ["個食べたら胃は大丈夫"] = {"個", "食べ", "たら", "胃", "は", "大丈夫"},
    ["食べたら胃は大丈夫"] = {"食べ", "たら", "胃", "は", "大丈夫"},
    ["個食べたら"] = {"個", "食べ", "たら"},
    ["元気になる"] = {"元気", "に", "なる"},
    ["所です"] = {"所", "です"},
    ["になることがある"] = {"に", "なる", "こと", "が", "ある"},
    ["なることがある"] = {"なる", "こと", "が", "ある"},
    -- UniDic offering no boundary inside: no shorter word can end on one.
    ["個食べ"] = {"個食べ"}
}
local function morphOf(text)
    local surfaces = morphemes[text]
    if not surfaces then
        surfaces = {}
        for _, cp in utf8.codes(text) do
            table.insert(surfaces, utf8.char(cp))
        end
    end
    local out = {}
    for i, surface in ipairs(surfaces) do
        out[i] = {surface = surface}
    end
    return out
end
local standInMorph = {analyze = morphOf}
local realMorph = Morph
Morph = standInMorph

local stemmer = require("Stemmer")

local function words(text)
    local texts, known = {}, {}
    for i, word in ipairs(stemmer.segment(text)) do
        texts[i] = word.text
        known[i] = word.known
    end
    return texts, known
end

-- Runs @p fn with Morph set to @p morph, and puts the stand-in back even
-- when an assertion fails (global test functions get no setUp).
local function withMorph(morph, fn)
    Morph = morph
    local ok, err = pcall(fn)
    Morph = standInMorph
    if not ok then
        error(err, 0)
    end
end

function test_TheReportedLine()
    local texts, known = words("柿を3～4個食べたら胃は大丈夫？")
    lu.assertEquals(texts, {"柿", "を", "3～4", "個", "食べたら", "胃", "は", "大丈夫", "？"})
    lu.assertEquals(known, {true, true, false, true, true, true, true, true, false})
end

-- A click scans from the word through the rest of the line; it must look
-- up the word that is shown.
function test_AClickLooksUpTheShownWord()
    lu.assertEquals(stemmer.scanPrefix("個食べたら胃は大丈夫？"), "個")
    lu.assertEquals(stemmer.scanPrefix("食べたら胃は大丈夫？"), "食べたら")
    lu.assertEquals(stemmer.scanPrefix("3～4個"), "")
end

-- Without UniDic there is no guard, and the scan is the plain longest match
-- it always was: the line as it was reported.
function test_WithoutUniDicTheLongestMatchStays()
    withMorph(nil, function()
        lu.assertEquals((words("柿を3～4個食べたら胃は大丈夫？")),
            {"柿", "を", "3～4", "個食", "べ", "たら", "胃", "は", "大丈夫", "？"})
        lu.assertEquals(stemmer.scanPrefix("個食べたら"), "個食")
    end)
end

-- A word ending where UniDic's morpheme ends is kept, even though a
-- shorter word and a longer expression after it would also read.
function test_AWordEndingOnABoundaryIsKept()
    lu.assertEquals((words("元気になる")), {"元気", "に", "なる"})
end

-- The sweep's open case (GRAMMAR-CPP-SWEEP 2026-09-29): 所で is a word
-- (ところで, "by the way") and left す; です is the copula.
function test_TokoroDesu()
    lu.assertEquals((words("所です")), {"所", "です"})
end

-- When no shorter word ends on a boundary, the longest stays.
function test_NoWordOnABoundaryKeepsTheLongest()
    lu.assertEquals((words("個食べ")), {"個食", "べ"})
end

-- Morphemes that do not spell the run are no evidence: no guard.
function test_MorphemesThatDoNotSpellTheRunAreIgnored()
    local misspelled = {
        analyze = function()
            return {{surface = "個"}, {surface = "食"}}
        end
    }
    withMorph(misspelled, function()
        lu.assertEquals((words("個食べたら")), {"個食", "べ", "たら"})
    end)
end

-- The line from the report of 2026-10-01: hovering な showed 鳴子 and the
-- colours ran なるこ | とがある. なるこ ends inside UniDic's こと and なる ends
-- on a boundary, so なる is the word; ことがある is one expression.
function test_NaruKotoGaAru()
    local texts, known = words("JLPTで「0点」になることがある？")
    lu.assertEquals(texts, {"JLPT", "で", "「0", "点", "」", "に", "なる", "ことがある", "？"})
    lu.assertEquals(known, {false, true, false, true, false, true, true, true, false})
    lu.assertEquals(stemmer.scanPrefix("なることがある？"), "なる")
end

-- Each known word carries the dictionary form that validated it, which is
-- what Segmenter::words resolves an entry id from: the word itself, or the
-- form it deinflects to. Unknown runs carry none.
function test_KnownWordsCarryTheirDictionaryForm()
    local bases = {}
    for _, word in ipairs(stemmer.segment("柿を3～4個食べたら")) do
        table.insert(bases, word.base or "-")
    end
    lu.assertEquals(bases, {"柿", "を", "-", "個", "食べる"})
end

-- A word found only after a rewrite carries the dictionary's spelling,
-- which is what has an entry: ながーい is found as ながい (review,
-- 2026-10-01; it carried ながーい, and no entry).
function test_ARewrittenWordCarriesTheDictionarysSpelling()
    local segmented = stemmer.segment("ながーい")
    lu.assertEquals(#segmented, 1)
    lu.assertEquals(segmented[1].text, "ながーい")
    lu.assertEquals(segmented[1].base, "ながい")
end

-- What the spelling cascade reads is inside a word (review, 2026-10-01):
-- half-width katakana from OCR, the wave dash of stretched speech, kanji
-- beyond the main block. The scan ended its runs at them, so the cascade
-- never saw them. Digits around ～ are still text no word takes.
function test_TheScanSeesWhatTheCascadeReads()
    local stretched = stemmer.segment("すご～い")
    lu.assertEquals(#stretched, 1)
    lu.assertEquals(stretched[1].text, "すご～い")
    lu.assertEquals(stretched[1].base, "すごい")
    local halfwidth = stemmer.segment("ﾀﾞﾒ")
    lu.assertEquals(#halfwidth, 1)
    lu.assertEquals(halfwidth[1].base, "だめ")
    lu.assertEquals((words("𠮟る")), {"𠮟る"})
    lu.assertEquals((words("3～4")), {"3～4"})
end

-- A サ変 compound's entry is the noun it is listed under.
function test_ASuruCompoundCarriesItsNoun()
    local segmented = stemmer.segment("勉強しています")
    lu.assertEquals(#segmented, 1)
    lu.assertEquals(segmented[1].text, "勉強しています")
    lu.assertEquals(segmented[1].base, "勉強")
end

function test_EmptyAndNonJapanese()
    lu.assertEquals(stemmer.segment(""), {})
    lu.assertEquals(stemmer.segment(nil), {})
    lu.assertEquals(stemmer.segment("abc 123"), {{text = "abc 123", known = false}})
    lu.assertEquals(stemmer.scanPrefix(""), "")
end

local result = lu.LuaUnit.run()
JmdictSearch = realJmdict
Morph = realMorph
os.exit(result)
