-- ============================================================================
-- grammar_corpus.lua — the library behind the corpus test and the report
-- (spec 030).
--
-- Loads the corpus files under tests/data/grammar/ (one per reference book,
-- the shape of specs/030-grammar-corpus/contracts/corpus-format.md),
-- validates them against data-model.md's "Validation", computes each entry's
-- coverage over the engine's Lua paths and compares it with the recorded
-- status. Nothing here writes a corpus file: the tool does that, for a
-- person to commit.
--
-- Used by tests/lua/test_grammar_corpus.lua and tests/lua/grammar_corpus_report.lua
-- through dofile, from the repository root.
-- ============================================================================
local M = {}

M.CORPUS_DIR = "tests/data/grammar"
M.SOURCE_IDS = {"lavrentiev", "kaiser", "makino_tsutsui", "iori", "jamashii"}
M.FREE_TEXT_LIMIT = 200
M.STATUSES = {covered = true, partial = true, none = true}
M.CLASSES = {["v1"] = true, ["v5"] = true, ["vk"] = true, ["vs"] = true, ["adj-i"] = true, ["adj-na"] = true}
M.FAMILY_PATHS = {chain = true, stemmer = true, analyzer = true, card = true}
M.PATTERN_PATHS = {finder = true}
M.FAMILY_FIELDS = {"id", "names", "classes", "formation", "citations", "examples", "engine", "coverage", "confirmed"}
M.PATTERN_FIELDS = {"id", "headword", "kana", "names", "meaning", "attaches_to", "citations", "examples",
                    "catalogue", "coverage", "confirmed"}

local function toSet(list)
    local set = {}
    for _, item in ipairs(list or {}) do
        set[item] = true
    end
    return set
end

local function fileExists(path)
    local f = io.open(path, "r")
    if f then
        f:close()
        return true
    end
    return false
end

-- ── Loading ─────────────────────────────────────────────────────────────

