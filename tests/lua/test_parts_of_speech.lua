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
    -- New with the card's comparison (T050): the C++ gave "Noun" for both
    -- prenominal texts, by the "noun" in them, and an interjection's own text.
    lu.assertEquals(J("pre-noun adjectival (rentaishi)"), "Prenominal")
    lu.assertEquals(J("noun or verb acting prenominally"), "Prenominal")
    lu.assertEquals(J("adj-pn"), "Prenominal")
    lu.assertEquals(J("adj-f"), "Prenominal")
    lu.assertEquals(J("interjection (kandoushi)"), "Interjection")
    lu.assertEquals(J("int"), "Interjection")
    lu.assertEquals(J("pronoun"), "Noun")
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

local function row(pos1, conjugationType, conjugationForm, lemma)
    return { pos1 = pos1, conjugationType = conjugationType, conjugationForm = conjugationForm, lemma = lemma }
end

function test_BaseForms()
    lu.assertTrue(PartsOfSpeech.isBaseForm("*"))
    lu.assertTrue(PartsOfSpeech.isBaseForm("終止形-一般"))
    lu.assertTrue(PartsOfSpeech.isBaseForm(""))
    lu.assertTrue(PartsOfSpeech.isBaseForm(nil))
    lu.assertFalse(PartsOfSpeech.isBaseForm("連用形-一般"))
    lu.assertFalse(PartsOfSpeech.isBaseForm("未然形-一般"))
end

function test_Compare_Agree()
    local same = PartsOfSpeech.compare({ "Godan verb with 'tsu' ending", "intransitive verb" },
        { row("動詞", "五段-タ行", "終止形-一般", "待つ") })
    lu.assertTrue(same.agree)
    lu.assertEquals(same.jmdict, "Godan verb")
    lu.assertEquals(same.unidic, "Godan verb")
    -- A later JMdict POS that names UniDic's class is agreement.
    local suru = PartsOfSpeech.compare({ "suru verb - included", "noun (common) (futsuumeishi)" },
        { row("名詞", "*", "*", "勉強") })
    lu.assertTrue(suru.agree)
    -- UniDic's bare "Verb" agrees with any verb.
    lu.assertTrue(PartsOfSpeech.compare({ "Ichidan verb" }, { row("動詞", "特殊型", "*", "") }).agree)
    -- Any of UniDic's base-form rows will do: これ is a pronoun and an interjection.
    local kore = PartsOfSpeech.compare({ "pronoun" }, { row("感動詞", "*", "*", "これ"), row("代名詞", "*", "*", "此れ") })
    lu.assertTrue(kore.agree)
    lu.assertEquals(kore.unidic, "Interjection")
    -- One row may be given as itself.
    lu.assertTrue(PartsOfSpeech.compare({ "noun (common) (futsuumeishi)" }, row("名詞", "*", "*", "本")).agree)
    -- A prenominal is no longer a noun against 連体詞.
    lu.assertTrue(PartsOfSpeech.compare({ "pre-noun adjectival (rentaishi)" }, { row("連体詞", "*", "*", "此の") }).agree)
end

function test_Compare_Disagree()
    -- 便利 (the corpus, 2026-10-02): JMdict's keiyodoshi, UniDic's 名詞
    -- (普通名詞-形状詞可能). kaiwa_card/both_parts_of_speech_when_they_disagree.
    local benri = PartsOfSpeech.compare({ "adjectival nouns or quasi-adjectives (keiyodoshi)" },
        { row("名詞", "*", "*", "便利") })
    lu.assertFalse(benri.agree)
    lu.assertEquals(benri.jmdict, "Na-adjective")
    lu.assertEquals(benri.unidic, "Noun")
end

function test_Compare_AnotherWordsInflectionIsNotThisWord()
    -- An inflected row of another word spelled the same is not compared.
    local only = PartsOfSpeech.compare({ "Ichidan verb" }, { row("動詞", "五段-ラ行", "連用形-一般", "寝る") })
    lu.assertTrue(only.agree)
    lu.assertEquals(only.unidic, "")
end

function test_Compare_NothingToDisagreeAbout()
    -- A text no rule knows is not a class.
    lu.assertTrue(PartsOfSpeech.compare({ "expressions (phrases, clauses, etc.)" }, { row("名詞", "*", "*", "") }).agree)
    lu.assertTrue(PartsOfSpeech.compare({ "noun (common) (futsuumeishi)" }, { row("接続詞", "*", "*", "") }).agree)
    lu.assertTrue(PartsOfSpeech.compare({}, { row("名詞", "*", "*", "") }).agree)
    lu.assertTrue(PartsOfSpeech.compare({ "noun (common) (futsuumeishi)" }, {}).agree)
end

os.exit(lu.LuaUnit.run())
