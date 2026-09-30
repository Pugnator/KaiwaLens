-- ============================================================================
-- grammar_corpus_cases.lua — generates tests/data/grammar/cases.lua, the
-- corpus's own case list (spec 030, research R11, FR-012a).
--
-- For every family the rule chains cover (its recorded coverage names the
-- chain path), every class it applies to and every lemma of our fixed set
-- for that class, each of the family's generators (the inflector methods it
-- names) produces a surface; the family's own examples are added as they
-- stand. Each case is then run through the rule chains and kept only when
-- the chain reaches its lemma in its class: the list is what the engine
-- resolves today, and a rule change that loses one fails test_deinflect's
-- test_CorpusCases. The generated forms that did not resolve are written to
-- third_party/results/cases-dropped.txt (ignored) as the rule table's
-- backlog; they are not lost, only not asserted.
--
-- Run from the repository root (grammar_corpus.py cases does):
--   kaiwa_cli --script tests/lua/grammar_corpus_cases.lua
-- Needs the dictionary: the inflectors confirm a lemma's class through JMdict.
-- ============================================================================
package.preload["JapaneseTransforms"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/transforms_ja.lua")
end
package.preload["Deinflector"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/main.lua")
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
    return dofile("src/kaiwa_core/lua/inflection/adjective_i.lua")
end
package.preload["NaAdjectiveInflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/adjective_na.lua")
end

local deinflector = require("Deinflector")
local grammarCorpus = dofile("tests/lua/grammar_corpus.lua")

local OUT = "tests/data/grammar/cases.lua"
local DROPPED = "tests/data/grammar/third_party/results/cases-dropped.txt"

-- Our own lemmas per class (research R11).
local LEMMAS = {
    ["v1"] = {"食べる", "見る"},
    ["v5"] = {"書く", "読む", "話す", "待つ", "死ぬ", "遊ぶ", "買う", "泳ぐ"},
    ["vs"] = {"する", "勉強する"},
    ["vk"] = {"来る"},
    ["adj-i"] = {"高い", "いい"},
    ["adj-na"] = {"静か"}
}

local inflectors = {
    ["v1"] = require("IchidanInflector"),
    ["v5"] = require("GodanInflector"),
    ["vs"] = require("IrregularInflector"),
    ["vk"] = require("IrregularInflector"),
    ["adj-i"] = require("IAdjectiveInflector"),
    ["adj-na"] = require("NaAdjectiveInflector")
}

--- An inflector for @p lemma of @p class, and the prefix to put before its
--- forms (the noun of a noun + する compound, which the irregular inflector
--- does not know).
local function inflectorFor(class, lemma)
    local module = inflectors[class]
    local ok, inflector = pcall(function()
        return module:new(lemma)
    end)
    if ok and inflector then
        return inflector, ""
    end
    if class == "vs" and lemma ~= "する" and lemma:sub(-#"する") == "する" then
        local base = pcall(function()
            return module:new("する")
        end) and module:new("する")
        if base then
            return base, lemma:sub(1, -#"する" - 1)
        end
    end
    return nil, ""
end

local function reaches(surface, lemma, class)
    for _, result in ipairs(deinflector.deinflect(surface)) do
        if result.text == lemma then
            if surface == lemma then
                return true
            end
            for _, name in ipairs(deinflector.conditionNames(result.conditions)) do
                if name == class then
                    return true
                end
            end
        end
    end
    return false
end

local corpus = grammarCorpus.load()
local cases, seen, dropped = {}, {}, {}
local generated, noMethod = 0, {}

local function add(family, surface, lemma, class, origin)
    if type(surface) ~= "string" or surface == "" then
        return
    end
    local key = family .. "|" .. surface .. "|" .. lemma .. "|" .. class
    if seen[key] then
        return
    end
    seen[key] = true
    if reaches(surface, lemma, class) then
        table.insert(cases, {family = family, surface = surface, lemma = lemma, class = class})
    else
        table.insert(dropped, string.format("%s\t%s\t%s\t%s\t%s", family, surface, lemma, class, origin))
    end
end

for _, sourceId in ipairs(corpus.order) do
    for _, family in ipairs(corpus.bySource[sourceId].families) do
        local covered = false
        for _, path in ipairs(family.coverage and family.coverage.by or {}) do
            if path == "chain" then
                covered = true
            end
        end
        if covered then
            local label = sourceId .. ":" .. family.id
            for _, example in ipairs(family.examples or {}) do
                add(label, example.surface, example.lemma, example.class, "example")
            end
            for _, class in ipairs(family.classes or {}) do
                for _, lemma in ipairs(LEMMAS[class] or {}) do
                    local inflector, prefix = inflectorFor(class, lemma)
                    if inflector then
                        for _, method in ipairs(family.engine and family.engine.generators or {}) do
                            if type(inflector[method]) == "function" then
                                local ok, form = pcall(inflector[method], inflector)
                                if ok and type(form) == "string" and form ~= "" then
                                    generated = generated + 1
                                    add(label, prefix .. form, lemma, class, method)
                                end
                            else
                                noMethod[class .. ":" .. method] = true
                            end
                        end
                    end
                end
            end
        end
    end
end

table.sort(cases, function(a, b)
    if a.family ~= b.family then
        return a.family < b.family
    end
    return a.surface < b.surface
end)

local function q(text)
    return '"' .. text:gsub("\\", "\\\\"):gsub('"', '\\"') .. '"'
end

local out = assert(io.open(OUT, "wb"))
out:write("-- tests/data/grammar/cases.lua: the corpus's own case list (spec 030, research R11).\n")
out:write("-- Generated by tests/lua/grammar_corpus_cases.lua (grammar_corpus.py cases) from the\n")
out:write("-- families the rule chains cover, over our own lemmas; run by test_deinflect.lua's\n")
out:write("-- test_CorpusCases. Regenerate, never edit: a diff here is a change in what resolves.\n")
out:write("return {\n")
for _, case in ipairs(cases) do
    out:write(string.format("  {family = %s, surface = %s, lemma = %s, class = %s},\n", q(case.family), q(case.surface),
        q(case.lemma), q(case.class)))
end
out:write("}\n")
out:close()

-- cmd's mkdir makes the parents too; POSIX needs -p and /dev/null.
if package.config:sub(1, 1) == "\\" then
    os.execute('mkdir "tests\\data\\grammar\\third_party\\results" 2>nul')
else
    os.execute("mkdir -p tests/data/grammar/third_party/results 2>/dev/null")
end
local drop = io.open(DROPPED, "wb")
if drop then
    drop:write("family\tsurface\tlemma\tclass\torigin\n")
    for _, line in ipairs(dropped) do
        drop:write(line, "\n")
    end
    drop:close()
end

local missing = {}
for key in pairs(noMethod) do
    table.insert(missing, key)
end
table.sort(missing)
print(string.format("cases: %d written to %s (%d generated forms, %d of all candidates did not resolve -> %s)", #cases,
    OUT, generated, #dropped, DROPPED))
if #missing > 0 then
    print("generators the inflector of the class does not have: " .. table.concat(missing, ", "))
end
