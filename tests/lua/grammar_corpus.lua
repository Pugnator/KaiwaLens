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
M.FAMILY_FIELDS = {"id", "names", "classes", "formation", "citations", "differences", "examples", "engine", "coverage",
                   "confirmed"}
M.PATTERN_FIELDS = {"id", "headword", "kana", "names", "meaning", "attaches_to", "citations", "differences",
                    "examples", "catalogue", "coverage", "confirmed"}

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

    -- Where another book says otherwise: its citation, what it says and the
    -- maintainer's choice, each in our words (spec 030, T036).
    local function checkDifferences(where, entry)
        local differences = entry.differences
        if differences == nil then
            return
        end
        if not isList(differences) or #differences == 0 then
            fault(where, "differences: a list with at least one entry, or absent")
            return
        end
        for n, difference in ipairs(differences) do
            if type(difference) ~= "table" then
                fault(where, "difference #" .. n .. " is not a table")
            else
                local data = corpus.bySource[difference.source or ""]
                if not data then
                    fault(where, string.format("difference #%d names an unknown source '%s'", n,
                        tostring(difference.source)))
                else
                    local header = data.source
                    local last = (header.pages or 0) - (header.scan_offset or 0)
                    local page = difference.page
                    if math.type(page) ~= "integer" or page < 1 or page > last then
                        fault(where, string.format("difference #%d: page %s is not within 1..%d of %s", n,
                            tostring(page), last, difference.source))
                    end
                end
                checkText(where .. " difference #" .. n, difference, "says", true)
                checkText(where .. " difference #" .. n, difference, "choice", true)
            end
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
                    checkDifferences(where, entry)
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

-- ── Coverage (contracts/coverage-test.md) ───────────────────────────────
--
-- Each half of the test handles some of the paths an example names: this
-- half `chain`, `stemmer` and `finder`; the C++ half `analyzer` and `card`.
-- A path resolves an entry when it resolves every example that names it.
-- The recorded `coverage.by` lists the paths that resolved the entry at the
-- last confirmed run (and the rule groups the chains used, as "rule:<id>");
-- a recorded path this half now fails is a REGRESSION, a path not recorded
-- that now resolves is a RAISE. `status` follows from `by` against the
-- paths the examples expect: covered (all), partial (some), none.

M.LUA_PATHS = {chain = true, stemmer = true, finder = true}

local function chainReaches(deinflector, surface, lemma, class)
    for _, result in ipairs(deinflector.deinflect(surface)) do
        if result.text == lemma then
            if surface == lemma then
                return true, result.ids
            end
            for _, name in ipairs(deinflector.conditionNames(result.conditions)) do
                if name == class then
                    return true, result.ids
                end
            end
        end
    end
    return false, nil
end

--- Is the dictionary there for the stemmer path? (JMdict answers 食べる.)
function M.dictionaryAvailable()
    local ok, ids = pcall(function()
        return JmdictSearch.IDbyKanji("食べる")
    end)
    return ok and type(ids) == "table" and #ids > 0
end

