-- ============================================================================
-- test_lemma_corpus.lua — seed golden corpus for lemma (best plain form)
--
-- Regression net for issue #260: Stemmer.getBestPlainForm must return a real
-- dictionary form, never a fabricated base such as 行っる or 読んだる.
--
-- Run from the repository root with the real corpus available:
--   kaiwa_cli script tests/lua/test_lemma_corpus.lua
--
-- Genuinely ambiguous surfaces (行った = 行く/行う) accept a set of lemmas;
-- everything else pins one expected value. Grow this file with lines from
-- real subtitles/news as they expose mistakes (issue #270).
-- ============================================================================
local lu = require('LuaUnit')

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
    return {}
end

package.preload["NaAdjectiveInflector"] = function()
    return {}
end

package.preload["JapaneseTransforms"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/transforms_ja.lua")
end

package.preload["Deinflector"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/main.lua")
end

local stemmer = require("Stemmer")

-- ----------------------------------------------------------------------------
-- Pre-flight: this corpus is meaningful only against the real JMdict.
-- ----------------------------------------------------------------------------
local function jmdictAvailable()
    local ok, ids = pcall(function()
        return JmdictSearch.IDbyKanji("食べる")
    end)
    return ok and type(ids) == "table" and #ids > 0
end

if not jmdictAvailable() then
    print("SKIP: JMdict not available — lemma corpus requires the real dictionary")
    os.exit(0)
end

-- ----------------------------------------------------------------------------
-- Assertion helpers
-- ----------------------------------------------------------------------------
local function expectLemma(word, accepted)
    local best = stemmer.getBestPlainForm(word)
    for _, lemma in ipairs(accepted) do
        if best == lemma then
            return
        end
    end
    lu.fail(string.format("lemma of '%s': expected one of {%s}, got '%s'",
        word, table.concat(accepted, ", "), tostring(best)))
end

local function expectNoVerbLemma(word)
    local best = stemmer.getBestPlainForm(word)
    lu.assertNil(best, string.format("'%s' is not a verb form but produced lemma '%s'",
        word, tostring(best)))
end

-- ----------------------------------------------------------------------------
-- Ichidan verbs
-- ----------------------------------------------------------------------------
function test_Ichidan_Tabeta()      expectLemma("食べた",     {"食べる"}) end
function test_Ichidan_Tabenai()     expectLemma("食べない",   {"食べる"}) end
function test_Ichidan_Tabemasu()    expectLemma("食べます",   {"食べる"}) end
function test_Ichidan_Tabete()      expectLemma("食べて",     {"食べる"}) end
function test_Ichidan_Taberareru()  expectLemma("食べられる", {"食べられる", "食べる"}) end
function test_Ichidan_Mita()        expectLemma("見た",       {"見る"}) end
function test_Ichidan_Mite()        expectLemma("見て",       {"見る"}) end
function test_Ichidan_Okitai()      expectLemma("起きたい",   {"起きる"}) end

-- ----------------------------------------------------------------------------
-- Godan verbs across endings (the #260 fabrication cases live here)
-- ----------------------------------------------------------------------------
function test_Godan_Kaita()         expectLemma("書いた",     {"書く"}) end
function test_Godan_Kaite()         expectLemma("書いて",     {"書く"}) end
function test_Godan_Kakanai()       expectLemma("書かない",   {"書く"}) end
function test_Godan_Kakimasu()      expectLemma("書きます",   {"書く"}) end
function test_Godan_Yonda()         expectLemma("読んだ",     {"読む"}) end
function test_Godan_Yonde()         expectLemma("読んで",     {"読む"}) end
function test_Godan_Oyoida()        expectLemma("泳いだ",     {"泳ぐ"}) end
function test_Godan_Hanashita()     expectLemma("話した",     {"話す"}) end
function test_Godan_Matta()         expectLemma("待った",     {"待つ"}) end
function test_Godan_Shinda()        expectLemma("死んだ",     {"死ぬ"}) end
function test_Godan_Asonda()        expectLemma("遊んだ",     {"遊ぶ"}) end
function test_Godan_Katta()         expectLemma("買った",     {"買う"}) end
function test_Godan_Hashitta()      expectLemma("走った",     {"走る"}) end
-- Continuous family incl. polite and speech contractions (the 向いています case).
-- 向いている is itself a lexicalized JMdict entry ("to be suited for"), so the
-- polite form legitimately resolves to either lemma.
function test_Godan_Muiteimasu()    expectLemma("向いています", {"向く", "向いている"}) end
function test_Godan_Muiteru()       expectLemma("向いてる",   {"向く"}) end
function test_Godan_Yondeimashita() expectLemma("読んでいました", {"読む"}) end
function test_Ichidan_Tabeteimasu() expectLemma("食べています", {"食べる"}) end
-- Rule-chain deinflection (#286): stacks the suffix catalogs cannot enumerate
function test_Chain_CausativePassiveProgressive()
    expectLemma("食べさせられていました", {"食べる"})
end
function test_Chain_PassivePast()      expectLemma("書かれた",     {"書く"}) end
function test_Chain_CompletiveCasual() expectLemma("読んじゃった", {"読む"}) end
function test_Chain_NegativeCasual()   expectLemma("行かなきゃ",   {"行く"}) end
function test_Chain_PoliteRequest()    expectLemma("待ってください", {"待つ"}) end

-- ----------------------------------------------------------------------------
-- Scan-based lookup (#286): longest validated prefix from a click position
-- ----------------------------------------------------------------------------
local function expectScan(text, expected)
    lu.assertEquals(stemmer.scanPrefix(text), expected,
        string.format("scanPrefix('%s')", text))
end

function test_Scan_ChainBeatsFragment()  expectScan("向いていますね", "向いています") end
function test_Scan_StopsAtPunctuation()  expectScan("食べた。そして", "食べた") end
function test_Scan_ExactCompound()       expectScan("日本語能力試験を受ける", "日本語能力試験") end
-- ダメ is a な-adjective, and since the な-adjective rules moved into Lua
-- (GRAMMAR-CPP-SWEEP 2026-09-29) the copula comes with it, as 静かだ does:
-- in school grammar that is the 形容動詞's own dictionary form.
function test_Scan_KatakanaWord()        expectScan("ダメだよ", "ダメだ") end
function test_Scan_NaAdjectivePast()     expectScan("静かだったね", "静かだった") end
function test_Scan_NonJapaneseIsEmpty()  expectScan("hello world", "") end
-- A rule once let any word ending in てか pass as a verb form, so the scan
-- stopped inside から: 受けてか | ら | でなければ (field report, 2026-09-29).
function test_Scan_TeKaraIsNotAWord()     expectScan("受けてからでなければ", "受けて") end
function test_Scan_TeKaraAfterTeForm()    expectScan("決まってからでないと", "決まって") end
-- What that rule seems to have been for: ていく, contracted.
function test_Chain_TeikuContracted()     expectLemma("持ってかない", {"持つ"}) end
-- 行った is genuinely ambiguous: いった (行く) / おこなった (行う).
function test_Godan_Itta()          expectLemma("行った",     {"行く", "行う"}) end

-- ----------------------------------------------------------------------------
-- Irregular verbs
-- ----------------------------------------------------------------------------
function test_Irregular_Shita()     expectLemma("した",       {"する"}) end
function test_Irregular_Shinai()    expectLemma("しない",     {"する"}) end
function test_Irregular_Shimasu()   expectLemma("します",     {"する"}) end
function test_Irregular_Kita()      expectLemma("きた",       {"くる", "きる"}) end
function test_Irregular_Konai()     expectLemma("こない",     {"くる"}) end
function test_Irregular_Atta()      expectLemma("あった",     {"ある", "あう"}) end

-- ----------------------------------------------------------------------------
-- Non-verbs must not produce a verb lemma
-- ----------------------------------------------------------------------------
function test_Noun_Nihon()          expectNoVerbLemma("日本") end
function test_Noun_Gakusei()        expectNoVerbLemma("学生") end
function test_Noun_Ocha()           expectNoVerbLemma("お茶") end

-- ----------------------------------------------------------------------------
-- By the book (spec 030 T045): a headword that is also a form the books name
-- leads with the word it is a form of. Each guard #290 needed has its case.
-- Decided by UniDic; without it the policy does not apply, and nor do these.
-- ----------------------------------------------------------------------------
local function unidicAvailable()
    if type(UnidicSearch) ~= "table" or type(UnidicSearch.lemmaCosts) ~= "function" then
        return false
    end
    local ok, rows = pcall(UnidicSearch.lemmaCosts, "読める")
    return ok and type(rows) == "table" and #rows > 0
end

local function expectBook(word, lemma)
    if not unidicAvailable() then
        print("SKIP: UniDic not available — " .. word)
        return
    end
    lu.assertEquals(stemmer.bookLemma(word), lemma, "book reading of " .. word)
    lu.assertEquals(stemmer.getBestPlainForm(word), lemma, "best plain form of " .. word)
end

local function expectOwnWord(word)
    if not unidicAvailable() then
        print("SKIP: UniDic not available — " .. word)
        return
    end
    lu.assertEquals(stemmer.bookLemma(word), "", word .. " is a word of its own")
end

-- The potential, the passive, the imperative, the past: the verb leads.
function test_Book_Yomeru()         expectBook("読める",       "読む") end
function test_Book_Ikeru()          expectBook("行ける",       "行く") end
function test_Book_Utareru()        expectBook("打たれる",     "打つ") end
function test_Book_Shiro()          expectBook("しろ",         "する") end
function test_Book_Shita()          expectBook("した",         "する") end
function test_Book_MotteIku()       expectBook("持っていく",   "持つ") end
function test_Book_Itadakimasu()    expectBook("いただきます", "いただく") end
function test_Book_FushigiGaru()    expectBook("不思議がる",   "不思議") end

-- Particles reach a verb only through a bare masu stem (で -> 出る).
function test_Book_ParticleWa()     expectOwnWord("は") end
function test_Book_ParticleNi()     expectOwnWord("に") end
function test_Book_ParticleDe()     expectOwnWord("で") end
function test_Book_ParticleTo()     expectOwnWord("と") end
-- Verbs of their own that look like a potential or a passive.
function test_Book_Akeru()          expectOwnWord("開ける") end
function test_Book_Ureru()          expectOwnWord("売れる") end
function test_Book_Wareru()         expectOwnWord("割れる") end
function test_Book_Toreru()         expectOwnWord("取れる") end
function test_Book_Umareru()        expectOwnWord("生まれる") end
-- Adverbs and expressions spelled like a te-form.
function test_Book_Aratamete()      expectOwnWord("改めて") end
function test_Book_Kesshite()       expectOwnWord("決して") end
function test_Book_Nitsuite()       expectOwnWord("について") end
-- くれ is くれる's before it is 来る's; the chain to くる does not lead.
function test_Book_Kure()           expectOwnWord("くれ") end
-- 下 written in kanji has no verb in it.
function test_Book_Shita_Kanji()    expectOwnWord("下") end

-- Short causatives (spec 032 T027): the books read 待たす as 待つ's, though
-- JMdict and UniDic list it as a verb, and 歩かす (UniDic's alone) as 歩く's.
-- A surface a chain merely crosses is not one: しました is not しむ's.
function test_Book_ShortCausative_Matasu()   expectBook("待たす", "待つ") end
function test_Book_ShortCausative_Arukasu()  expectBook("歩かす", "歩く") end
function test_Book_ShortCausative_NotShimashita() expectOwnWord("しました") end

-- Spec 040: register-validated compounds and voice through auxiliary stacks.
function test_Humble_NounCompound() expectLemma("応援いただきます", {"応援いただく"}) end
function test_Humble_SuruNoun() expectLemma("邁進致します", {"邁進致す"}) end
function test_Humble_Potential() expectLemma("ご覧頂けます", {"ご覧頂く"}) end
function test_Honorific_Stack() expectLemma("お取りになられました", {"お取りになる"}) end
function test_Honorific_RequiresCataloguedShape()
    lu.assertEquals(stemmer.compoundPos("お取りに下さる"), "")
end
function test_Voice_PassiveStack() expectLemma("されており", {"する"}) end
function test_Voice_CausativeStack() expectLemma("走らせてしまった", {"走る"}) end
function test_Book_BareStemHanashi() expectOwnWord("話し") end
function test_Book_BareStemYomi() expectOwnWord("読み") end

-- Spec 047: known UniDic lexemes, deictic pro-verbs and paradigm twins.
function test_UniDicOnly_Godan() expectLemma("寄り倒した", {"寄り倒す"}) end
function test_UniDicOnly_Ichidan() expectLemma("兼ね揃えています", {"兼ね揃える"}) end
function test_Deictic_SuruRequest() expectLemma("どうしてほしい", {"どうする"}) end
function test_Deictic_SuruPast() expectLemma("こうした", {"こうする"}) end
function test_Deictic_RejectsArbitraryAdverb()
    lu.assertEquals(stemmer.compoundPos("いつもする"), "")
end
function test_Paradigm_SuruCompound() expectLemma("指示した", {"指示する"}) end
function test_Paradigm_SuruVoice() expectLemma("科せられている", {"科する"}) end
function test_Paradigm_SuruProgressive() expectLemma("達している", {"達する"}) end
function test_Paradigm_GodanVoice() expectLemma("称される", {"称す"}) end
function test_Paradigm_PastKeepsCompetingReading() expectLemma("没した", {"没する"}) end
function test_UniDicOnly_CausativeKeepsUnderlyingVerb() expectLemma("蘇らせる", {"蘇る"}) end
function test_UniDicOnly_KanaCausative() expectLemma("さびさせ", {"さびる"}) end
function test_LexicalTransitiveKeepsDictionaryVerb() expectLemma("乾かしておきます", {"乾かす"}) end
function test_UniDicOnly_ExplanationMatchesValidation()
    local found = false
    for _, chain in ipairs(stemmer.explainChains("寄り倒した").chains) do
        if chain.base == "寄り倒す" then
            lu.assertEquals(chain.validated, "v5")
            found = true
        end
    end
    lu.assertTrue(found)
end

os.exit(lu.LuaUnit.run())
