-- ============================================================================
-- test_deinflect.lua — rule-chain deinflection engine tests (issue #286).
--
-- Pure engine tests: no dictionary required, so these verify chaining logic
-- everywhere. Over-generation is by design — assertions check that correct
-- bases ARE produced with sensible traces, not that junk is absent (junk is
-- the dictionary-validation layer's job).
--
-- Run from the repository root: kaiwa_cli --script tests/lua/test_deinflect.lua
-- ============================================================================
local lu = require('LuaUnit')

package.preload["JapaneseTransforms"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/transforms_ja.lua")
end

package.preload["Deinflector"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/main.lua")
end

local deinflector = require("Deinflector")

-- ----------------------------------------------------------------------------
-- Helpers
-- ----------------------------------------------------------------------------
local function findBase(results, text, class)
    for _, result in ipairs(results) do
        if result.text == text then
            if not class then
                return result
            end
            for _, name in ipairs(deinflector.conditionNames(result.conditions)) do
                if name == class then
                    return result
                end
            end
        end
    end
    return nil
end

local function assertResolves(word, base, class, minTrace)
    local results = deinflector.deinflect(word)
    local hit = findBase(results, base, class)
    lu.assertNotIsNil(hit, string.format("%s should deinflect to %s [%s]", word, base, class or "?"))
    if minTrace then
        lu.assertTrue(#hit.trace >= minTrace,
            string.format("%s -> %s: expected >= %d rule applications, got %d", word, base, minTrace, #hit.trace))
    end
    return hit
end

-- ----------------------------------------------------------------------------
-- Single-step families
-- ----------------------------------------------------------------------------
function test_PlainPast()
    assertResolves("食べた", "食べる", "v1", 1)
    assertResolves("書いた", "書く", "v5", 1)
    assertResolves("泳いだ", "泳ぐ", "v5", 1)
    assertResolves("読んだ", "読む", "v5", 1)
    assertResolves("行った", "行く", "v5", 1)
    assertResolves("した", "する", "vs", 1)
    assertResolves("きた", "くる", "vk", 1)
    assertResolves("高かった", "高い", "adj-i", 1)
end

function test_Negative()
    assertResolves("書かない", "書く", "v5", 1)
    assertResolves("食べない", "食べる", "v1", 1)
    assertResolves("しない", "する", "vs", 1)
    assertResolves("こない", "くる", "vk", 1)
    assertResolves("高くない", "高い", "adj-i", 1)
end

function test_Polite()
    assertResolves("書きます", "書く", "v5", 1)
    assertResolves("食べます", "食べる", "v1", 1)
    assertResolves("します", "する", "vs", 1)
end

function test_TeForm()
    assertResolves("書いて", "書く", "v5", 1)
    assertResolves("食べて", "食べる", "v1", 1)
    assertResolves("して", "する", "vs", 1)
end

-- ----------------------------------------------------------------------------
-- Chained forms — the reason this engine exists
-- ----------------------------------------------------------------------------
function test_PoliteProgressive()
    -- 向いています: ます → ている → て → 向く
    assertResolves("向いています", "向く", "v5", 3)
    -- The one-step lexicalized reading also exists (向いている is a JMdict entry)
    assertResolves("向いています", "向いている", "v1", 1)
end

function test_ContractedProgressive()
    assertResolves("向いてる", "向く", "v5", 2)
    assertResolves("食べてた", "食べる", "v1", 3)
end

function test_PassiveProgressivePast()
    -- 書かれていた: た → ている → て → passive → 書く
    assertResolves("書かれていた", "書く", "v5", 4)
end

function test_DeepCausativePassiveStack()
    -- 食べさせられていませんでした:
    -- ませんでした → ます → ている → て → passive → causative → 食べる
    assertResolves("食べさせられていませんでした", "食べる", "v1", 5)
end

function test_CompletiveContraction()
    assertResolves("読んじゃった", "読む", "v5", 2)
end

function test_NegativeConditionalCasual()
    assertResolves("行かなきゃ", "行く", "v5", 2)
    assertResolves("行かなければ", "行く", "v5", 2)
end

function test_StemSuffixes()
    assertResolves("泳ぎすぎ", "泳ぐ", "v5", 2)
    assertResolves("飲みながら", "飲む", "v5", 2)
end

function test_PoliteRequest()
    assertResolves("食べてください", "食べる", "v1", 2)
    assertResolves("読んでください", "読む", "v5", 2)
end

function test_PastNegativeAdjective()
    assertResolves("楽しくなかった", "楽しい", "adj-i", 2)
end

-- ----------------------------------------------------------------------------
-- Extended families (evidentials, honorifics, colloquial contractions)
-- ----------------------------------------------------------------------------
function test_Evidentials()
    assertResolves("行くらしい", "行く", "v5", 1)
    assertResolves("降るそうだ", "降る", "v5", 1)
end

function test_ColloquialNegative()
    -- ～ん / ～へん contractions of ～ない
    assertResolves("分からん", "分かる", "v5", 2)
end

function test_Unavoidable()
    assertResolves("行かざるを得ない", "行く", "v5", 2)
end

-- ----------------------------------------------------------------------------
-- Engine invariants
-- ----------------------------------------------------------------------------
function test_RawTextIsFirstResult()
    local results = deinflector.deinflect("食べた")
    lu.assertEquals(results[1].text, "食べた")
    lu.assertEquals(results[1].conditions, 0)
    lu.assertEquals(#results[1].trace, 0)
end

function test_EmptyAndNonStringInputs()
    lu.assertEquals(#deinflector.deinflect(""), 0)
    lu.assertEquals(#deinflector.deinflect(nil), 0)
end

function test_BoundedResults()
    -- Pathological repetition must not explode the worklist.
    local results = deinflector.deinflect("たたたたたたたたたたたたたたたた")
    lu.assertTrue(#results <= 192)
end

function test_TraceNamesAreDescriptive()
    local hit = assertResolves("向いています", "向く", "v5")
    local sawMasu, sawTe = false, false
    for _, name in ipairs(hit.trace) do
        if name:find("ます") then
            sawMasu = true
        end
        if name:find("て", 1, true) then
            sawTe = true
        end
    end
    lu.assertTrue(sawMasu, "trace should name the polite step")
    lu.assertTrue(sawTe, "trace should name the te-form step")
end

os.exit(lu.LuaUnit.run())
