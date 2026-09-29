-- ============================================================================
-- grammar_corpus_report.lua — the coverage report (spec 030, FR-007).
--
-- Reads the corpus files' recorded statuses and prints every source's counts
-- and the not-covered entries in the book's order (the backlog for the rule
-- table and the catalogue). No engine is consulted: the statuses are what the
-- last confirmed run recorded; the tests compute, this reports.
--
-- Run from the repository root: kaiwa_cli --script tests/lua/grammar_corpus_report.lua
-- (grammar_corpus.py report does that). KAIWA_CORPUS_SOURCE limits it to one
-- source. Exit 0 always: the report informs; the tests decide.
-- ============================================================================
local grammarCorpus = dofile("tests/lua/grammar_corpus.lua")

local only = os.getenv("KAIWA_CORPUS_SOURCE")
local corpus = grammarCorpus.load()

print("Grammar corpus, " .. os.date("%Y-%m-%d"))
local backlog = {}
for _, sourceId in ipairs(corpus.order) do
    if not only or only == sourceId then
        local data = corpus.bySource[sourceId]
        for _, section in ipairs({"families", "patterns"}) do
            local counts = {covered = 0, partial = 0, none = 0, unrecorded = 0}
            for _, entry in ipairs(data[section]) do
                local status = entry.coverage and entry.coverage.status or "unrecorded"
                counts[status] = (counts[status] or 0) + 1
                if status ~= "covered" then
                    table.insert(backlog, string.format("  %-40s %-28s %s  %s", sourceId .. ":" .. entry.id,
                        entry.headword or (entry.names and (entry.names.en or entry.names.ru or entry.names.ja)) or "",
                        grammarCorpus.citationText(entry), status))
                end
            end
            local total = #data[section]
            if total > 0 then
                print(string.format("  %-16s %-9s %4d covered %4d partial %4d none %4d unrecorded   (of %d)", sourceId,
                    section, counts.covered, counts.partial, counts.none, counts.unrecorded, total))
            end
        end
    end
end
print("")
print("Not covered, in the book's order:")
for _, line in ipairs(backlog) do
    print(line)
end
if #backlog == 0 then
    print("  (none)")
end
