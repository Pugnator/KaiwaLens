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
    tense = true,
    polarity = true,
    formality = true,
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
        if type(rule) ~= "table" or #rule ~= 4 then
            error(ruleWhere .. " does not have four fields")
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

local function compileTransforms(transforms)
    for index, transform in ipairs(transforms) do
        checkTransform(transform, index)
        local rules = {}
        for _, rule in ipairs(transform.rules) do
            table.insert(rules, {
                suffix_in = rule[1],
                suffix_out = rule[2],
                cond_in = flagsFor(rule[3]),
                cond_out = flagsFor(rule[4])
            })
        end
        local compiled = {
            id = transform.id,
            name = transform.name,
            description = transform.description,
            tense = transform.tense,
            polarity = transform.polarity,
            formality = transform.formality,
            source = transform.source,
            source_note = transform.source_note,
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

--- Deinflect @p text.
--- @return array of { text, conditions, trace, ids } where trace lists the
---         applied transform display names in strip order (outermost suffix
---         first) and ids their stable ids in the same order. The first
---         entry is always the raw text itself.
function Deinflector.deinflect(text)
    if type(text) ~= "string" or text == "" then
        return {}
    end

    local results = {{
        text = text,
        conditions = 0,
        trace = {},
        ids = {}
    }}
    local seen = {} -- conditions -> text -> true, prunes duplicate states

    local index = 1
    while index <= #results and #results < MAX_RESULTS do
        local current = results[index]
        if #current.trace < MAX_TRACE_DEPTH then
            for _, entry in ipairs(rulesFor(current.text, current.conditions)) do
                local transform, rule = entry.transform, entry.rule
                local produced = current.text:sub(1, #current.text - #rule.suffix_in) .. rule.suffix_out
                if #produced > 0 then
                    local seenFor = seen[rule.cond_out]
                    if not seenFor then
                        seenFor = {}
                        seen[rule.cond_out] = seenFor
                    end
                    if not seenFor[produced] then
                        seenFor[produced] = true
                        local trace = {}
                        local ids = {}
                        for _, frame in ipairs(current.trace) do
                            table.insert(trace, frame)
                        end
                        for _, id in ipairs(current.ids) do
                            table.insert(ids, id)
                        end
                        table.insert(trace, transform.name)
                        table.insert(ids, transform.id)
                        table.insert(results, {
                            text = produced,
                            conditions = rule.cond_out,
                            trace = trace,
                            ids = ids
                        })
                    end
                end
            end
        end
        index = index + 1
    end

    return results
end

--- The candidates deinflect(@p text) gives, as {text, conditions} only, in
--- the same order: what a caller that only asks "does any of these
--- validate?" needs (Stemmer.segment, for every prefix of a line). Building
--- each candidate's trace and ids was half of what deinflect cost there.
function Deinflector.candidates(text)
    if type(text) ~= "string" or text == "" then
        return {}
    end

    local results = {{
        text = text,
        conditions = 0,
        depth = 0
    }}
    local seen = {}

    local index = 1
    while index <= #results and #results < MAX_RESULTS do
        local current = results[index]
        if current.depth < MAX_TRACE_DEPTH then
            for _, entry in ipairs(rulesFor(current.text, current.conditions)) do
                local rule = entry.rule
                local produced = current.text:sub(1, #current.text - #rule.suffix_in) .. rule.suffix_out
                if #produced > 0 then
                    local seenFor = seen[rule.cond_out]
                    if not seenFor then
                        seenFor = {}
                        seen[rule.cond_out] = seenFor
                    end
                    if not seenFor[produced] then
                        seenFor[produced] = true
                        table.insert(results, {
                            text = produced,
                            conditions = rule.cond_out,
                            depth = current.depth + 1
                        })
                    end
                end
            end
        end
        index = index + 1
    end

    return results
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
--- otherwise. Replaces the analyzer's search of the English names for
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

--- Human-readable description for a transform display name (for UI cards).
function Deinflector.describe(transformName)
    for _, transform in ipairs(compiledTransforms) do
        if transform.name == transformName then
            return transform.description
        end
    end
    return nil
end

return Deinflector
