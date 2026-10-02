-- ============================================================================
-- test_conjugation_tables.lua - inflection/conjugation_tables.lua, rule by
-- rule (AGENTS.md: every language rule is a Lua entry proven by a case).
--
-- The word classes, the analyzer's rows and the card's label rule moved here
-- from C++ on 2026-09-30. tests/cpp/grammar/tst_conjugation_tables.cc holds
-- the analyzer to these tables; this suite holds the tables to themselves:
-- each rule answers as it says, every row names a method its class's
-- inflectors have, and a malformed entry is refused when the module loads.
-- ============================================================================
local lu = require('LuaUnit')

-- The sources, not the embedded bytecode: this suite checks the file.
package.loaded["ConjugationTables"] = nil
package.loaded["InflectionForms"] = nil
package.preload["InflectionForms"] = function()
    return dofile("src/kaiwa_core/lua/inflection/forms.lua")
end
package.preload["ConjugationTables"] = function()
    return dofile("src/kaiwa_core/lua/inflection/conjugation_tables.lua")
end

local tables = require("ConjugationTables")

local function labels(rows)
    local out = {}
    for i, row in ipairs(rows) do
        out[i] = row.label
    end
    return out
end

function test_VerbTableNamesItsRows()
    lu.assertEquals(labels(tables.rows("verb", "table")),
        {"dictionary form", "plain past", "plain negative", "past negative", "polite present", "te-form",
         "potential", "passive", "causative"})
end

function test_AdjectiveTablesNameTheTenseGridByTenseAlone()
    lu.assertEquals(labels(tables.rows("adjective", "table")),
        {"present", "past", "negative", "past negative", "polite present", "te-form", "adverbial"})
    -- The na-adjective's adverbial row is its own form, not the te-form again.
    local rows = tables.rows("adjective", "table")
    lu.assertEquals(rows[7].method, "adverbialForm")
    lu.assertEquals(labels(tables.rows("i_adjective", "table")),
        {"present", "past", "negative", "past negative", "te-form", "adverbial"})
end

-- A detect row carries the grammar of its form, from forms.lua unless the
-- row gives its own; the first row is the dictionary form.
function test_DetectRowsCarryTheirGrammar()
    local rows = tables.rows("verb", "detect")
    lu.assertEquals(rows[1].method, "presentSimpleForm")
    lu.assertTrue(rows[1].dictionary)
    lu.assertEquals(rows[1].label, "dictionary form")
    for _, row in ipairs(rows) do
        if row.method == "pastSimpleNegativeForm" then
            lu.assertEquals({row.tense, row.polarity, row.formality, row.label},
                {"past", "negative", "plain", "plain past negative"})
            lu.assertFalse(row.dictionary)
        end
    end
    -- adverbialForm is an adjective's method; forms.lua lists verbs' only.
    local adverbial
    for _, row in ipairs(tables.rows("i_adjective", "detect")) do
        if row.method == "adverbialForm" then
            adverbial = row
        end
    end
    lu.assertNotIsNil(adverbial)
    lu.assertEquals({adverbial.tense, adverbial.polarity, adverbial.formality, adverbial.label},
        {"present", "positive", "plain", "adverbial"})
end

function test_UnknownClassOrPurposeHasNoRows()
    lu.assertEquals(tables.rows("noun", "table"), {})
    lu.assertEquals(tables.rows("verb", "nothing"), {})
    lu.assertEquals(tables.rows(nil, nil), {})
end

function test_ClassOfReadsThePartOfSpeech()
    lu.assertEquals(tables.classOf("Ichidan verb").class, "verb")
    -- A verb conjugates by the class the dictionary gave it; only a verb of
    -- unknown class guesses (ichidan first, then godan).
    lu.assertEquals(tables.classOf("Ichidan verb").inflectors, {"ichidan"})
    lu.assertEquals(tables.classOf("Godan verb").inflectors, {"godan"})
    lu.assertEquals(tables.classOf("Irregular verb").inflectors, {"irregular", "any"})
    lu.assertEquals(tables.classOf("Verb").inflectors, {"any"})
    lu.assertEquals(tables.classOf("Na-adjective").inflectors, {"adjective"})
    lu.assertEquals(tables.classOf("Ichidan verb").records, {"ichidan"})
    lu.assertEquals(tables.classOf("Godan verb").records, {"godan"})
    lu.assertEquals(tables.classOf("Irregular verb").records, {"irregular"})
    lu.assertEquals(tables.classOf("Verb").records, {"ichidan", "godan", "irregular"})
    lu.assertEquals(tables.classOf("Auxiliary verb").class, "verb")
    lu.assertEquals(tables.classOf("I-adjective").class, "i_adjective")
    lu.assertEquals(tables.classOf("Na-adjective").class, "adjective")
    -- "Adverb" contains "verb": the order of the entries is the rule.
    lu.assertFalse(tables.classOf("Adverb").conjugates)
    lu.assertEquals(tables.classOf("Adverb").note, "Adverbs do not conjugate")
    lu.assertEquals(tables.classOf("Noun").note, "Nouns do not conjugate")
    lu.assertEquals(tables.classOf("Particle").note, "Particles do not conjugate")
    lu.assertEquals(tables.classOf("Prenominal"), {})
    lu.assertEquals(tables.classOf(nil), {})
end