--- Compute this half's results for one entry.
--- @param engine { deinflector, stemmer, constructions, dictionary = bool }
--- @return { paths = {name -> true|false|"skipped"}, rules = {ids}, failures = {strings} }
function M.computeEntry(entry, section, engine)
    local result = {paths = {}, rules = {}, failures = {}}
    local rulesSeen = {}
    local expected = {}
    for _, example in ipairs(entry.examples or {}) do
        for _, path in ipairs(example.paths or {}) do
            if M.LUA_PATHS[path] then
                expected[path] = true
            end
        end
    end
    for path in pairs(expected) do
        result.paths[path] = true
    end
    for _, example in ipairs(entry.examples or {}) do
        for _, path in ipairs(example.paths or {}) do
            if path == "chain" and section == "families" then
                local ok, ids = chainReaches(engine.deinflector, example.surface, example.lemma, example.class)
                if ok then
                    for _, id in ipairs(ids or {}) do
                        if not rulesSeen[id] then
                            rulesSeen[id] = true
                            table.insert(result.rules, id)
                        end
                    end
                else
                    result.paths.chain = false
                    table.insert(result.failures, string.format("example %s -> %s [%s]  path chain: no chain reaches %s in class %s",
                        example.surface, example.lemma, example.class, example.lemma, example.class))
                end
            elseif path == "stemmer" and section == "families" then
                if not engine.dictionary then
                    result.paths.stemmer = "skipped"
                else
                    local ok, best = pcall(engine.stemmer.getBestPlainForm, example.surface)
                    if not ok or best ~= example.lemma then
                        result.paths.stemmer = false
                        table.insert(result.failures, string.format("example %s -> %s [%s]  path stemmer: best plain form is %s",
                            example.surface, example.lemma, example.class, ok and tostring(best) or ("an error: " .. tostring(best))))
                    end
                end
            elseif path == "finder" and section == "patterns" then
                local wanted = {}
                for _, id in ipairs(entry.catalogue or {}) do
                    wanted[id] = true
                end
                local found = nil
                if next(wanted) ~= nil then
                    local ok, matches = pcall(engine.constructions.find, example.surface)
                    if ok then
                        for _, match in ipairs(matches) do
                            if wanted[match.id] then
                                found = match.id
                                break
                            end
                        end
                    end
                end
                if not found then
                    result.paths.finder = false
                    table.insert(result.failures, string.format("example %s  path finder: %s", example.surface,
                        next(wanted) == nil and "no catalogue pattern is mapped" or
                            ("Constructions.find does not return " .. table.concat(entry.catalogue, " or "))))
                end
            end
        end
    end
    table.sort(result.rules)
    return result
end

--- The status a `by` list implies for an entry: every expected path in it →
--- covered; some → partial; none → none. Expected paths are the union of the
--- examples' paths (all four halves' paths, not only this half's).
function M.statusFor(entry, by)
    local expected, count = {}, 0
    for _, example in ipairs(entry.examples or {}) do
        for _, path in ipairs(example.paths or {}) do
            if not expected[path] then
                expected[path] = true
                count = count + 1
            end
        end
    end
    local have = 0
    local bySet = toSet(by)
    for path in pairs(expected) do
        if bySet[path] then
            have = have + 1
        end
    end
    if count > 0 and have == count then
        return "covered"
    elseif have > 0 then
        return "partial"
    end
    return "none"
end

--- Compare a computed result with the entry's recorded coverage.
--- @return regressions (list of strings), raises (list of strings)
function M.compare(sourceId, entry, computed)
    local recorded = toSet(entry.coverage and entry.coverage.by or {})
    local regressions, raises = {}, {}
    local label = sourceId .. ":" .. entry.id
    for path, value in pairs(computed.paths) do
        if value == false and recorded[path] then
            for _, failure in ipairs(computed.failures) do
                if failure:find("path " .. path, 1, true) then
                    table.insert(regressions, string.format("REGRESSION  %s  %s  %s", label, M.citationText(entry), failure))
                end
            end
        elseif value == true and not recorded[path] then
            table.insert(raises, string.format("RAISE  %s  %s now resolves on path %s", label, M.citationText(entry), path))
        end
    end
    table.sort(regressions)
    table.sort(raises)
    return regressions, raises
end

