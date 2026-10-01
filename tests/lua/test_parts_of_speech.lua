--[[
    PartsOfSpeech (spec 015 C003, spec 032 T048): one case for every rule.

    Written before the move, from the answers word_analyzer.cc's
    normalizePosFromJmdict and normalizePosFromUniDic gave (2026-10-02), so
    the module answers as the C++ did - except where the C++ never gave
    the answer it meant to: the three 品詞 that contain "動詞" without being
    verbs (test_Unidic_NotVerbsThoughTheyContainVerb), and the irregular
    verbs by the 活用型 UniDic actually writes (test_Unidic_Verbs).

    Run: KAIWA_CLI --script tests/lua/test_parts_of_speech.lua
]]

local lu = require('LuaUnit')
local PartsOfSpeech = require("PartsOfSpeech")

local J = PartsOfSpeech.fromJmdict
local U = PartsOfSpeech.fromUnidic

function test_Jmdict_Verbs()
    lu.assertEquals(J("Ichidan verb"), "Ichidan verb")
    lu.assertEquals(J("Ichidan verb - zuru verb (alternative form of -jiru verbs)"), "Ichidan verb")
    lu.assertEquals(J("Godan verb with 'ku' ending"), "Godan verb")
    lu.assertEquals(J("Godan verb - Iku/Yuku special class"), "Godan verb")
    lu.assertEquals(J("irregular nu verb"), "Godan verb") -- asked before "irregular"
    lu.assertEquals(J("Irregular nu verb"), "Godan verb")
    lu.assertEquals(J("suru verb - irregular"), "Irregular verb")
    lu.assertEquals(J("suru verb - included"), "Irregular verb")
    lu.assertEquals(J("Kuru verb - special class"), "Irregular verb")
    lu.assertEquals(J("vs"), "Irregular verb")
    lu.assertEquals(J("vs-i"), "Irregular verb")
    lu.assertEquals(J("vs-s"), "Irregular verb")
    lu.assertEquals(J("vs-c"), "Irregular verb")
    lu.assertEquals(J("VS"), "Irregular verb")
end

function test_Jmdict_Adjectives()
    lu.assertEquals(J("adjectival nouns or quasi-adjectives (keiyodoshi)"), "Na-adjective")
    lu.assertEquals(J("na-adjective"), "Na-adjective")
    lu.assertEquals(J("adj-na"), "Na-adjective")
    lu.assertEquals(J("adjective (keiyoushi)"), "I-adjective")
    lu.assertEquals(J("adjective (keiyoushi) - yoi/ii class"), "I-adjective")
    lu.assertEquals(J("i-adjective"), "I-adjective")
    lu.assertEquals(J("adj-i"), "I-adjective")
    lu.assertEquals(J("adj-ix"), "I-adjective")
end

function test_Jmdict_TheRest()
    lu.assertEquals(J("adverb (fukushi)"), "Adverb")
    lu.assertEquals(J("adverbial noun (fukushitekimeishi)"), "Adverb") -- asked before "noun"
    lu.assertEquals(J("adverb taking the 'to' particle"), "Adverb")
    lu.assertEquals(J("adv"), "Adverb")
    lu.assertEquals(J("adv-to"), "Adverb")
    lu.assertEquals(J("particle"), "Particle")
    lu.assertEquals(J("prt"), "Particle")
    lu.assertEquals(J("pt"), "Particle")
    lu.assertEquals(J("noun (common) (futsuumeishi)"), "Noun")
    lu.assertEquals(J("pre-noun adjectival (rentaishi)"), "Noun") -- "noun" in "pre-noun"
    lu.assertEquals(J("counter"), "Noun")
    lu.assertEquals(J("n"), "Noun")
    lu.assertEquals(J("n-suf"), "Noun")
    lu.assertEquals(J("n-pref"), "Noun")
    lu.assertEquals(J("n-t"), "Noun")
    lu.assertEquals(J("n-adv"), "Noun")
    lu.assertEquals(J("pn"), "Noun")
end

function test_Jmdict_NothingAndUnnamed()
    lu.assertEquals(J(""), "Unknown")
    lu.assertEquals(J(nil), "Unknown")
    lu.assertEquals(J("expressions (phrases, clauses, etc.)"), "expressions (phrases, clauses, etc.)")
    lu.assertEquals(J("conjunction"), "conjunction")
    lu.assertEquals(J("v5k"), "v5k") -- a verb code no rule names, as the C++ had it
end

