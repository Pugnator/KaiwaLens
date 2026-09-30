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

-- Every row names a method the backend of its class really has, so a row
-- cannot quietly make nothing. "any" is the ichidan class, then the godan.
function test_EveryRowNamesAMethodItsInflectorsHave()
    local backends = {
        verb = {IchidanInflector = require("IchidanInflector"), GodanInflector = require("GodanInflector")},
        adjective = {NaAdjectiveInflector = require("NaAdjectiveInflector")},
        i_adjective = {IAdjectiveInflector = require("IAdjectiveInflector")}
    }
    local misses = {}
    for class, modules in pairs(backends) do
        for _, purpose in ipairs({"detect", "table"}) do
            for _, row in ipairs(tables.rows(class, purpose)) do
                if not row.dictionary then
                    for name, module in pairs(modules) do
                        if type(module[row.method]) ~= "function" then
                            table.insert(misses, string.format("%s %s: %s has no %s", class, purpose, name, row.method))
                        end
                    end
                end
            end
        end
    end
    table.sort(misses)
    lu.assertEquals(misses, {})
end

function test_MalformedTableIsRefused()
    local saved = tables.classRows.verb.table
    tables.classRows.verb.table = {{method = "noSuchForm"}}
    local ok, problems = tables.check()
    tables.classRows.verb.table = saved
    lu.assertFalse(ok)
    lu.assertStrContains(table.concat(problems, "\n"), "noSuchForm has no tense")

    local savedClasses = tables.classes
    tables.classes = {{pos = "Verb", conjugates = true, class = "nothing", inflector = "none", records = {"x"}}}
    ok, problems = tables.check()
    tables.classes = savedClasses
    lu.assertFalse(ok)
    local text = table.concat(problems, "\n")
    lu.assertStrContains(text, "needs a lowercase pos")

    tables.classes = {{pos = "verb", conjugates = true, class = "nothing", inflector = "none", records = {"x"}}}
    ok, problems = tables.check()
    tables.classes = savedClasses
    text = table.concat(problems, "\n")
    lu.assertStrContains(text, "names class 'nothing'")
    lu.assertStrContains(text, "names inflector 'none'")
    lu.assertStrContains(text, "names record 'x'")

    -- And the real tables pass again, which also restores the resolved rows.
    lu.assertTrue(tables.check())
end

os.exit(lu.LuaUnit.run())
