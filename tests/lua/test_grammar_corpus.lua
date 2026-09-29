-- ============================================================================
-- test_grammar_corpus.lua — the grammar corpus against the engine (spec 030).
--
-- The corpus under tests/data/grammar/ says which forms the reference books
-- describe; this suite says whether the engine covers them. The Lua half:
-- the files are well formed; every family example resolves through the rule
-- chains (and the stemmer, with the dictionary) and every pattern example
-- through the construction finder; each entry's computed status is compared
-- with the one recorded in the file, and a family that stops resolving fails
-- here naming the family, the example and the page. The C++ half
-- (tests/cpp/grammar/tst_grammar_corpus.cc) covers the analyzer and the card.
--
-- Run from the repository root: kaiwa_cli --script tests/lua/test_grammar_corpus.lua
-- Suite `corpus` in tests/lua/suites.txt: the stemmer path needs JMdict and
-- is skipped, with a notice, without it.
-- ============================================================================
local lu = require('LuaUnit')

package.preload["JapaneseTransforms"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/transforms_ja.lua")
end
package.preload["Deinflector"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/main.lua")
end
package.preload["Stemmer"] = function()
    return dofile("src/kaiwa_core/lua/inflection/stemmer.lua")
end
package.preload["Inflector"] = function()
    return dofile("src/kaiwa_core/lua/inflection/main.lua")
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
package.preload["Constructions"] = function()
    return dofile("src/kaiwa_core/lua/grammar/constructions.lua")
end

local deinflector = require("Deinflector")
local constructions = require("Constructions")
local stemmer = require("Stemmer")
local grammarCorpus = dofile("tests/lua/grammar_corpus.lua")

local corpus = grammarCorpus.load()

function test_CorpusFilesAreWellFormed()
    lu.assertTrue(#corpus.order > 0, "no corpus files under " .. grammarCorpus.CORPUS_DIR)
    local faults = grammarCorpus.validate(corpus, {
        ruleIds = deinflector.transformIds(),
        patternIds = constructions.patternIds()
    })
    lu.assertEquals(faults, {})
end

-- Every example through this half's paths; each entry's result against its
-- recorded coverage. A recorded path that stops resolving fails here naming
-- the family, the example and the page; a path that starts resolving is
-- printed as RAISE for `grammar_corpus.py record` to take up.
function test_CoverageHoldsOrRises()
    local dictionary = grammarCorpus.dictionaryAvailable()
    if not dictionary then
        print("NOTICE: JMdict is not available; the stemmer path is skipped for every family")
    end
    local results, regressions, raises, lines = grammarCorpus.computeAll(corpus, {
        deinflector = deinflector,
        stemmer = stemmer,
        constructions = constructions,
        dictionary = dictionary
    })
    print(string.format("%-10s %-42s %-8s %s", "recorded", "entry", "", "this half's paths"))
    for _, line in ipairs(lines) do
        print(line)
    end
    -- What did not resolve, entry by entry, so a gap can be read without
    -- --explain: the backlog for the rule table.
    for _, sourceId in ipairs(corpus.order) do
        for _, section in ipairs({"families", "patterns"}) do
            for _, entry in ipairs(corpus.bySource[sourceId][section]) do
                for _, failure in ipairs(results[sourceId][section][entry.id].failures) do
                    print(string.format("  gap  %s:%s  %s", sourceId, entry.id, failure))
                end
            end
        end
    end
    for _, line in ipairs(raises) do
        print(line)
    end
    local written = grammarCorpus.writeResults(results)
    for _, path in ipairs(written) do
        print("results written to " .. path)
    end
    lu.assertEquals(regressions, {})
end

os.exit(lu.LuaUnit.run())
