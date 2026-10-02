--[[
    TextNormalize — orthographic variants for dictionary lookup (issue #289).

    Screen text is not dictionary text. What the OCR hands us has been through a
    subtitle renderer, a manga letterer or a game's font, and carries spelling
    that no lexicographer ever wrote down: すっごーい for すごい, ながーい for
    ながい, ９時 for 9時, decomposed か+゛ for が.

    Every function here produces an *alternative* spelling. None of them is
    applied to the text the user sees, and none replaces the original in a
    lookup: the caller tries the text as written first and only then walks the
    variants. That ordering matters, because the aggressive collapse below is
    wrong for words that legitimately contain っ or a doubled vowel — がっこう
    would become がこう. Those words are found as written, so the wrong variant
    is never reached; it only fires on text that failed outright, where a
    plausible answer beats none.

    Yomitan runs the equivalent set as input preprocessors. We generate variants
    instead of rewriting the query, so a match can always be traced back to the
    spelling that produced it.
]] local utf8 = require("utf8")

local M = {}

-- ── Character classes ───────────────────────────────────────────────────

-- Characters used purely to stretch a sound. Both the sokuon (which doubles
-- the following consonant) and the chouonpu (which lengthens a vowel) get
-- repeated for emphasis in speech bubbles; the wave dashes do the same job in
-- subtitles (そうね～).
local EMPHATIC = {
    ["っ"] = true,
    ["ッ"] = true,
    ["ー"] = true,
    ["〜"] = true, -- U+301C wave dash
    ["～"] = true -- U+FF5E fullwidth tilde
}

-- Small hiragana vowels. In hiragana these are emphatic lengthening (すごぉい);
-- the katakana ones are deliberately absent because there they form real
-- loanword clusters — フェ, ティ, ウォ are spellings, not emphasis.
local SMALL_VOWEL = {
    ["ぁ"] = true,
    ["ぃ"] = true,
    ["ぅ"] = true,
    ["ぇ"] = true,
    ["ぉ"] = true
}

--- Kana that accept a voiced mark, mapped to their voiced form (+1 codepoint
--- for every one of them, in both syllabaries). う/ウ is the exception and is
--- listed explicitly.
local VOICEABLE = {}
local SEMI_VOICEABLE = {}

do
    local voiceable = {"か", "き", "く", "け", "こ", "さ", "し", "す", "せ", "そ", "た", "ち", "つ", "て", "と", "は",
                       "ひ", "ふ", "へ", "ほ", "カ", "キ", "ク", "ケ", "コ", "サ", "シ", "ス", "セ", "ソ", "タ", "チ",
                       "ツ", "テ", "ト", "ハ", "ヒ", "フ", "ヘ", "ホ"}
    for _, ch in ipairs(voiceable) do
        VOICEABLE[ch] = utf8.char(utf8.codepoint(ch) + 1)
    end
    VOICEABLE["う"] = "ゔ"
    VOICEABLE["ウ"] = "ヴ"

    for _, ch in ipairs({"は", "ひ", "ふ", "へ", "ほ", "ハ", "ヒ", "フ", "ヘ", "ホ"}) do
        SEMI_VOICEABLE[ch] = utf8.char(utf8.codepoint(ch) + 2)
    end
end

-- Voiced/semi-voiced marks that can follow a kana. U+3099/U+309A are the
-- combining forms produced by decomposed (NFD) text; U+309B/U+309C are the
-- spacing forms, which OCR emits when it reads the mark as its own glyph.
local VOICED_MARK = {
    [0x3099] = true,
    [0x309B] = true
}
local SEMI_VOICED_MARK = {
    [0x309A] = true,
    [0x309C] = true
}

-- ── Helpers ─────────────────────────────────────────────────────────────

-- The scan asks for the variants of every prefix of a line that is not a
-- word as written (Stemmer.segment), and nearly all of them hold none of the
-- characters a normaliser rewrites. Each normaliser first asks whether its
-- characters occur at all, by their UTF-8 bytes, and answers "nothing
-- changed" at once when they do not; the answers are the same.

-- U+3099..U+309C, the voiced and semi-voiced marks: E3 82 99..9C.
local HAS_VOICED_MARK = "\227\130[\153-\156]"
-- U+FF01..U+FF5D, full-width ASCII but ～: EF BC 81..BF and EF BD 80..9D, and
-- nothing else, so half-width katakana (EF BD A1..) is not asked about.
local HAS_FULLWIDTH_LOW = "\239\188[\129-\191]"
local HAS_FULLWIDTH_HIGH = "\239\189[\128-\157]"
-- U+3000, the ideographic space: E3 80 80.
local HAS_IDEOGRAPHIC_SPACE = "\227\128\128"

-- What collapseEmphatic touches, by bytes: the emphatic characters and the
-- small vowels together (ぁぃぅぇぉっ, ッー, 〜, ～), and the emphatic ones
-- doubled. E3 and EF are lead bytes, so a match starts on a character.
local EMPHATIC_OR_SMALL = {"\227\129[\129\131\133\135\137\163]", "\227\131[\131\188]", "\227\128\156",
                           "\239\189\158"}
local EMPHATIC_DOUBLED = {}
for ch in pairs(EMPHATIC) do
    EMPHATIC_DOUBLED[#EMPHATIC_DOUBLED + 1] = ch .. ch
end
-- One character (a lead byte and its continuation bytes) and the same twice
-- more.
local TRIPLE_RUN = "([\0-\127\194-\244][\128-\191]*)%1%1"

local function hasAny(text, patterns, plain)
    for _, pattern in ipairs(patterns) do
        if text:find(pattern, 1, plain) then
            return true
        end
    end
    return false
end

local function toChars(text)
    local out = {}
    for _, cp in utf8.codes(text) do
        out[#out + 1] = utf8.char(cp)
    end
    return out
end

-- ── Normalisers ─────────────────────────────────────────────────────────

--- Merge a trailing voiced/semi-voiced mark into the kana before it.
--- か + ゛ -> が. Returns nil when nothing changed.
function M.composeVoicedMarks(text)
    if type(text) ~= "string" or text == "" or not text:find(HAS_VOICED_MARK) then
        return nil
    end

    local out = {}
    local changed = false
    for _, cp in utf8.codes(text) do
        local previous = out[#out]
        if VOICED_MARK[cp] and previous and VOICEABLE[previous] then
            out[#out] = VOICEABLE[previous]
            changed = true
        elseif SEMI_VOICED_MARK[cp] and previous and SEMI_VOICEABLE[previous] then
            out[#out] = SEMI_VOICEABLE[previous]
            changed = true
        else
            out[#out + 1] = utf8.char(cp)
        end
    end

    if not changed then
        return nil
    end
    return table.concat(out)
end

--- Fold full-width ASCII and the ideographic space onto their ASCII forms:
--- Ａ -> A, ９ -> 9, ！ -> !. Returns nil when nothing changed.
function M.narrowAlphanumerics(text)
    if type(text) ~= "string" or text == "" then
        return nil
    end
    if not text:find(HAS_FULLWIDTH_LOW) and not text:find(HAS_FULLWIDTH_HIGH) and
        not text:find(HAS_IDEOGRAPHIC_SPACE, 1, true) then
        return nil
    end

    local out = {}
    local changed = false
    for _, cp in utf8.codes(text) do
        -- Not ～ (U+FF5E): it is the wave dash of stretched speech (そうね～),
        -- which collapseEmphatic drops; as ASCII ~ it was dropped by nothing
        -- and そうね～ never became そうね (review, 2026-10-01).
        if cp >= 0xFF01 and cp <= 0xFF5D then
            cp = cp - 0xFEE0
            changed = true
        elseif cp == 0x3000 then
            cp = 0x20
            changed = true
        end
        out[#out + 1] = utf8.char(cp)
    end

    if not changed then
        return nil
    end
    return table.concat(out)
end

--- Shorten runs of repeated characters used for emphasis.
---
--- @param full when false, only over-long runs are trimmed: a run of an
---        emphatic character collapses to one (すっっごーーい -> すっごーい)
---        and a run of three or more identical kana collapses to two
---        (おおおきい -> おおきい, which is the real spelling). Nothing that
---        can occur in ordinary orthography is touched, so this variant is
---        safe to try early.
--- @param full when true, emphasis is removed outright: every emphatic
---        character and small hiragana vowel is dropped (すっごーい -> すごい,
---        ながーい -> ながい, おおきーい -> おおきい). Doubled kana are still
---        left alone, because a doubled vowel is ordinary spelling — collapsing
---        those as well turned おおきーい into おきい and lost the word this
---        level exists to recover. Removing the sokuon is lossy on its own
---        (がっこう would become がこう), so this level still belongs last.
--- @return the collapsed text, or nil when nothing changed.
function M.collapseEmphatic(text, full)
    if type(text) ~= "string" or text == "" then
        return nil
    end

    -- Without a run of three, the walk below keeps every other character
    -- as it is: full mode only drops the emphatic characters and small
    -- vowels, and the conservative one only halves an emphatic pair. The
    -- scan asks this of nearly every prefix of a line (Stemmer.segment), and
    -- っ alone, which is ordinary spelling (行った), changes nothing here.
    if not text:find(TRIPLE_RUN) then
        local out = text
        if full then
            for _, pattern in ipairs(EMPHATIC_OR_SMALL) do
                out = out:gsub(pattern, "")
            end
        elseif hasAny(text, EMPHATIC_DOUBLED, true) then
            for ch in pairs(EMPHATIC) do
                out = out:gsub(ch .. ch, ch)
            end
        end
        if out == text then
            return nil
        end
        return out
    end

    local chars = toChars(text)
    local out = {}
    local changed = false
    local index = 1

    while index <= #chars do
        local ch = chars[index]
        local runEnd = index
        while runEnd < #chars and chars[runEnd + 1] == ch do
            runEnd = runEnd + 1
        end
        local run = runEnd - index + 1

        local keep
        if EMPHATIC[ch] or (full and SMALL_VOWEL[ch]) then
            keep = full and 0 or 1
        else
            keep = math.min(run, 2)
        end

        if keep ~= run then
            changed = true
        end
        for _ = 1, keep do
            out[#out + 1] = ch
        end
        index = runEnd + 1
    end

    if not changed then
        return nil
    end
    return table.concat(out)
end

-- ── Cascade ─────────────────────────────────────────────────────────────

--- Alternative spellings to try when @p text itself is not in the dictionary,
--- ordered least destructive first.
---
--- Each entry is { text = <spelling>, why = <short phrase or nil> }. The
--- phrase explains, in the user's terms, what had to be changed for the match
--- to happen — a lookup that only worked after emphasis was stripped should
--- say so on the card rather than presenting the result as a plain hit (#290).
---
--- The list never contains @p text and never contains duplicates or empty
--- strings, so a caller can walk it without extra checks. It is bounded at
--- four entries: lookups are the expensive part, and every variant beyond a
--- faithful reinterpretation of the same characters is a guess.
--- @p text without its stretch marks: the wave dashes anywhere, and the
--- long mark after a hiragana (なってま～す, すごーい). っ stays, as does
--- katakana's ー, which is spelling (ビール). nil when nothing changed.
function M.dropStretchMarks(text)
    if type(text) ~= "string" or text == "" then
        return nil
    end
    local out = text:gsub("\227\128\156", ""):gsub("\239\189\158", "")
    -- ー (E3 83 BC) after a hiragana (E3 81 81..E3 82 96).
    out = out:gsub("(\227[\129\130][\128-\191])\227\131\188", "%1")
    if out == text or out == "" then
        return nil
    end
    return out
end

function M.variants(text)
    if type(text) ~= "string" or text == "" then
        return {}
    end

    -- Lossless first: composing marks and narrowing width recover characters
    -- that were only ever split or widened by the rendering, so this is the
    -- same word, spelled the way the dictionary spells it.
    local canonical = M.composeVoicedMarks(text) or text
    canonical = M.narrowAlphanumerics(canonical) or canonical

    local out = {}
    local seen = {
        [text] = true
    }

    -- Appended one at a time rather than collected into a table constructor:
    -- a normaliser returns nil when it changed nothing, and {a, nil, c} leaves
    -- a hole that ipairs stops at — which silently dropped the full collapse
    -- whenever the conservative one had nothing to do. That is every ordinary
    -- case: すっごーい has no doubled run, so its only useful variant was the
    -- one being skipped.
    local function offer(variant, why)
        if variant and variant ~= "" and not seen[variant] then
            seen[variant] = true
            out[#out + 1] = {
                text = variant,
                why = why
            }
        end
    end

    -- `why` is shown to the user when a lookup only succeeded because of a
    -- rewrite (#290). Phrased as what was done to the text, not as the name
    -- of the function that did it — "matched after composing the voiced mark"
    -- means something to a learner; "composeVoicedMarks" does not.
    local canonicalWhy = nil
    if canonical ~= text then
        canonicalWhy = "after normalising the spelling"
    end
    offer(canonical, canonicalWhy)
    offer(M.dropStretchMarks(canonical), "after removing stretched emphasis")
    offer(M.collapseEmphatic(canonical, false), "after trimming repeated characters")
    offer(M.collapseEmphatic(canonical, true), "after removing stretched emphasis")
    return out
end

return M
