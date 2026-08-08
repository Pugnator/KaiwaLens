--[[
    Constructions — multi-morpheme grammar pattern recognition (issue #271).

    Names the auxiliary chains that single-token analysis cannot see:
    行かなければならない is tokenized into five morphemes, none of which
    alone means "obligation". This module scans a text span for known
    construction surfaces and returns the matched spans with a name and a
    learner-facing meaning template.

    v1 is surface-based: each construction lists its dictionary form and the
    conjugated/casual variants that actually occur in subtitles. Patterns that
    are too ambiguous as plain substrings (たら, ため, 前に, bare らしい)
    are deliberately absent — they need morpheme-aware matching (phase 2,
    UniDic lattice).

    Matching: at each position the longest variant wins, and matches never
    overlap. Offsets in results are 0-based codepoint indices, matching the
    tokenizer's convention.
]] local utf8 = require("utf8")

local Constructions = {}

-- ── Pattern catalogue ───────────────────────────────────────────────────
-- name: short label; meaning: learner-facing template ({verb} slots kept
-- abstract); variants: surfaces to scan for, most-specific spellings listed
-- explicitly. Order inside the file is irrelevant — the matcher sorts by
-- variant length.
local catalogue = {{
    id = "obligation",
    name = "～なければならない (obligation)",
    meaning = "must do; have to do",
    variants = {"なければならない", "なければなりません", "なければいけない", "なければいけません",
                "なくてはならない", "なくてはいけない", "なくてはいけません", "ないといけない",
                "ないといけません", "ねばならない", "なきゃいけない", "なきゃ"}
}, {
    id = "prohibition",
    name = "～てはいけない (prohibition)",
    meaning = "must not do",
    variants = {"てはいけない", "てはいけません", "ではいけない", "ではいけません", "ちゃいけない",
                "じゃいけない", "てはだめ", "ちゃだめ"}
}, {
    id = "permission",
    name = "～てもいい (permission)",
    meaning = "may do; it is okay to do",
    variants = {"てもいい", "てもいいです", "てもよろしい", "でもいい", "でもいいです", "ても構わない",
                "てもかまわない"}
}, {
    id = "no-obligation",
    name = "～なくてもいい (no obligation)",
    meaning = "do not have to do",
    variants = {"なくてもいい", "なくてもいいです", "なくても構わない", "なくてもかまわない"}
}, {
    id = "completive",
    name = "～てしまう (completion / regret)",
    meaning = "do completely; end up doing (often with regret)",
    variants = {"てしまう", "てしまった", "てしまいます", "てしまいました", "てしまって", "でしまう",
                "でしまった", "でしまいました", "ちゃった", "じゃった", "ちゃいました"}
}, {
    id = "preparatory",
    name = "～ておく (preparation)",
    meaning = "do in advance; leave in a state",
    variants = {"ておく", "ておいた", "ておきます", "ておきました", "ておいて", "でおく", "でおいた",
                "でおいて", "ときます", "といて"}
}, {
    id = "attempt",
    name = "～てみる (try doing)",
    meaning = "try doing and see",
    variants = {"てみる", "てみた", "てみます", "てみました", "てみたい", "てみて", "でみる", "でみた",
                "でみて"}
}, {
    id = "resultative",
    name = "～てある (resulting state)",
    meaning = "has been done (state remains)",
    variants = {"てある", "てあります", "てあった", "であります"}
}, {
    id = "ability",
    name = "～ことができる (ability)",
    meaning = "can do; be able to do",
    variants = {"ことができる", "ことができます", "ことができない", "ことができません", "ことができた",
                "ことができました"}
}, {
    id = "experience",
    name = "～たことがある (experience)",
    meaning = "have done before",
    variants = {"たことがある", "たことがあります", "たことがない", "たことがありません", "だことがある",
                "だことがない"}
}, {
    id = "habitual",
    name = "～ことがある (occasional)",
    meaning = "sometimes does",
    variants = {"ことがある", "ことがあります"}
}, {
    id = "change-of-state",
    name = "～ようになる (change)",
    meaning = "come to do; reach the point where",
    variants = {"ようになる", "ようになった", "ようになります", "ようになりました", "ようになって"}
}, {
    id = "effort",
    name = "～ようにする (effort)",
    meaning = "make an effort to; see to it that",
    variants = {"ようにする", "ようにした", "ようにします", "ようにしている", "ようにしています"}
}, {
    id = "decision",
    name = "～ことにする (decision)",
    meaning = "decide to do",
    variants = {"ことにする", "ことにした", "ことにします", "ことにしました"}
}, {
    id = "arrangement",
    name = "～ことになる (arrangement)",
    meaning = "it has been arranged/decided that",
    variants = {"ことになる", "ことになった", "ことになります", "ことになりました", "ことになっている"}
}, {
    id = "intention",
    name = "～つもりだ (intention)",
    meaning = "intend to do",
    variants = {"つもりだ", "つもりです", "つもりだった", "つもりでした", "つもりはない"}
}, {
    id = "conjecture",
    name = "～かもしれない (possibility)",
    meaning = "might; may possibly",
    variants = {"かもしれない", "かもしれません", "かもしれなかった", "かも知れない"}
}, {
    id = "expectation",
    name = "～はずだ (expectation)",
    meaning = "is supposed to; should be the case",
    variants = {"はずだ", "はずです", "はずだった", "はずがない", "はずはない"}
}, {
    id = "denial",
    name = "～わけではない (partial denial)",
    meaning = "it is not that ...; it does not mean that",
    variants = {"わけではない", "わけではありません", "わけじゃない", "わけがない"}
}, {
    id = "recommendation",
    name = "～たほうがいい (advice)",
    meaning = "had better do",
    variants = {"たほうがいい", "たほうがいいです", "た方がいい", "だほうがいい", "だ方がいい",
                "ないほうがいい", "ない方がいい"}
}, {
    id = "sequence",
    name = "～てから (sequence)",
    meaning = "after doing",
    variants = {"てから", "でから"}
}, {
    id = "without-doing",
    name = "～ずに (without doing)",
    meaning = "without doing",
    variants = {"ずに"}
}, {
    id = "whether",
    name = "～かどうか (whether)",
    meaning = "whether or not",
    variants = {"かどうか"}
}, {
    id = "invitation",
    name = "～ませんか (invitation)",
    meaning = "won't you ...? (invitation)",
    variants = {"ませんか"}
}, {
    id = "conjecture-copula",
    name = "～でしょう / だろう (conjecture)",
    meaning = "probably; I suppose",
    variants = {"でしょう", "だろう"}
}, {
    id = "seems-like",
    name = "～みたいだ (resemblance)",
    meaning = "seems like; looks like",
    variants = {"みたいだ", "みたいです", "みたいな", "みたいに"}
}, {
    id = "just-did",
    name = "～たばかり (recency)",
    meaning = "just did",
    variants = {"たばかり", "だばかり"}
}, {
    id = "in-progress-point",
    name = "～ところだ (point of action)",
    meaning = "about to do / in the middle of / just did",
    variants = {"るところだ", "るところです", "ているところ", "たところだ", "たところです"}
}, -- ── N3-N2 additions ─────────────────────────────────────────────────
{
    id = "hearsay",
    name = "～そうだ (hearsay)",
    meaning = "I hear that ...; reportedly",
    variants = {"そうだ", "そうです"}
}, {
    id = "appearance",
    name = "～そう (looks like)",
    meaning = "looks like; appears about to",
    variants = {"そうな", "そうに", "なさそう", "よさそう"}
}, {
    id = "evidential",
    name = "～らしい (apparently)",
    meaning = "apparently; seems (from indirect evidence)",
    variants = {"らしいです", "らしくない"}
}, {
    id = "unavoidable",
    name = "～ざるを得ない (unavoidable)",
    meaning = "cannot help but do; have no choice but to",
    variants = {"ざるを得ない", "ざるをえない"}
}, {
    id = "while-doing",
    name = "～ながら (simultaneous)",
    meaning = "while doing (two actions at once)",
    variants = {"ながら"}
}, {
    id = "excess",
    name = "～すぎる (excess)",
    meaning = "too much; excessively",
    variants = {"すぎる", "過ぎる", "すぎた", "すぎます"}
}, {
    id = "purpose",
    name = "～ために (purpose/cause)",
    meaning = "in order to; because of",
    variants = {"ために", "ため"}
}, {
    id = "conditional-tara",
    name = "～たら (conditional)",
    meaning = "if/when ... then",
    variants = {"たらどう", "たら良い", "たらいい"}
}, {
    id = "obligation-soft",
    name = "～べき (should)",
    meaning = "should; ought to",
    variants = {"べきだ", "べきです", "べきではない", "べきじゃない"}
}, {
    id = "as-soon-as",
    name = "～たとたん (as soon as)",
    meaning = "the moment that; just as",
    variants = {"たとたん", "た途端"}
}, {
    id = "during",
    name = "～うちに (while)",
    meaning = "while; before the situation changes",
    variants = {"うちに"}
}, {
    id = "regardless",
    name = "～のに (although)",
    meaning = "although; despite",
    variants = {"のに"}
}, {
    id = "only",
    name = "～しかない (nothing but)",
    meaning = "there is nothing but; have only to",
    variants = {"しかない", "しかありません"}
}, {
    id = "tendency",
    name = "～がち (tendency)",
    meaning = "tends to; often does (usually undesirable)",
    variants = {"がちだ", "がちです", "がちな"}
}, {
    id = "middle-of",
    name = "～最中に (in the middle of)",
    meaning = "right in the middle of doing",
    variants = {"最中に", "さいちゅうに"}
}}

-- ── Matcher ─────────────────────────────────────────────────────────────

-- Flattened variant list, longest first, so the most specific surface wins
-- (なくてもいい must beat the てもいい it contains).
local orderedVariants = nil

local function buildOrderedVariants()
    local list = {}
    for _, entry in ipairs(catalogue) do
        for _, variant in ipairs(entry.variants) do
            table.insert(list, {
                surface = variant,
                entry = entry
            })
        end
    end
    table.sort(list, function(a, b)
        if #a.surface ~= #b.surface then
            return #a.surface > #b.surface
        end
        return a.surface < b.surface
    end)
    return list
end

--- Find known grammar constructions in @p text.
--- @return array of { surface, id, name, meaning, from, to } with 0-based
---         codepoint offsets ([from, to) like the tokenizer).
function Constructions.find(text)
    local results = {}
    if type(text) ~= "string" or text == "" then
        return results
    end

    orderedVariants = orderedVariants or buildOrderedVariants()

    local byteLen = #text
    local bytePos = 1
    local cpPos = 0

    while bytePos <= byteLen do
        local matched = nil
        for _, candidate in ipairs(orderedVariants) do
            local surface = candidate.surface
            if bytePos + #surface - 1 <= byteLen and text:sub(bytePos, bytePos + #surface - 1) == surface then
                matched = candidate
                break
            end
        end

        if matched then
            local cpCount = utf8.len(matched.surface)
            table.insert(results, {
                surface = matched.surface,
                id = matched.entry.id,
                name = matched.entry.name,
                meaning = matched.entry.meaning,
                from = cpPos,
                to = cpPos + cpCount
            })
            bytePos = bytePos + #matched.surface
            cpPos = cpPos + cpCount
        else
            local nextPos = utf8.offset(text, 2, bytePos)
            if not nextPos then
                break
            end
            bytePos = nextPos
            cpPos = cpPos + 1
        end
    end

    return results
end

return Constructions
