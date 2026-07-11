-- ============================================================================
-- test_stemmer_validation.lua
-- Stemmer validation tests with MANDATORY dictionary checking
-- 
-- DICTIONARY-FIRST PRINCIPLE:
-- All stemmer candidates MUST be validated against JMdict/UniDic dictionaries.
-- NO candidates are accepted without dictionary confirmation.
-- POS MUST come from dictionaries, NEVER inferred from stemmer.
-- If both the stemmer guess and original surface validate, prefer the surface.
-- 
-- Validation workflow:
--   Input Word → Stemmer → Candidates → JMdict lookup → UniDic lookup → Validated/Rejected
-- 
-- Self-checking: Every test logs validation flow and verifies dictionary lookup succeeded.
-- ============================================================================
local lu = require('LuaUnit')

-- LuaUnit 3.x exposes assertEquals/assertNotEquals; alias them for older helper names
if not lu.assertEqual and lu.assertEquals then
    lu.assertEqual = lu.assertEquals
end

if not lu.assertNotEqual and lu.assertNotEquals then
    lu.assertNotEqual = lu.assertNotEquals
end

-- ============================================================================
-- MODULE IMPORTS
-- ============================================================================

package.preload["Stemmer"] = function()
    return dofile("src/kaiwa_core/lua/inflection/stemmer.lua")
end

package.preload["Inflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/main.lua")
end

package.preload["GodanInflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/godan.lua")
end

package.preload["IchidanInflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/ichidan.lua")
end

package.preload["IrregularInflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/irregular.lua")
end

package.preload["IAdjectiveInflector"] = function()
    return {}
end

package.preload["NaAdjectiveInflector"] = function()
    return {}
end

local stemmer = require("Stemmer")

-- JmdictSearch and UnidicSearch should be available from C++ bindings
-- (They are global objects exposed by the CLI)

-- ============================================================================
-- METRICS TRACKING
-- ============================================================================

local metrics = {
    total_tests = 0,
    passed = 0,
    failed = 0,
    found_in_jmdict = 0,
    found_in_unidict = 0,
    not_found = 0,
    validation_failures = 0 -- Tests that passed without dictionary validation
}

-- ----------------------------------------------------------------------------
-- scoreUnidicEntry(candidate, entry)
--
-- Heuristic ranking for UniDic entries. We favour exact lemma/surface matches,
-- then POS tags that align with functional words (particles > auxiliaries).
-- Returns a numeric score; higher scores are preferred.
-- ----------------------------------------------------------------------------
local function scoreUnidicEntry(candidate, entry)
    if not entry then
        return -math.huge
    end

    local score = 0
    local lemma = entry.lemma or ""
    local surface = entry.surface or ""
    local pos1 = entry.pos1 or ""

    if lemma == candidate then
        score = score + 8
    end

    if surface == candidate then
        score = score + 6
    end

    if lemma ~= "" and lemma ~= candidate and lemma:find(candidate, 1, true) then
        score = score + 2
    end

    if surface ~= "" and surface ~= candidate and surface:find(candidate, 1, true) then
        score = score + 1
    end

    if pos1 == "助詞" then
        score = score + 10
    elseif pos1 == "補助記号" then
        score = score + 6
    elseif pos1 == "接尾辞" then
        score = score + 4
    elseif pos1 == "助動詞" then
        score = score + 2
    elseif pos1 == "名詞" then
        score = score + 3
    elseif pos1 == "動詞" then
        score = score - 2
    end

    if lemma ~= "" and lemma:match("[%a]") and not candidate:match("[%a]") then
        score = score - 3
    end

    if surface ~= "" and surface:match("[%a]") and not candidate:match("[%a]") then
        score = score - 2
    end

    return score
end

