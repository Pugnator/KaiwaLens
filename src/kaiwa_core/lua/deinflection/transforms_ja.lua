--[[
    Japanese deinflection rule table (issue #286).

    Authored for KaiwaLens from standard conjugation grammar. Structure:

    conditions: name -> { isDictionaryForm?, subConditions? }
      Dictionary-form conditions correspond to JMdict POS classes and gate
      final validation; the others are intermediate grammatical states.

    transforms: array of { id, name, description?, rules }
      rule = { suffix_in, suffix_out, conditions_in, conditions_out }
      A rule fires on raw text (conditions == 0) or when the current state
      intersects conditions_in; the result carries conditions_out.

    Naming: v1 = ichidan (v1d dictionary form, v1p progressive/auxiliary てる
    stem which also conjugates as ichidan), v5 = godan, vk = 来る, vs = する,
    adj-i = i-adjective. States: te (te-form), masu (ます stem reachable),
    nai (ない form), ta (plain past reachable).

    The engine over-generates by design — impossible candidates are dropped by
    dictionary validation. Rules therefore favour coverage over precision.

    Each group is checked when the table loads (deinflection/main.lua): a
    stable id, a name, rules of four fields naming known conditions, and
    the grammar it contributes to a chain as data - `tense = "past"`,
    `polarity = "negative"`, `formality = "polite"`, `voice = "passive"`
    (or "causative", "potential") - which the analyzer
    reads instead of guessing from the English of the name. A group with
    no such field contributes the default (present, positive, plain).
    Every group has a case in tests/lua/test_deinflect.lua that proves it;
    that test lists the ids it knows, so a new group fails it until it has
    one (GRAMMAR-CPP-SWEEP 2026-09-29, finding 3).

    Every group also says where its forms come from (spec 030): `source`
    lists the corpus families it serves, "<source>:<family>" as
    tests/data/grammar/<source>.lua names them, or is empty with a
    `source_note` saying why the books have none (a dialect contraction, a
    chapter not yet read). The shape is checked at load; that every cited
    family exists and names the group back is tests/lua/test_grammar_corpus.lua's.

    Some spellings are derived rather than written out, at the end of this
    file (2026-10-02), so a form added for one is had by all:
      * 來る, the old form of 来る: every rule that names 来 has a 來 twin;
      * 為る, する written in kanji: every する rule has a 為 twin (します ->
        為ます, される -> 為れる, させる -> 為せる and 為させる);
      * ～ずる verbs (論ずる, class vz) conjugate as する with the voiced
        stem (論じます, 論ぜず, 論ずれば): every する rule has a ずる twin;
      * historical kana (歴史的仮名遣い) for う-verbs, whose stem was written
        in the は row: every う-verb rule on わ/い/う/え has a は/ひ/ふ/へ twin
        (思はない, 思ひます, 思へば), leading to the modern 思う.
    The twins join the group of the rule they copy, so they carry its grammar.
    Two more derivations: 逝く and 往く take 行く's irregular te and ta
    (逝った), and いい takes its forms on よ (よかった, よくない).

    A group may say `once = true`: it appears at most once in a chain (or
    `once = "<step>"`, shared by groups that are one step), so
    見させさせる and 見ていている do not reach 見る. And `whole = true`: its
    rules fire only on the whole text - the copula's forms and ある's ない
    are words, not endings to strip from other words.
]] local M = {}

M.conditions = {
    ["v1"] = {
        isDictionaryForm = true,
        subConditions = {"v1d", "v1p"}
    },
    ["v1d"] = {},
    ["v1p"] = {},
    ["v5"] = {
        isDictionaryForm = true
    },
    ["vk"] = {
        isDictionaryForm = true
    },
    ["vs"] = {
        isDictionaryForm = true
    },
    -- ～ずる verbs (論ずる, 感ずる): する's conjugation on a voiced stem.
    ["vz"] = {
        isDictionaryForm = true
    },
    ["adj-i"] = {
        isDictionaryForm = true
    },
    -- A noun that takes する (勉強, 仕事): what remains of 仕事なさる and
    -- お願いいたします.
    ["n-vs"] = {
        isDictionaryForm = true
    },
    -- The copula だ and its polite です, as words of their own (だった, でした).
    ["cop"] = {
        isDictionaryForm = true
    },
    -- な-adjectives (形容動詞): the stem is the dictionary form (静か).
    ["adj-na"] = {
        isDictionaryForm = true
    },
    ["te"] = {},
    ["masu"] = {},
    ["nai"] = {},
    ["ta"] = {}
}

-- Shorthand: r(in, out, condIn, condOut[, never]), never listing the
-- endings the result may not have.
local function r(suffix_in, suffix_out, conditions_in, conditions_out, never)
    return {suffix_in, suffix_out, conditions_in, conditions_out, never}
end

-- The auxiliary ～ていく conjugates as 行く: its て and た are ～ていって and
-- ～ていった, and its contraction's ～てって. So the generic ～いて and ～いた
-- never come back to it: 見ていて is neither 見ていく's て nor 見てく's.
local NOT_IKU = {"ていく", "でいく", "てく", "でく"}

M.transforms = {
    -- ── Politeness ──────────────────────────────────────────────────────
    {
        id = "masu",
        source = {"lavrentiev:polite_masu"},
        formality = "polite",
        name = "～ます (polite)",
        description = "Polite non-past. Attaches to the continuative stem.",
        rules = {
            r("ます", "る", {"masu"}, {"v1"}),
            r("います", "う", {"masu"}, {"v5"}),
            r("きます", "く", {"masu"}, {"v5"}),
            r("ぎます", "ぐ", {"masu"}, {"v5"}),
            r("します", "す", {"masu"}, {"v5"}),
            r("ちます", "つ", {"masu"}, {"v5"}),
            r("にます", "ぬ", {"masu"}, {"v5"}),
            r("びます", "ぶ", {"masu"}, {"v5"}),
            r("みます", "む", {"masu"}, {"v5"}),
            r("ります", "る", {"masu"}, {"v5"}),
            r("します", "する", {"masu"}, {"vs"}),
            r("きます", "くる", {"masu"}, {"vk"}),
            r("来ます", "来る", {"masu"}, {"vk"}),
            -- The five honorific godan verbs take い, not り, before ます:
            -- いらっしゃいます, おっしゃいます, なさいます, くださいます,
            -- ございます.
            r("ゃいます", "ゃる", {"masu"}, {"v5"}),
            r("さいます", "さる", {"masu"}, {"v5"}),
            r("ざいます", "ざる", {"masu"}, {"v5"}),
            r("座います", "座る", {"masu"}, {"v5"}), -- 御座います, ご座います
            r("仰います", "仰る", {"masu"}, {"v5"}),
            r("仰有います", "仰有る", {"masu"}, {"v5"})
        }
    }, {
        -- One group per form: a group's tense and polarity are the grammar of
        -- every rule in it, and ません, ませんでした and ましょう in this one
        -- read as past and positive (review, 2026-10-01).
        id = "mashita",
        source = {"lavrentiev:polite_masu"},
        tense = "past",
        formality = "polite",
        name = "～ました (polite past)",
        -- From the た state too: ましたら, ましたり.
        rules = {r("ました", "ます", {"ta"}, {"masu"})}
    }, {
        id = "masen",
        source = {"lavrentiev:polite_masu"},
        polarity = "negative",
        formality = "polite",
        name = "～ません (polite negative)",
        rules = {
            r("ません", "ます", {"masu"}, {"masu"}),
            r("ませんで", "ます", {"te"}, {"masu"}) -- the polite negative て
        }
    }, {
        id = "masen_deshita",
        source = {"lavrentiev:polite_masu"},
        tense = "past",
        polarity = "negative",
        formality = "polite",
        name = "～ませんでした (polite past negative)",
        rules = {
            r("ませんでした", "ます", {"ta"}, {"masu"}),
            -- The colloquial past of ません, ない's かった on ません.
            r("ませんかった", "ます", {}, {"masu"})
        }
    }, {
        id = "mashou",
        source = {"lavrentiev:volitional"},
        formality = "polite",
        name = "～ましょう (polite volitional)",
        rules = {
            r("ましょう", "ます", {}, {"masu"}),
            r("ませう", "ます", {}, {"masu"}), -- historical kana
            r("ましょっか", "ます", {}, {"masu"}) -- ましょうか, clipped
        }
    }, {
        id = "mashite",
        source = {},
        source_note = "The polite て form ～まして is in none of the books' morphology chapters read so far.",
        formality = "polite",
        name = "～まして (polite te-form)",
        rules = {r("まして", "ます", {"te"}, {"masu"})}
    }, {
        id = "mase",
        source = {},
        source_note = "The polite imperative ～ませ (いらっしゃいませ) is in none of the books' morphology chapters read so far.",
        formality = "polite",
        name = "～ませ (polite imperative)",
        rules = {r("ませ", "ます", {}, {"masu"})}
    }, {
        id = "masureba",
        source = {},
        source_note = "The polite ～ますれば is formal speech, in none of the books' morphology chapters read so far.",
        formality = "polite",
        name = "～ますれば (polite conditional, formal)",
        rules = {r("ますれば", "ます", {}, {"masu"})}
    }, {
        id = "masumai",
        source = {},
        source_note = "The polite negative volitional ～ますまい is in none of the books' morphology chapters read so far.",
        polarity = "negative",
        formality = "polite",
        name = "～ますまい (polite negative volitional)",
        rules = {r("ますまい", "ます", {}, {"masu"}), r("ませんまい", "ます", {}, {"masu"})}
    }, -- ── te-form and the auxiliary hub ───────────────────────────────────
    {
        id = "te",
        source = {"lavrentiev:te_form", "lavrentiev:adj_te"},
        name = "～て (te-form)",
        description = "Connective form; the attachment point of most auxiliaries.",
        rules = {
            r("て", "る", {"te"}, {"v1"}),
            r("いて", "く", {"te"}, {"v5"}, NOT_IKU),
            r("いで", "ぐ", {"te"}, {"v5"}),
            r("して", "す", {"te"}, {"v5"}),
            r("って", "う", {"te"}, {"v5"}),
            r("って", "つ", {"te"}, {"v5"}),
            r("って", "る", {"te"}, {"v5"}),
            r("行って", "行く", {"te"}, {"v5"}),
            r("いって", "いく", {"te"}, {"v5"}),
            r("んで", "ぬ", {"te"}, {"v5"}),
            r("んで", "ぶ", {"te"}, {"v5"}),
            r("んで", "む", {"te"}, {"v5"}),
            r("して", "する", {"te"}, {"vs"}),
            r("きて", "くる", {"te"}, {"vk"}),
            r("来て", "来る", {"te"}, {"vk"}),
            r("くて", "い", {"te"}, {"adj-i"})
        }
    }, {
        id = "teiru",
        once = true,
        source = {"lavrentiev:progressive_teiru"},
        name = "～ている (progressive/resultative)",
        description = "Ongoing action or resulting state. い is often dropped in speech.",
        rules = { -- full and contracted; both land on the te-form state
        r("ている", "て", {"v1p"}, {"te"}), r("でいる", "で", {"v1p"}, {"te"}), r("てる", "て", {"v1p"}, {"te"}),
        r("でる", "で", {"v1p"}, {"te"}), -- direct casual conjugations of the contracted stem (てた/てます…)
        -- arrive here via the v1 rules because てる conjugates as ichidan.
        r("ておる", "て", {"v5"}, {"te"}), r("でおる", "で", {"v5"}, {"te"}),
        -- ゐる, いる in historical kana.
        r("てゐる", "て", {"v1p"}, {"te"}), r("でゐる", "で", {"v1p"}, {"te"})}
    }, {
        id = "teshimau",
        once = true,
        source = {"lavrentiev:completive_teshimau"},
        name = "～てしまう (completion/regret)",
        rules = {
            r("てしまう", "て", {"v5"}, {"te"}),
            r("でしまう", "で", {"v5"}, {"te"}),
            r("てまう", "て", {"v5"}, {"te"}), -- Kansai: やめてまう, やめてまえ
            r("でまう", "で", {"v5"}, {"te"}),
            r("ちゃう", "る", {"v5"}, {"v1"}),
            r("いちゃう", "く", {"v5"}, {"v5"}),
            r("しちゃう", "す", {"v5"}, {"v5"}),
            r("っちゃう", "う", {"v5"}, {"v5"}),
            r("っちゃう", "つ", {"v5"}, {"v5"}),
            r("っちゃう", "る", {"v5"}, {"v5"}),
            r("んじゃう", "ぬ", {"v5"}, {"v5"}),
            r("んじゃう", "ぶ", {"v5"}, {"v5"}),
            r("んじゃう", "む", {"v5"}, {"v5"}),
            r("しちゃう", "する", {"v5"}, {"vs"}),
            -- 行く takes 行って, not *行いて, so its contraction needs naming
            -- outright — the っ-rules above all reconstruct う/つ/る.
            r("行っちゃう", "行く", {"v5"}, {"v5"}),
            r("いっちゃう", "いく", {"v5"}, {"v5"}),
            r("いじゃう", "ぐ", {"v5"}, {"v5"}), -- 泳いじゃう
            r("来ちゃう", "来る", {"v5"}, {"vk"}),
            r("きちゃう", "くる", {"v5"}, {"vk"})
        }
    }, {
        id = "teoku",
        once = true,
        source = {"lavrentiev:preparatory_teoku"},
        name = "～ておく (preparation)",
        rules = {
            r("ておく", "て", {"v5"}, {"te"}),
            r("でおく", "で", {"v5"}, {"te"}),
            r("とく", "て", {"v5"}, {"te"}),
            r("どく", "で", {"v5"}, {"te"})
        }
    }, {
        id = "temiru",
        once = true,
        source = {"lavrentiev:attempt_temiru"},
        name = "～てみる (try doing)",
        rules = {
            r("てみる", "て", {"v1"}, {"te"}),
            r("でみる", "で", {"v1"}, {"te"}),
            r("て見る", "て", {"v1"}, {"te"}),
            r("で見る", "で", {"v1"}, {"te"})
        }
    }, {
        id = "tearu",
        once = true,
        source = {"lavrentiev:resultative_tearu"},
        name = "～てある (resulting state)",
        rules = {
            r("てある", "て", {"v5"}, {"te"}),
            r("である", "で", {"v5"}, {"te"})
        }
    }, {
        id = "teiku_tekuru",
        once = true,
        source = {"lavrentiev:directional_teiku", "lavrentiev:directional_tekuru"},
        name = "～ていく・てくる (directional)",
        rules = {
            r("ていく", "て", {"v5"}, {"te"}),
            r("でいく", "で", {"v5"}, {"te"}),
            -- The spoken contraction: 持ってく, and through the godan
            -- negative, 持ってかない.
            r("てく", "て", {"v5"}, {"te"}),
            r("でく", "で", {"v5"}, {"te"}),
            r("てくる", "て", {"vk"}, {"te"}),
            r("でくる", "で", {"vk"}, {"te"}),
            r("て行く", "て", {"v5"}, {"te"}),
            r("で行く", "で", {"v5"}, {"te"}),
            r("てゆく", "て", {"v5"}, {"te"}),
            r("でゆく", "で", {"v5"}, {"te"}),
            r("て来る", "て", {"vk"}, {"te"}),
            r("で来る", "で", {"vk"}, {"te"})
        }
    }, {
        id = "benefactive",
        once = true,
        source = {},
        source_note = "The giving and receiving auxiliaries after て are in S1's chapters after §97, outside the morphology slice; cite when read.",
        name = "～てあげる・くれる・もらう (giving and receiving)",
        description = "Done for someone, or had done: 買ってあげる, 焼いてくれる, 洗ってもらう, and their "
            .. "humble and honorific forms.",
        rules = {
            r("てあげる", "て", {"v1"}, {"te"}), r("であげる", "で", {"v1"}, {"te"}),
            r("てくれる", "て", {"v1"}, {"te"}), r("でくれる", "で", {"v1"}, {"te"}),
            r("てもらう", "て", {"v5"}, {"te"}), r("でもらう", "で", {"v5"}, {"te"}),
            r("て貰う", "て", {"v5"}, {"te"}), r("で貰う", "で", {"v5"}, {"te"}),
            r("てやる", "て", {"v5"}, {"te"}), r("でやる", "で", {"v5"}, {"te"}),
            r("ていただく", "て", {"v5"}, {"te"}), r("でいただく", "で", {"v5"}, {"te"}),
            r("て頂く", "て", {"v5"}, {"te"}), r("で頂く", "で", {"v5"}, {"te"}),
            r("てくださる", "て", {"v5"}, {"te"}), r("でくださる", "で", {"v5"}, {"te"}),
            r("て下さる", "て", {"v5"}, {"te"}), r("で下さる", "で", {"v5"}, {"te"}),
            r("て差し上げる", "て", {"v1"}, {"te"}), r("で差し上げる", "で", {"v1"}, {"te"}),
            r("てさしあげる", "て", {"v1"}, {"te"}), r("でさしあげる", "で", {"v1"}, {"te"})
        }
    }, {
        id = "te_irassharu",
        once = true,
        source = {},
        source_note = "The respectful ～ていらっしゃる is S1 §152-§159 (speech styles), outside the morphology slice; cite when read.",
        name = "～ていらっしゃる (respectful continuous)",
        rules = {
            r("ていらっしゃる", "て", {"v5"}, {"te"}), r("でいらっしゃる", "で", {"v5"}, {"te"}),
            r("てらっしゃる", "て", {"v5"}, {"te"}), r("でらっしゃる", "で", {"v5"}, {"te"})
        }
    }, {
        id = "tekudasai",
        source = {"lavrentiev:imperative_negative_request"},
        formality = "polite",
        name = "～てください (polite request)",
        rules = {
            r("てください", "て", {}, {"te"}),
            r("でください", "で", {}, {"te"}),
            r("て下さい", "て", {}, {"te"})
        }
    }, -- ── Negation ────────────────────────────────────────────────────────
    {
        id = "nai",
        source = {"lavrentiev:negative_nai", "lavrentiev:adj_negative", "lavrentiev:negative_naide"},
        polarity = "negative",
        name = "～ない (negative)",
        description = "Plain negative. Conjugates as an i-adjective.",
        rules = {
            r("ない", "る", {"nai"}, {"v1"}),
            r("わない", "う", {"nai"}, {"v5"}),
            r("かない", "く", {"nai"}, {"v5"}),
            r("がない", "ぐ", {"nai"}, {"v5"}),
            r("さない", "す", {"nai"}, {"v5"}),
            r("たない", "つ", {"nai"}, {"v5"}),
            r("なない", "ぬ", {"nai"}, {"v5"}),
            r("ばない", "ぶ", {"nai"}, {"v5"}),
            r("まない", "む", {"nai"}, {"v5"}),
            r("らない", "る", {"nai"}, {"v5"}),
            r("しない", "する", {"nai"}, {"vs"}),
            r("こない", "くる", {"nai"}, {"vk"}),
            r("来ない", "来る", {"nai"}, {"vk"}),
            r("くない", "い", {"nai"}, {"adj-i"}),
            -- The adverbial negative: 使わなく(なる), できなく.
            r("なく", "ない", {}, {"nai"}),
            r("なかろう", "ない", {}, {"nai"}), -- the written presumptive: 離さなかろう
            -- The special する verbs take the godan negative too: 愛さない.
            r("さない", "する", {"nai"}, {"vs"})
        }
    }, {
        id = "nakatta",
        source = {"lavrentiev:negative_past", "lavrentiev:adj_negative"},
        tense = "past",
        polarity = "negative",
        name = "～なかった (past negative)",
        -- From the た state too: なかったら, なかったり.
        rules = {r("なかった", "ない", {"ta"}, {"nai"})}
    }, {
        id = "nakereba",
        source = {"lavrentiev:negative_nakute", "lavrentiev:conditional_ba", "lavrentiev:adj_negative"},
        polarity = "negative",
        name = "～なければ (negative conditional)",
        rules = {
            r("なければ", "ない", {}, {"nai"}),
            -- Obligation: ならない conjugates as ない does (なければならなかった).
            r("なければならない", "ない", {"nai"}, {"nai"}),
            r("なければならず", "ない", {}, {"nai"}), -- and the written ず: 接していなければならず
            r("ねばならず", "ない", {}, {"nai"}),
            r("なきゃ", "ない", {}, {"nai"}),
            -- Also from the te state: なくても comes back through temo as なくて.
            r("なくて", "ない", {"te"}, {"nai"})
        }
    }, -- ── Past ────────────────────────────────────────────────────────────
    {
        id = "ta",
        source = {"lavrentiev:past", "lavrentiev:adj_past", "lavrentiev:verbal_adjective_ta"},
        tense = "past",
        name = "～た (plain past)",
        rules = {
            r("た", "る", {"ta"}, {"v1"}),
            r("いた", "く", {"ta"}, {"v5"}, NOT_IKU),
            r("いだ", "ぐ", {"ta"}, {"v5"}),
            r("した", "す", {"ta"}, {"v5"}),
            r("った", "う", {"ta"}, {"v5"}),
            r("った", "つ", {"ta"}, {"v5"}),
            r("った", "る", {"ta"}, {"v5"}),
            r("行った", "行く", {"ta"}, {"v5"}),
            r("いった", "いく", {"ta"}, {"v5"}),
            r("んだ", "ぬ", {"ta"}, {"v5"}),
            r("んだ", "ぶ", {"ta"}, {"v5"}),
            r("んだ", "む", {"ta"}, {"v5"}),
            r("した", "する", {"ta"}, {"vs"}),
            r("きた", "くる", {"ta"}, {"vk"}),
            r("来た", "来る", {"ta"}, {"vk"}),
            r("かった", "い", {"ta"}, {"adj-i"})
        }
    }, {
        id = "tara",
        source = {"lavrentiev:conditional_tara", "lavrentiev:adj_tara"},
        name = "～たら (conditional)",
        rules = {
            r("たら", "た", {}, {"ta"}),
            r("だら", "だ", {}, {"ta"})
        }
    }, {
        id = "tari",
        source = {"lavrentiev:representative_tari", "lavrentiev:adj_tari"},
        name = "～たり (representative)",
        rules = {
            r("たり", "た", {}, {"ta"}),
            r("だり", "だ", {}, {"ta"})
        }
    }, -- ── Desire / potential / passive / causative ───────────────────────
    {
        id = "tai",
        source = {"lavrentiev:desiderative_tai", "lavrentiev:desiderative_tagaru"},
        name = "～たい (desire)",
        description = "Wanting to do. Conjugates as an i-adjective.",
        rules = {
            r("たい", "る", {"adj-i"}, {"v1"}),
            r("いたい", "う", {"adj-i"}, {"v5"}),
            r("きたい", "く", {"adj-i"}, {"v5"}),
            r("ぎたい", "ぐ", {"adj-i"}, {"v5"}),
            r("したい", "す", {"adj-i"}, {"v5"}),
            r("ちたい", "つ", {"adj-i"}, {"v5"}),
            r("にたい", "ぬ", {"adj-i"}, {"v5"}),
            r("びたい", "ぶ", {"adj-i"}, {"v5"}),
            r("みたい", "む", {"adj-i"}, {"v5"}),
            r("りたい", "る", {"adj-i"}, {"v5"}),
            r("したい", "する", {"adj-i"}, {"vs"}),
            r("きたい", "くる", {"adj-i"}, {"vk"}),
            r("来たい", "来る", {"adj-i"}, {"vk"})
        }
    }, {
        id = "potential",
        voice = "potential",
        source = {"lavrentiev:potential"},
        name = "potential (～られる/～える)",
        rules = {
            r("られる", "る", {"v1"}, {"v1"}),
            r("える", "う", {"v1"}, {"v5"}),
            r("ける", "く", {"v1"}, {"v5"}),
            r("げる", "ぐ", {"v1"}, {"v5"}),
            r("せる", "す", {"v1"}, {"v5"}),
            r("てる", "つ", {"v1"}, {"v5"}),
            r("ねる", "ぬ", {"v1"}, {"v5"}),
            r("べる", "ぶ", {"v1"}, {"v5"}),
            r("める", "む", {"v1"}, {"v5"}),
            r("れる", "る", {"v1"}, {"v5"}),
            r("できる", "する", {"v1"}, {"vs"}),
            r("出来る", "する", {"v1"}, {"vs"}),
            r("しられる", "する", {"v1"}, {"vs"}), -- 発しられる
            r("せる", "する", {"v1"}, {"vs"}),
            r("こられる", "くる", {"v1"}, {"vk"}),
            r("来られる", "来る", {"v1"}, {"vk"})
        }
    }, {
        id = "passive",
        voice = "passive",
        source = {"lavrentiev:passive", "lavrentiev:causative_passive"},
        name = "passive (～られる/～れる)",
        rules = {
            r("られる", "る", {"v1"}, {"v1"}),
            r("われる", "う", {"v1"}, {"v5"}),
            r("かれる", "く", {"v1"}, {"v5"}),
            r("がれる", "ぐ", {"v1"}, {"v5"}),
            r("される", "す", {"v1"}, {"v5"}),
            r("たれる", "つ", {"v1"}, {"v5"}),
            r("なれる", "ぬ", {"v1"}, {"v5"}),
            r("ばれる", "ぶ", {"v1"}, {"v5"}),
            r("まれる", "む", {"v1"}, {"v5"}),
            r("られる", "る", {"v1"}, {"v5"}),
            r("される", "する", {"v1"}, {"vs"}),
            r("為られる", "為る", {"v1"}, {"vs"}),
            r("せらる", "する", {}, {"vs"}), -- the written passive: 実施せらる
            r("ぜられる", "ずる", {"v1"}, {"vz"}), -- 論ぜられる
            r("じされる", "ずる", {"v1"}, {"vz"}),
            r("ぜされる", "ずる", {"v1"}, {"vz"}),
            r("こられる", "くる", {"v1"}, {"vk"}),
            r("来られる", "来る", {"v1"}, {"vk"})
        }
    }, {
        id = "causative",
        voice = "causative",
        once = "causative",
        source = {"lavrentiev:causative", "lavrentiev:causative_passive"},
        name = "causative (～させる/～せる)",
        rules = {
            r("させる", "る", {"v1"}, {"v1"}),
            r("わせる", "う", {"v1"}, {"v5"}),
            r("かせる", "く", {"v1"}, {"v5"}),
            r("がせる", "ぐ", {"v1"}, {"v5"}),
            r("させる", "す", {"v1"}, {"v5"}),
            r("たせる", "つ", {"v1"}, {"v5"}),
            r("なせる", "ぬ", {"v1"}, {"v5"}),
            r("ばせる", "ぶ", {"v1"}, {"v5"}),
            r("ませる", "む", {"v1"}, {"v5"}),
            r("らせる", "る", {"v1"}, {"v5"}),
            r("させる", "する", {"v1"}, {"vs"}),
            r("じさせる", "ずる", {"v1"}, {"vz"}), -- 論じさせる
            r("しさせる", "する", {"v1"}, {"vs"}), -- 発しさせる
            r("ぜさせる", "ずる", {"v1"}, {"vz"}),
            r("こさせる", "くる", {"v1"}, {"vk"}),
            r("来させる", "来る", {"v1"}, {"vk"})
        }
    }, -- ── Conditional / volitional / stems ────────────────────────────────
    {
        id = "ba",
        source = {"lavrentiev:conditional_ba", "lavrentiev:adj_conditional"},
        name = "～ば (conditional)",
        rules = {
            r("れば", "る", {}, {"v1"}),
            r("えば", "う", {}, {"v5"}),
            r("けば", "く", {}, {"v5"}),
            r("げば", "ぐ", {}, {"v5"}),
            r("せば", "す", {}, {"v5"}),
            r("てば", "つ", {}, {"v5"}),
            r("ねば", "ぬ", {}, {"v5"}),
            r("べば", "ぶ", {}, {"v5"}),
            r("めば", "む", {}, {"v5"}),
            r("れば", "る", {}, {"v5"}),
            r("すれば", "する", {}, {"vs"}),
            r("せば", "する", {}, {"vs"}), -- 愛せば
            r("くれば", "くる", {}, {"vk"}),
            r("来れば", "来る", {}, {"vk"}),
            r("ければ", "い", {}, {"adj-i"})
        }
    }, {
        id = "volitional",
        source = {"lavrentiev:volitional", "lavrentiev:presumptive_simple"},
        name = "volitional (～よう/～おう)",
        rules = {
            r("よう", "る", {}, {"v1"}),
            r("おう", "う", {}, {"v5"}),
            r("こう", "く", {}, {"v5"}),
            r("ごう", "ぐ", {}, {"v5"}),
            r("そう", "す", {}, {"v5"}),
            r("とう", "つ", {}, {"v5"}),
            r("のう", "ぬ", {}, {"v5"}),
            r("ぼう", "ぶ", {}, {"v5"}),
            r("もう", "む", {}, {"v5"}),
            r("ろう", "る", {}, {"v5"}),
            r("しよう", "する", {}, {"vs"}),
            r("そう", "する", {}, {"vs"}), -- 発そう
            r("こよう", "くる", {}, {"vk"}),
            r("来よう", "来る", {}, {"vk"})
        }
    }, {
        id = "volitional_historical",
        source = {},
        source_note = "Historical kana (歴史的仮名遣い) spellings of the volitional; the books use the modern ones.",
        name = "volitional, historical kana (～やう/～かう)",
        description = "Before 1946 the volitional was written as it once sounded: 食べやう, 行かう, 思はう.",
        rules = {
            r("やう", "る", {}, {"v1"}),
            r("はう", "う", {}, {"v5"}),
            r("かう", "く", {}, {"v5"}),
            r("がう", "ぐ", {}, {"v5"}),
            r("さう", "す", {}, {"v5"}),
            r("たう", "つ", {}, {"v5"}),
            r("なう", "ぬ", {}, {"v5"}),
            r("ばう", "ぶ", {}, {"v5"}),
            r("まう", "む", {}, {"v5"}),
            r("らう", "る", {}, {"v5"}),
            r("しやう", "する", {}, {"vs"}),
            r("こやう", "くる", {}, {"vk"}),
            r("来やう", "来る", {}, {"vk"})
        }
    }, {
        id = "classical_mu",
        source = {},
        source_note = "The classical volitional ～む is in none of the books' morphology chapters read so far.",
        name = "～む (classical volitional)",
        description = "The written volitional and conjecture on the irrealis stem: 思はむ, 行かむ.",
        rules = {
            r("かむ", "く", {}, {"v5"}),
            r("がむ", "ぐ", {}, {"v5"}),
            r("さむ", "す", {}, {"v5"}),
            r("たむ", "つ", {}, {"v5"}),
            r("なむ", "ぬ", {}, {"v5"}),
            r("ばむ", "ぶ", {}, {"v5"}),
            r("まむ", "む", {}, {"v5"}),
            r("らむ", "る", {}, {"v5"}),
            r("わむ", "う", {}, {"v5"}),
            r("はむ", "う", {}, {"v5"})
        }
    }, {
        id = "historical_kana",
        source = {},
        source_note = "Historical kana (歴史的仮名遣い): the books use the modern spelling.",
        name = "historical kana (～ふ)",
        description = "A う-verb's dictionary form in historical kana: 思ふ, しまふ. The other forms are derived at the end of this file.",
        rules = {r("ふ", "う", {}, {"v5"})}
    }, {
        id = "masu_stem",
        source = {"lavrentiev:continuative_stem"},
        name = "continuative stem (連用形)",
        description = "The stem ます/たい/ながら/etc. attach to. Reached when stripping those suffixes.",
        rules = { -- masu-stem back to dictionary form: text in 'masu' state whose
        -- suffix was already consumed (e.g. raw 向き from 向きます handled
        -- by the composed rules above; these cover the bare stem itself)
        r("", "る", {"masu"}, {"v1"}), r("い", "う", {"masu"}, {"v5"}), r("き", "く", {"masu"}, {"v5"}),
        r("ぎ", "ぐ", {"masu"}, {"v5"}), r("し", "す", {"masu"}, {"v5"}), r("ち", "つ", {"masu"}, {"v5"}),
        r("に", "ぬ", {"masu"}, {"v5"}), r("び", "ぶ", {"masu"}, {"v5"}), r("み", "む", {"masu"}, {"v5"}),
        r("り", "る", {"masu"}, {"v5"}), r("し", "する", {"masu"}, {"vs"}), r("き", "くる", {"masu"}, {"vk"}),
        r("来", "来る", {"masu"}, {"vk"}),
        -- いらっしゃい, なさい, ください, ござい: the honorific verbs' stem.
        r("ゃい", "ゃる", {"masu"}, {"v5"}), r("さい", "さる", {"masu"}, {"v5"}), r("ざい", "ざる", {"masu"}, {"v5"})}
    }, {
        id = "nagara",
        source = {"lavrentiev:simultaneous_nagara"},
        name = "～ながら (simultaneous)",
        rules = {r("ながら", "", {}, {"masu"})}
    }, {
        id = "adj_desu",
        source = {},
        source_note = "Adjective + です is in S1's chapters after §97, outside the morphology slice; cite when read.",
        formality = "polite",
        name = "～です after an adjective (polite)",
        description = "The polite adjective: 高いです, 高かったです, 高くないです; and 食べないです.",
        rules = {r("です", "", {}, {"adj-i", "ta", "nai"})}
    }, {
        id = "copula",
        whole = true,
        source = {},
        source_note = "The copula's own forms, as words: S1 treats だ and です after §97, outside the morphology slice; cite when read.",
        name = "the copula だ (～で, ～なら, ～だろう)",
        rules = {
            r("で", "だ", {}, {"cop"}),
            r("であり", "だ", {}, {"cop"}),
            r("であれ", "だ", {}, {"cop"}),
            r("であれば", "だ", {}, {"cop"}),
            r("なら", "だ", {}, {"cop"}),
            r("ならば", "だ", {}, {"cop"}),
            r("だろう", "だ", {}, {"cop"})
        }
    }, {
        id = "copula_polite",
        whole = true,
        source = {},
        source_note = "The copula's own forms, as words: S1 treats だ and です after §97, outside the morphology slice; cite when read.",
        formality = "polite",
        name = "the copula, polite (です, でしょう)",
        rules = {
            r("です", "だ", {}, {"cop"}),
            r("でしょう", "だ", {}, {"cop"}),
            r("でありまして", "だ", {}, {"cop"}),
            r("でしょう", "です", {}, {"cop"})
        }
    }, {
        id = "copula_past",
        whole = true,
        source = {},
        source_note = "The copula's own forms, as words: S1 treats だ and です after §97, outside the morphology slice; cite when read.",
        tense = "past",
        name = "the copula, past (だった)",
        rules = {
            r("だった", "だ", {}, {"cop"}),
            r("だったら", "だ", {}, {"cop"}),
            r("だったり", "だ", {}, {"cop"}),
            r("であった", "だ", {}, {"cop"})
        }
    }, {
        id = "copula_past_polite",
        whole = true,
        source = {},
        source_note = "The copula's own forms, as words: S1 treats だ and です after §97, outside the morphology slice; cite when read.",
        tense = "past",
        formality = "polite",
        name = "the copula, polite past (でした)",
        rules = {
            r("でした", "だ", {}, {"cop"}),
            r("でしたら", "だ", {}, {"cop"}),
            r("でした", "です", {}, {"cop"}),
            r("でしたら", "です", {}, {"cop"})
        }
    }, {
        id = "copula_negative",
        whole = true,
        source = {},
        source_note = "The copula's own forms, as words: S1 treats だ and です after §97, outside the morphology slice; cite when read.",
        polarity = "negative",
        name = "the copula, negative (ではない)",
        rules = {
            r("ではない", "だ", {}, {"cop"}),
            r("じゃない", "だ", {}, {"cop"}),
            r("ではなく", "だ", {}, {"cop"}),
            r("じゃなく", "だ", {}, {"cop"}),
            r("ではなくて", "だ", {}, {"cop"}),
            r("じゃなくて", "だ", {}, {"cop"})
        }
    }, {
        id = "copula_negative_polite",
        whole = true,
        source = {},
        source_note = "The copula's own forms, as words: S1 treats だ and です after §97, outside the morphology slice; cite when read.",
        polarity = "negative",
        formality = "polite",
        name = "the copula, polite negative (ではありません)",
        rules = {
            r("ではありません", "だ", {}, {"cop"}),
            r("じゃありません", "だ", {}, {"cop"}),
            r("ではないです", "だ", {}, {"cop"}),
            r("じゃないです", "だ", {}, {"cop"}),
            r("ではありません", "です", {}, {"cop"}),
            r("じゃありません", "です", {}, {"cop"})
        }
    }, {
        id = "copula_negative_past",
        whole = true,
        source = {},
        source_note = "The copula's own forms, as words: S1 treats だ and です after §97, outside the morphology slice; cite when read.",
        tense = "past",
        polarity = "negative",
        name = "the copula, past negative (ではなかった)",
        rules = {
            r("ではなかった", "だ", {}, {"cop"}),
            r("じゃなかった", "だ", {}, {"cop"}),
            r("ではなかったら", "だ", {}, {"cop"}),
            r("じゃなかったら", "だ", {}, {"cop"})
        }
    }, {
        id = "copula_negative_past_polite",
        whole = true,
        source = {},
        source_note = "The copula's own forms, as words: S1 treats だ and です after §97, outside the morphology slice; cite when read.",
        tense = "past",
        polarity = "negative",
        formality = "polite",
        name = "the copula, polite past negative (ではありませんでした)",
        rules = {
            r("ではありませんでした", "だ", {}, {"cop"}),
            r("じゃありませんでした", "だ", {}, {"cop"}),
            r("ではありませんでしたら", "だ", {}, {"cop"}),
            r("ではありませんでした", "です", {}, {"cop"}),
            r("じゃありませんでした", "です", {}, {"cop"})
        }
    }, {
        id = "aru_negative",
        whole = true,
        source = {},
        source_note = "ある's negative ない (not *あらない) is not a family in the books read so far.",
        polarity = "negative",
        name = "ない as ある's negative",
        description = "The bare ない, and what comes back to it (なかった, なくて), is also ある negated.",
        rules = {r("ない", "ある", {"nai"}, {"v5"})}
    }, {
        id = "adj_arimasen",
        source = {"lavrentiev:adj_negative"},
        polarity = "negative",
        formality = "polite",
        name = "～くありません (adjective, polite negative)",
        description = "The other polite negative of an い-adjective, beside ～くないです.",
        rules = {r("くありません", "い", {}, {"adj-i"})}
    }, {
        id = "adj_arimasen_deshita",
        source = {"lavrentiev:adj_negative"},
        tense = "past",
        polarity = "negative",
        formality = "polite",
        name = "～くありませんでした (adjective, polite negative past)",
        rules = {
            r("くありませんでした", "い", {}, {"adj-i"}),
            r("くありませんかった", "い", {}, {"adj-i"})
        }
    }, {
        id = "ra_nuki",
        voice = "potential",
        source = {"lavrentiev:potential"},
        name = "ら抜き (ra-less potential)",
        description = "Spoken potential of ichidan verbs and 来る without ら: 食べれる, 見れる, 来れる.",
        rules = {
            r("れる", "る", {"v1"}, {"v1"}),
            r("来れる", "来る", {"v1"}, {"vk"}),
            r("これる", "くる", {"v1"}, {"vk"}),
            r("じれる", "ずる", {"v1"}, {"vz"}) -- 感じれる
        }
    }, {
        id = "tsutsu",
        source = {"lavrentiev:simultaneous_tsutsu"},
        name = "～つつ (while doing, written)",
        description = "The written ながら: continuative stem + つつ.",
        rules = {r("つつ", "", {}, {"masu"})}
    }, {
        id = "tsutsu_aru",
        source = {"lavrentiev:progressive_tsutsu_aru"},
        name = "～つつある (in the course of)",
        description = "ある conjugates as godan, so あった and あります reach here through the v5 rules.",
        rules = {r("つつある", "", {"v5"}, {"masu"})}
    }, {
        id = "uru",
        source = {"lavrentiev:potential_uru"},
        name = "～うる・える (literary potential)",
        description = "Continuative stem + 得る, which conjugates as ichidan (ありえない, 考えうる).",
        rules = {r("うる", "", {"v1"}, {"masu"}), r("える", "", {"v1"}, {"masu"}), r("得る", "", {"v1"}, {"masu"})}
    }, {
        id = "naide",
        source = {"lavrentiev:negative_naide", "lavrentiev:imperative_negative_request"},
        polarity = "negative",
        name = "～ないで (negative て form)",
        description = "ない + で: without doing; the negative request ないでください strips ください first.",
        rules = {r("ないで", "ない", {"te"}, {"nai"})}
    }, {
        id = "temo",
        source = {"lavrentiev:concessive_temo"},
        name = "～ても・でも (concessive)",
        description = "Even if: the て form + も, so なくても and くても come back through it too.",
        rules = {r("ても", "て", {}, {"te"}), r("でも", "で", {}, {"te"})}
    }, {
        id = "darou",
        source = {"lavrentiev:presumptive_darou", "lavrentiev:adj_presumptive"},
        name = "～だろう・でしょう (presumptive)",
        description = "Conjecture after a finished form, which is left as it is; たろう is た + ろう.",
        rules = {
            r("だろう", "", {}, {"v1", "v5", "vs", "vk", "adj-i", "ta"}),
            r("でしょう", "", {}, {"v1", "v5", "vs", "vk", "adj-i", "ta"}),
            r("たろう", "た", {}, {"ta"}),
            r("だろう", "だ", {}, {"ta"})
        }
    }, {
        id = "nara",
        source = {},
        source_note = "The conditional ～なら after a finished form is in S1's chapters after §97, outside the morphology slice; cite when read.",
        name = "～なら (conditional, after a finished form)",
        description = "食べるなら, 食べますなら, 食べませんならば: the copula's conditional after a form.",
        rules = {
            r("なら", "", {}, {"v1", "v5", "vs", "vk", "adj-i", "ta", "masu"}),
            r("ならば", "", {}, {"v1", "v5", "vs", "vk", "adj-i", "ta", "masu"}),
            r("なれば", "", {}, {"v1", "v5", "vs", "vk", "adj-i", "ta", "masu"})
        }
    }, {
        id = "beki",
        source = {},
        source_note = "べき (the classical べし) is in S1's chapters after §97, outside the morphology slice; cite when read.",
        name = "～べき (should)",
        description = "On the dictionary form: 行くべき, 確認すべき (する takes す), 行くべきだ.",
        rules = {
            r("べき", "", {}, {"v1", "v5", "vk", "vs", "vz"}),
            r("すべき", "する", {}, {"vs"}),
            r("べく", "", {}, {"v1", "v5", "vk", "vs", "vz"}),
            r("すべく", "する", {}, {"vs"})
        }
    }, {
        id = "te_hoshii",
        source = {"lavrentiev:desiderative_te_hoshii"},
        name = "～てほしい (wanting someone to)",
        description = "ほしい conjugates as an i-adjective (てほしかった, ないでほしい).",
        rules = {
            r("てほしい", "て", {"adj-i"}, {"te"}),
            r("でほしい", "で", {"adj-i"}, {"te"}),
            r("て欲しい", "て", {"adj-i"}, {"te"}),
            r("で欲しい", "で", {"adj-i"}, {"te"})
        }
    }, {
        id = "temiseru",
        source = {"lavrentiev:demonstrative_temiseru"},
        name = "～てみせる (showing how; resolve)",
        rules = {r("てみせる", "て", {"v1"}, {"te"}), r("でみせる", "で", {"v1"}, {"te"})}
    }, {
        id = "tagaru",
        source = {"lavrentiev:desiderative_tagaru"},
        name = "～たがる (a third person's wish)",
        description = "たい + がる, conjugating as godan; it comes back to たい.",
        rules = {r("たがる", "たい", {"v5"}, {"adj-i"})}
    }, {
        id = "sugiru",
        source = {},
        source_note = "S1 treats すぎる among the function words after §97, outside the morphology slice; cite when that slice is read.",
        name = "～すぎる (excess)",
        rules = {
            -- すぎる conjugates as ichidan: 食べすぎた, 食べすぎない.
            r("すぎる", "", {"v1"}, {"masu"}),
            r("過ぎる", "", {"v1"}, {"masu"}),
            r("すぎ", "", {}, {"masu"}),
            -- On an adjective's stem: 高すぎる, 愛し過ぎる.
            r("すぎる", "い", {"v1"}, {"adj-i"}),
            r("過ぎる", "い", {"v1"}, {"adj-i"}),
            r("すぎ", "い", {}, {"adj-i"})
        }
    }, -- ── Evidentials / hearsay / appearance ─────────────────────────────
    {
        id = "souda_hearsay",
        source = {},
        source_note = "Hearsay そうだ is a modal ending in S1's chapters after §97, outside the morphology slice; cite when read.",
        name = "～そうだ (hearsay)",
        description = "I hear that ...; they say that ... Attaches to the plain form.",
        -- What remains must itself be a dictionary form, so these rules emit
        -- the dictionary-form classes rather than an intermediate state.
        rules = {
            r("そうだ", "", {}, {"v1", "v5", "vk", "vs", "adj-i"}),
            r("そうです", "", {}, {"v1", "v5", "vk", "vs", "adj-i"})
        }
    }, {
        id = "souda_appearance",
        source = {},
        source_note = "Appearance そう is a modal ending in S1's chapters after §97, outside the morphology slice; cite when read.",
        name = "～そう (looks like)",
        description = "Looks/seems ... Attaches to the continuative stem, or to an adjective stem.",
        rules = {
            r("そう", "", {"masu"}, {"masu"}),
            r("そうな", "", {"masu"}, {"masu"}),
            r("そうに", "", {"masu"}, {"masu"}),
            r("さう", "", {"masu"}, {"masu"}), -- historical kana: 食べさう
            r("そうだ", "", {"masu"}, {"masu"}), -- 倒れそうだ
            r("そうです", "", {"masu"}, {"masu"}),
            r("そうだった", "", {"masu"}, {"masu"}),
            r("そうでした", "", {"masu"}, {"masu"}),
            r("良さそう", "良い", {}, {"adj-i"}),
            r("さう", "い", {}, {"adj-i"}),
            r("なさそう", "ない", {}, {"nai"}),
            r("よさそう", "いい", {}, {"adj-i"}),
            -- After an adjective's stem: 高そう, おいしそうな, 静かそうに. The
            -- description said so and no rule did; 高そう ended at 高 in the
            -- masu state, which no class takes (review, 2026-10-01).
            r("そう", "い", {}, {"adj-i"}),
            r("そうな", "い", {}, {"adj-i"}),
            r("そうに", "い", {}, {"adj-i"}),
            r("そうだ", "い", {}, {"adj-i"}),
            r("そうです", "い", {}, {"adj-i"}),
            r("そう", "", {}, {"adj-na"}),
            r("そうな", "", {}, {"adj-na"}),
            r("そうに", "", {}, {"adj-na"}),
            r("そうだ", "", {}, {"adj-na"}),
            r("そうです", "", {}, {"adj-na"})
        }
    }, {
        id = "rashii",
        source = {},
        source_note = "らしい is a modal ending in S1's chapters after §97, outside the morphology slice; cite when read.",
        name = "～らしい (seems)",
        description = "Seems/apparently, based on indirect evidence.",
        rules = {
            r("らしい", "", {"adj-i"}, {"v1", "v5", "vk", "vs", "adj-i"}), -- らしく, らしかった
            r("らしくない", "らしい", {}, {"adj-i"})
        }
    }, {
        id = "you",
        source = {},
        source_note = "ようだ and みたいだ are modal endings in S1's chapters after §97, outside the morphology slice; cite when read.",
        name = "～ようだ (appears)",
        rules = {
            r("ようだ", "", {}, {"v1", "v5", "vk", "vs", "adj-i"}),
            r("ようです", "", {}, {"v1", "v5", "vk", "vs", "adj-i"}),
            r("みたいだ", "", {}, {"v1", "v5", "vk", "vs", "adj-i"}),
            r("みたいです", "", {}, {"v1", "v5", "vk", "vs", "adj-i"})
        }
    }, -- ── Honorific / humble ─────────────────────────────────────────────
    {
        id = "honorific",
        source = {},
        source_note = "The honorific verb forms are S1 §152-§159 (speech styles), outside the morphology slice; cite when read.",
        name = "honorific (お～になる)",
        -- になる and なさる conjugate as godan: 喜びなさった, お読みになります.
        -- After a noun that takes する, the noun remains: 仕事なさる, 到着になる.
        rules = {
            r("になる", "", {"masu", "v5"}, {"masu"}),
            r("になります", "", {"masu"}, {"masu"}),
            r("なさる", "", {"masu", "v5"}, {"masu"}),
            r("なさいます", "", {"masu"}, {"masu"}),
            r("になる", "", {"v5"}, {"n-vs"}),
            r("なさる", "", {"v5"}, {"n-vs"})
        }
    }, {
        id = "humble",
        source = {},
        source_note = "The humble verb forms are S1 §152-§159 (speech styles), outside the morphology slice; cite when read.",
        name = "humble (お～する)",
        rules = {
            r("いたす", "", {"masu", "v5"}, {"masu"}),
            r("いたします", "", {"masu"}, {"masu"}),
            r("致す", "", {"masu", "v5"}, {"masu"}),
            r("いたす", "", {"v5"}, {"n-vs"}), -- お願いいたします
            r("致す", "", {"v5"}, {"n-vs"})
        }
    }, -- ── Negative volitional / colloquial contractions ──────────────────
    {
        id = "mai",
        source = {"lavrentiev:negative_mai"},
        polarity = "negative",
        name = "～まい (negative volitional)",
        rules = {
            r("まい", "る", {}, {"v1"}),
            r("まい", "", {}, {"v5"}),
            r("まい", "", {}, {"v1"}), -- 食べるまい beside 食べまい
            r("しまい", "する", {}, {"vs"}),
            r("来まい", "来る", {}, {"vk"}),
            r("こまい", "くる", {}, {"vk"}),
            r("するまい", "する", {}, {"vs"}),
            r("すまい", "する", {}, {"vs"}),
            r("くるまい", "くる", {}, {"vk"}),
            r("来るまい", "来る", {}, {"vk"})
        }
    }, {
        id = "n_contraction",
        source = {"lavrentiev:negative_nu"},
        polarity = "negative",
        name = "～ん (colloquial negative)",
        description = "Casual/Kansai contraction of ～ない.",
        rules = {
            r("ん", "ない", {}, {"nai"}),
            r("へん", "ない", {}, {"nai"})
        }
    }, {
        id = "n_katta",
        source = {},
        source_note = "The western past negative ～んかった (= なかった): in none of the books.",
        tense = "past",
        polarity = "negative",
        name = "～んかった (colloquial past negative)",
        description = "The contracted negative ん takes かった: 食べんかった, 行かんかった.",
        rules = {
            r("んかった", "ない", {}, {"nai"}),
            r("せんかった", "する", {}, {"vs"}) -- する's ん is on せ
        }
    }, {
        id = "zaru",
        source = {"lavrentiev:negative_zaru"},
        name = "～ざるを得ない (unavoidable)",
        rules = {
            r("ざるを得ない", "ない", {"nai"}, {"nai"}),
            r("ざるをえない", "ない", {"nai"}, {"nai"}),
            r("ざる得ない", "ない", {"nai"}, {"nai"}),
            r("ざるえない", "ない", {"nai"}, {"nai"}),
            r("ざるを得ぬ", "ない", {}, {"nai"}),
            r("ざるをえぬ", "ない", {}, {"nai"}),
            r("ざる得ぬ", "ない", {}, {"nai"}),
            r("ざるえぬ", "ない", {}, {"nai"})
        }
    }, -- ── Imperative & classical negation (issue #289) ───────────────────
    {
        id = "imperative",
        source = {"lavrentiev:imperative"},
        name = "命令形 (imperative)",
        description = "Plain command. Godan shifts the final mora to the え row.",
        rules = {
            r("え", "う", {}, {"v5"}),
            r("け", "く", {}, {"v5"}),
            r("げ", "ぐ", {}, {"v5"}),
            r("せ", "す", {}, {"v5"}),
            r("て", "つ", {}, {"v5"}),
            r("ね", "ぬ", {}, {"v5"}),
            r("べ", "ぶ", {}, {"v5"}),
            r("め", "む", {}, {"v5"}),
            r("れ", "る", {}, {"v5"}),
            r("ろ", "る", {}, {"v1"}),
            r("よ", "る", {}, {"v1"}),
            r("しろ", "する", {}, {"vs"}),
            r("せよ", "する", {}, {"vs"}),
            r("こい", "くる", {}, {"vk"}),
            r("来い", "来る", {}, {"vk"}),
            r("くれ", "くれる", {}, {"v1"}), -- irregular: not くれろ
            -- The honorific godan verbs' imperative is their い stem.
            r("ゃい", "ゃる", {}, {"v5"}), r("さい", "さる", {}, {"v5"}), r("ざい", "ざる", {}, {"v5"})
        }
    }, {
        id = "nasai",
        source = {"lavrentiev:imperative_nasai"},
        formality = "polite",
        name = "～なさい (soft command)",
        rules = {
            r("なさい", "", {}, {"masu"}),
            r("為さい", "", {}, {"masu"})
        }
    }, {
        id = "zu",
        source = {"lavrentiev:negative_zu", "lavrentiev:negative_nu"},
        polarity = "negative",
        name = "～ず (classical negative)",
        description = "Literary/adverbial negation. Common in writing and set phrases.",
        rules = {
            r("ず", "る", {}, {"v1"}),
            r("かず", "く", {}, {"v5"}),
            r("がず", "ぐ", {}, {"v5"}),
            r("さず", "す", {}, {"v5"}),
            r("たず", "つ", {}, {"v5"}),
            r("なず", "ぬ", {}, {"v5"}),
            r("ばず", "ぶ", {}, {"v5"}),
            r("まず", "む", {}, {"v5"}),
            r("らず", "る", {}, {"v5"}),
            r("わず", "う", {}, {"v5"}),
            r("せず", "する", {}, {"vs"}),
            r("さず", "する", {}, {"vs"}), -- 発さず
            r("こず", "くる", {}, {"vk"}),
            r("来ず", "来る", {}, {"vk"}),
            r("せずに", "する", {}, {"vs"}),
            r("来ずに", "来る", {}, {"vk"}),
            r("こずに", "くる", {}, {"vk"}),
            -- ～ずに / ～ねば route through ない so the negative chain applies.
            r("ずに", "ない", {}, {"nai"}),
            r("ねば", "ない", {}, {"nai"}),
            r("ねばならない", "ない", {}, {"nai"}),
            -- ～にゃ, ねば in speech: 食べにゃ, 行かにゃ.
            r("にゃ", "ない", {}, {"nai"}),
            -- する's irrealis before ねば is せ: せねば, not *しねば.
            r("せねば", "する", {}, {"vs"}),
            r("せにゃ", "する", {}, {"vs"})
        }
    }, {
        id = "nu",
        source = {"lavrentiev:negative_nu"},
        polarity = "negative",
        name = "～ぬ (classical negative, attributive)",
        rules = {
            r("ぬ", "る", {}, {"v1"}),
            r("かぬ", "く", {}, {"v5"}),
            r("がぬ", "ぐ", {}, {"v5"}),
            r("さぬ", "す", {}, {"v5"}),
            r("たぬ", "つ", {}, {"v5"}),
            r("なぬ", "ぬ", {}, {"v5"}), -- 死なぬ
            r("ばぬ", "ぶ", {}, {"v5"}),
            r("まぬ", "む", {}, {"v5"}),
            r("らぬ", "る", {}, {"v5"}),
            r("わぬ", "う", {}, {"v5"}),
            r("せぬ", "する", {}, {"vs"}),
            r("こぬ", "くる", {}, {"vk"}),
            r("来ぬ", "来る", {}, {"vk"}),
            r("せん", "する", {}, {"vs"}),
            r("来ん", "来る", {}, {"vk"})
        }
    }, {
        id = "short_causative",
        voice = "causative",
        once = "causative",
        source = {"lavrentiev:causative_short", "lavrentiev:causative_passive"},
        name = "～す (short causative)",
        description = "Contracted causative: 行かす for 行かせる. Conjugates as godan.",
        rules = {
            r("かす", "く", {"v5"}, {"v5"}),
            r("がす", "ぐ", {"v5"}, {"v5"}),
            r("たす", "つ", {"v5"}, {"v5"}),
            r("なす", "ぬ", {"v5"}, {"v5"}),
            r("ばす", "ぶ", {"v5"}, {"v5"}),
            r("ます", "む", {"v5"}, {"v5"}),
            r("らす", "る", {"v5"}, {"v5"}),
            r("わす", "う", {"v5"}, {"v5"}),
            r("さす", "す", {"v5"}, {"v5"}), -- 話さす
            r("さす", "る", {"v5"}, {"v1"}),
            r("さす", "する", {"v5"}, {"vs"}),
            r("来さす", "来る", {"v5"}, {"vk"}),
            r("こさす", "くる", {"v5"}, {"vk"}),
            r("じさす", "ずる", {"v5"}, {"vz"}), -- 論じさす
            r("ぜさす", "ずる", {"v5"}, {"vz"})
        }
    }, -- ── Adjective derivations (issue #289) ─────────────────────────────
    {
        id = "adj_derivation",
        source = {"lavrentiev:adj_stem_noun", "lavrentiev:adj_garu", "lavrentiev:adj_adverbial", "lavrentiev:adj_presumptive", "lavrentiev:desiderative_tagaru"},
        name = "adjective stems (～く・～さ・～げ・～がる)",
        description = "Adverbial, nominalised and emotive forms built on the い-stem.",
        rules = {
            r("く", "い", {}, {"adj-i"}), -- 高く
            r("さ", "い", {}, {"adj-i"}), -- 高さ
            r("げ", "い", {}, {"adj-i"}), -- 嬉しげ
            r("気", "い", {}, {"adj-i"}), -- 嬉し気, 可愛気
            r("がる", "い", {}, {"adj-i"}), -- 嬉しがる、～たがる
            r("がる", "い", {"v5"}, {"adj-i"}), -- 嬉しがって: がる conjugates as godan
            r("がり", "い", {}, {"adj-i"}),
            r("くする", "い", {}, {"adj-i"}), -- 高くする
            r("くさせる", "い", {"v1"}, {"adj-i"}), -- 高くさせる
            -- 恥ずかしながら; but the bare し of しながら is する's stem, not しい.
            r("ながら", "い", {}, {"adj-i"}, {"^しい"}),
            r("ながら", "", {}, {"adj-i"}), -- 小さいながら
            r("くなる", "い", {}, {"adj-i"}), -- 高くなる
            r("かろう", "い", {}, {"adj-i"}), -- 高かろう
            r("からう", "い", {}, {"adj-i"}), -- historical kana
            r("けれど", "い", {}, {"adj-i"}) -- 高けれど (literary concessive)
        }
    }, {
        -- These lived in C++ until 2026-09-29, in WordAnalyzer's fallback
        -- table, where no other path could see them: the card answered 静
        -- for 静かな (GRAMMAR-CPP-SWEEP, finding 2).
        id = "na_adjective",
        source = {"lavrentiev:adj_na", "lavrentiev:conditional_tara", "lavrentiev:representative_tari",
                  "lavrentiev:presumptive_darou", "lavrentiev:concessive_temo", "lavrentiev:adj_stem_noun",
                  "lavrentiev:adj_garu"},
        name = "な-adjective (形容動詞)",
        description = "Attributive な, and the copula after a な-adjective stem.",
        rules = {
            r("な", "", {}, {"adj-na"}), -- 静かな
            r("だ", "", {}, {"adj-na"}), -- 静かだ
            r("です", "", {}, {"adj-na"}),
            r("だった", "", {}, {"adj-na"}),
            r("でした", "", {}, {"adj-na"}),
            r("ではない", "", {"nai"}, {"adj-na"}),
            r("じゃない", "", {"nai"}, {"adj-na"}), -- also 上手じゃなさそう
            r("ではなかった", "", {}, {"adj-na"}),
            r("じゃなかった", "", {}, {"adj-na"}),
            r("だったら", "", {}, {"adj-na"}), -- 静かだったら
            r("だったり", "", {}, {"adj-na"}), -- 静かだったり
            r("だろう", "", {}, {"adj-na"}), -- 大丈夫だろう
            r("でしょう", "", {}, {"adj-na"}),
            r("でも", "", {}, {"adj-na"}), -- 静かでも
            r("さ", "", {}, {"adj-na"}), -- 陽気さ
            r("がる", "", {}, {"adj-na"}), -- 不思議がる
            r("がる", "", {"v5"}, {"adj-na"}) -- 不思議がって: がる conjugates as godan
        }
    }, {
        -- で, に and なら are particles as often as they are the copula after
        -- a な-adjective: a reading, not a reason to make 元気に one word.
        id = "na_adjective_particles",
        scan = false,
        source = {},
        source_note = "Kept apart from na_adjective (whose family is lavrentiev:adj_na) so the line scanner reads に and で as particles.",
        name = "な-adjective + で・に・なら",
        description = "The て form, the adverb and the conditional: 静かで, 静かに, 静かなら.",
        rules = {
            r("で", "", {}, {"adj-na"}),
            r("に", "", {}, {"adj-na"}),
            r("なら", "", {}, {"adj-na"}),
            r("ならば", "", {}, {"adj-na"})
        }
    }, -- ── Compound verbs on the continuative stem (issue #289) ───────────
    {
        id = "aux_compound",
        source = {"lavrentiev:aspect_compound"},
        name = "auxiliary compounds (～やすい・～始める・～すぎ…)",
        description = "Verbs and adjectives that attach to the 連用形 and carry their own conjugation.",
        rules = {
            r("やすい", "", {"adj-i"}, {"masu"}),
            r("易い", "", {"adj-i"}, {"masu"}),
            r("にくい", "", {"adj-i"}, {"masu"}),
            r("難い", "", {"adj-i"}, {"masu"}),
            r("づらい", "", {"adj-i"}, {"masu"}),
            r("始める", "", {"v1"}, {"masu"}),
            r("はじめる", "", {"v1"}, {"masu"}),
            r("終わる", "", {"v5"}, {"masu"}),
            r("おわる", "", {"v5"}, {"masu"}),
            r("続ける", "", {"v1"}, {"masu"}),
            r("つづける", "", {"v1"}, {"masu"}),
            r("出す", "", {"v5"}, {"masu"}),
            r("だす", "", {"v5"}, {"masu"}),
            r("合う", "", {"v5"}, {"masu"}),
            r("直す", "", {"v5"}, {"masu"}),
            r("なおす", "", {"v5"}, {"masu"}),
            r("かた", "", {}, {"masu"}), -- 食べ方
            r("方", "", {}, {"masu"}),
            r("っぱなし", "", {}, {"masu"})
        }
    }, -- ── Colloquial & dialectal (issue #289) ────────────────────────────
    {
        id = "cha_ja",
        source = {},
        source_note = "A speech contraction of ては/では; S1 §79 has only the full form, as the pattern lavrentiev:prohibition_tewa_ikenai.",
        name = "～ちゃ・～じゃ (contracted ては/では)",
        rules = {
            r("ちゃ", "て", {}, {"te"}),
            r("じゃ", "で", {}, {"te"}),
            r("ちゃいけない", "て", {}, {"te"}),
            r("じゃいけない", "で", {}, {"te"}),
            r("ちゃだめ", "て", {}, {"te"}),
            r("じゃだめ", "で", {}, {"te"})
        }
    }, {
        id = "tatte",
        source = {"lavrentiev:concessive_temo"},
        name = "～たって (concessive, = ～ても)",
        rules = {
            r("たって", "た", {}, {"ta"}),
            r("だって", "だ", {}, {"ta"})
        }
    }, {
        id = "yagaru",
        source = {},
        source_note = "Contemptuous やがる: in none of the books read so far.",
        name = "～やがる (contemptuous)",
        rules = {
            r("やがる", "", {"v5"}, {"masu"}),
            r("やがった", "", {"v5"}, {"masu"})
        }
    }, {
        id = "kansai",
        source = {},
        source_note = "Kansai dialect: in none of the books.",
        name = "関西弁 (Kansai forms)",
        description = "Regional forms common in speech and subtitles.",
        rules = {
            r("まひょ", "ます", {}, {"masu"}),
            r("とる", "て", {"v5"}, {"te"}), -- 見とる < 見ておる
            r("どる", "で", {"v5"}, {"te"}),
            r("はる", "", {"v5"}, {"masu"}) -- 行かはる (honorific)
        }
    }, {
        id = "u_onbin",
        source = {},
        source_note = "U-onbin is western and classical speech; in none of the books.",
        name = "ウ音便 (～うて・～うた)",
        description = "Where Tokyo geminates, the west and the old language lengthen: 思うて, 買うた "
            .. "(こうた), のたもうた. An あ-row stem becomes お + う; たら and たり follow.",
        rules = {
            r("うて", "う", {"te"}, {"v5"}), -- 思うて, 言うて
            r("うた", "う", {"ta"}, {"v5"}),
            r("こうて", "かう", {"te"}, {"v5"}), r("こうた", "かう", {"ta"}, {"v5"}),
            r("ごうて", "がう", {"te"}, {"v5"}), r("ごうた", "がう", {"ta"}, {"v5"}),
            r("そうて", "さう", {"te"}, {"v5"}), r("そうた", "さう", {"ta"}, {"v5"}),
            r("とうて", "たう", {"te"}, {"v5"}), r("とうた", "たう", {"ta"}, {"v5"}),
            r("のうて", "なう", {"te"}, {"v5"}), r("のうた", "なう", {"ta"}, {"v5"}),
            r("ぼうて", "ばう", {"te"}, {"v5"}), r("ぼうた", "ばう", {"ta"}, {"v5"}),
            r("もうて", "まう", {"te"}, {"v5"}), r("もうた", "まう", {"ta"}, {"v5"}),
            r("ろうて", "らう", {"te"}, {"v5"}), r("ろうた", "らう", {"ta"}, {"v5"}),
            r("ゆうて", "いう", {"te"}, {"v5"}), r("ゆうた", "いう", {"ta"}, {"v5"})
        }
    }, {
        -- Kansai's negatives, each its own group so the chain says negative.
        id = "kansai_masen",
        source = {},
        source_note = "Kansai dialect: in none of the books.",
        polarity = "negative",
        formality = "polite",
        name = "～まへん (Kansai polite negative)",
        rules = {r("まへん", "ます", {}, {"masu"})} -- 行きまへん
    }, {
        id = "kansai_nakatta",
        source = {},
        source_note = "Kansai dialect: in none of the books.",
        tense = "past",
        polarity = "negative",
        name = "～へんかった (Kansai past negative)",
        -- To ない, where the ない rules go on (行かへんかった -> 行かない ->
        -- 行く). It went to へん, a state no rule takes on from: the chain
        -- ended there.
        rules = {r("へんかった", "ない", {}, {"nai"})}
    }, -- ── Second pass on issue #289 ──────────────────────────────────────
    {
        id = "zaru_bare",
        source = {"lavrentiev:negative_zaru"},
        polarity = "negative",
        name = "～ざる (classical negative, attributive)",
        description = "Literary negation modifying a noun: 行かざる客, 己を知らざる者.",
        rules = {
            r("ざる", "る", {}, {"v1"}),
            r("かざる", "く", {}, {"v5"}),
            r("がざる", "ぐ", {}, {"v5"}),
            r("さざる", "す", {}, {"v5"}),
            r("たざる", "つ", {}, {"v5"}),
            r("なざる", "ぬ", {}, {"v5"}), -- 死なざる
            r("ばざる", "ぶ", {}, {"v5"}),
            r("まざる", "む", {}, {"v5"}),
            r("らざる", "る", {}, {"v5"}),
            r("わざる", "う", {}, {"v5"}),
            r("せざる", "する", {}, {"vs"}),
            r("こざる", "くる", {}, {"vk"}),
            r("来ざる", "来る", {}, {"vk"})
        }
    }, {
        id = "chimau",
        once = true,
        source = {"lavrentiev:completive_teshimau"},
        name = "～ちまう (completion/regret, regional)",
        description = "Eastern counterpart of ～ちゃう: 行っちまう for 行ってしまう.",
        rules = {
            r("ちまう", "る", {"v5"}, {"v1"}),
            r("いちまう", "く", {"v5"}, {"v5"}),
            r("しちまう", "す", {"v5"}, {"v5"}),
            r("っちまう", "う", {"v5"}, {"v5"}),
            r("っちまう", "つ", {"v5"}, {"v5"}),
            r("っちまう", "る", {"v5"}, {"v5"}),
            r("んじまう", "ぬ", {"v5"}, {"v5"}),
            r("んじまう", "ぶ", {"v5"}, {"v5"}),
            r("んじまう", "む", {"v5"}, {"v5"}),
            r("しちまう", "する", {"v5"}, {"vs"}),
            r("行っちまう", "行く", {"v5"}, {"v5"}),
            r("いっちまう", "いく", {"v5"}, {"v5"}),
            r("いじまう", "ぐ", {"v5"}, {"v5"}),
            r("来ちまう", "来る", {"v5"}, {"vk"}),
            r("きちまう", "くる", {"v5"}, {"vk"})
        }
    }, {
        id = "rya",
        source = {"lavrentiev:conditional_ba"},
        name = "～りゃ・～きゃ (contracted ～ば)",
        description = "Speech contraction of the conditional: 行きゃ, 食べりゃ, 高けりゃ.",
        rules = {
            r("りゃ", "る", {}, {"v1"}), -- 食べりゃ < 食べれば
            r("きゃ", "く", {}, {"v5"}), -- 行きゃ < 行けば
            r("ぎゃ", "ぐ", {}, {"v5"}),
            r("しゃ", "す", {}, {"v5"}),
            r("ちゃ", "つ", {}, {"v5"}),
            r("にゃ", "ぬ", {}, {"v5"}),
            r("びゃ", "ぶ", {}, {"v5"}),
            r("みゃ", "む", {}, {"v5"}),
            r("りゃ", "る", {}, {"v5"}),
            r("すりゃ", "する", {}, {"vs"}),
            r("くりゃ", "くる", {}, {"vk"}),
            r("来りゃ", "来る", {}, {"vk"}),
            -- えば after a vowel: 買えば -> 買や.
            r("や", "う", {}, {"v5"}),
            r("けりゃ", "い", {}, {"adj-i"}), -- 高けりゃ < 高ければ
            r("なけりゃ", "ない", {}, {"nai"})
        }
    }, {
        id = "volitional_slang",
        source = {},
        source_note = "The clipped volitional (行こっ) is speech; in none of the books.",
        name = "volitional (～っ, casual)",
        description = "The volitional with its final vowel clipped: 行こっ, 食べよっ.",
        rules = {
            r("おっ", "う", {}, {"v5"}),
            r("こっ", "く", {}, {"v5"}),
            r("ごっ", "ぐ", {}, {"v5"}),
            r("そっ", "す", {}, {"v5"}),
            r("とっ", "つ", {}, {"v5"}),
            r("のっ", "ぬ", {}, {"v5"}),
            r("ぼっ", "ぶ", {}, {"v5"}),
            r("もっ", "む", {}, {"v5"}),
            r("ろっ", "る", {}, {"v5"}),
            r("よっ", "る", {}, {"v1"}),
            r("しよっ", "する", {}, {"vs"}),
            r("こよっ", "くる", {}, {"vk"}),
            r("来よっ", "来る", {}, {"vk"}),
            -- With the question か: 行こっか, 食べよっか.
            r("おっか", "う", {}, {"v5"}),
            r("こっか", "く", {}, {"v5"}),
            r("ごっか", "ぐ", {}, {"v5"}),
            r("そっか", "す", {}, {"v5"}),
            r("とっか", "つ", {}, {"v5"}),
            r("のっか", "ぬ", {}, {"v5"}),
            r("ぼっか", "ぶ", {}, {"v5"}),
            r("もっか", "む", {}, {"v5"}),
            r("ろっか", "る", {}, {"v5"}),
            r("よっか", "る", {}, {"v1"}),
            r("しよっか", "する", {}, {"vs"}),
            r("こよっか", "くる", {}, {"vk"}),
            r("来よっか", "来る", {}, {"vk"})
        }
    }, {
        id = "imperative_negative",
        source = {"lavrentiev:prohibitive_na"},
        polarity = "negative",
        name = "禁止 (～な, prohibitive)",
        description = "Blunt prohibition attached to the dictionary form: 行くな, 見るな.",
        -- What remains has to be a dictionary form in its own right, so the
        -- rule emits the dictionary classes rather than an intermediate state.
        rules = {
            r("な", "", {}, {"v1", "v5", "vk", "vs"}),
            r("なよ", "", {}, {"v1", "v5", "vk", "vs"}),
            r("んな", "る", {}, {"v1", "v5"}), -- 見んな, やんな
            r("すんな", "する", {}, {"vs"}),
            r("くんな", "くる", {}, {"vk"}),
            r("来んな", "来る", {}, {"vk"})
        }
    }, {
        id = "ee_dialect",
        source = {},
        source_note = "Rough-speech ee endings: in none of the books.",
        name = "～えぇ (rough speech)",
        description = "Rough/eastern speech flattens a two-mora ending to ee: すげえ, やべえ, 知らねえ.",
        -- ～ねえ for ～ない is the one that matters most: it carries the
        -- entire plain negative into subtitle register (知らねえ, 分かんねえ).
        -- The adjective endings follow, made below from one table.
        rules = {r("ねえ", "ない", {}, {"nai"}), r("ねぇ", "ない", {}, {"nai"})}
    }, {
        id = "n_slang",
        source = {},
        source_note = "The ら・れ to ん contraction before な is speech; in none of the books.",
        name = "～んない (ら・れ to ん)",
        description = "Before な, speech turns ら and れ into ん: わかんない, 食べらんない, やんなさい.",
        rules = {
            r("んない", "らない", {"nai"}, {"nai"}), -- わかんない < わからない
            r("んない", "れない", {"nai"}, {"nai"}), -- くんない < くれない
            r("んなさい", "る", {}, {"v5"}) -- やんなさい < やりなさい
        }
    }, {
        id = "literary",
        source = {},
        source_note = "Literary attributive き and negative ん: S1 treats the written style after §97, outside the morphology slice; cite when read.",
        name = "文語 (literary forms)",
        description = "Written and set-phrase forms: 高き理想, 言わんばかり, 言わんとする.",
        rules = {
            r("き", "い", {}, {"adj-i"}), -- 高き, 良き
            r("しき", "しい", {}, {"adj-i"}), -- 美しき
            -- ～ん here is the classical negative, so both route through ない
            -- and pick up the rest of the negative chain.
            r("んばかり", "ない", {}, {"nai"}), -- 言わんばかり
            -- とする conjugates: 言わんとした, 食べんとしません.
            r("んとする", "ない", {"vs"}, {"nai"}), -- 言わんとする
            r("んとして", "ない", {}, {"nai"}),
            r("せんばかり", "する", {}, {"vs"}),
            r("せんとする", "する", {"vs"}, {"vs"})
        }
    }
}

-- ── Rough-speech adjective endings (ee_dialect) ──────────────────────────
-- The adjective's last two morae become one long e or i: すごい -> すげえ,
-- さむい -> さみい, つよい -> つええ. Each pair is written once; the small
-- ぇ・ぃ spelling of the second mora comes with it.
do
    local endings = {
        -- -ai
        {"かい", "けえ"}, {"がい", "げえ"}, {"さい", "せえ"}, {"ざい", "ぜえ"}, {"たい", "てえ"},
        {"だい", "でえ"}, {"ない", "ねえ"}, {"ばい", "べえ"}, {"まい", "めえ"}, {"らい", "れえ"},
        {"はい", "へえ"}, {"わい", "ええ"}, {"わい", "うぇえ"}, {"やい", "ええ"}, {"あい", "ええ"},
        {"ちゃい", "ちぇえ"},
        -- -oi
        {"こい", "けえ"}, {"ごい", "げえ"}, {"そい", "せえ"}, {"とい", "てえ"}, {"どい", "でえ"},
        {"のい", "ねえ"}, {"ぼい", "べえ"}, {"もい", "めえ"}, {"ろい", "れえ"}, {"よい", "ええ"},
        {"よい", "いぇえ"}, {"おい", "ええ"},
        -- -ui
        {"くい", "きい"}, {"ぐい", "ぎい"}, {"すい", "せえ"}, {"ずい", "ぜえ"}, {"ずい", "っぜえ"},
        {"つい", "ちい"}, {"つい", "ちぇえ"}, {"ぶい", "びい"}, {"むい", "みい"}, {"むい", "めえ"},
        {"るい", "りい"},
        -- -ii
        {"いい", "ええ"}
    }
    local rules
    for _, transform in ipairs(M.transforms) do
        if transform.id == "ee_dialect" then
            rules = transform.rules
        end
    end
    local small = {["え"] = "ぇ", ["い"] = "ぃ"}
    for _, ending in ipairs(endings) do
        local plain, rough = ending[1], ending[2]
        table.insert(rules, r(rough, plain, {}, {"adj-i"}))
        local last = rough:sub(-3)
        if small[last] then
            table.insert(rules, r(rough:sub(1, -4) .. small[last], plain, {}, {"adj-i"}))
        end
    end
end

-- ── Derived spellings (see the header) ──────────────────────────────────
-- Each twin goes into the group of the rule it copies. Made after the table
-- is complete, so a rule added above is twinned without being listed here.
do
    local KANA_LENGTH = #"し" -- every kana here is three bytes of UTF-8

    local function names(list, name)
        for _, value in ipairs(list) do
            if value == name then
                return true
            end
        end
        return false
    end

    -- する's stem kana -> 為 and the voiced ～ずる stem.
    local suruStem = {["し"] = "じ", ["さ"] = "ざ", ["せ"] = "ぜ", ["す"] = "ず"}
    -- A う-verb's ending in modern kana -> the は row it was written in.
    local haRow = {["わ"] = "は", ["い"] = "ひ", ["う"] = "ふ", ["え"] = "へ"}

    for _, transform in ipairs(M.transforms) do
        local twins = {}
        for _, rule in ipairs(transform.rules) do
            local suffixIn, suffixOut, conditionsIn, conditionsOut = rule[1], rule[2], rule[3], rule[4]
            -- 來る for 来る.
            if suffixIn:find("来", 1, true) or suffixOut:find("来", 1, true) then
                table.insert(twins, r((suffixIn:gsub("来", "來")), (suffixOut:gsub("来", "來")), conditionsIn,
                    conditionsOut))
            end
            if suffixOut == "する" and names(conditionsOut, "vs") then
                local first, rest = suffixIn:sub(1, KANA_LENGTH), suffixIn:sub(KANA_LENGTH + 1)
                if suruStem[first] then
                    -- 為る: the stem kana is the kanji (為ます, 為れる, 為せる).
                    if rest ~= "る" then
                        table.insert(twins, r("為" .. rest, "為る", conditionsIn, conditionsOut))
                    end
                    -- 為させる keeps the さ as well.
                    if first == "さ" and rest:sub(1, KANA_LENGTH) == "せ" then
                        table.insert(twins, r("為" .. suffixIn, "為る", conditionsIn, conditionsOut))
                    end
                    -- ～ずる: the same forms on the voiced stem.
                    table.insert(twins, r(suruStem[first] .. rest, "ずる", conditionsIn, {"vz"}))
                end
            end
            -- 逝く and 往く conjugate as 行く does: 逝った, 往って.
            if suffixOut:find("行く", 1, true) then
                for _, spelling in ipairs({"逝", "往"}) do
                    table.insert(twins, r((suffixIn:gsub("行", spelling)), (suffixOut:gsub("行", spelling)),
                        conditionsIn, conditionsOut))
                end
            end
            -- いい takes its forms on よ: よかった, よくない, よければ.
            if suffixOut == "い" and names(conditionsOut, "adj-i") and suffixIn ~= "" then
                table.insert(twins, r("よ" .. suffixIn, "いい", conditionsIn, conditionsOut))
            end
            -- Historical kana: 思はない, 思ひます, 思へば -> 思う.
            if suffixOut == "う" and names(conditionsOut, "v5") then
                local first = suffixIn:sub(1, KANA_LENGTH)
                if haRow[first] then
                    table.insert(twins, r(haRow[first] .. suffixIn:sub(KANA_LENGTH + 1), suffixOut, conditionsIn,
                        conditionsOut))
                end
            end
        end
        for _, twin in ipairs(twins) do
            table.insert(transform.rules, twin)
        end
    end
end

return M
