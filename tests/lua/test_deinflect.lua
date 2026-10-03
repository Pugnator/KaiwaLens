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

-- ----------------------------------------------------------------------------
-- Every rule group has a case (GRAMMAR-CPP-SWEEP 2026-09-29, finding 3).
--
-- One surface per group id, resolving to the given base with the group in
-- its chain. The list is checked against Deinflector.transformIds(), so a
-- group added to the table without a case here fails this test, and a case
-- naming a group that no longer exists fails it too. A rule that lived
-- unexercised (てか, removed 2026-09-29) is what this exists to prevent.
-- ----------------------------------------------------------------------------
local COVERAGE = {
    {"masu", "食べます", "食べる", "v1"},
    {"mashita", "食べました", "食べる", "v1"},
    {"masen", "食べません", "食べる", "v1"},
    {"masen_deshita", "食べませんでした", "食べる", "v1"},
    {"mashou", "食べましょう", "食べる", "v1"},
    {"te", "食べて", "食べる", "v1"},
    {"teiru", "食べている", "食べる", "v1"},
    {"teshimau", "食べてしまう", "食べる", "v1"},
    {"teoku", "食べておく", "食べる", "v1"},
    {"temiru", "食べてみる", "食べる", "v1"},
    {"tearu", "書いてある", "書く", "v5"},
    {"teiku_tekuru", "持っていく", "持つ", "v5"},
    {"tekudasai", "待ってください", "待つ", "v5"},
    {"nai", "食べない", "食べる", "v1"},
    {"nakatta", "食べなかった", "食べる", "v1"},
    {"nakereba", "食べなければ", "食べる", "v1"},
    {"ta", "食べた", "食べる", "v1"},
    {"tara", "食べたら", "食べる", "v1"},
    {"tari", "食べたり", "食べる", "v1"},
    {"tai", "食べたい", "食べる", "v1"},
    {"potential", "食べられる", "食べる", "v1"},
    {"passive", "書かれる", "書く", "v5"},
    {"causative", "食べさせる", "食べる", "v1"},
    {"ba", "食べれば", "食べる", "v1"},
    {"volitional", "食べよう", "食べる", "v1"},
    {"masu_stem", "見せなさい", "見せる", "v1"},
    {"nagara", "食べながら", "食べる", "v1"},
    {"tsutsu", "食べつつ", "食べる", "v1"},
    {"tsutsu_aru", "変わりつつある", "変わる", "v5"},
    {"uru", "ありえない", "ある", "v5"},
    {"naide", "食べないで", "食べる", "v1"},
    {"temo", "食べても", "食べる", "v1"},
    {"darou", "食べただろう", "食べる", "v1"},
    {"te_hoshii", "食べてほしい", "食べる", "v1"},
    {"temiseru", "食べてみせた", "食べる", "v1"},
    {"tagaru", "食べたがっている", "食べる", "v1"},
    {"sugiru", "食べすぎる", "食べる", "v1"},
    {"souda_hearsay", "食べるそうだ", "食べる", "v1"},
    {"souda_appearance", "食べそう", "食べる", "v1"}, -- そう on the stem; そうだ is the hearsay group
    {"rashii", "食べるらしい", "食べる", "v1"},
    {"you", "食べるようだ", "食べる", "v1"},
    {"honorific", "読みになる", "読む", "v5"},
    {"humble", "待ちいたします", "待つ", "v5"},
    {"mai", "行くまい", "行く", "v5"},
    {"n_contraction", "食べん", "食べる", "v1"},
    {"zaru", "行かざるを得ない", "行く", "v5"},
    {"imperative", "書け", "書く", "v5"},
    {"nasai", "食べなさい", "食べる", "v1"},
    {"zu", "食べず", "食べる", "v1"},
    {"nu", "食べぬ", "食べる", "v1"},
    {"short_causative", "行かす", "行く", "v5"},
    {"adj_derivation", "高く", "高い", "adj-i"},
    {"adj_arimasen", "高くありません", "高い", "adj-i"},
    {"adj_arimasen_deshita", "高くありませんでした", "高い", "adj-i"},
    {"ra_nuki", "食べれる", "食べる", "v1"},
    {"na_adjective", "静かな", "静か", "adj-na"},
    {"aux_compound", "食べやすい", "食べる", "v1"},
    {"cha_ja", "食べちゃ", "食べる", "v1"},
    {"tatte", "食べたって", "食べる", "v1"},
    {"yagaru", "食べやがる", "食べる", "v1"},
    {"kansai", "行きはる", "行く", "v5"}, -- 行かはる does not resolve: はる goes to the ます stem
    {"kansai_masen", "行きまへん", "行く", "v5"},
    {"kansai_nakatta", "行かへんかった", "行く", "v5"},
    {"zaru_bare", "行かざる", "行く", "v5"},
    {"chimau", "行っちまう", "行く", "v5"},
    {"rya", "食べりゃ", "食べる", "v1"},
    {"volitional_slang", "行こっ", "行く", "v5"},
    {"imperative_negative", "行くな", "行く", "v5"},
    {"ee_dialect", "知らねえ", "知る", "v5"},
    {"literary", "高き", "高い", "adj-i"},
    -- 2026-10-02, the Yomitan cross-check made whole.
    {"mashite", "食べまして", "食べる", "v1"},
    {"mase", "いらっしゃいませ", "いらっしゃる", "v5"},
    {"benefactive", "買ってあげました", "買う", "v5"},
    {"te_irassharu", "読んでいらっしゃる", "読む", "v5"},
    {"adj_desu", "高かったです", "高い", "adj-i"},
    {"nara", "食べますなら", "食べる", "v1"},
    {"beki", "確認すべき", "確認する", "vs"},
    {"na_adjective_particles", "静かに", "静か", "adj-na"},
    {"aru_negative", "なかった", "ある", "v5"},
    {"copula", "なら", "だ", "cop"},
    {"copula_polite", "でしょう", "です", "cop"},
    {"copula_past", "だった", "だ", "cop"},
    {"copula_past_polite", "でした", "です", "cop"},
    {"copula_negative", "じゃない", "だ", "cop"},
    {"copula_negative_polite", "ではありません", "です", "cop"},
    {"copula_negative_past", "じゃなかった", "だ", "cop"},
    {"copula_negative_past_polite", "ではありませんでした", "です", "cop"},
    {"masureba", "行きますれば", "行く", "v5"},
    {"masumai", "行きますまい", "行く", "v5"},
    {"volitional_historical", "行かう", "行く", "v5"},
    {"classical_mu", "行かむ", "行く", "v5"},
    {"historical_kana", "思ふ", "思う", "v5"},
    {"n_katta", "食べんかった", "食べる", "v1"},
    {"n_slang", "わかんない", "わかる", "v5"},
    {"u_onbin", "のたもうた", "のたまう", "v5"},
}

