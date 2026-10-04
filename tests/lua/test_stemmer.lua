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

package.preload["InflectionForms"] = function()
    return dofile("src/kaiwa_core/lua/inflection/forms.lua")
end
package.preload["JapaneseTransforms"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/transforms_ja.lua")
end
package.preload["Deinflector"] = function()
    return dofile("src/kaiwa_core/lua/deinflection/main.lua")
end

local stemmer = require("Stemmer")

JmdictSearch = JmdictSearch or {}
JmdictSearch.IDbyKanji = function()
    return {}
end
-- The scan's own lookups too (spec 038): nothing validates here.
JmdictSearch.idsOfSpelling = function()
    return {}, {}
end
JmdictSearch.idsOfPrefixes = function()
    return {}
end
JmdictSearch.posByID = function()
    return {}
end

local function listContains(list, value)
    for _, item in ipairs(list) do
        if item == value then
            return true
        end
    end
    return false
end

local function findDetailEntry(details, base)
    for _, entry in ipairs(details) do
        if entry.base == base then
            return entry
        end
    end
    return nil
end

function test_IchidanStemmer()
    local cases = {{
        word = "食べます",
        base = "食べる",
        method = "presentPoliteForm"
    }, {
        word = "食べた",
        base = "食べる",
        method = "pastSimpleForm"
    }, {
        word = "食べない",
        base = "食べる",
        method = "presentSimpleNegativeForm"
    }, {
        word = "食べ",
        base = "食べる",
        method = "formalConjunctiveForm"
    }, {
        word = "見て",
        base = "見る",
        method = "conjunctiveForm"
    }, {
        word = "起きたい",
        base = "起きる",
        method = "desireForm"
    }}

    for _, caseInfo in ipairs(cases) do
        local results = stemmer.getPlainForms(caseInfo.word)
        lu.assertTrue(listContains(results.ichidan, caseInfo.base),
            "Expected ichidan base not found for " .. caseInfo.word)
        local entry = findDetailEntry(results.details.ichidan, caseInfo.base)
        lu.assertNotIsNil(entry, "Missing ichidan detail for base " .. caseInfo.base)
        lu.assertTrue(listContains(entry.matches, caseInfo.method),
            string.format("Ichidan match %s not recorded for %s", caseInfo.method, caseInfo.word))
    end
end

function test_GodanStemmer()
    local cases = {{
        word = "書いた",
        base = "書く",
        method = "pastSimpleForm"
    }, {
        word = "書いて",
        base = "書く",
        method = "conjunctiveForm"
    }, {
        word = "書いている",
        base = "書く",
        method = "presentContinuousForm"
    }, {
        word = "読んで",
        base = "読む",
        method = "conjunctiveForm"
    }, {
        word = "泳いだ",
        base = "泳ぐ",
        method = "pastSimpleForm"
    }, {
        word = "行った",
        base = "行く",
        method = "pastSimpleForm"
    }}

    for _, caseInfo in ipairs(cases) do
        local results = stemmer.getPlainForms(caseInfo.word)
        lu.assertTrue(listContains(results.godan, caseInfo.base), "Expected godan base not found for " .. caseInfo.word)
        local entry = findDetailEntry(results.details.godan, caseInfo.base)
        lu.assertNotIsNil(entry, "Missing godan detail for base " .. caseInfo.base)
        lu.assertTrue(listContains(entry.matches, caseInfo.method),
            string.format("Godan match %s not recorded for %s", caseInfo.method, caseInfo.word))
    end
end

function test_IrregularStemmer()
    local cases = {{
        word = "した",
        base = "する",
        method = "pastSimpleForm"
    }, {
        word = "しない",
        base = "する",
        method = "presentSimpleNegativeForm"
    }, {
        word = "こない",
        base = "くる",
        method = "presentSimpleNegativeForm"
    }, {
        word = "あった",
        base = "ある",
        method = "pastSimpleForm"
    }}

    for _, caseInfo in ipairs(cases) do
        local results = stemmer.getPlainForms(caseInfo.word)
        lu.assertTrue(listContains(results.irregular, caseInfo.base),
            "Expected irregular base not found for " .. caseInfo.word)
        local entry = findDetailEntry(results.details.irregular, caseInfo.base)
        lu.assertNotIsNil(entry, "Missing irregular detail for base " .. caseInfo.base)
        lu.assertTrue(listContains(entry.matches, caseInfo.method),
            string.format("Irregular match %s not recorded for %s", caseInfo.method, caseInfo.word))
    end
end

-- 行く's って and った belong to the Iku/Yuku class alone: なって is なる's
-- (or なう's), never なく's; 行って and 持っていって are 行く's.
function test_IkuSuffixesStayWithIku()
    local function godan(word)
        local set = {}
        for _, base in ipairs(stemmer.getPlainForms(word).godan) do
            set[base] = true
        end
        return set
    end
    lu.assertNil(godan("なって")["なく"])
    lu.assertTrue(godan("なって")["なる"])
    lu.assertNil(godan("やった")["やく"])
    lu.assertTrue(godan("やった")["やる"])
    lu.assertTrue(godan("行って")["行く"])
    lu.assertTrue(godan("持っていった")["持っていく"])
    lu.assertTrue(godan("書いて")["書く"])
end

function test_AllListUniqueness()
    local results = stemmer.getPlainForms("書いている")
    lu.assertTrue(listContains(results.all, "書く"))

    local seen = {}
    for _, base in ipairs(results.all) do
        lu.assertNil(seen[base], "Duplicate base detected in combined list: " .. base)
        seen[base] = true
    end

    local mixed = stemmer.getPlainForms("した")
    lu.assertTrue(listContains(mixed.all, "する"))
    local seenMixed = {}
    for _, base in ipairs(mixed.all) do
        lu.assertNil(seenMixed[base], "Duplicate base detected in combined list: " .. base)
        seenMixed[base] = true
    end

    local noun = stemmer.getPlainForms("日本")
    lu.assertTrue(listContains(noun.all, "日本"))
    local seenNoun = {}
    for _, base in ipairs(noun.all) do
        lu.assertNil(seenNoun[base], "Duplicate base detected in combined list: " .. base)
        seenNoun[base] = true
    end
end

-- inflection/forms.lua is what C++ reads for a form's tense, polarity,
-- formality and label (spec 030, Phase 8). Every *Form method of the
-- ichidan, godan and irregular inflectors has an entry, and no entry names
-- a method that no inflector has; the two lists cannot drift apart again.
function test_EveryInflectorMethodHasAForm()
    local forms = stemmer.inflectionForms()
    lu.assertEquals(type(forms), "table")
    local inflectors = {
        ichidan = require("IchidanInflector"),
        godan = require("GodanInflector"),
        irregular = require("IrregularInflector")
    }
    local misses = {}
    local known = {}
    for name, module in pairs(inflectors) do
        for key, value in pairs(module) do
            -- The helpers (getTeForm, getTaForm) are not forms.
            if type(value) == "function" and key:match("Form$") and not key:match("^get") then
                known[key] = true
                local entry = forms[key]
                if type(entry) ~= "table" then
                    table.insert(misses, string.format("%s.%s has no entry in inflection/forms.lua", name, key))
                else
                    for _, field in ipairs({"tense", "polarity", "formality", "label"}) do
                        if type(entry[field]) ~= "string" or entry[field] == "" then
                            table.insert(misses, string.format("forms.%s has no %s", key, field))
                        end
                    end
                end
            end
        end
    end
    for key in pairs(forms) do
        if not known[key] then
            table.insert(misses, string.format("forms.%s names a method no verb inflector has", key))
        end
    end
    table.sort(misses)
    lu.assertEquals(misses, {})
end

-- The CLI's fallback policy, in Lua now: a word that does not end in
-- hiragana is not an inflected form and gets no stem.
function test_StemIfInflected()
    lu.assertEquals(stemmer.stemIfInflected("日本"), "")
    lu.assertEquals(stemmer.stemIfInflected("テレビ"), "")
    lu.assertEquals(stemmer.stemIfInflected(""), "")
    lu.assertEquals(stemmer.stemIfInflected(nil), "")
    lu.assertNotEquals(stemmer.stemIfInflected("食べた"), "")
end

-- What the analyzer used to keep as C++ lists (GRAMMAR-CPP-SWEEP, the
-- disposition's last table): the forms of する itself, UniDic's spellings of
-- する, and which words are passive or causative forms.
function test_SuruFormsComeFromTheInflector()
    for _, word in ipairs({"する", "した", "して", "します", "しない", "しなかった", "しよう", "させる", "される",
                           "しません"}) do
        lu.assertTrue(stemmer.isSuruForm(word), word)
        lu.assertTrue(stemmer.mayBeSuru(word), word)
        lu.assertEquals(stemmer.suruLemma(word, word), "する", word)
    end
    -- The bare stem stays itself (spec 030 T045); a word ending in する is
    -- offered する but keeps its own lemma.
    lu.assertFalse(stemmer.isSuruForm("し"))
    lu.assertFalse(stemmer.isSuruForm("愛する"))
    lu.assertTrue(stemmer.mayBeSuru("愛する"))
    lu.assertEquals(stemmer.suruLemma("愛する", "愛する"), "")
    lu.assertFalse(stemmer.mayBeSuru("食べる"))
    lu.assertFalse(stemmer.mayBeSuru(""))
    -- UniDic's spellings.
    lu.assertEquals(stemmer.dictionarySpelling("為る"), "する")
    lu.assertEquals(stemmer.dictionarySpelling("スル"), "する")
    lu.assertEquals(stemmer.dictionarySpelling("来る"), "来る")
    lu.assertEquals(stemmer.suruLemma("為た", "為る"), "する")
end

function test_VoiceFormsComeFromTheRuleTable()
    for _, word in ipairs({"食べられる", "見られる", "書かれる", "打たれる", "読ませる", "させる", "待たす"}) do
        lu.assertTrue(stemmer.isVoiceForm(word), word)
    end
    -- A potential is not one: 開ける is a verb of its own.
    for _, word in ipairs({"開ける", "読める", "食べる", "した", ""}) do
        lu.assertFalse(stemmer.isVoiceForm(word), word)
    end
end

os.exit(lu.LuaUnit.run())
