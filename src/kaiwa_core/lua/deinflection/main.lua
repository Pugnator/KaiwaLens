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

local function compileTransforms(transforms)
    for _, transform in ipairs(transforms) do
        local rules = {}
        for _, rule in ipairs(transform.rules) do
            table.insert(rules, {
                suffix_in = rule[1],
                suffix_out = rule[2],
                cond_in = flagsFor(rule[3]),
                cond_out = flagsFor(rule[4])
            })
        end
        table.insert(compiledTransforms, {
            id = transform.id,
            name = transform.name,
            description = transform.description,
            rules = rules
        })
    end
end

compileConditions(transformsModule.conditions)
compileTransforms(transformsModule.transforms)

-- ── Engine ──────────────────────────────────────────────────────────────

local function endsWith(text, suffix)
    -- Every string ends with the empty suffix. This case must be handled
    -- explicitly: text:sub(-0) is text:sub(0), which Lua evaluates to the
    -- whole string, so the generic path would compare "見せ" == "" and say
    -- no. That silently disabled every zero-suffix rule — notably the bare
    -- continuative-stem rule r("", "る", {masu}, {v1}), which meant a stem
    -- reached by stripping an auxiliary (見せなさい -> 見せ, 食べにくい ->
    -- 食べ) could never be closed back to its dictionary form.
    if suffix == "" then
        return true
    end
    if #suffix > #text then
        return false
    end
    return text:sub(-#suffix) == suffix
end

local function conditionsMatch(current, ruleIn)
    return current == 0 or (current & ruleIn) ~= 0
end

--- Deinflect @p text.
--- @return array of { text, conditions, trace } where trace lists the applied
---         transform display names in strip order (outermost suffix first).
---         The first entry is always the raw text itself.
function Deinflector.deinflect(text)
    if type(text) ~= "string" or text == "" then
        return {}
    end

    local results = {{
        text = text,
        conditions = 0,
        trace = {}
    }}
    local seen = {} -- "text|conditions" -> true, prunes duplicate states

    local index = 1
    while index <= #results and #results < MAX_RESULTS do
        local current = results[index]
        if #current.trace < MAX_TRACE_DEPTH then
            for _, transform in ipairs(compiledTransforms) do
                for _, rule in ipairs(transform.rules) do
                    if conditionsMatch(current.conditions, rule.cond_in) and endsWith(current.text, rule.suffix_in) then
                        local produced = current.text:sub(1, #current.text - #rule.suffix_in) .. rule.suffix_out
                        if #produced > 0 then
                            local key = produced .. "|" .. tostring(rule.cond_out)
                            if not seen[key] then
                                seen[key] = true
                                local trace = {}
                                for _, frame in ipairs(current.trace) do
                                    table.insert(trace, frame)
                                end
                                table.insert(trace, transform.name)
                                table.insert(results, {
                                    text = produced,
                                    conditions = rule.cond_out,
                                    trace = trace
                                })
                            end
                        end
                    end
                end
            end
        end
        index = index + 1
    end

    return results
end

--- Names of dictionary-form conditions matching @p conditions — used by the
--- caller to decide which dictionary POS may validate this candidate.
--- Empty for raw/intermediate states.
function Deinflector.conditionNames(conditions)
    local names = {}
    if conditions == 0 then
        return names
    end
    for name, flags in pairs(dictionaryFormFlags) do
        if (conditions & flags) ~= 0 then
            table.insert(names, name)
        end
    end
    table.sort(names)
    return names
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
