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
    ["adj-i"] = {
        isDictionaryForm = true
    },
    ["te"] = {},
    ["masu"] = {},
    ["nai"] = {},
    ["ta"] = {}
}

-- Shorthand: r(in, out, condIn, condOut)
local function r(suffix_in, suffix_out, conditions_in, conditions_out)
    return {suffix_in, suffix_out, conditions_in, conditions_out}
end

M.transforms = {
    -- ── Politeness ──────────────────────────────────────────────────────
    {
        id = "masu",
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
            r("きます", "くる", {"masu"}, {"vk"})
        }
    }, {
        id = "mashita",
        name = "～ました (polite past)",
        rules = {
            r("ました", "ます", {}, {"masu"}),
            r("ましょう", "ます", {}, {"masu"}),
            r("ません", "ます", {}, {"masu"}),
            r("ませんでした", "ます", {}, {"masu"})
        }
    }, -- ── te-form and the auxiliary hub ───────────────────────────────────
    {
        id = "te",
        name = "～て (te-form)",
        description = "Connective form; the attachment point of most auxiliaries.",
        rules = {
            r("て", "る", {"te"}, {"v1"}),
            r("いて", "く", {"te"}, {"v5"}),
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
        name = "～ている (progressive/resultative)",
        description = "Ongoing action or resulting state. い is often dropped in speech.",
        rules = { -- full and contracted; both land on the te-form state
        r("ている", "て", {"v1p"}, {"te"}), r("でいる", "で", {"v1p"}, {"te"}), r("てる", "て", {"v1p"}, {"te"}),
        r("でる", "で", {"v1p"}, {"te"}), -- direct casual conjugations of the contracted stem (てた/てます…)
        -- arrive here via the v1 rules because てる conjugates as ichidan.
        r("ておる", "て", {"v5"}, {"te"}), r("でおる", "で", {"v5"}, {"te"})}
    }, {
        id = "teshimau",
        name = "～てしまう (completion/regret)",
        rules = {
            r("てしまう", "て", {"v5"}, {"te"}),
            r("でしまう", "で", {"v5"}, {"te"}),
            r("ちゃう", "る", {"v5"}, {"v1"}),
            r("いちゃう", "く", {"v5"}, {"v5"}),
            r("しちゃう", "す", {"v5"}, {"v5"}),
            r("っちゃう", "う", {"v5"}, {"v5"}),
            r("っちゃう", "つ", {"v5"}, {"v5"}),
            r("っちゃう", "る", {"v5"}, {"v5"}),
            r("んじゃう", "ぬ", {"v5"}, {"v5"}),
            r("んじゃう", "ぶ", {"v5"}, {"v5"}),
            r("んじゃう", "む", {"v5"}, {"v5"}),
            r("しちゃう", "する", {"v5"}, {"vs"})
        }
    }, {
        id = "teoku",
        name = "～ておく (preparation)",
        rules = {
            r("ておく", "て", {"v5"}, {"te"}),
            r("でおく", "で", {"v5"}, {"te"}),
            r("とく", "て", {"v5"}, {"te"}),
            r("どく", "で", {"v5"}, {"te"})
        }
    }, {
        id = "temiru",
        name = "～てみる (try doing)",
        rules = {
            r("てみる", "て", {"v1"}, {"te"}),
            r("でみる", "で", {"v1"}, {"te"})
        }
    }, {
        id = "tearu",
        name = "～てある (resulting state)",
        rules = {
            r("てある", "て", {"v5"}, {"te"}),
            r("である", "で", {"v5"}, {"te"})
        }
    }, {
        id = "teiku_tekuru",
        name = "～ていく・てくる (directional)",
        rules = {
            r("ていく", "て", {"v5"}, {"te"}),
            r("でいく", "で", {"v5"}, {"te"}),
            r("てくる", "て", {"vk"}, {"te"}),
            r("でくる", "で", {"vk"}, {"te"})
        }
    }, {
        id = "tekudasai",
        name = "～てください (polite request)",
        rules = {
            r("てください", "て", {}, {"te"}),
            r("でください", "で", {}, {"te"}),
            r("て下さい", "て", {}, {"te"})
        }
    }, -- ── Negation ────────────────────────────────────────────────────────
    {
        id = "nai",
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
            r("くない", "い", {"nai"}, {"adj-i"})
        }
    }, {
        id = "nakatta",
        name = "～なかった (past negative)",
        rules = {r("なかった", "ない", {}, {"nai"})}
    }, {
        id = "nakereba",
        name = "～なければ (negative conditional)",
        rules = {
            r("なければ", "ない", {}, {"nai"}),
            r("なきゃ", "ない", {}, {"nai"}),
            r("なくて", "ない", {}, {"nai"})
        }
    }, -- ── Past ────────────────────────────────────────────────────────────
    {
        id = "ta",
        name = "～た (plain past)",
        rules = {
            r("た", "る", {"ta"}, {"v1"}),
            r("いた", "く", {"ta"}, {"v5"}),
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
        name = "～たら (conditional)",
        rules = {
            r("たら", "た", {}, {"ta"}),
            r("だら", "だ", {}, {"ta"})
        }
    }, {
        id = "tari",
        name = "～たり (representative)",
        rules = {
            r("たり", "た", {}, {"ta"}),
            r("だり", "だ", {}, {"ta"})
        }
    }, -- ── Desire / potential / passive / causative ───────────────────────
    {
        id = "tai",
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
            r("きたい", "くる", {"adj-i"}, {"vk"})
        }
    }, {
        id = "potential",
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
            r("こられる", "くる", {"v1"}, {"vk"})
        }
    }, {
        id = "passive",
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
            r("こられる", "くる", {"v1"}, {"vk"})
        }
    }, {
        id = "causative",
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
            r("こさせる", "くる", {"v1"}, {"vk"})
        }
    }, -- ── Conditional / volitional / stems ────────────────────────────────
    {
        id = "ba",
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
            r("くれば", "くる", {}, {"vk"}),
            r("ければ", "い", {}, {"adj-i"})
        }
    }, {
        id = "volitional",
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
            r("こよう", "くる", {}, {"vk"})
        }
    }, {
        id = "masu_stem",
        name = "continuative stem (連用形)",
        description = "The stem ます/たい/ながら/etc. attach to. Reached when stripping those suffixes.",
        rules = { -- masu-stem back to dictionary form: text in 'masu' state whose
        -- suffix was already consumed (e.g. raw 向き from 向きます handled
        -- by the composed rules above; these cover the bare stem itself)
        r("", "る", {"masu"}, {"v1"}), r("い", "う", {"masu"}, {"v5"}), r("き", "く", {"masu"}, {"v5"}),
        r("ぎ", "ぐ", {"masu"}, {"v5"}), r("し", "す", {"masu"}, {"v5"}), r("ち", "つ", {"masu"}, {"v5"}),
        r("に", "ぬ", {"masu"}, {"v5"}), r("び", "ぶ", {"masu"}, {"v5"}), r("み", "む", {"masu"}, {"v5"}),
        r("り", "る", {"masu"}, {"v5"})}
    }, {
        id = "nagara",
        name = "～ながら (simultaneous)",
        rules = {r("ながら", "", {}, {"masu"})}
    }, {
        id = "sugiru",
        name = "～すぎる (excess)",
        rules = {
            r("すぎる", "", {}, {"masu"}),
            r("過ぎる", "", {}, {"masu"}),
            r("すぎ", "", {}, {"masu"})
        }
    }, -- ── Evidentials / hearsay / appearance ─────────────────────────────
    {
        id = "souda_hearsay",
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
        name = "～そう (looks like)",
        description = "Looks/seems ... Attaches to the continuative stem, or to an adjective stem.",
        rules = {
            r("そう", "", {"masu"}, {"masu"}),
            r("そうな", "", {"masu"}, {"masu"}),
            r("そうに", "", {"masu"}, {"masu"}),
            r("なさそう", "ない", {}, {"nai"}),
            r("よさそう", "いい", {}, {"adj-i"})
        }
    }, {
        id = "rashii",
        name = "～らしい (seems)",
        description = "Seems/apparently, based on indirect evidence.",
        rules = {
            r("らしい", "", {}, {"v1", "v5", "vk", "vs", "adj-i"}),
            r("らしくない", "らしい", {}, {"adj-i"})
        }
    }, {
        id = "you",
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
        name = "honorific (お～になる)",
        rules = {
            r("になる", "", {"masu"}, {"masu"}),
            r("になります", "", {"masu"}, {"masu"}),
            r("なさる", "", {"masu"}, {"masu"}),
            r("なさいます", "", {"masu"}, {"masu"})
        }
    }, {
        id = "humble",
        name = "humble (お～する)",
        rules = {
            r("いたす", "", {"masu"}, {"masu"}),
            r("いたします", "", {"masu"}, {"masu"})
        }
    }, -- ── Negative volitional / colloquial contractions ──────────────────
    {
        id = "mai",
        name = "～まい (negative volitional)",
        rules = {
            r("まい", "る", {}, {"v1"}),
            r("まい", "", {}, {"v5"})
        }
    }, {
        id = "n_contraction",
        name = "～ん (colloquial negative)",
        description = "Casual/Kansai contraction of ～ない.",
        rules = {
            r("ん", "ない", {}, {"nai"}),
            r("へん", "ない", {}, {"nai"})
        }
    }, {
        id = "chau_teru_stems",
        name = "colloquial stem contraction",
        description = "Speech contractions that drop a mora (とく < ておく, どく < でおく).",
        rules = {
            r("てか", "て", {}, {"te"}),
            r("でか", "で", {}, {"te"})
        }
    }, {
        id = "zaru",
        name = "～ざるを得ない (unavoidable)",
        rules = {
            r("ざるを得ない", "ない", {}, {"nai"}),
            r("ざるをえない", "ない", {}, {"nai"})
        }
    }
}

return M