function test_Unidic_Verbs()
    lu.assertEquals(U("動詞", "上一段-ア行"), "Ichidan verb")
    lu.assertEquals(U("動詞", "下一段-バ行"), "Ichidan verb")
    lu.assertEquals(U("動詞", "下二段-ダ行"), "Ichidan verb")
    -- The C++ asked for "サ変" and "カ変", which UniDic never writes, and
    -- gave "Verb" for all five.
    lu.assertEquals(U("動詞", "サ行変格"), "Irregular verb")
    lu.assertEquals(U("動詞", "カ行変格"), "Irregular verb")
    lu.assertEquals(U("動詞", "文語サ行変格"), "Irregular verb")
    lu.assertEquals(U("動詞", "文語カ行変格"), "Irregular verb")
    lu.assertEquals(U("動詞", "文語ラ行変格"), "Irregular verb")
    lu.assertEquals(U("動詞", "特殊型"), "Verb")
    lu.assertEquals(U("動詞", "五段-カ行"), "Godan verb")
    lu.assertEquals(U("動詞", "四段-ラ行"), "Godan verb")
    lu.assertEquals(U("動詞", "子音動詞"), "Godan verb")
    lu.assertEquals(U("動詞", ""), "Verb")
    lu.assertEquals(U("動詞", nil), "Verb")
end

function test_Unidic_NotVerbsThoughTheyContainVerb()
    -- The C++ asked "動詞" first and gave "Verb", "Ichidan verb", "Verb".
    lu.assertEquals(U("助動詞", "助動詞-タ", "た"), "Auxiliary verb")
    lu.assertEquals(U("助動詞", "下一段-サ行", "せる"), "Auxiliary verb")
    lu.assertEquals(U("助動詞", "サ行変格", "する"), "Irregular verb")
    lu.assertEquals(U("助動詞", "助動詞-マス"), "Auxiliary verb")
    lu.assertEquals(U("感動詞", ""), "Interjection")
    lu.assertEquals(U("形容動詞", ""), "Na-adjective")
end

function test_Unidic_TheRest()
    lu.assertEquals(U("名詞", ""), "Noun")
    lu.assertEquals(U("代名詞", ""), "Noun")
    lu.assertEquals(U("形容詞", "形容詞"), "I-adjective")
    lu.assertEquals(U("形状詞", ""), "Na-adjective")
    lu.assertEquals(U("助詞", ""), "Particle")
    lu.assertEquals(U("副詞", ""), "Adverb")
    lu.assertEquals(U("連体詞", ""), "Prenominal")
    lu.assertEquals(U("接続詞", ""), "接続詞")
    lu.assertEquals(U("", ""), "")
    lu.assertEquals(U(nil, nil), "")
end

function test_Compare_Agree()
    local same = PartsOfSpeech.compare({ "Godan verb with 'tsu' ending", "intransitive verb" },
        { pos1 = "動詞", conjugationType = "五段-タ行" })
    lu.assertTrue(same.agree)
    lu.assertEquals(same.jmdict, "Godan verb")
    lu.assertEquals(same.unidic, "Godan verb")
    -- A later JMdict POS that names UniDic's class is agreement.
    local suru = PartsOfSpeech.compare({ "suru verb - included", "noun (common) (futsuumeishi)" },
        { pos1 = "名詞", conjugationType = "" })
    lu.assertTrue(suru.agree)
    -- UniDic's bare "Verb" agrees with any verb.
    local verb = PartsOfSpeech.compare({ "Ichidan verb" }, { pos1 = "動詞", conjugationType = "" })
    lu.assertTrue(verb.agree)
end

function test_Compare_Disagree()
    local rentai = PartsOfSpeech.compare({ "pre-noun adjectival (rentaishi)" },
        { pos1 = "連体詞", conjugationType = "" })
    lu.assertFalse(rentai.agree)
    lu.assertEquals(rentai.jmdict, "Noun")
    lu.assertEquals(rentai.unidic, "Prenominal")
end

function test_Compare_NothingToDisagreeAbout()
    -- A text no rule knows is not a class.
    lu.assertTrue(PartsOfSpeech.compare({ "expressions (phrases, clauses, etc.)" },
        { pos1 = "名詞", conjugationType = "" }).agree)
    lu.assertTrue(PartsOfSpeech.compare({ "noun (common) (futsuumeishi)" },
        { pos1 = "接続詞", conjugationType = "" }).agree)
    lu.assertTrue(PartsOfSpeech.compare({}, { pos1 = "名詞", conjugationType = "" }).agree)
end

os.exit(lu.LuaUnit.run())