--- Every corpus file in @p dir (default tests/data/grammar), in source order.
--- @return { order = {source ids}, bySource = {id -> the file's table} }
function M.load(dir)
    dir = dir or M.CORPUS_DIR
    local corpus = {order = {}, bySource = {}}
    for _, id in ipairs(M.SOURCE_IDS) do
        local path = dir .. "/" .. id .. ".lua"
        if fileExists(path) then
            local data = dofile(path)
            if type(data) ~= "table" or type(data.source) ~= "table" then
                error(path .. ": does not return a table with a `source`")
            end
            data.families = data.families or {}
            data.patterns = data.patterns or {}
            table.insert(corpus.order, id)
            corpus.bySource[id] = data
        end
    end
    return corpus
end

-- ── Validation (data-model.md, "Validation") ────────────────────────────

local function isDate(value)
    return type(value) == "string" and value:match("^%d%d%d%d%-%d%d%-%d%d$") ~= nil
end

local function isList(value)
    return type(value) == "table"
end

--- The faults in @p corpus, each a string naming file, entry and field.
--- @param engine optional { ruleIds = {...}, patternIds = {...} } (lists);
---        when given, engine.rules / engine.patterns / catalogue ids are
---        checked against them.
function M.validate(corpus, engine)
    local faults = {}
    local ruleIds = engine and engine.ruleIds and toSet(engine.ruleIds) or nil
    local patternIds = engine and engine.patternIds and toSet(engine.patternIds) or nil

    local function fault(where, what)
        table.insert(faults, where .. ": " .. what)
    end

    local function checkText(where, entry, field, required)
        local value = entry[field]
        if value == nil then
            if required then
                fault(where, field .. " is missing")
            end
            return
        end
        if type(value) ~= "string" then
            fault(where, field .. " is not a string")
        elseif value:find("\n", 1, true) then
            fault(where, field .. " holds a line break")
        elseif (utf8.len(value) or #value) > M.FREE_TEXT_LIMIT then
            fault(where, string.format("%s is %d characters; the limit is %d", field, utf8.len(value) or #value,
                M.FREE_TEXT_LIMIT))
        end
    end

    local function checkCitations(where, entry)
        local citations = entry.citations
        if not isList(citations) or #citations == 0 then
            fault(where, "citations: at least one is needed")
            return
        end
        for n, citation in ipairs(citations) do
            if type(citation) ~= "table" then
                fault(where, "citation #" .. n .. " is not a table")
            else
                local data = corpus.bySource[citation.source or ""]
                if not data then
                    fault(where, string.format("citation #%d names an unknown source '%s'", n,
                        tostring(citation.source)))
                else
                    local header = data.source
                    local last = (header.pages or 0) - (header.scan_offset or 0)
                    local page = citation.page
                    if math.type(page) ~= "integer" or page < 1 or page > last then
                        fault(where, string.format("citation #%d: page %s is not within 1..%d of %s", n,
                            tostring(page), last, citation.source))
                    end
                end
            end
        end
    end

    local function checkCoverage(where, entry)
        local coverage = entry.coverage
        if coverage == nil then
            return
        end
        if type(coverage) ~= "table" then
            fault(where, "coverage is not a table")
            return
        end
        if not M.STATUSES[coverage.status] then
            fault(where, "coverage.status '" .. tostring(coverage.status) .. "' is not covered, partial or none")
        end
        if coverage.by ~= nil and not isList(coverage.by) then
            fault(where, "coverage.by is not a list")
        end
        if not isDate(coverage.checked) then
            fault(where, "coverage.checked '" .. tostring(coverage.checked) .. "' is not a date (YYYY-MM-DD)")
        end
    end

    local function checkExamples(where, entry, section)
        local examples = entry.examples
        if not isList(examples) or #examples == 0 then
            fault(where, "examples: at least one is needed")
            return
        end
        local allowed = section == "families" and M.FAMILY_PATHS or M.PATTERN_PATHS
        local classes = toSet(entry.classes)
        local classesSeen = {}
        for n, example in ipairs(examples) do
            local exWhere = where .. " example #" .. n
            if type(example) ~= "table" then
                fault(exWhere, "is not a table")
            else
                if type(example.surface) ~= "string" or example.surface == "" then
                    fault(exWhere, "has no surface")
                end
                if example.origin ~= "read" and example.origin ~= "supplied" then
                    fault(exWhere, "origin '" .. tostring(example.origin) .. "' is not read or supplied")
                end
                if not isList(example.paths) or #example.paths == 0 then
                    fault(exWhere, "paths: at least one is needed")
                else
                    for _, path in ipairs(example.paths) do
                        if not allowed[path] then
                            fault(exWhere, "path '" .. tostring(path) .. "' is not one this section has")
                        end
                    end
                end
                if section == "families" then
                    if type(example.lemma) ~= "string" or example.lemma == "" then
                        fault(exWhere, "has no lemma")
                    end
                    if not classes[example.class] then
                        fault(exWhere, "class '" .. tostring(example.class) .. "' is not one of the family's classes")
                    else
                        classesSeen[example.class] = true
                    end
                end
            end
        end
        if section == "families" then
            for _, class in ipairs(entry.classes or {}) do
                if not classesSeen[class] then
                    fault(where, "no example for class " .. class)
                end
            end
        end
    end

    for _, sourceId in ipairs(corpus.order) do
        local data = corpus.bySource[sourceId]
        local file = sourceId .. ".lua"
        local header = data.source
        for _, field in ipairs({"id", "title", "authors", "year", "publisher", "language", "kind", "pages",
                                "scan_offset", "inventory"}) do
            if header[field] == nil then
                fault(file .. " source", field .. " is missing")
            end
        end
        if header.id ~= sourceId then
            fault(file .. " source", "id '" .. tostring(header.id) .. "' does not match the file")
        end
        for _, section in ipairs({"families", "patterns"}) do
            local entries = data[section]
            local fields = toSet(section == "families" and M.FAMILY_FIELDS or M.PATTERN_FIELDS)
            local seen = {}
            for _, entry in ipairs(entries) do
                if type(entry) ~= "table" or type(entry.id) ~= "string" then
                    fault(file .. " " .. section, "an entry has no id")
                else
                    local where = string.format("%s %s %s", file, section:sub(1, -2), entry.id)
                    if seen[entry.id] then
                        fault(where, "id is given twice")
                    end
                    seen[entry.id] = true
                    for key in pairs(entry) do
                        if not fields[key] then
                            fault(where, "field '" .. tostring(key) .. "' is not in the contract")
                        end
                    end
                    checkCitations(where, entry)
                    checkExamples(where, entry, section)
                    checkCoverage(where, entry)
                    if not isDate(entry.confirmed) then
                        fault(where, "confirmed '" .. tostring(entry.confirmed) .. "' is not a date (YYYY-MM-DD)")
                    end
                    if section == "families" then
                        checkText(where, entry, "formation", true)
                        if not isList(entry.classes) or #entry.classes == 0 then
                            fault(where, "classes: at least one is needed")
                        else
                            for _, class in ipairs(entry.classes) do
                                if not M.CLASSES[class] then
                                    fault(where, "class '" .. tostring(class) .. "' is not one the engine has")
                                end
                            end
                        end
                        if type(entry.names) ~= "table" or next(entry.names) == nil then
                            fault(where, "names: at least the citing source's language is needed")
                        end
                        if type(entry.engine) ~= "table" then
                            fault(where, "engine is missing")
                        else
                            for _, key in ipairs({"rules", "generators", "patterns"}) do
                                if entry.engine[key] ~= nil and not isList(entry.engine[key]) then
                                    fault(where, "engine." .. key .. " is not a list")
                                end
                            end
                            if ruleIds then
                                for _, rule in ipairs(entry.engine.rules or {}) do
                                    if not ruleIds[rule] then
                                        fault(where, "engine.rules names '" .. tostring(rule) ..
                                                  "', which the rule table does not have")
                                    end
                                end
                            end
                            if patternIds then
                                for _, pattern in ipairs(entry.engine.patterns or {}) do
                                    if not patternIds[pattern] then
                                        fault(where, "engine.patterns names '" .. tostring(pattern) ..
                                                  "', which the catalogue does not have")
                                    end
                                end
                            end
                        end
                    else
                        checkText(where, entry, "meaning", true)
                        if type(entry.headword) ~= "string" or entry.headword == "" then
                            fault(where, "headword is missing")
                        end
                        if entry.catalogue ~= nil and not isList(entry.catalogue) then
                            fault(where, "catalogue is not a list")
                        elseif patternIds then
                            for _, pattern in ipairs(entry.catalogue or {}) do
                                if not patternIds[pattern] then
                                    fault(where, "catalogue names '" .. tostring(pattern) ..
                                              "', which the catalogue does not have")
                                end
                            end
                        end
                    end
                end
            end
        end
    end
    return faults
end

--- The citation of an entry, as the report and the failure message print it:
--- "(p. 98, §51)" or "(p. 439, #1727)".
function M.citationText(entry)
    local citation = entry.citations and entry.citations[1]
    if not citation then
        return "(no citation)"
    end
    local parts = {"p. " .. tostring(citation.page)}
    if citation.paragraph ~= nil then
        table.insert(parts, "§" .. tostring(citation.paragraph))
    end
    if citation.entry ~= nil then
        table.insert(parts, "#" .. tostring(citation.entry))
    end
    return "(" .. table.concat(parts, ", ") .. ")"
end

return M
