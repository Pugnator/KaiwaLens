--[[
    Deinflector — composable rule-based deinflection engine (issue #286).

    Replaces suffix-catalog enumeration with rule chaining: each rule strips a
    literal suffix, appends a replacement, and moves the text between
    grammatical states (condition bitmasks). A worklist search applies rules to
    every intermediate result, so arbitrarily deep auxiliary stacks
    (食べさせられていませんでした) resolve through a handful of generic rules
    instead of a pre-enumerated surface list.

    Semantics (mirrors the classic Rikai/Yomitan approach; implementation and
    rule data are original to KaiwaLens):
      * A candidate starts with conditions == 0 ("raw text" — matches any rule).
      * A rule fires when its suffix_in matches the end of the text AND
        (conditions == 0 or conditions & rule.cond_in ~= 0).
      * The produced candidate carries rule.cond_out and an extended trace.
      * A group marked `once` appears at most once in a chain: 見させさせる
        and 見ていている are not forms of 見る (2026-10-02, 10ten's cases).
      * A group marked `whole` fires only on the whole text: the copula's
        だった, ある's ない - forms that are words, not endings.
      * A group marked `scan = false` is a reading, not a reason for the line
        scanner to make a longer word: a candidate reached through such
        groups alone says `weak` (静かに is 静か's, but 元気になる still
        reads 元気 | に | なる).
      * Katakana in the text (走りマス, ヤラレチャッタ) is read through its
        hiragana; a word all in katakana keeps katakana in its results.
      * Results deliberately over-generate; the caller validates candidates
        against the dictionary, gated by the final conditions (see
        Deinflector.conditionNames / stemmer.lua).

    Rule table: require("JapaneseTransforms") — see transforms_ja.lua.
]] local transformsModule = require("JapaneseTransforms")

local Deinflector = {}

local MAX_TRACE_DEPTH = 8
local MAX_RESULTS = 192

-- ── Condition compilation ───────────────────────────────────────────────

local conditionFlags = {} -- name -> integer bitmask
local dictionaryFormFlags = {} -- name -> bitmask, only for isDictionaryForm conditions

local function compileConditions(conditions)
    local nextBit = 0
    local pending = {}
    for name, condition in pairs(conditions) do
        table.insert(pending, {
            name = name,
            condition = condition
        })
    end
    -- Leaf conditions get fresh bits; composite conditions OR their children.
    -- Iterate until fixpoint (children may be declared after parents).
    while #pending > 0 do
        local remaining = {}
        local progressed = false
        for _, entry in ipairs(pending) do
            local sub = entry.condition.subConditions
            if not sub then
                conditionFlags[entry.name] = 1 << nextBit
                nextBit = nextBit + 1
                progressed = true
            else
                local flags = 0
                local ready = true
                for _, childName in ipairs(sub) do
                    local childFlags = conditionFlags[childName]
                    if not childFlags then
                        ready = false
                        break
                    end
                    flags = flags | childFlags
                end
                if ready then
                    conditionFlags[entry.name] = flags
                    progressed = true
                else
                    table.insert(remaining, entry)
                end
            end
        end
        if not progressed then
            error("Deinflector: cycle or missing condition in rule table")
        end
        pending = remaining
    end

    for name, condition in pairs(conditions) do
        if condition.isDictionaryForm then
            dictionaryFormFlags[name] = conditionFlags[name]
        end
    end
end

local function flagsFor(names)
    local flags = 0
    for _, name in ipairs(names) do
        local bits = conditionFlags[name]
        if not bits then
            error("Deinflector: unknown condition '" .. name .. "'")
        end
        flags = flags | bits
    end
    return flags
end

-- ── Transform compilation ───────────────────────────────────────────────

local compiledTransforms = {}
local transformsById = {}

-- The schema every group must satisfy (transforms_ja.lua's header). A
-- violation is an error at load, named by group, so a typo in the table
-- cannot ride into a release as a rule that never fires or a feature the
-- analyzer never sees.
local allowedKeys = {
    id = true,
    name = true,
    description = true,
    rules = true,
    once = true,
    whole = true,
    scan = true,
    tense = true,
    polarity = true,
    formality = true,
    voice = true,
    source = true,
    source_note = true
}
local allowedValues = {
    tense = {
        past = true
    },
    polarity = {
        negative = true
    },
    formality = {
        polite = true
    },
    voice = {
        passive = true,
        causative = true,
        potential = true
    }
}

local function checkTransform(transform, index)
    local where = "Deinflector: transform #" .. index
    if type(transform) ~= "table" then
        error(where .. " is not a table")
    end
    if type(transform.id) ~= "string" or not transform.id:match("^[a-z][a-z0-9_]*$") then
        error(where .. " has no id (lower-case letters, digits and _)")
    end
    where = "Deinflector: transform '" .. transform.id .. "'"
    if transformsById[transform.id] then
        error(where .. " is declared twice")
    end
    if type(transform.name) ~= "string" or transform.name == "" then
        error(where .. " has no name")
    end
    if transform.description ~= nil and type(transform.description) ~= "string" then
        error(where .. ": description is not a string")
    end
    if transform.whole ~= nil and transform.whole ~= true then
        error(where .. ": whole is true or absent")
    end
    if transform.scan ~= nil and transform.scan ~= false then
        error(where .. ": scan is false or absent")
    end
    -- once = true, or the name of a step two groups share (the causative
    -- and the short causative are one step in two shapes).
    if transform.once ~= nil and transform.once ~= true and
        not (type(transform.once) == "string" and transform.once:match("^[a-z][a-z0-9_]*$")) then
        error(where .. ": once is true, a step's name, or absent")
    end
    for key, value in pairs(transform) do
        if not allowedKeys[key] then
            error(where .. ": unknown field '" .. tostring(key) .. "'")
        end
        if allowedValues[key] and not allowedValues[key][value] then
            error(where .. ": " .. key .. " = '" .. tostring(value) .. "' is not a value it can take")
        end
    end
    -- Where the group's forms come from (spec 030, research R10): a list of
    -- corpus family ids, "<source>:<family>", or an empty list with a
    -- source_note saying why the books have none. The shape is checked here;
    -- whether a cited family exists is the corpus test's business, since the
    -- corpus is test data the engine never sees.
    if transform.source ~= nil then
        if type(transform.source) ~= "table" then
            error(where .. ": source is not a list of \"<source>:<family>\" strings")
        end
        for _, citation in ipairs(transform.source) do
            if type(citation) ~= "string" or not citation:match("^[a-z][a-z0-9_]*:[a-z][a-z0-9_]*$") then
                error(where .. ": source entry '" .. tostring(citation) ..
                          "' is not of the form <source>:<family> (lower-case letters, digits and _)")
            end
        end
        if #transform.source == 0 and type(transform.source_note) ~= "string" then
            error(where .. ": an empty source needs a source_note saying why the books have no such family")
        end
    end
    if transform.source_note ~= nil and (type(transform.source_note) ~= "string" or transform.source_note == "") then
        error(where .. ": source_note is not a string")
    end
    if type(transform.rules) ~= "table" or #transform.rules == 0 then
        error(where .. " has no rules")
    end
    for ruleIndex, rule in ipairs(transform.rules) do
        local ruleWhere = where .. ", rule #" .. ruleIndex
        if type(rule) ~= "table" or (#rule ~= 4 and #rule ~= 5) then
            error(ruleWhere .. " does not have four fields (and an optional fifth)")
        end
        -- The fifth: endings the rule's result may not have (行く's て is
        -- 行って, so ～いて never comes back to ～いく); ^ before one makes it
        -- a whole word the result may not be.
        if rule[5] ~= nil then
            if type(rule[5]) ~= "table" or #rule[5] == 0 then
                error(ruleWhere .. ": the fifth field lists the endings its result may not have")
            end
            for _, ending in ipairs(rule[5]) do
                if type(ending) ~= "string" or ending == "" then
                    error(ruleWhere .. ": an ending in the fifth field is not a string")
                end
            end
        end
        if type(rule[1]) ~= "string" or type(rule[2]) ~= "string" then
            error(ruleWhere .. ": the suffixes are not strings")
        end
        if type(rule[3]) ~= "table" or type(rule[4]) ~= "table" or #rule[4] == 0 then
            error(ruleWhere .. ": conditions are lists of names, and a rule must lead to a state")
        end
        for _, name in ipairs(rule[3]) do
            if not conditionFlags[name] then
                error(ruleWhere .. ": unknown condition '" .. tostring(name) .. "'")
            end
        end
        for _, name in ipairs(rule[4]) do
            if not conditionFlags[name] then
                error(ruleWhere .. ": unknown condition '" .. tostring(name) .. "'")
            end
        end
    end
end

local onceBits = 0 -- steps marked `once`, one bit each
local onceBitByStep = {}

local function compileTransforms(transforms)
    for index, transform in ipairs(transforms) do
        checkTransform(transform, index)
        local onceBit = 0
        if transform.once then
            local step = transform.once == true and transform.id or transform.once
            onceBit = onceBitByStep[step]
            if not onceBit then
                onceBits = onceBits + 1
                if onceBits > 62 then
                    error("Deinflector: more than 62 steps marked once")
                end
                onceBit = 1 << (onceBits - 1)
                onceBitByStep[step] = onceBit
            end
        end
        local rules = {}
        for _, rule in ipairs(transform.rules) do
            table.insert(rules, {
                suffix_in = rule[1],
                suffix_out = rule[2],
                cond_in = flagsFor(rule[3]),
                cond_out = flagsFor(rule[4]),
                never = rule[5]
            })
        end
        local compiled = {
            id = transform.id,
            name = transform.name,
            description = transform.description,
            tense = transform.tense,
            polarity = transform.polarity,
            formality = transform.formality,
            voice = transform.voice,
            source = transform.source,
            source_note = transform.source_note,
            once = onceBit,
            whole = transform.whole == true,
            weak = transform.scan == false,
            rules = rules
        }
        table.insert(compiledTransforms, compiled)
        transformsById[transform.id] = compiled
    end
end

compileConditions(transformsModule.conditions)
compileTransforms(transformsModule.transforms)

-- Every rule by the suffix it strips, each with its place in the table, and
-- the byte lengths those suffixes come in. deinflect() asks the index for
-- the text's own endings rather than testing every rule against the text:
-- the scan deinflects every prefix of a line (Stemmer.segment), and testing
-- each of the table's rules on each state was most of what a line cost.
-- Matches are taken in table order, so the results are the same.
local rulesBySuffix = {} -- suffix_in -> array of {order, transform, rule}
local suffixLengths = {} -- distinct #suffix_in, ascending
do
    local order, lengths = 0, {}
    for _, transform in ipairs(compiledTransforms) do
        for _, rule in ipairs(transform.rules) do
            order = order + 1
            local list = rulesBySuffix[rule.suffix_in]
            if not list then
                list = {}
                rulesBySuffix[rule.suffix_in] = list
            end
            table.insert(list, {order = order, transform = transform, rule = rule})
            lengths[#rule.suffix_in] = true
        end
    end
    for length in pairs(lengths) do
        table.insert(suffixLengths, length)
    end
    table.sort(suffixLengths, function(a, b)
        return a > b
    end)
end

-- When a text ends with two rule suffixes, the shorter ends the longer. So
-- the rules that can fire on a text are those of every suffix that ends the
-- longest suffix it ends with: one list per suffix, made here in table
-- order, and filtered by conditions once per condition set (rulesFor).
local rulesEnding = {} -- suffix_in -> array of entries, in table order
do
    for suffix in pairs(rulesBySuffix) do
        local list = {}
        for other, entries in pairs(rulesBySuffix) do
            if #other <= #suffix and (other == "" or suffix:sub(-#other) == other) then
                for _, entry in ipairs(entries) do
                    table.insert(list, entry)
                end
            end
        end
        table.sort(list, function(a, b)
            return a.order < b.order
        end)
        rulesEnding[suffix] = list
    end
end
local rulesEndingFor = {} -- suffix_in -> conditions -> the entries that fire

-- ── Engine ──────────────────────────────────────────────────────────────

local function conditionsMatch(current, ruleIn)
    return current == 0 or (current & ruleIn) ~= 0
end

local NO_RULES = {}

--- The rules whose suffix @p text ends with and whose conditions @p
--- conditions meets, in table order. Shared and cached: read, never change.
local function rulesFor(text, conditions)
    local longest
    for _, length in ipairs(suffixLengths) do
        -- Every string ends with the empty suffix, and it must be asked for
        -- explicitly: text:sub(-0) is the whole string. Missing it once
        -- disabled every zero-suffix rule, notably the bare continuative
        -- stem r("", "る", {masu}, {v1}), so 見せなさい -> 見せ could never
        -- close back to 見せる.
        if length <= #text then
            local suffix = length == 0 and "" or text:sub(-length)
            if rulesBySuffix[suffix] then
                longest = suffix
                break
            end
        end
    end
    if not longest then
        return NO_RULES
    end
    local byConditions = rulesEndingFor[longest]
    if not byConditions then
        byConditions = {}
        rulesEndingFor[longest] = byConditions
    end
    local fire = byConditions[conditions]
    if not fire then
        fire = {}
        for _, entry in ipairs(rulesEnding[longest]) do
            if conditionsMatch(conditions, entry.rule.cond_in) then
                table.insert(fire, entry)
            end
        end
        byConditions[conditions] = fire
    end
    return fire
end

--- Whether @p entry may fire on @p current: a `whole` group only on the
--- whole text, a `once` group only if the chain has not used it.
local function mayFire(entry, current)
    local transform = entry.transform
    if transform.whole and #current.text ~= #entry.rule.suffix_in then
        return false
    end
    return (current.used & transform.once) == 0
end

--- Whether @p produced ends with one of the endings @p rule may not give,
--- or is one of the words it may not give (an entry starting with ^).
local function forbidden(rule, produced)
    if rule.never then
        for _, ending in ipairs(rule.never) do
            if ending:sub(1, 1) == "^" then
                if produced == ending:sub(2) then
                    return true
                end
            elseif #produced >= #ending and produced:sub(-#ending) == ending then
                return true
            end
        end
    end
    return false
end

--- The worklist search behind deinflect and candidates. @p withTrace keeps
--- each candidate's trace and ids (deinflect); without it, depth only.
local function walk(text, withTrace)
    local results = {{
        text = text,
        conditions = 0,
        used = 0,
        depth = 0,
        trace = withTrace and {} or nil,
        ids = withTrace and {} or nil
    }}
    -- conditions -> used groups -> text -> true: prunes duplicate states. The
    -- used set is part of the state: the same text reached through a `once`
    -- group can go on where the other path cannot.
    local seen = {}

    local index = 1
    while index <= #results and #results < MAX_RESULTS do
        local current = results[index]
        if current.depth < MAX_TRACE_DEPTH then
            for _, entry in ipairs(rulesFor(current.text, current.conditions)) do
                if mayFire(entry, current) then
                    local transform, rule = entry.transform, entry.rule
                    local produced = current.text:sub(1, #current.text - #rule.suffix_in) .. rule.suffix_out
                    if #produced > 0 and not forbidden(rule, produced) then
                        local used = current.used | transform.once
                        local byUsed = seen[rule.cond_out]
                        if not byUsed then
                            byUsed = {}
                            seen[rule.cond_out] = byUsed
                        end
                        local seenFor = byUsed[used]
                        if not seenFor then
                            seenFor = {}
                            byUsed[used] = seenFor
                        end
                        if not seenFor[produced] then
                            seenFor[produced] = true
                            local result = {
                                text = produced,
                                conditions = rule.cond_out,
                                used = used,
                                depth = current.depth + 1,
                                -- Reached through scan = false groups alone.
                                weak = (current.depth == 0 or current.weak) and transform.weak
                            }
                            if withTrace then
                                local trace, ids = {}, {}
                                for _, frame in ipairs(current.trace) do
                                    table.insert(trace, frame)
                                end
                                for _, id in ipairs(current.ids) do
                                    table.insert(ids, id)
                                end
                                table.insert(trace, transform.name)
                                table.insert(ids, transform.id)
                                result.trace, result.ids = trace, ids
                            end
                            table.insert(results, result)
                        end
                    end
                end
            end
        end
        index = index + 1
    end
    return results
end

-- ── Katakana ────────────────────────────────────────────────────────────
-- The rules are written in hiragana. Text with katakana in it (走りマス,
-- 走ッた, ヤラレチャッタ) is also read in hiragana; a word written all in
-- katakana gets its results back in katakana as well (ヤラレチャッタ -> ヤル).
local function codepoints(text)
    local ok, list = pcall(function()
        local out = {}
        for _, cp in utf8.codes(text) do
            out[#out + 1] = cp
        end
        return out
    end)
    return ok and list or nil
end

local function isKatakana(cp)
    return cp >= 0x30A1 and cp <= 0x30F6
end

--- @return the text in hiragana, or nil when it has no katakana;
---         whether every character is katakana (or the long mark).
local function hiraganaOf(text)
    local cps = codepoints(text)
    if not cps then
        return nil, false
    end
    local any, all = false, true
    local out = {}
    for i, cp in ipairs(cps) do
        if isKatakana(cp) then
            any = true
            out[i] = utf8.char(cp - 0x60)
        else
            if cp ~= 0x30FC then
                all = false
            end
            out[i] = utf8.char(cp)
        end
    end
    if not any then
        return nil, false
    end
    return table.concat(out), all
end

local function katakanaOf(text)
    local cps = codepoints(text)
    if not cps then
        return text
    end
    local out = {}
    for i, cp in ipairs(cps) do
        out[i] = utf8.char((cp >= 0x3041 and cp <= 0x3096) and cp + 0x60 or cp)
    end
    return table.concat(out)
end

--- @p result's text with the part it shares with @p folded put back as
--- @p original wrote it: ハチキレてしまう -> はちきれる -> ハチキレる.
local function restoredStem(original, folded, text)
    local o, f, t = codepoints(original), codepoints(folded), codepoints(text)
    if not (o and f and t) then
        return nil
    end
    local out, i = {}, 1
    while i <= #t and i <= #f and t[i] == f[i] do
        out[i] = utf8.char(o[i])
        i = i + 1
    end
    for j = i, #t do
        out[j] = utf8.char(t[j])
    end
    return table.concat(out), i - 1
end

--- Whether the first @p count characters of @p text are all katakana.
local function stemIsKatakana(text, count)
    local cps = codepoints(text)
    if not cps then
        return false
    end
    for i = 1, math.min(count, #cps) do
        if not isKatakana(cps[i]) and cps[i] ~= 0x30FC then
            return false
        end
    end
    return true
end

local function withText(result, text)
    local again = {}
    for key, value in pairs(result) do
        again[key] = value
    end
    again.text = text
    return again
end

--- walk(@p text), and when it has katakana, the walk of its hiragana after
--- it: each result also with its stem as written, and all in katakana when
--- the stem was (ヤラレチャッタ -> ヤル, ハチキレてしまう -> ハチキレル).
local function walkAll(text, withTrace)
    local results = walk(text, withTrace)
    local hiragana, allKatakana = hiraganaOf(text)
    if hiragana then
        for _, result in ipairs(walk(hiragana, withTrace)) do
            table.insert(results, result)
            local restored, kept = restoredStem(text, hiragana, result.text)
            if restored and restored ~= result.text then
                table.insert(results, withText(result, restored))
            end
            if allKatakana or (kept and kept > 0 and stemIsKatakana(text, kept)) then
                local katakana = katakanaOf(result.text)
                if katakana ~= restored then
                    table.insert(results, withText(result, katakana))
                end
            end
        end
    end
    return results
end

--- Deinflect @p text.
--- @return array of { text, conditions, trace, ids } where trace lists the
---         applied transform display names in strip order (outermost suffix
---         first) and ids their stable ids in the same order. The first
---         entry is always the raw text itself.
function Deinflector.deinflect(text)
    if type(text) ~= "string" or text == "" then
        return {}
    end
    return walkAll(text, true)
end

--- The candidates deinflect(@p text) gives, as {text, conditions} only, in
--- the same order: what a caller that only asks "does any of these
--- validate?" needs (Stemmer.segment, for every prefix of a line). Building
--- each candidate's trace and ids was half of what deinflect cost there.
function Deinflector.candidates(text)
    if type(text) ~= "string" or text == "" then
        return {}
    end
    return walkAll(text, false)
end

local namesByConditions = {}

--- Names of dictionary-form conditions matching @p conditions — used by the
--- caller to decide which dictionary POS may validate this candidate.
--- Empty for raw/intermediate states. A handful of condition sets ever
--- occur, so each list is made once: shared, read it, never change it.
function Deinflector.conditionNames(conditions)
    local names = namesByConditions[conditions]
    if names then
        return names
    end
    names = {}
    if conditions ~= 0 then
        for name, flags in pairs(dictionaryFormFlags) do
            if (conditions & flags) ~= 0 then
                table.insert(names, name)
            end
        end
        table.sort(names)
    end
    namesByConditions[conditions] = names
    return names
end

--- The grammar a chain carries, from its groups' data: the tense, polarity
--- and formality of the form, with the defaults where no group says
--- otherwise, and its voice (passive, causative, potential) when a group
--- gives one; an active form has none. Replaces the analyzer's search of the English names for
--- "past", "negative" and "polite" (GRAMMAR-CPP-SWEEP 2026-09-29, finding 3).
function Deinflector.features(ids)
    local features = {
        tense = "present",
        polarity = "positive",
        formality = "plain"
    }
    for _, id in ipairs(ids or {}) do
        local transform = transformsById[id]
        if transform then
            features.tense = transform.tense or features.tense
            features.polarity = transform.polarity or features.polarity
            features.formality = transform.formality or features.formality
            features.voice = transform.voice or features.voice
        end
    end
    return features
end

--- Every group's id, sorted: what a coverage test has to prove.
function Deinflector.transformIds()
    local ids = {}
    for _, transform in ipairs(compiledTransforms) do
        table.insert(ids, transform.id)
    end
    table.sort(ids)
    return ids
end

--- What each group cites (spec 030): id -> { source = {"<source>:<family>", …},
--- source_note = "…" or nil }. Groups that cite nothing are absent, so the
--- corpus test can name them.
function Deinflector.transformSources()
    local sources = {}
    for _, transform in ipairs(compiledTransforms) do
        if transform.source ~= nil or transform.source_note ~= nil then
            sources[transform.id] = {
                source = transform.source,
                source_note = transform.source_note
            }
        end
    end
    return sources
end

return Deinflector