-- The derived spellings (transforms_ja.lua, end of file): 來 for 来, 為 for
-- the kana of する, the ～ずる verbs on する's forms, and the historical は
-- row of the う-verbs. Each is made from the rules above, so one case per
-- kind proves the derivation runs; the Yomitan cross-check covers the rest.
function test_DerivedSpellings()
    assertResolves("來ませんでした", "來る", "vk")
    assertResolves("為させられない", "為る", "vs")
    assertResolves("論じませんでした", "論ずる", "vz")
    assertResolves("論ぜず", "論ずる", "vz")
    assertResolves("思はれる", "思う", "v5")
    assertResolves("思ひます", "思う", "v5")
    -- The stem kana of する is never a stem by itself (Yomitan's invalid
    -- cases): すます and すない are not する.
    lu.assertIsNil(findBase(deinflector.deinflect("すます"), "する", "vs"))
    lu.assertIsNil(findBase(deinflector.deinflect("すない"), "する", "vs"))
    assertResolves("逝った", "逝く", "v5")
    assertResolves("よくなかった", "いい", "adj-i")
end

-- once and whole (2026-10-02, 10ten's cases): a chain does not repeat a
-- group that cannot repeat, and a word's own forms are not endings.
function test_OnceAndWhole()
    lu.assertIsNil(findBase(deinflector.deinflect("見させさせる"), "見る", "v1"))
    lu.assertIsNil(findBase(deinflector.deinflect("見ていている"), "見る", "v1"))
    assertResolves("見させられている", "見る", "v1")
    lu.assertIsNil(findBase(deinflector.deinflect("読んだった"), "読んだ", "cop"))
    lu.assertIsNil(findBase(deinflector.deinflect("知らない"), "知らある", "v5"))
end

-- Katakana in the text is read through its hiragana (10ten's kana cases).
function test_Katakana()
    assertResolves("走りマス", "走る", "v5")
    assertResolves("走ッタ", "走る", "v5")
    assertResolves("ヤラレチャッタ", "ヤル", "v5")
end

local function chainWithGroup(results, base, class, group)
    for _, result in ipairs(results) do
        if result.text == base then
            local hasClass = false
            for _, name in ipairs(deinflector.conditionNames(result.conditions)) do
                if name == class then
                    hasClass = true
                end
            end
            if hasClass then
                for _, id in ipairs(result.ids) do
                    if id == group then
                        return result
                    end
                end
            end
        end
    end
    return nil
end

function test_EveryRuleGroupHasACase()
    local misses = {}
    local covered = {}
    for _, case in ipairs(COVERAGE) do
        local group, word, base, class = case[1], case[2], case[3], case[4]
        covered[group] = true
        local hit = chainWithGroup(deinflector.deinflect(word), base, class, group)
        if not hit then
            local seen = {}
            for _, result in ipairs(deinflector.deinflect(word)) do
                if result.text == base then
                    table.insert(seen, table.concat(result.ids, "<-") .. " [" ..
                        table.concat(deinflector.conditionNames(result.conditions), ",") .. "]")
                end
            end
            table.insert(misses, string.format("%s: %s -> %s [%s] not reached through it (chains to that base: %s)",
                group, word, base, class, #seen > 0 and table.concat(seen, "; ") or "none"))
        end
    end
    for _, id in ipairs(deinflector.transformIds()) do
        if not covered[id] then
            table.insert(misses, id .. ": no case in COVERAGE")
        end
    end
    for group in pairs(covered) do
        local known = false
        for _, id in ipairs(deinflector.transformIds()) do
            if id == group then
                known = true
            end
        end
        if not known then
            table.insert(misses, group .. ": a case for a group that is not in the table")
        end
    end
    lu.assertEquals(misses, {})
end

-- The corpus's own case list (spec 030, research R11): every family the
-- chains cover, over our own lemmas, generated into
-- tests/data/grammar/cases.lua by grammar_corpus.py cases. Every case must
-- still reach its lemma in its class; a rule change that loses one fails
-- here naming the family the corpus cites.
function test_CorpusCases()
    local f = io.open("tests/data/grammar/cases.lua", "r")
    lu.assertNotIsNil(f, "tests/data/grammar/cases.lua is missing; run grammar_corpus.py cases")
    f:close()
    local cases = dofile("tests/data/grammar/cases.lua")
    lu.assertTrue(#cases > 0, "cases.lua is empty")
    local misses = {}
    for _, case in ipairs(cases) do
        local results = deinflector.deinflect(case.surface)
        local hit = findBase(results, case.lemma, case.class)
        if not hit and case.surface ~= case.lemma then
            table.insert(misses, string.format("%s: %s -> %s [%s]", case.family, case.surface, case.lemma, case.class))
        end
    end
    lu.assertEquals(misses, {})
end

-- Appearance そう after an adjective's stem (review, 2026-10-01): 高そう
-- split as 高 | そう, the chain ending in a state no class takes.
function test_AppearanceSouAfterAnAdjective()
    assertResolves("高そう", "高い", "adj-i")
    assertResolves("おいしそうな", "おいしい", "adj-i")
    assertResolves("難しそうだ", "難しい", "adj-i")
    assertResolves("静かそう", "静か", "adj-na")
    assertResolves("元気そうに", "元気", "adj-na")
    -- And the stem forms the group already had stay.
    assertResolves("降りそう", "降りる", "v1")
    assertResolves("よさそう", "いい", "adj-i")
end

function test_FeaturesComeFromTheGroups()
    local hit = assertResolves("読んでいました", "読む", "v5", 3)
    local features = deinflector.features(hit.ids)
    lu.assertEquals(features, {tense = "past", polarity = "positive", formality = "polite"})
    local plain = assertResolves("食べる", "食べる")
    lu.assertEquals(deinflector.features(plain.ids), {tense = "present", polarity = "positive", formality = "plain"})
    local negative = assertResolves("書かれなかった", "書く", "v5")
    lu.assertEquals(deinflector.features(negative.ids),
        {tense = "past", polarity = "negative", formality = "plain", voice = "passive"})
    -- One group held ました, ません, ませんでした and ましょう, and gave them
    -- all its "past" and no polarity (review, 2026-10-01).
    local function features(word, base, class)
        return deinflector.features(assertResolves(word, base, class).ids)
    end
    lu.assertEquals(features("食べません", "食べる", "v1"), {tense = "present", polarity = "negative", formality = "polite"})
    lu.assertEquals(features("食べませんでした", "食べる", "v1"),
        {tense = "past", polarity = "negative", formality = "polite"})
    lu.assertEquals(features("食べましょう", "食べる", "v1"), {tense = "present", polarity = "positive", formality = "polite"})
    lu.assertEquals(features("行きまへん", "行く", "v5"), {tense = "present", polarity = "negative", formality = "polite"})
    lu.assertEquals(features("行かへんかった", "行く", "v5"), {tense = "past", polarity = "negative", formality = "plain"})
end

-- The voice a form carries is the rule table's data, as its tense is: the
-- analyzer asks it (Stemmer.isVoiceForm) instead of a C++ list of endings.
-- An active form has none.
function test_VoiceComesFromTheGroups()
    local function voice(word, base, class)
        return deinflector.features(assertResolves(word, base, class).ids).voice
    end
    lu.assertEquals(voice("書かれる", "書く", "v5"), "passive")
    lu.assertEquals(voice("読まれた", "読む", "v5"), "passive")
    lu.assertEquals(voice("読ませる", "読む", "v5"), "causative")
    lu.assertEquals(voice("待たす", "待つ", "v5"), "causative")
    lu.assertEquals(voice("させる", "する", "vs"), "causative")
    lu.assertEquals(voice("読める", "読む", "v5"), "potential")
    lu.assertEquals(voice("見れる", "見る", "v1"), "potential")
    lu.assertNil(voice("食べた", "食べる", "v1"))
end

-- The checker at load: a table with a fault is refused, naming the group
-- and the fault, rather than loading with a rule that never fires.
local function loadWith(transforms)
    local real = package.loaded["JapaneseTransforms"]
    package.loaded["JapaneseTransforms"] = {conditions = real.conditions, transforms = transforms}
    local ok, err = pcall(dofile, "src/kaiwa_core/lua/deinflection/main.lua")
    package.loaded["JapaneseTransforms"] = real
    return ok, err
end

function test_MalformedTableIsRefused()
    local ok, err = loadWith({{id = "bad", name = "bad", rules = {{"a", "b", {}, {"nowhere"}}}}})
    lu.assertFalse(ok)
    lu.assertStrContains(tostring(err), "unknown condition 'nowhere'")

    ok, err = loadWith({{id = "bad", name = "bad", tence = "past", rules = {{"a", "b", {}, {"v1"}}}}})
    lu.assertFalse(ok)
    lu.assertStrContains(tostring(err), "unknown field 'tence'")

    ok, err = loadWith({{id = "bad", name = "bad", tense = "future", rules = {{"a", "b", {}, {"v1"}}}}})
    lu.assertFalse(ok)
    lu.assertStrContains(tostring(err), "tense = 'future'")

    ok, err = loadWith({{id = "twice", name = "x", rules = {{"a", "b", {}, {"v1"}}}},
                        {id = "twice", name = "y", rules = {{"a", "b", {}, {"v1"}}}}})
    lu.assertFalse(ok)
    lu.assertStrContains(tostring(err), "declared twice")

    ok, err = loadWith({{id = "Bad Id", name = "x", rules = {{"a", "b", {}, {"v1"}}}}})
    lu.assertFalse(ok)
    lu.assertStrContains(tostring(err), "has no id")

    ok, err = loadWith({{id = "fine", name = "x", tense = "past", rules = {{"a", "b", {}, {"v1"}}}}})
    lu.assertTrue(ok, tostring(err))

    ok, err = loadWith({{id = "bad", name = "x", voice = "middle", rules = {{"a", "b", {}, {"v1"}}}}})
    lu.assertFalse(ok)
    lu.assertStrContains(tostring(err), "voice = 'middle'")

    -- Citations of the corpus (spec 030, research R10): "<source>:<family>"
    -- strings, or an empty list with a note. Existence is the corpus test's.
    ok, err = loadWith({{id = "bad", name = "x", source = {"lavrentiev past"}, rules = {{"a", "b", {}, {"v1"}}}}})
    lu.assertFalse(ok)
    lu.assertStrContains(tostring(err), "not of the form <source>:<family>")

    ok, err = loadWith({{id = "bad", name = "x", source = {}, rules = {{"a", "b", {}, {"v1"}}}}})
    lu.assertFalse(ok)
    lu.assertStrContains(tostring(err), "needs a source_note")

    ok, err = loadWith({{id = "fine", name = "x", source = {"lavrentiev:past", "kaiser:past"},
                         rules = {{"a", "b", {}, {"v1"}}}},
                        {id = "none", name = "y", source = {}, source_note = "a Kansai contraction",
                         rules = {{"c", "d", {}, {"v1"}}}}})
    lu.assertTrue(ok, tostring(err))
end

function test_TransformSourcesAreReadable()
    -- The corpus test reads the citations back through this; a group with
    -- neither field is absent from the map, so the test can name it.
    local sources = deinflector.transformSources()
    lu.assertEquals(type(sources), "table")
    for id, entry in pairs(sources) do
        lu.assertEquals(type(id), "string")
        lu.assertTrue(entry.source ~= nil or entry.source_note ~= nil, id .. ": empty entry")
    end
end

-- ============================================================================
-- Rule families added for issue #289.
--
-- These are the forms a learner meets in subtitles and novels but that the
-- first rule pass did not cover: commands, literary negation, adjective
-- derivations, stem compounds, and the contractions of actual speech.
-- ============================================================================

function TestImperative()
    assertResolves("書け", "書く", "v5")
    assertResolves("待て", "待つ", "v5")
    assertResolves("食べろ", "食べる", "v1")
    assertResolves("食べよ", "食べる", "v1")
    assertResolves("しろ", "する", "vs")
    assertResolves("せよ", "する", "vs")
    assertResolves("来い", "来る", "vk")
    assertResolves("こい", "くる", "vk")
end

function TestSoftCommand()
    assertResolves("見せなさい", "見せる", "v1")
    assertResolves("読みなさい", "読む", "v5")
end

function TestClassicalNegative()
    assertResolves("行かず", "行く", "v5")
    assertResolves("知らぬ", "知る", "v5")
    assertResolves("見ず", "見る", "v1")
    assertResolves("せず", "する", "vs")
    -- ～ずに and ～ねば route through ない, so the negative chain applies.
    assertResolves("行かずに", "行く", "v5")
    assertResolves("読まねば", "読む", "v5")
end

function TestShortCausative()
    -- 行かす is the contracted 行かせる; it conjugates as godan in its own
    -- right, so 行かせた and 行かした both have to land on 行く.
    assertResolves("行かす", "行く", "v5")
    assertResolves("飲ます", "飲む", "v5")
    assertResolves("食べさす", "食べる", "v1")
end

function TestAdjectiveDerivations()
    assertResolves("高く", "高い", "adj-i")
    assertResolves("高さ", "高い", "adj-i")
    assertResolves("嬉しげ", "嬉しい", "adj-i")
    assertResolves("嬉しがる", "嬉しい", "adj-i")
    assertResolves("高くなる", "高い", "adj-i")
    -- ～たがる chains through ～たい: 食べたがる -> 食べたい -> 食べる.
    assertResolves("食べたがる", "食べる", "v1", 2)
end

function TestStemCompounds()
    assertResolves("読みやすい", "読む", "v5")
    assertResolves("食べにくい", "食べる", "v1")
    assertResolves("食べ始める", "食べる", "v1")
    assertResolves("降り出す", "降りる", "v1")
    assertResolves("食べ方", "食べる", "v1")
    assertResolves("出しっぱなし", "出す", "v5")
end

function TestSpeechContractions()
    assertResolves("食べちゃだめ", "食べる", "v1")
    assertResolves("言いやがる", "言う", "v5")
    -- ～たって is concessive ～ても, not the past tense.
    assertResolves("行ったって", "行く", "v5")
end

function TestKansaiForms()
    assertResolves("見とる", "見る", "v1")
    assertResolves("行きまへん", "行く", "v5")
    assertResolves("行かへん", "行く", "v5")
    -- U-onbin: 買うた/買うて where Tokyo says 買った/買って.
    assertResolves("買うた", "買う", "v5")
    assertResolves("思うて", "思う", "v5")
end

-- ============================================================================
-- Second pass on issue #289: the families the first pass left out.
--
-- Weighted towards what actually appears in subtitles — rough speech and
-- contracted conditionals — rather than towards completing a grammar table.
-- ============================================================================

function TestBareZaru()
    assertResolves("行かざる", "行く", "v5")
    assertResolves("知らざる", "知る", "v5")
    assertResolves("見ざる", "見る", "v1")
    assertResolves("せざる", "する", "vs")
end

function TestChimau()
    assertResolves("読んじまう", "読む", "v5")
    assertResolves("食べちまう", "食べる", "v1")
    -- 行く takes 行って rather than *行いて, so its contraction is named
    -- outright in both the ちゃう and ちまう families.
    assertResolves("行っちまう", "行く", "v5")
    assertResolves("行っちゃう", "行く", "v5")
end

function TestContractedConditional()
    assertResolves("行きゃ", "行く", "v5")
    assertResolves("食べりゃ", "食べる", "v1")
    assertResolves("高けりゃ", "高い", "adj-i")
    assertResolves("行かなけりゃ", "行く", "v5", 2)
end

function TestVolitionalSlang()
    assertResolves("行こっ", "行く", "v5")
    assertResolves("食べよっ", "食べる", "v1")
    assertResolves("しよっ", "する", "vs")
end

function TestProhibitive()
    assertResolves("行くな", "行く", "v5")
    assertResolves("見るな", "見る", "v1")
    assertResolves("するな", "する", "vs")
end

function TestRoughSpeechEndings()
    -- ～ねえ is the plain negative in subtitle register, and it has to keep
    -- chaining: 知らねえ -> 知らない -> 知る.
    assertResolves("知らねえ", "知る", "v5", 2)
    assertResolves("分からねえ", "分かる", "v5", 2)
    assertResolves("すげえ", "すごい", "adj-i")
    assertResolves("やべえ", "やばい", "adj-i")
    assertResolves("うめえ", "うまい", "adj-i")
    assertResolves("でけえ", "でかい", "adj-i")
    assertResolves("はええ", "はやい", "adj-i")
    assertResolves("食いてえ", "食いたい", "adj-i")
end

function TestLiteraryForms()
    assertResolves("高き", "高い", "adj-i")
    assertResolves("美しき", "美しい", "adj-i")
    -- ～ん is the classical negative, so these route through ない and the
    -- rest of the negative chain still applies.
    assertResolves("言わんばかり", "言う", "v5", 2)
    assertResolves("言わんとする", "言う", "v5", 2)
end

-- ============================================================================
-- Rule-table integrity (issue #290).
--
-- The engine is a worklist BFS bounded by MAX_TRACE_DEPTH/MAX_RESULTS, so a
-- cyclic rule table does not hang — it silently burns the budget and starves
-- the *correct* long derivations that need that depth. 食べさせられていません
-- でした takes six chained rules; a cycle eating four of them makes it fail
-- with no error anywhere. These tests find such rules statically, which is the
-- only way to catch them before they cost a user a lookup.
-- ============================================================================
local transforms = require("JapaneseTransforms")

-- Expand a condition name to the set of leaf names it can stand for, so
-- "v1" and "v1d" are recognised as capable of meeting.
local function expandCondition(name, into)
    into = into or {}
    if into[name] then
        return into
    end
    into[name] = true
    local spec = transforms.conditions[name]
    if spec and spec.subConditions then
        for _, sub in ipairs(spec.subConditions) do
            expandCondition(sub, into)
        end
    end
    return into
end

local function expandConditionList(names)
    local set = {}
    for _, name in ipairs(names or {}) do
        expandCondition(name, set)
    end
    return set
end

-- Can a state carrying `out` conditions satisfy a rule requiring `into`?
-- An empty conditions_in matches anything (the engine's own convention).
local function canFeed(outNames, inNames)
    if not inNames or #inNames == 0 then
        return true
    end
    local outSet = expandConditionList(outNames)
    if next(outSet) == nil then
        return false
    end
    for _, name in ipairs(inNames) do
        -- Meet in either direction: a "v1" state satisfies a "v1d" rule and
        -- vice versa, since one is a generalisation of the other.
        if outSet[name] then
            return true
        end
        for candidate in pairs(expandCondition(name)) do
            if outSet[candidate] then
                return true
            end
        end
    end
    return false
end

local function eachRule(visit)
    for _, family in ipairs(transforms.transforms) do
        for index, rule in ipairs(family.rules) do
            visit(family, rule, index)
        end
    end
end

function TestNoIdentityRules()
    -- A rule whose output text equals its input text re-enqueues the same
    -- state forever, capped only by the result budget.
    eachRule(function(family, rule, index)
        lu.assertNotEquals(rule[1], rule[2],
            string.format("%s rule #%d is an identity transform (%q -> %q)",
                family.id, index, rule[1], rule[2]))
    end)
end

function TestNoInverseRulePairs()
    -- Rule A: a1 -> a2. Rule B: b1 -> b2. If a2 == b1 and b2 == a1, applying
    -- A then B restores the original text. When the conditions also line up
    -- in both directions, that is a genuine two-step cycle.
    local rules = {}
    eachRule(function(family, rule, index)
        rules[#rules + 1] = {
            family = family.id,
            index = index,
            suffixIn = rule[1],
            suffixOut = rule[2],
            condIn = rule[3],
            condOut = rule[4]
        }
    end)

    local cycles = {}
    for i = 1, #rules do
        for j = 1, #rules do
            local a, b = rules[i], rules[j]
            if a.suffixOut == b.suffixIn and b.suffixOut == a.suffixIn then
                if canFeed(a.condOut, b.condIn) and canFeed(b.condOut, a.condIn) then
                    cycles[#cycles + 1] = string.format(
                        "%s#%d (%q->%q) <-> %s#%d (%q->%q)",
                        a.family, a.index, a.suffixIn, a.suffixOut,
                        b.family, b.index, b.suffixIn, b.suffixOut)
                end
            end
        end
    end

    lu.assertEquals(#cycles, 0,
        "rule table contains reversible pairs: " .. table.concat(cycles, "; "))
end

function TestAllRuleConditionsAreDeclared()
    -- A typo in a condition name silently produces a rule that can never
    -- fire (conditions_in) or a state nothing can consume (conditions_out).
    -- Both fail open: the word just does not deinflect.
    eachRule(function(family, rule, index)
        for _, slot in ipairs({3, 4}) do
            for _, name in ipairs(rule[slot] or {}) do
                lu.assertNotNil(transforms.conditions[name],
                    string.format("%s rule #%d references undeclared condition %q",
                        family.id, index, name))
            end
        end
    end)
end

function TestTransformIdsAreUnique()
    local seen = {}
    for _, family in ipairs(transforms.transforms) do
        lu.assertNil(seen[family.id], "duplicate transform id: " .. tostring(family.id))
        seen[family.id] = true
    end
end

function TestDeinflectionStaysWithinBudget()
    -- If a probe saturates MAX_RESULTS the engine stopped early, which means
    -- some longer derivation was dropped. Deeply-stacked real forms are the
    -- ones most at risk, so probe with those.
    local probes = {
        "食べさせられていませんでした", "書かせられなかったら", "読まなければならない",
        "行かなくてもよかったでしょう", "見せてくださいませんか", "考えさせられちゃった"
    }
    for _, probe in ipairs(probes) do
        local results = deinflector.deinflect(probe)
        lu.assertTrue(#results < 192,
            string.format("%q saturated the result budget (%d) — a cycle is likely",
                probe, #results))
    end
end

os.exit(lu.LuaUnit.run())
