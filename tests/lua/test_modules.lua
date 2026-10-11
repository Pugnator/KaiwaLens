-- ============================================================================
-- test_modules.lua — embedded Lua module registry consistency (issue #295).
--
-- Three lists must agree: lua/lua_sources.lst (compiled to bytecode), the
-- INCBIN entries in luabind/resources_map.cc (embedded in the DLL), and
-- modulesToPreload/resourceMap (requireable at runtime). They had drifted —
-- two modules were compiled but never embedded, one file was never compiled.
--
-- Drift is otherwise invisible until the affected feature runs, and then it
-- surfaces as a confusing "module not found" deep inside a lookup. This test
-- requires every module the app relies on and checks the entry points C++
-- calls through LuaTableFacade, so a broken registration fails here instead.
--
-- Runs against the REAL embedded bytecode via kaiwa_cli (no dofile/preload
-- stubbing), which is the whole point.
-- ============================================================================
local lu = require('LuaUnit')

-- Every module that must be requireable at runtime.
local requiredModules = {"UtfChars", "Inflector", "IchidanInflector", "GodanInflector", "IrregularInflector",
                         "IAdjectiveInflector", "NaAdjectiveInflector", "AdjectiveInflector", "CopulaInflector",
                         "AdverbInflector", "Stemmer", "Deinflector", "JapaneseTransforms", "Constructions",
                         "InflectionForms", "ConjugationTables", "Lexicon", "LexiconNumerals", "LexiconParticles",
                         "TextNormalize", "SpeechVoice", "ReadingAnnotations"}
-- Removed 2026-10-01 (review of the in-house Lua): Vowels, DictManager,
-- SearchRequest, MayBePosDeinflector and LexiconPOS - nothing required or
-- called them.
-- Removed 2026-09-06: JlptTraining and the five Training* modules. They were
-- deleted in #298 - "nothing outside the Lua wrapper ever called it" - and
-- this list was never updated, so the test that exists to catch registry
-- drift had been failing on its own stale expectations ever since. That it
-- went unnoticed is the finding: nothing in CI runs the Lua suites (#379).

-- Entry points reached from C++ via LuaTableFacade. A rename on the Lua side
-- otherwise only surfaces as a LuaException when a user triggers the feature.
local entryPoints = {
    ReadingAnnotations = {"annotation", "grammarMask", "inlineMeaning"},
    Stemmer = {"getPlainForms", "getBestPlainForm", "scanPrefix", "segment", "inflectionForms", "stemIfInflected"},
    Deinflector = {"deinflect", "candidates", "conditionNames", "features"},
    Constructions = {"find"},
    -- AGENTS.md: the analyzer's classes, rows and card labels (conjugation_tables.cc).
    ConjugationTables = {"classOf", "rows", "cardLabel"},
    TextNormalize = {"variants", "collapseEmphatic", "composeVoicedMarks", "narrowAlphanumerics"},
    -- spec 022 US5: voice_setup.cc calls every one of these.
    SpeechVoice = {"status", "message", "actionLabel", "ensure", "openSettings", "describe"}
}

function test_EveryRegisteredModuleLoads()
    for _, name in ipairs(requiredModules) do
        local ok, module = pcall(require, name)
        lu.assertTrue(ok, string.format("require('%s') failed: %s", name, tostring(module)))
        lu.assertNotIsNil(module, string.format("module '%s' loaded as nil", name))
    end
end

function test_DocumentedEntryPointsExist()
    for moduleName, functions in pairs(entryPoints) do
        local ok, module = pcall(require, moduleName)
        lu.assertTrue(ok, string.format("require('%s') failed", moduleName))
        lu.assertEquals(type(module), "table", moduleName .. " did not return a table")

        for _, functionName in ipairs(functions) do
            lu.assertEquals(type(module[functionName]), "function",
                string.format("%s.%s is missing or not callable", moduleName, functionName))
        end
    end
end

-- The two adjective inflectors both named their table AdjectiveInflector,
-- as globals, so with both loaded (as the app loads them) an i-adjective
-- built through IAdjectiveInflector got the な-adjective's methods: いい
-- conjugated to よだった (found by spec 030's case generator, 2026-09-29).
-- いい needs no dictionary, so this runs anywhere.
function test_AdjectiveInflectorsDoNotShareATable()
    local iAdjective = require("IAdjectiveInflector")
    local naAdjective = require("NaAdjectiveInflector")
    lu.assertNotEquals(iAdjective, naAdjective)
    local good = iAdjective:new("いい")
    lu.assertNotIsNil(good)
    lu.assertEquals(good:pastSimpleForm(), "よかった")
    lu.assertEquals(good:presentSimpleNegativeForm(), "よくない")
    lu.assertEquals(good:presentSimpleForm(), "いい")
end

function test_TransformTableIsWellFormed()
    -- The deinflection rule data drives the whole engine; a malformed entry
    -- would otherwise only explode when a specific surface hits that rule.
    local transforms = require("JapaneseTransforms")
    lu.assertEquals(type(transforms.conditions), "table", "conditions table missing")
    lu.assertEquals(type(transforms.transforms), "table", "transforms table missing")
    lu.assertTrue(#transforms.transforms > 0, "no transforms defined")

    for _, transform in ipairs(transforms.transforms) do
        lu.assertEquals(type(transform.id), "string", "transform without an id")
        lu.assertEquals(type(transform.name), "string",
            string.format("transform '%s' has no display name", tostring(transform.id)))
        lu.assertEquals(type(transform.rules), "table",
            string.format("transform '%s' has no rules", transform.id))
        lu.assertTrue(#transform.rules > 0, string.format("transform '%s' has an empty rule list", transform.id))

        for index, rule in ipairs(transform.rules) do
            local where = string.format("%s.rules[%d]", transform.id, index)
            lu.assertEquals(type(rule[1]), "string", where .. ": suffix_in must be a string")
            lu.assertEquals(type(rule[2]), "string", where .. ": suffix_out must be a string")
            lu.assertEquals(type(rule[3]), "table", where .. ": conditions_in must be a table")
            lu.assertEquals(type(rule[4]), "table", where .. ": conditions_out must be a table")
            -- Every named condition must exist, or the engine errors at load.
            for _, group in ipairs({rule[3], rule[4]}) do
                for _, conditionName in ipairs(group) do
                    lu.assertNotIsNil(transforms.conditions[conditionName],
                        string.format("%s references unknown condition '%s'", where, conditionName))
                end
            end
        end
    end
end

os.exit(lu.LuaUnit.run())