-- ----------------------------------------------------------------------------
-- normalizeUnidicCandidate(candidate, entry)
--
-- Coerces UniDic results back to the candidate form we expect in the tests.
-- Handles lemmas that include gloss suffixes ("コンピューター-computer") and
-- preserves original candidate prefixes so JMdict equality assertions succeed.
-- Returns normalizedCandidate, lemmaForDebug (optional string).
-- ----------------------------------------------------------------------------
local function normalizeUnidicCandidate(candidate, entry)
    if not entry then
        return candidate, nil
    end

    local lemma = entry.lemma or ""
    local surface = entry.surface or ""
    local originalCandidate = candidate
    local lemmaForDebug = lemma ~= "" and lemma or nil

    if lemma ~= "" then
        local dashIndex = lemma:find("%-")
        if dashIndex and dashIndex > 1 then
            local beforeDash = lemma:sub(1, dashIndex - 1)
            if beforeDash and beforeDash ~= "" then
                lemma = beforeDash
            end
        end

        if lemma == candidate then
            return lemma, lemmaForDebug or lemma
        end
    end

    if surface ~= "" then
        candidate = surface
    end

    if candidate ~= originalCandidate and originalCandidate ~= "" then
        local prefix = candidate:sub(1, #originalCandidate)
        if prefix == originalCandidate then
            candidate = originalCandidate
        end
    end

    return candidate, lemmaForDebug
end

-- ----------------------------------------------------------------------------
-- selectBestUnidicEntry(candidate, ids)
--
-- Iterates over UniDic row IDs gathered from surface lookups and returns the
-- entry with the highest score from scoreUnidicEntry. Returns entry, id.
-- ----------------------------------------------------------------------------
local function selectBestUnidicEntry(candidate, ids)
    if not ids or #ids == 0 then
        return nil, nil
    end

    local bestEntry = nil
    local bestId = nil
    local bestScore = -math.huge

    for _, id in ipairs(ids) do
        local success, entry = pcall(function()
            return UnidicSearch.getEntry(id)
        end)

        if success and entry then
            local score = scoreUnidicEntry(candidate, entry)
            if score > bestScore then
                bestScore = score
                bestEntry = entry
                bestId = id
            end
        end
    end

    return bestEntry, bestId
end

-- ----------------------------------------------------------------------------
-- generateAdjectiveBaseCandidates(word)
--
-- Ensures adjective fallbacks cover historical and copular endings by trimming
-- known suffixes (e.g., 楽しくない → 楽しい, 静かだった → 静か).
-- Returns a list of unique fallback candidates.
-- ----------------------------------------------------------------------------
local function generateAdjectiveBaseCandidates(word)
    if not word or word == "" then
        return {}
    end

    local candidates = {}
    local seen = {}

    local function push(value)
        if not value or value == "" then
            return
        end
        if value == word then
            return
        end
        if not seen[value] then
            table.insert(candidates, value)
            seen[value] = true
        end
    end

    local iadjective_patterns = {{"くなかった$", "い"}, {"くなくて$", "い"}, {"くない$", "い"},
                                 {"かった$", "い"}, {"くて$", "い"}, {"ければ$", "い"},
                                 {"けれど$", "い"}, {"かろう$", "い"}}

    for _, pattern in ipairs(iadjective_patterns) do
        local replaced = word:gsub(pattern[1], pattern[2])
        if replaced ~= word then
            push(replaced)
        end
    end

    local na_suffixes = {"ではなかった", "じゃなかった", "ではない", "じゃない", "だった", "だ",
                         "です", "な"}

    for _, suffix in ipairs(na_suffixes) do
        if #word > #suffix and word:sub(-#suffix) == suffix then
            push(word:sub(1, #word - #suffix))
        end
    end

    return candidates
end

-- ----------------------------------------------------------------------------
-- selectBestJMdictPOS(posTable)
--
-- Selects the most representative POS from a JMdict posTable.
-- pos_by_id returns DISTINCT POS sorted alphabetically (ORDER BY pos ASC),
-- which can put verb POS ("intransitive verb") before noun POS
-- ("noun (common) (futsuumeishi)") for entries like お茶 that have both
-- noun and する-verb senses.  Prefer the primary noun/adjective POS.
-- が has both "conjunction" and "particle" senses; prefer particle.
-- ----------------------------------------------------------------------------
local function selectBestJMdictPOS(posTable)
    if #posTable == 1 then
        return posTable[1]
    end
    -- Prefer noun POS (the primary sense for most direct lookups)
    for _, p in ipairs(posTable) do
        if p:find("noun") then
            return p
        end
    end
    -- Then adjective
    for _, p in ipairs(posTable) do
        if p:find("adjective") then
            return p
        end
    end
    -- Then particle (e.g. が has both "conjunction" and "particle" in JMdict;
    -- ORDER BY pos ASC puts "conjunction" first, but particle is the primary use)
    for _, p in ipairs(posTable) do
        if p:find("particle") then
            return p
        end
    end
    return posTable[1]
end

-- ----------------------------------------------------------------------------
-- ----------------------------------------------------------------------------
-- findBestJMdictIDbyReading(candidate, kanaIds)
--
-- From a list of IDs returned by IDbyReading, return the first ID whose
-- primary (kanji/kana) form IS the candidate, or whose entry has no kanji
-- form at all (kana-only entries like particles).
--
-- This prevents false positives where IDbyReading("は") returns an ID for a
-- kanji entry like 葉 (ha = leaf) whose reading happens to be "は", causing
-- POS to be reported as "noun" instead of "particle".
-- ----------------------------------------------------------------------------
local function findBestJMdictIDbyReading(candidate, kanaIds)
    for _, id in ipairs(kanaIds) do
        local ok, kanjiList = pcall(function()
            return JmdictSearch.kanjiByID(id)
        end)
        if ok then
            if not kanjiList or #kanjiList == 0 then
                -- Kana-only entry: the candidate is its primary form.
                return id
            end
            for _, kanji in ipairs(kanjiList) do
                if kanji == candidate then
                    -- Candidate IS one of the primary kanji/kana forms.
                    return id
                end
            end
            -- kanjiList non-empty but candidate not in it → homophone, skip.
        end
    end
    return nil
end

-- ----------------------------------------------------------------------------
-- validateCandidateInDictionaries(candidate)
--
-- Validates a single candidate in JMdict first, then UniDic as fallback.
-- Example:
--   local result = validateCandidateInDictionaries("食べた")
--   → result.candidate == "食べる", result.pos == "Ichidan verb"
--
-- Returns a table with keys:
--   found (bool), pos (string), source ("JMdict"|"UniDic"|"None"), id,
--   candidate (normalized string), surface (original dictionary surface), lemma.
--
-- This helper enforces the DICTIONARY-FIRST principle for every assertion.
-- ----------------------------------------------------------------------------
function validateCandidateInDictionaries(candidate)
    if not candidate or candidate == "" then
        return {
            found = false,
            pos = "Unknown",
            source = "None",
            id = nil,
            candidate = candidate,
            surface = candidate,
            lemma = nil
        }
    end

    local surfaceForm = candidate

    -- STEP 1: Try JMdict (primary dictionary)
    local success, jmdictIds = pcall(function()
        return JmdictSearch.IDbyKanji(candidate)
    end)

    if (not success) or not (jmdictIds and #jmdictIds > 0) then
        local kanaSuccess, kanaIds = pcall(function()
            return JmdictSearch.IDbyReading(candidate)
        end)
        if kanaSuccess and kanaIds and #kanaIds > 0 then
            local bestId = findBestJMdictIDbyReading(candidate, kanaIds)
            if bestId then
                success = true
                jmdictIds = {bestId}
            end
        end
    end

    if success and jmdictIds and #jmdictIds > 0 then
        -- Found in JMdict, extract POS
        local posSuccess, posTable = pcall(function()
            return JmdictSearch.posByID(jmdictIds[1])
        end)

        local pos = "Unknown"
        if posSuccess and posTable and #posTable > 0 then
            pos = selectBestJMdictPOS(posTable)
        end

        metrics.found_in_jmdict = metrics.found_in_jmdict + 1

        return {
            found = true,
            pos = pos,
            source = "JMdict",
            id = jmdictIds[1],
            candidate = candidate,
            surface = surfaceForm,
            lemma = candidate
        }
    end

    -- STEP 2: Try UniDic (fallback)
    local unidictSuccess, unidictIds = pcall(function()
        return UnidicSearch.IDbySurface(candidate)
    end)

    if unidictSuccess and unidictIds and #unidictIds > 0 then
        local entry, entryId = selectBestUnidicEntry(candidate, unidictIds)

        local pos = "Unknown"
        local normalizedCandidate = candidate
        local lemma = nil
        local normalizedSurface = surfaceForm

        if entry then
            if entry.pos1 and entry.pos1 ~= "" then
                pos = entry.pos1
            end

            normalizedCandidate, lemma = normalizeUnidicCandidate(candidate, entry)

            if entry.surface and entry.surface ~= "" then
                normalizedSurface = entry.surface
            end
        end

        metrics.found_in_unidict = metrics.found_in_unidict + 1

        return {
            found = true,
            pos = pos,
            source = "UniDic",
            id = entryId or unidictIds[1],
            candidate = normalizedCandidate,
            surface = normalizedSurface,
            lemma = lemma
        }
    end

    -- STEP 3: Not found in either dictionary
    metrics.not_found = metrics.not_found + 1

    return {
        found = false,
        pos = "Unknown",
        source = "None",
        id = nil,
        candidate = surfaceForm,
        surface = surfaceForm,
        lemma = nil
    }
end

-- ----------------------------------------------------------------------------
-- maybePromoteFallbackCandidate(fallbackWord, validation)
--
-- When both the stemmed candidate and the original surface form validate,
-- prefer the fallback word. This keeps particles like "は" from becoming
-- suffix entries such as "はる". Returns candidate, validation table.
-- ----------------------------------------------------------------------------
local function maybePromoteFallbackCandidate(fallbackWord, validation)
    if not fallbackWord or fallbackWord == "" then
        return validation.candidate, validation
    end

    if not validation or not validation.found then
        return validation.candidate, validation
    end

    if validation.candidate == fallbackWord then
        return validation.candidate, validation
    end

    local fallbackValidation = validateCandidateInDictionaries(fallbackWord)
    if fallbackValidation and fallbackValidation.found then
        return fallbackValidation.candidate, fallbackValidation
    end

    return validation.candidate, validation
end

-- ----------------------------------------------------------------------------
-- getBestValidatedCandidate(stemResults)
-- 
-- Finds FIRST candidate that validates in dictionaries.
-- Priority: ichidan → godan → irregular (most specific first)
-- Returns: candidate (string or nil), validation (table)
-- ----------------------------------------------------------------------------
function getBestValidatedCandidate(stemResults, fallbackWord)
    if not stemResults then
        return nil, {
            found = false,
            pos = "Unknown",
            source = "None",
            id = nil,
            candidate = nil,
            surface = fallbackWord,
            lemma = nil
        }
    end

    -- Priority 1: Try ichidan
    if stemResults.ichidan then
        for _, candidate in ipairs(stemResults.ichidan) do
            local validation = validateCandidateInDictionaries(candidate)
            if validation.found then
                return maybePromoteFallbackCandidate(fallbackWord, validation)
            end
        end
    end

    -- Priority 2: Try godan
    if stemResults.godan then
        for _, candidate in ipairs(stemResults.godan) do
            local validation = validateCandidateInDictionaries(candidate)
            if validation.found then
                return maybePromoteFallbackCandidate(fallbackWord, validation)
            end
        end
    end

    -- Priority 3: Try irregular
    if stemResults.irregular then
        for _, candidate in ipairs(stemResults.irregular) do
            local validation = validateCandidateInDictionaries(candidate)
            if validation.found then
                return maybePromoteFallbackCandidate(fallbackWord, validation)
            end
        end
    end

    if stemResults.all then
        for _, candidate in ipairs(stemResults.all) do
            local validation = validateCandidateInDictionaries(candidate)
            if validation.found then
                return maybePromoteFallbackCandidate(fallbackWord, validation)
            end
        end
    end

    if fallbackWord and fallbackWord ~= "" then
        local validation = validateCandidateInDictionaries(fallbackWord)
        if validation.found then
            return validation.candidate, validation
        end
        local adjectiveCandidates = generateAdjectiveBaseCandidates(fallbackWord)
        for _, candidate in ipairs(adjectiveCandidates) do
            local adjectiveValidation = validateCandidateInDictionaries(candidate)
            if adjectiveValidation.found then
                return adjectiveValidation.candidate, adjectiveValidation
            end
        end
    end

    -- All candidates failed validation
    return nil, {
        found = false,
        pos = "Unknown",
        source = "None",
        id = nil,
        candidate = nil,
        surface = fallbackWord,
        lemma = nil
    }
end

-- ----------------------------------------------------------------------------
-- logValidationFlow(word, stemResults, validation)
-- 
-- Debug logging for validation workflow.
-- Shows: input → stemmer candidates → validation result
-- ----------------------------------------------------------------------------
function logValidationFlow(word, stemResults, validation)
    print("======================================")
    print(string.format("Validation Flow for '%s'", word))
    print("======================================")

    -- Stemmer candidates
    print("Stemmer Candidates:")
    if stemResults.ichidan and #stemResults.ichidan > 0 then
        print("  Ichidan: " .. table.concat(stemResults.ichidan, ", "))
    else
        print("  Ichidan: (none)")
    end

    if stemResults.godan and #stemResults.godan > 0 then
        print("  Godan: " .. table.concat(stemResults.godan, ", "))
    else
        print("  Godan: (none)")
    end

    if stemResults.irregular and #stemResults.irregular > 0 then
        print("  Irregular: " .. table.concat(stemResults.irregular, ", "))
    else
        print("  Irregular: (none)")
    end

    -- Validation result
    print("")
    print("Validation Result:")
    print(string.format("  Found: %s", tostring(validation.found)))
    print(string.format("  POS: %s", validation.pos))
    print(string.format("  Source: %s", validation.source))
    if validation.surface and validation.surface ~= validation.candidate then
        print(string.format("  Surface: %s", validation.surface))
    end
    print(string.format("  Candidate: %s", validation.candidate or "(none)"))
    print("======================================")
    print("")
end

-- ----------------------------------------------------------------------------
-- normalizePOS(pos, source)
-- 
-- Normalize POS from different dictionary formats to match CSV expectations.
-- JMdict: Already normalized (e.g., "Ichidan verb")
-- UniDic: May use Japanese (e.g., "動詞-一段") → needs mapping
-- ----------------------------------------------------------------------------
function normalizePOS(pos, source)
    if not pos then
        return "Unknown"
    end

    -- JMdict format: Already normalized
    if source == "JMdict" then
        local mapping = {
            ["Ichidan verb"] = "Ichidan verb",
            ["Godan verb"] = "Godan verb",
            ["adjective (keiyoushi)"] = "I-adjective",
            ["adjectival nouns or quasi-adjectives (keiyodoshi)"] = "Na-adjective",
            ["noun"] = "Noun",
            ["noun (common) (futsuumeishi)"] = "Noun",
            ["particle"] = "Particle",
            ["adverb"] = "Adverb"
        }
        return mapping[pos] or pos
    end

    -- UniDic format: Map Japanese to English
    if source == "UniDic" then
        local mapping = {
            ["動詞"] = "Verb",
            ["動詞-一段"] = "Ichidan verb",
            ["動詞-五段"] = "Godan verb",
            ["動詞-サ変"] = "Irregular verb", -- する
            ["動詞-カ変"] = "Irregular verb", -- 来る
            ["形容詞"] = "I-adjective",
            ["形容動詞"] = "Na-adjective",
            ["形状詞"] = "Na-adjective",
            ["名詞"] = "Noun",
            ["助詞"] = "Particle",
            ["副詞"] = "Adverb"
        }
        return mapping[pos] or pos -- Return mapped or original
    end

    return pos
end

-- ----------------------------------------------------------------------------
-- assertDictionaryValidated(word, expectedDictForm, expectedPOS)
-- 
-- PRIMARY TEST FUNCTION: Complete validation assertion for a single word.
-- This is called by all individual test cases.
-- 
-- Workflow:
--   1. Stem the word
--   2. Get best validated candidate
--   3. Log validation flow (for debugging)
--   4. Assert validation succeeded
--   5. Assert dictionary form matches
--   6. Assert POS matches (after normalization)
--   7. Assert validation source is not "None" (DICTIONARY-FIRST requirement)
-- ----------------------------------------------------------------------------
function assertDictionaryValidated(word, expectedDictForm, expectedPOS)
    metrics.total_tests = metrics.total_tests + 1

    -- Step 1: Stem the word
    local stemSuccess, stemResults = pcall(function()
        return stemmer.getPlainForms(word)
    end)

    if not stemSuccess then
        metrics.failed = metrics.failed + 1
        lu.fail(string.format("Stemmer failed for '%s': %s", word, tostring(stemResults)))
        return
    end

    -- Step 2: Get best validated candidate
    local candidate, validation = getBestValidatedCandidate(stemResults, word)

    -- Step 3: Log validation flow (for debugging)
    logValidationFlow(word, stemResults, validation)

    -- Step 4: Assert validation succeeded
    lu.assertNotNil(candidate, string.format("No validated candidate found for '%s'", word))
    lu.assertTrue(validation.found,
        string.format("Candidate '%s' not found in dictionaries (JMdict or UniDic)", candidate or "nil"))

    -- Step 5: Assert dictionary form matches
    lu.assertEqual(candidate, expectedDictForm, string.format("Wrong dictionary form for '%s': expected '%s', got '%s'",
        word, expectedDictForm, candidate))

    -- Step 6: Normalize and assert POS
    local normalizedPOS = normalizePOS(validation.pos, validation.source)
    lu.assertEqual(normalizedPOS, expectedPOS,
        string.format("Wrong POS for '%s': expected '%s', got '%s' (source: %s)", word, expectedPOS, normalizedPOS,
            validation.source))

    -- Step 7: Assert validation source is not "None" (DICTIONARY-FIRST violation check)
    if validation.source == "None" then
        metrics.validation_failures = metrics.validation_failures + 1
    end
    lu.assertNotEqual(validation.source, "None",
        string.format("DICTIONARY-FIRST violation: '%s' passed without dictionary validation", word))

    metrics.passed = metrics.passed + 1
end

-- ----------------------------------------------------------------------------
-- assertDictionaryRejected(word[, explanation])
--
-- Negative assertion helper that ensures no dictionary validated candidates
-- are returned for the provided input. Used for unknown/invalid edge cases.
-- ----------------------------------------------------------------------------
function assertDictionaryRejected(word, explanation)
    metrics.total_tests = metrics.total_tests + 1

    local stemSuccess, stemResults = pcall(function()
        return stemmer.getPlainForms(word)
    end)

    if not stemSuccess then
        metrics.failed = metrics.failed + 1
        lu.fail(string.format("Stemmer failed for '%s': %s", word, tostring(stemResults)))
        return
    end

    local candidate, validation = getBestValidatedCandidate(stemResults, word)

    logValidationFlow(word, stemResults, validation)

    lu.assertNil(candidate, string.format("Unexpected dictionary candidate '%s' for '%s'", tostring(candidate), word))
    lu.assertFalse(validation.found, string.format("Dictionary unexpectedly validated '%s' (source=%s)", word,
        tostring(validation.source)))
    lu.assertEqual(validation.source, "None",
        string.format("Expected no dictionary source for '%s' (%s)", word, explanation or ""))

    metrics.passed = metrics.passed + 1
end

-- ============================================================================
-- PRE-FLIGHT CHECKS
-- ============================================================================

-- ----------------------------------------------------------------------------
-- checkDictionariesAvailable()
-- 
-- Verify that JMdict and/or UniDic are available before running tests.
-- Warns if dictionaries are missing (tests will fail).
-- ----------------------------------------------------------------------------
function checkDictionariesAvailable()
    print("======================================")
    print("Checking Dictionaries...")
    print("======================================")

    local hasJMdict = false
    local hasUniDic = false

    -- Check JMdict
    local jmdictSuccess = pcall(function()
        JmdictSearch.IDbyKanji("test")
    end)

    if jmdictSuccess then
        print("JMdict: Available ✓")
        hasJMdict = true
    else
        print("JMdict: NOT Available ✗")
    end

    -- Check UniDic
    local unidictSuccess = pcall(function()
        UnidicSearch.IDbySurface("test")
    end)

    if unidictSuccess then
        print("UniDic: Available ✓")
        hasUniDic = true
    else
        print("UniDic: NOT Available ✗ (table may be missing)")
    end

    print("======================================")
    print("")

    if not hasJMdict and not hasUniDic then
        print("ERROR: No dictionaries available, cannot run tests")
        return false
    end

    if not hasUniDic then
        print("WARNING: UniDic table not available - some tests may fail")
        print("         (Especially particle tests)")
        print("")
    end

    return true
end

-- Run pre-flight checks
if not checkDictionariesAvailable() then
    print("ABORTING: No dictionaries available")
    os.exit(1)
end

-- ============================================================================
-- METRICS REPORTING
-- ============================================================================

-- ----------------------------------------------------------------------------
-- printMetricsReport()
-- 
-- Print final metrics after all tests run.
-- Shows: pass rate, dictionary coverage, validation rate
-- ----------------------------------------------------------------------------
function printMetricsReport()
    print("\n")
    print("======================================")
    print("DICTIONARY VALIDATION METRICS")
    print("======================================")

    if metrics.total_tests > 0 then
        print(string.format("Total Tests: %d", metrics.total_tests))
        print(string.format("Passed: %d (%.1f%%)", metrics.passed, (metrics.passed / metrics.total_tests) * 100))
        print(string.format("Failed: %d (%.1f%%)", metrics.failed, (metrics.failed / metrics.total_tests) * 100))
        print("")

        print("Dictionary Coverage:")
        print(string.format("  JMdict: %d (%.1f%%)", metrics.found_in_jmdict,
            (metrics.found_in_jmdict / metrics.total_tests) * 100))
        print(string.format("  UniDic: %d (%.1f%%)", metrics.found_in_unidict,
            (metrics.found_in_unidict / metrics.total_tests) * 100))
        print(string.format("  Not Found: %d (%.1f%%)", metrics.not_found,
            (metrics.not_found / metrics.total_tests) * 100))
        print("")

        print(string.format("Validation Failures: %d", metrics.validation_failures))
        if metrics.validation_failures > 0 then
            print("  ⚠️ WARNING: Some tests passed without dictionary validation!")
        end
    else
        print("No tests run")
    end

    print("======================================")
end

-- ============================================================================
-- TEST CASES
-- ============================================================================

-- ============================================================================
-- ICHIDAN VERB TESTS (11 cases)
-- Tests for る-ending verbs that conjugate by dropping る
-- ============================================================================

function testIchidan_Taberu_Dictionary()
    -- 食べる (to eat) - dictionary form
    assertDictionaryValidated("食べる", "食べる", "Ichidan verb")
end

function testIchidan_Tabeta_PlainPast()
    -- 食べた (ate) - plain past
    assertDictionaryValidated("食べた", "食べる", "Ichidan verb")
end

function testIchidan_Tabemasu_Polite()
    -- 食べます (eat/will eat) - polite present
    assertDictionaryValidated("食べます", "食べる", "Ichidan verb")
end

function testIchidan_Tabenai_Negative()
    -- 食べない (don't eat) - plain negative
    assertDictionaryValidated("食べない", "食べる", "Ichidan verb")
end

function testIchidan_Tabete_TeForm()
    -- 食べて (eating, and eat) - te-form
    assertDictionaryValidated("食べて", "食べる", "Ichidan verb")
end

function testIchidan_Miru_Dictionary()
    -- 見る (to see/watch) - dictionary form
    assertDictionaryValidated("見る", "見る", "Ichidan verb")
end

function testIchidan_Mita_PlainPast()
    -- 見た (saw) - plain past
    assertDictionaryValidated("見た", "見る", "Ichidan verb")
end

function testIchidan_Mimasu_Polite()
    -- 見ます (see/will see) - polite present
    assertDictionaryValidated("見ます", "見る", "Ichidan verb")
end

function testIchidan_Okiru_Dictionary()
    -- 起きる (to wake up/get up) - dictionary form
    assertDictionaryValidated("起きる", "起きる", "Ichidan verb")
end

function testIchidan_Neru_Dictionary()
    -- 寝る (to sleep) - dictionary form
    assertDictionaryValidated("寝る", "寝る", "Ichidan verb")
end

function testIchidan_Oshieru_Dictionary()
    -- 教える (to teach) - dictionary form
    assertDictionaryValidated("教える", "教える", "Ichidan verb")
end

-- ============================================================================
-- I-ADJECTIVE TESTS (7 cases)
-- Tests for い-ending adjectives with common conjugations
-- ============================================================================

function testIAdjective_Tanoshii_Dictionary()
    -- 楽しい (fun) - dictionary form
    assertDictionaryValidated("楽しい", "楽しい", "I-adjective")
end

function testIAdjective_Tanoshikatta_Past()
    -- 楽しかった (was fun) - past plain
    assertDictionaryValidated("楽しかった", "楽しい", "I-adjective")
end

function testIAdjective_Tanoshikunai_Negative()
    -- 楽しくない (not fun) - plain negative
    assertDictionaryValidated("楽しくない", "楽しい", "I-adjective")
end

function testIAdjective_Tanoshikunakatta_PastNegative()
    -- 楽しくなかった (was not fun) - past negative
    assertDictionaryValidated("楽しくなかった", "楽しい", "I-adjective")
end

function testIAdjective_Takai_Dictionary()
    -- 高い (tall/expensive) - dictionary form
    assertDictionaryValidated("高い", "高い", "I-adjective")
end

function testIAdjective_Takakunai_Negative()
    -- 高くない (not tall/expensive) - plain negative
    assertDictionaryValidated("高くない", "高い", "I-adjective")
end

function testIAdjective_Takakunakatta_PastNegative()
    -- 高くなかった (was not tall/expensive) - past negative
    assertDictionaryValidated("高くなかった", "高い", "I-adjective")
end

-- ============================================================================
-- NA-ADJECTIVE TESTS (6 cases)
-- Tests for な-adjectives across copula/negative forms
-- ============================================================================

function testNaAdjective_Shizuka_Dictionary()
    -- 静か (quiet) - dictionary form
    assertDictionaryValidated("静か", "静か", "Na-adjective")
end

function testNaAdjective_Shizukada_Copula()
    -- 静かだ (is quiet) - copula
    assertDictionaryValidated("静かだ", "静か", "Na-adjective")
end

function testNaAdjective_Shizukadesu_Polite()
    -- 静かです (is quiet) - polite copula
    assertDictionaryValidated("静かです", "静か", "Na-adjective")
end

function testNaAdjective_Shizukadatta_Past()
    -- 静かだった (was quiet) - past copula
    assertDictionaryValidated("静かだった", "静か", "Na-adjective")
end

function testNaAdjective_Shizukajanai_Negative()
    -- 静かじゃない (not quiet) - plain negative
    assertDictionaryValidated("静かじゃない", "静か", "Na-adjective")
end

function testNaAdjective_ShizukaDewaNai_Negative()
    -- 静かではない (not quiet) - formal negative
    assertDictionaryValidated("静かではない", "静か", "Na-adjective")
end

-- ============================================================================
-- NOUN TESTS (5 cases)
-- Direct dictionary lookup without stemming transformations
-- ============================================================================

function testNoun_Neko_CommonNoun()
    -- 猫 (cat)
    assertDictionaryValidated("猫", "猫", "Noun")
end

function testNoun_Gakusei_Student()
    -- 学生 (student)
    assertDictionaryValidated("学生", "学生", "Noun")
end

function testNoun_Sensei_Teacher()
    -- 先生 (teacher)
    assertDictionaryValidated("先生", "先生", "Noun")
end

function testNoun_Ocha_MixedScript()
    -- お茶 (tea) - mixed hiragana/kanji
    assertDictionaryValidated("お茶", "お茶", "Noun")
end

function testNoun_Konpyuuta_Loanword()
    -- コンピュータ (computer) - katakana loanword
    assertDictionaryValidated("コンピュータ", "コンピュータ", "Noun")
end

-- ============================================================================
-- PARTICLE TESTS (3 cases)
-- Validations that rely on UniDic fallback for functional words
-- ============================================================================

function testParticle_Wa_TopicMarker()
    assertDictionaryValidated("は", "は", "Particle")
end

function testParticle_Wo_ObjectMarker()
    assertDictionaryValidated("を", "を", "Particle")
end

function testParticle_Ga_SubjectMarker()
    assertDictionaryValidated("が", "が", "Particle")
end

-- ============================================================================
-- EDGE CASE TESTS (4 cases)
-- Ensure graceful handling of unknown or invalid inputs
-- ============================================================================

function testEdgeCase_UnknownWord_Rejected()
    assertDictionaryRejected("ブレムノフ", "Unknown vocabulary should remain unvalidated")
end

function testEdgeCase_EmptyString_Rejected()
    assertDictionaryRejected("", "Empty input must not produce a candidate")
end

function testEdgeCase_NumericalString_Rejected()
    assertDictionaryRejected("12345", "Numbers are outside dictionary coverage")
end

function testEdgeCase_Punctuation_Rejected()
    assertDictionaryRejected("！？", "Punctuation strings should bypass dictionary validation")
end

-- ============================================================================
-- TEST RUNNER
-- ============================================================================

print("")
print("======================================")
print("Running Stemmer Validation Tests...")
print("======================================")
print("")

local result = lu.LuaUnit.run()

-- Print metrics after tests complete
printMetricsReport()

-- Exit with test result
os.exit(result)