--- Run this half over the whole corpus.
--- @return results { [sourceId] = { families = {[id] = computed}, patterns = {[id] = computed} } },
---         regressions, raises, lines (one per entry, for the log)
function M.computeAll(corpus, engine)
    local results, regressions, raises, lines = {}, {}, {}, {}
    for _, sourceId in ipairs(corpus.order) do
        local data = corpus.bySource[sourceId]
        results[sourceId] = {families = {}, patterns = {}}
        for _, section in ipairs({"families", "patterns"}) do
            for _, entry in ipairs(data[section]) do
                local computed = M.computeEntry(entry, section, engine)
                results[sourceId][section][entry.id] = computed
                local r, up = M.compare(sourceId, entry, computed)
                for _, line in ipairs(r) do
                    table.insert(regressions, line)
                end
                for _, line in ipairs(up) do
                    table.insert(raises, line)
                end
                local parts = {}
                for _, path in ipairs({"chain", "stemmer", "finder"}) do
                    local value = computed.paths[path]
                    if value ~= nil then
                        table.insert(parts, path .. "=" .. (value == true and "ok" or value == false and "FAIL" or value))
                    end
                end
                local recorded = entry.coverage and entry.coverage.status or "unrecorded"
                table.insert(lines, string.format("%-10s %-42s %-8s %s", recorded, sourceId .. ":" .. entry.id,
                    #computed.rules > 0 and ("rules:" .. table.concat(computed.rules, ",")) or "", table.concat(parts, " ")))
            end
        end
    end
    return results, regressions, raises, lines
end

--- Write this half's results where `grammar_corpus.py record` reads them:
--- tests/data/grammar/third_party/results/<source>.lua (ignored).
function M.writeResults(results, dir, suffix)
    dir = dir or (M.CORPUS_DIR .. "/third_party/results")
    -- cmd's mkdir makes the parents too; POSIX needs -p, and its null device
    -- is not "nul" (2>nul there wrote a file of that name into the checkout).
    if package.config:sub(1, 1) == "\\" then
        os.execute(string.format('mkdir "%s" 2>nul', (dir:gsub("/", "\\"))))
    else
        os.execute(string.format("mkdir -p '%s' 2>/dev/null", dir))
    end
    local written = {}
    for sourceId, sections in pairs(results) do
        local path = string.format("%s/%s%s.lua", dir, sourceId, suffix or "")
        local f = io.open(path, "w")
        if f then
            f:write("-- written by tests/lua/test_grammar_corpus.lua; read by grammar_corpus.py record\nreturn {\n")
            for _, section in ipairs({"families", "patterns"}) do
                f:write("  ", section, " = {\n")
                local ids = {}
                for id in pairs(sections[section]) do
                    table.insert(ids, id)
                end
                table.sort(ids)
                for _, id in ipairs(ids) do
                    local computed = sections[section][id]
                    local paths = {}
                    for _, path in ipairs({"chain", "stemmer", "finder", "analyzer", "card"}) do
                        local value = computed.paths[path]
                        if value ~= nil then
                            table.insert(paths, string.format("%s = %s", path, value == true and "true" or value == false and "false" or '"skipped"'))
                        end
                    end
                    local rules = {}
                    for _, rule in ipairs(computed.rules) do
                        table.insert(rules, string.format("%q", rule))
                    end
                    f:write(string.format("    [%q] = {paths = {%s}, rules = {%s}},\n", id, table.concat(paths, ", "),
                        table.concat(rules, ", ")))
                end
                f:write("  },\n")
            end
            f:write("}\n")
            f:close()
            table.insert(written, path)
        end
    end
    return written
end

-- ── Rule citations (research R10, contracts/coverage-test.md) ───────────

--- Every group of the rule table cites the families it serves, or says why
--- the books have none; every cited family exists, and names the group in
--- its engine.rules (so the mapping holds both ways).
--- @param transformIds  Deinflector.transformIds()
--- @param transformSources  Deinflector.transformSources()
--- @return faults, each naming the group and the citation
function M.checkRuleCitations(corpus, transformIds, transformSources)
    local faults = {}
    for _, id in ipairs(transformIds) do
        local entry = transformSources[id]
        if not entry or (entry.source == nil and entry.source_note == nil) then
            table.insert(faults, string.format("group %s cites no family and has no source_note", id))
        elseif entry.source and #entry.source == 0 and not entry.source_note then
            table.insert(faults, string.format("group %s has an empty source and no source_note", id))
        else
            for _, citation in ipairs(entry.source or {}) do
                local sourceId, familyId = citation:match("^([^:]+):(.+)$")
                local data = sourceId and corpus.bySource[sourceId]
                if not data then
                    table.insert(faults, string.format("group %s cites %s: no corpus file for source '%s'", id,
                        citation, tostring(sourceId)))
                else
                    local family
                    for _, candidate in ipairs(data.families) do
                        if candidate.id == familyId then
                            family = candidate
                        end
                    end
                    if not family then
                        table.insert(faults, string.format("group %s cites %s, which %s.lua does not have", id,
                            citation, sourceId))
                    else
                        local named = false
                        for _, rule in ipairs(family.engine and family.engine.rules or {}) do
                            if rule == id then
                                named = true
                            end
                        end
                        if not named then
                            table.insert(faults, string.format("group %s cites %s, but that family's engine.rules does not name %s",
                                id, citation, id))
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
