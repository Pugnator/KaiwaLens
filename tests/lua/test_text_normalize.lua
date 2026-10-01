-- ============================================================================
-- test_text_normalize.lua — screen-text spelling variants (issue #289).
--
-- Pure string tests: no dictionary required. What matters here is not only
-- that the intended rewrites happen, but that the *ordering* guarantee holds —
-- the destructive collapse must never be produced before the faithful one, and
-- the original spelling must never appear in the variant list, because the
-- caller has already tried it.
--
-- Run from the repository root: kaiwa_cli --script tests/lua/test_text_normalize.lua
-- ============================================================================
local lu = require('LuaUnit')

package.preload["TextNormalize"] = function()
    return dofile("src/kaiwa_core/lua/morphology/text_normalize.lua")
end

local normalize = require("TextNormalize")

-- variants() returns { text = , why = } entries (#290): the phrase explaining
-- what had to change is part of the contract, not decoration.
local function indexOf(list, value)
    for index, entry in ipairs(list) do
        if entry.text == value then
            return index
        end
    end
    return nil
end

local function textsOf(list)
    local out = {}
    for _, entry in ipairs(list) do
        out[#out + 1] = entry.text
    end
    return out
end

local function assertVariantContains(text, expected)
    local variants = normalize.variants(text)
    lu.assertNotIsNil(indexOf(variants, expected),
        string.format("%s should offer the variant %s (got: %s)", text, expected,
            table.concat(textsOf(variants), ", ")))
end

-- ----------------------------------------------------------------------------
-- Voiced marks split off their kana
-- ----------------------------------------------------------------------------
function TestComposeCombiningVoicedMark()
    -- Decomposed (NFD) text: か followed by U+3099.
    lu.assertEquals(normalize.composeVoicedMarks("か" .. utf8.char(0x3099)), "が")
    lu.assertEquals(normalize.composeVoicedMarks("は" .. utf8.char(0x309A)), "ぱ")
    lu.assertEquals(normalize.composeVoicedMarks("シ" .. utf8.char(0x3099)), "ジ")
    lu.assertEquals(normalize.composeVoicedMarks("ウ" .. utf8.char(0x3099)), "ヴ")
end

function TestComposeSpacingVoicedMark()
    -- U+309B/U+309C: the standalone glyphs, which OCR reads as separate marks.
    lu.assertEquals(normalize.composeVoicedMarks("た" .. utf8.char(0x309B) .. "いす" .. utf8.char(0x309B)), "だいず")
    lu.assertEquals(normalize.composeVoicedMarks("ほ" .. utf8.char(0x309C)), "ぽ")
end

function TestComposeLeavesUnmarkableKanaAlone()
    -- A mark after a kana that cannot take one is not a composition error; it
    -- must survive untouched rather than corrupt the character before it.
    lu.assertNil(normalize.composeVoicedMarks("あ" .. utf8.char(0x3099)))
    lu.assertNil(normalize.composeVoicedMarks("か" .. utf8.char(0x309A)))
    lu.assertNil(normalize.composeVoicedMarks("がっこう"))
end

-- ----------------------------------------------------------------------------
-- Width folding
-- ----------------------------------------------------------------------------
function TestNarrowAlphanumerics()
    lu.assertEquals(normalize.narrowAlphanumerics("ＯＬ"), "OL")
    lu.assertEquals(normalize.narrowAlphanumerics("９時"), "9時")
    lu.assertEquals(normalize.narrowAlphanumerics("Ａ！"), "A!")
    lu.assertNil(normalize.narrowAlphanumerics("時間"))
end

-- ----------------------------------------------------------------------------
-- Emphasis
-- ----------------------------------------------------------------------------
function TestCollapseRunsIsConservative()
    -- Over-long runs only: nothing that occurs in ordinary spelling changes.
    lu.assertEquals(normalize.collapseEmphatic("すっっごーーい", false), "すっごーい")
    lu.assertEquals(normalize.collapseEmphatic("おおおきい", false), "おおきい")
    lu.assertEquals(normalize.collapseEmphatic("かわいいいい", false), "かわいい")
    -- Real words are left exactly as they are.
    lu.assertNil(normalize.collapseEmphatic("がっこう", false))
    lu.assertNil(normalize.collapseEmphatic("おおきい", false))
    lu.assertNil(normalize.collapseEmphatic("ながい", false))
end

function TestCollapseFullRemovesEmphasis()
    lu.assertEquals(normalize.collapseEmphatic("すっごーい", true), "すごい")
    lu.assertEquals(normalize.collapseEmphatic("ながーい", true), "ながい")
    lu.assertEquals(normalize.collapseEmphatic("そうね～", true), "そうね")
    lu.assertEquals(normalize.collapseEmphatic("すごぉい", true), "すごい")
    lu.assertEquals(normalize.collapseEmphatic("うれしーー", true), "うれし")
end

function TestCollapseFullKeepsDoubledKana()
    -- おお is spelling, not emphasis. Collapsing it too is what stopped
    -- おおきーい from ever reaching おおきい.
    lu.assertEquals(normalize.collapseEmphatic("おおきーい", true), "おおきい")
    lu.assertNil(normalize.collapseEmphatic("おおきい", true))
    lu.assertNil(normalize.collapseEmphatic("かわいい", true))
end

function TestCollapseFullLeavesKatakanaClustersAlone()
    -- フェ/ティ are spellings, not emphasis: dropping the small vowel would
    -- destroy the loanword. Only the hiragana small vowels are emphatic.
    lu.assertNil(normalize.collapseEmphatic("フェ", true))
    -- The chouonpu goes, the small ィ stays.
    lu.assertEquals(normalize.collapseEmphatic("パーティ", true), "パティ")
end

-- ----------------------------------------------------------------------------
-- The cascade the lookup actually walks
-- ----------------------------------------------------------------------------
function TestVariantsExcludeTheOriginal()
    for _, word in ipairs({"がっこう", "食べる", "おおきい", "時間"}) do
        local variants = normalize.variants(word)
        lu.assertNil(indexOf(variants, word), word .. " must not be offered as its own variant")
    end
end

function TestVariantsAreOrderedLeastDestructiveFirst()
    -- すっっごーーい: the conservative collapse (すっごーい) has to be tried
    -- before the full one (すごい), or a word that only needed its doubled
    -- emphasis trimmed gets resolved by the lossy rule instead.
    local variants = normalize.variants("すっっごーーい")
    local conservative = indexOf(variants, "すっごーい")
    local full = indexOf(variants, "すごい")
    lu.assertNotIsNil(conservative, "conservative collapse missing")
    lu.assertNotIsNil(full, "full collapse missing")
    lu.assertTrue(conservative < full, "conservative collapse must be tried first")
end

function TestVariantsCoverScreenText()
    assertVariantContains("すっごーい", "すごい")
    assertVariantContains("ながーい", "ながい")
    assertVariantContains("か" .. utf8.char(0x3099) .. "っこう", "がっこう")
    assertVariantContains("９時", "9時")
end

-- ～ is stretched speech, not full-width ASCII: narrowed to ~ first, the
-- collapse never saw it and そうね～ had no variant そうね (review,
-- 2026-10-01).
function TestVariantsDropTheWaveDash()
    lu.assertNil(normalize.narrowAlphanumerics("そうね～"))
    local texts = {}
    for _, variant in ipairs(normalize.variants("そうね～")) do
        texts[variant.text] = true
    end
    lu.assertTrue(texts["そうね"])
    lu.assertNil(texts["そうね~"])
end

function TestVariantsAreBoundedAndClean()
    -- The caller pays a dictionary query per variant, so the list stays short,
    -- free of duplicates, and free of empty strings.
    for _, word in ipairs({"すっっごーーい", "おおおおお", "ーーー", "っ", "食べる"}) do
        local variants = normalize.variants(word)
        lu.assertTrue(#variants <= 3, word .. " produced too many variants: " .. #variants)
        local seen = {}
        for _, variant in ipairs(variants) do
            lu.assertNotEquals(variant.text, "", word .. " produced an empty variant")
            lu.assertNil(seen[variant.text], word .. " produced a duplicate variant: " .. variant.text)
            seen[variant.text] = true
        end
    end
end

function TestEmptyAndNonStringInputs()
    lu.assertEquals(#normalize.variants(""), 0)
    lu.assertEquals(#normalize.variants(nil), 0)
    lu.assertEquals(#normalize.variants(42), 0)
    lu.assertNil(normalize.collapseEmphatic(nil, true))
    lu.assertNil(normalize.composeVoicedMarks(""))
    lu.assertNil(normalize.narrowAlphanumerics(nil))
end

function TestVariantsExplainThemselves()
    -- A rewrite the user can see the result of must also be explainable, or
    -- the card shows a match with no account of why it matched (#290).
    for _, word in ipairs({"すっごーい", "かわいいいい", "９時"}) do
        local variants = normalize.variants(word)
        lu.assertTrue(#variants > 0, word .. " produced no variants")
        for _, variant in ipairs(variants) do
            lu.assertEquals(type(variant.text), "string", word .. ": variant has no text")
            lu.assertEquals(type(variant.why), "string",
                string.format("%s -> %s has no explanation", word, variant.text))
            lu.assertNotEquals(variant.why, "", word .. ": explanation is empty")
        end
    end
end

os.exit(lu.LuaUnit.run())