function test_CardLabelJoinsThePartsInOrder()
    local function label(...)
        local l = tables.cardLabel(...)
        return l.family .. ":" .. l.key
    end
    lu.assertEquals(label("past", "negative", "polite", "polite past negative"), "combination:polite_negative_past")
    lu.assertEquals(label("past", "negative", "plain", "plain past negative"), "combination:negative_past")
    lu.assertEquals(label("present", "positive", "polite", "polite present"), "combination:polite")
    lu.assertEquals(label("present", "positive", "plain", "te-form"), "form:te-form")
    lu.assertEquals(label("present", "positive", "plain", "plain"), ":")
    lu.assertEquals(label("present", "positive", "plain", ""), ":")
    lu.assertEquals(label(nil, nil, nil, nil), ":")
end

-- Every row names a method each backend of its class really has, so a row
-- cannot quietly make nothing. "any" is the ichidan class, then the godan.
-- The one gap is on purpose, and says why.
local gaps = {
    ["IrregularInflector.potentialForm"] = "する's potential is できる, a verb of its own: as a form of する it " ..
        "would enter the stemmer's irregular catalog and make する its answer for できる"
}

function test_EveryRowNamesAMethodItsInflectorsHave()
    local ichidan = require("IchidanInflector")
    local godan = require("GodanInflector")
    local backends = {
        ichidan = {IchidanInflector = ichidan},
        godan = {GodanInflector = godan},
        any = {IchidanInflector = ichidan, GodanInflector = godan},
        irregular = {IrregularInflector = require("IrregularInflector")}
    }
    local adjectives = {
        adjective = {NaAdjectiveInflector = require("NaAdjectiveInflector")},
        i_adjective = {IAdjectiveInflector = require("IAdjectiveInflector")}
    }
    local misses = {}
    for _, entry in ipairs(tables.classes) do
        for _, backend in ipairs(entry.inflectors or {}) do
            local modules = backend == "adjective" and adjectives[entry.class] or backends[backend]
            lu.assertNotIsNil(modules, entry.pos .. ": no module for " .. backend)
            for _, purpose in ipairs({"detect", "table"}) do
                for _, row in ipairs(tables.rows(entry.class, purpose)) do
                    for name, module in pairs(modules) do
                        if not row.dictionary and type(module[row.method]) ~= "function" and
                            not gaps[name .. "." .. row.method] then
                            table.insert(misses, string.format("%s (%s) %s: %s has no %s", entry.pos, backend,
                                purpose, name, row.method))
                        end
                    end
                end
            end
        end
    end
    table.sort(misses)
    lu.assertEquals(misses, {})
end

-- する and くる compounds conjugate as their base with the prefix before
-- every form; a word that merely ends in ある is not a compound.
function test_IrregularCompounds()
    local irregular = require("IrregularInflector")
    local study = irregular:new("勉強する")
    lu.assertNotIsNil(study)
    lu.assertEquals(study:pastSimpleForm(), "勉強した")
    lu.assertEquals(study:presentSimpleNegativeForm(), "勉強しない")
    lu.assertEquals(study:conjunctiveForm(), "勉強して")
    local come = irregular:new("やってくる")
    lu.assertNotIsNil(come)
    lu.assertEquals(come:presentSimpleNegativeForm(), "やってこない")
    lu.assertEquals(irregular:new("する"):conjunctiveForm(), "して")
    lu.assertIsNil(irregular:new("はある"))
    -- 来る in kanji is written like an ichidan verb; the ichidan class makes it.
    lu.assertIsNil(irregular:new("来る"))
end

function test_NaAdjectiveAdverbial()
    local na = require("NaAdjectiveInflector")
    lu.assertEquals(na.adverbialForm({bareStem = "静か"}), "静かに")
end

function test_MalformedTableIsRefused()
    local saved = tables.classRows.verb.table
    tables.classRows.verb.table = {{method = "noSuchForm"}}
    local ok, problems = tables.check()
    tables.classRows.verb.table = saved
    lu.assertFalse(ok)
    lu.assertStrContains(table.concat(problems, "\n"), "noSuchForm has no tense")

    local savedClasses = tables.classes
    tables.classes = {{pos = "Verb", conjugates = true, class = "nothing", inflectors = {"none"}, records = {"x"}}}
    ok, problems = tables.check()
    tables.classes = savedClasses
    lu.assertFalse(ok)
    local text = table.concat(problems, "\n")
    lu.assertStrContains(text, "needs a lowercase pos")

    tables.classes = {{pos = "verb", conjugates = true, class = "nothing", inflectors = {"none"}, records = {"x"}}}
    ok, problems = tables.check()
    tables.classes = savedClasses
    text = table.concat(problems, "\n")
    lu.assertStrContains(text, "names class 'nothing'")
    lu.assertStrContains(text, "names inflector 'none'")
    lu.assertStrContains(text, "names record 'x'")

    -- And the real tables pass again, which also restores the resolved rows.
    lu.assertTrue(tables.check())
end

-- Spec 032 T052: the part of speech an entry conjugates by, from all of its
-- JMdict parts of speech in order.
function test_EntryPosIsTheFirstThatConjugates()
    lu.assertEquals(tables.entryPos({ "Ichidan verb", "transitive verb" }), "Ichidan verb")
    lu.assertEquals(tables.entryPos({ "noun (common) (futsuumeishi)", "suru verb - included" }), "Irregular verb")
    lu.assertEquals(tables.entryPos({ "adjective (keiyoushi)" }), "I-adjective")
    lu.assertEquals(tables.entryPos({ "adjectival nouns or quasi-adjectives (keiyodoshi)", "noun (common) (futsuumeishi)" }),
        "Na-adjective")
    lu.assertNil(tables.entryPos({ "noun (common) (futsuumeishi)" }))
    lu.assertNil(tables.entryPos({ "pre-noun adjectival (rentaishi)" }))
    lu.assertNil(tables.entryPos({}))
    lu.assertNil(tables.entryPos(nil))
end

os.exit(lu.LuaUnit.run())
