--[[
    Constructions — multi-morpheme grammar pattern recognition (issue #271).

    Names the auxiliary chains that single-token analysis cannot see:
    行かなければならない is tokenized into five morphemes, none of which
    alone means "obligation". This module scans a text span for known
    construction surfaces and returns the matched spans with a name and a
    learner-facing meaning template.

    v1 was surface-based: each construction lists its dictionary form and the
    conjugated/casual variants that actually occur in subtitles.

    Phase 3 (#271) adds guards for the patterns that are too ambiguous as
    plain substrings (たら, ため, 前に, bare らしい, ている). An entry may
    carry a `guard` table; a variant matches only when every guard passes:

      before      string of codepoints allowed immediately before the match.
                  Grammar attaches to morphology: ～前に is temporal only
                  after a plain verb ending, so the preceding character is
                  real evidence. A match at text start fails the guard —
                  these patterns all need something to attach to.
      before_kanji with `before`: also accept any CJK ideograph before the
                  match (noun attachment, e.g. 学生らしい).
      not_after   string of codepoints that must NOT follow the match
                  (たら followed by し is らしい arriving, not a conditional).
      confirm     a rule group's id for Stemmer.endsWithGrammar: the text
                  ending at the match must deinflect to a dictionary-validated
                  word through a chain using that group. It was a fragment of
                  the group's display name, and renaming a group would have
                  turned the guard off without a word (review, 2026-10-01). This is the morpheme-
                  aware check — the deinflection engine plus JMdict acting as
                  the morphology oracle. あたらしい fails it; 食べたら passes.
      not_lexical reject when a strictly longer JMdict word ends exactly
                  where the match ends: らしい inside かわいらしい is part of
                  the word, and the dictionary card already explains it.
                  Only entries with a kanji headword count — JMdict also
                  carries kana-only suffix entries (たらしい, ったらしい)
                  that are grammar wearing a dictionary coat, and treating
                  those as words would swallow every らしい after a past
                  tense.

    Guards degrade conservatively: when the machinery they need (deinflector,
    dictionary) is unavailable, the match is dropped. No annotation beats a
    wrong one.

    Matching: at each position the longest guard-passing variant wins, and
    matches never overlap. Offsets in results are 0-based codepoint indices,
    matching the tokenizer's convention. Results order substantive patterns
    before minor ones (rank), then by position — the analyzer caps how many
    it reports, and ～ている must not crowd out ～ざるを得ない.
]] local utf8 = require("utf8")

-- The morphology oracle for `confirm` guards. Optional — pure-Lua test
-- environments without it simply never match confirm-guarded variants.
local stemmerOk, Stemmer = pcall(require, "Stemmer")
if not stemmerOk then
    Stemmer = nil
end

local Constructions = {}

-- ── Pattern catalogue ───────────────────────────────────────────────────
-- name: short label; meaning: learner-facing template ({verb} slots kept
-- abstract); variants: surfaces to scan for, most-specific spellings listed
-- explicitly. Order inside the file is irrelevant — the matcher sorts by
-- variant length.
local catalogue = {{
    id = "obligation",
    name = "～なければならない (obligation)",
    meaning = "must do; have to do",
    variants = {"なければならない", "なければなりません", "なければいけない", "なければいけません",
                "なくてはならない", "なくてはなりません", "なくてはいけない", "なくてはいけません", "ないといけない",
                "ないといけません", "ねばならない", "なきゃいけない", "なきゃ", "なくちゃいけない",
                "なくちゃならない", "なくちゃ", "ないといかん", "なければいかん", "にゃならない"}
}, {
    id = "prohibition",
    name = "～てはいけない (prohibition)",
    meaning = "must not do",
    variants = {"てはいけない", "てはいけません", "ではいけない", "ではいけません", "ちゃいけない",
                "じゃいけない", "てはだめ", "ちゃだめ", "じゃだめ", "てはならない", "ではならない",
                "ちゃならない"}
}, {
    id = "permission",
    name = "～てもいい (permission)",
    meaning = "may do; it is okay to do",
    variants = {"てもいい", "てもいいです", "てもよろしい", "ても構わない", "てもかまわない", "たっていい",
                "だっていい"}
}, {
    id = "permission",
    name = "～てもいい (permission)",
    meaning = "may do; it is okay to do",
    -- でも is the te-form only after ん or い (読んでもいい, 泳いでもいい):
    -- どうでもいい, 何でもいい and いつでもいい are "any ... will do".
    variants = {"でもいい", "でもいいです", "でも構わない", "でもかまわない"},
    guard = {
        before = "んい"
    }
}, {
    id = "no-obligation",
    name = "～なくてもいい (no obligation)",
    meaning = "do not have to do",
    variants = {"なくてもいい", "なくてもいいです", "なくても構わない", "なくてもかまわない", "なくていい"}
}, {
    id = "completive",
    name = "～てしまう (completion / regret)",
    meaning = "do completely; end up doing (often with regret)",
    variants = {"てしまう", "てしまった", "てしまいます", "てしまいました", "てしまって", "でしまう",
                "でしまった", "でしまいました", "ちゃった", "じゃった", "ちゃいました"}
}, {
    id = "preparatory",
    name = "～ておく (preparation)",
    meaning = "do in advance; leave in a state",
    variants = {"ておく", "ておいた", "ておきます", "ておきました", "ておいて", "でおく", "でおいた",
                "でおいて", "ときます", "といて"}
}, {
    id = "attempt",
    name = "～てみる (try doing)",
    meaning = "try doing and see",
    variants = {"てみる", "てみた", "てみます", "てみました", "てみたい", "てみて", "でみる", "でみた",
                "でみて"}
}, {
    id = "resultative",
    name = "～てある (resulting state)",
    meaning = "has been done (state remains)",
    variants = {"てある", "てあります", "てあった"}
}, {
    id = "resultative",
    name = "～てある (resulting state)",
    meaning = "has been done (state remains)",
    -- であります is the formal copula (軍人であります) unless a te-form ends
    -- in で there: after ん or い (読んであります, 泳いであります).
    variants = {"である", "であります", "であった"},
    guard = {
        before = "んい"
    }
}, {
    id = "ability",
    name = "～ことができる (ability)",
    meaning = "can do; be able to do",
    variants = {"ことができる", "ことができます", "ことができない", "ことができません", "ことができた",
                "ことができました"}
}, {
    id = "experience",
    name = "～たことがある (experience)",
    meaning = "have done before",
    variants = {"たことがある", "たことがあります", "たことがない", "たことがありません", "だことがある",
                "だことがない"}
}, {
    id = "habitual",
    name = "～ことがある (occasional)",
    meaning = "sometimes does",
    variants = {"ことがある", "ことがあります"}
}, {
    id = "change-of-state",
    name = "～ようになる (change)",
    meaning = "come to do; reach the point where",
    variants = {"ようになる", "ようになった", "ようになります", "ようになりました", "ようになって"}
}, {
    id = "effort",
    name = "～ようにする (effort)",
    meaning = "make an effort to; see to it that",
    variants = {"ようにする", "ようにした", "ようにします", "ようにしている", "ようにしています"}
}, {
    id = "decision",
    name = "～ことにする (decision)",
    meaning = "decide to do",
    variants = {"ことにする", "ことにした", "ことにします", "ことにしました"}
}, {
    id = "arrangement",
    name = "～ことになる (arrangement)",
    meaning = "it has been arranged/decided that",
    variants = {"ことになる", "ことになった", "ことになります", "ことになりました", "ことになっている"}
}, {
    id = "intention",
    name = "～つもりだ (intention)",
    meaning = "intend to do",
    variants = {"つもりだ", "つもりです", "つもりだった", "つもりでした", "つもりはない"}
}, {
    id = "conjecture",
    name = "～かもしれない (possibility)",
    meaning = "might; may possibly",
    variants = {"かもしれない", "かもしれません", "かもしれなかった", "かも知れない"}
}, {
    id = "expectation",
    name = "～はずだ (expectation)",
    meaning = "is supposed to; should be the case",
    variants = {"はずだ", "はずです", "はずだった", "はずがない", "はずはない", "はずがありません",
                "はずはありません"}
}, {
    id = "denial",
    name = "～わけではない (partial denial)",
    meaning = "it is not that ...; it does not mean that",
    variants = {"わけではない", "わけではありません", "わけじゃない", "わけがない"}
}, {
    id = "recommendation",
    name = "～たほうがいい (advice)",
    meaning = "had better do",
    variants = {"たほうがいい", "たほうがいいです", "た方がいい", "だほうがいい", "だ方がいい",
                "ないほうがいい", "ない方がいい"}
}, {
    id = "sequence",
    name = "～てから (sequence)",
    meaning = "after doing",
    variants = {"てから", "でから"}
}, {
    -- Longer than ～てから, so it wins wherever both match.
    id = "not-until-after",
    name = "～てからでないと (not until after)",
    meaning = "not until after doing; only once it is done",
    variants = {"てからでないと", "でからでないと", "てからでなければ", "でからでなければ", "てからじゃないと",
                "でからじゃないと"}
}, {
    id = "without-doing",
    name = "～ずに (without doing)",
    meaning = "without doing",
    variants = {"ずに"}
}, {
    id = "whether",
    name = "～かどうか (whether)",
    meaning = "whether or not",
    variants = {"かどうか"}
}, {
    id = "invitation",
    name = "～ませんか (invitation)",
    meaning = "won't you ...? (invitation)",
    variants = {"ませんか"}
}, {
    id = "conjecture-copula",
    name = "～でしょう / だろう (conjecture)",
    meaning = "probably; I suppose",
    variants = {"でしょう", "だろう"}
}, {
    id = "seems-like",
    name = "～みたいだ (resemblance)",
    meaning = "seems like; looks like",
    variants = {"みたいだ", "みたいです", "みたいな", "みたいに"}
}, {
    id = "just-did",
    name = "～たばかり (recency)",
    meaning = "just did",
    variants = {"たばかり", "だばかり"}
}, {
    id = "in-progress-point",
    name = "～ところだ (point of action)",
    meaning = "about to do / in the middle of / just did",
    variants = {"るところだ", "るところです", "ているところ", "たところだ", "たところです"}
}, -- ── N3-N2 additions ─────────────────────────────────────────────────
{
    id = "hearsay",
    name = "～そうだ (hearsay)",
    meaning = "I hear that ...; reportedly",
    -- Hearsay attaches to the plain form (行くそうだ, 高いそうだ);
    -- appearance attaches to the stem (おいしそうだ). Requiring a plain
    -- ending before the match is what separates the two readings.
    -- The ending alone took かわいそうだ (an adjective, "pitiful"); the text
    -- must also deinflect through the hearsay group to a word.
    variants = {"そうだ", "そうです"},
    guard = {
        before = "うくぐすつぬぶむるいただ",
        confirm = "souda_hearsay"
    }
}, {
    id = "appearance",
    name = "～そう (looks like)",
    meaning = "looks like; appears about to",
    -- Not そうなんだ, そうなの ("is that so"), the commonest そうな of all.
    variants = {"そうな", "そうに", "なさそう", "よさそう"},
    guard = {
        not_after = "んの"
    }
}, {
    id = "evidential",
    name = "～らしい (apparently)",
    meaning = "apparently; seems; typical of",
    -- Bare らしい lives inside a whole family of lexicalized adjectives
    -- (かわいらしい, 素晴らしい, 男らしい). Those are JMdict entries — the
    -- dictionary card already explains them — so a match contained in a
    -- longer dictionary word is rejected and only genuine hearsay/typicality
    -- attachment (plain form or noun) is annotated.
    -- らしいです and らしくない were an entry of their own with no guard,
    -- and being longer they won: すばらしいです and めずらしくない were
    -- annotated "apparently" (review, 2026-10-01).
    variants = {"らしい", "らしいです", "らしくない"},
    guard = {
        before = "うくぐすつぬぶむるいただん",
        before_kanji = true,
        not_lexical = true
    }
}, {
    id = "unavoidable",
    name = "～ざるを得ない (unavoidable)",
    meaning = "cannot help but do; have no choice but to",
    variants = {"ざるを得ない", "ざるをえない"}
}, {
    id = "while-doing",
    name = "～ながら (simultaneous)",
    meaning = "while doing (two actions at once)",
    -- 残念ながら, しかしながら, 我ながら are set phrases with their own
    -- JMdict entries; the lexical check leaves those to the dictionary.
    variants = {"ながら"},
    guard = {
        not_lexical = true
    }
}, {
    id = "excess",
    name = "～すぎる (excess)",
    meaning = "too much; excessively",
    variants = {"すぎる", "過ぎる", "すぎた", "すぎます"}
}, {
    id = "purpose",
    name = "～ために (purpose/cause)",
    meaning = "in order to; because of",
    -- Guarded (#271 phase 3): ため is also the first mora of ためらう,
    -- ためす and ため息. Purpose ため attaches to a plain predicate or の,
    -- so the preceding character is required to be one.
    variants = {"ために", "ための"},
    guard = {
        before = "うくぐすつぬぶむるただいの"
    }
}, {
    id = "purpose",
    name = "～ために (purpose/cause)",
    meaning = "in order to; because of",
    variants = {"ため"},
    guard = {
        before = "うくぐすつぬぶむるただいの",
        not_after = "息ら" -- ため息, ためらう survive the precheck after の
    }
}, {
    id = "conditional-tara",
    name = "～たら (conditional)",
    meaning = "if/when ... then",
    variants = {"たらどう", "たら良い", "たらいい"}
}, {
    id = "conditional-tara",
    name = "～たら (conditional)",
    meaning = "if/when ... then",
    -- Bare たら needs morphology: あたらしい contains it, だったらしい is
    -- hearsay past, not a conditional. The confirm guard requires the text
    -- to deinflect through the ～たら rule to a real verb.
    variants = {"たら", "だら"},
    guard = {
        confirm = "tara",
        not_after = "し" -- ...たらしい is らしい arriving
    }
}, {
    id = "before-doing",
    name = "～前に (before doing)",
    meaning = "before doing",
    -- Temporal 前に attaches to the dictionary form (寝る前に); after の or
    -- a noun it is spatial (駅の前に) and after お it is お前. Requiring a
    -- plain verb ending keeps only the grammar reading.
    variants = {"前に", "まえに"},
    guard = {
        before = "うくぐすつぬぶむる"
    }
}, {
    id = "progressive",
    name = "～ている (progressive/resultative)",
    meaning = "is doing; is in the state of having done",
    -- Minor (rank 1): this is the most frequent construction in the language,
    -- and it must not crowd substantive patterns out of the annotation cap.
    -- Confirmed through the deinflector because the contracted forms collide
    -- with ordinary words: てる is inside 勝てる (potential), でる is 出る.
    rank = 1,
    variants = {"ている", "ています", "ていた", "ていました", "ていて", "でいる", "でいます", "でいた", "てる",
                "でる", "てた", "でた"},
    guard = {
        confirm = "teiru"
    }
}, {
    id = "obligation-soft",
    name = "～べき (should)",
    meaning = "should; ought to",
    variants = {"べきだ", "べきです", "べきではない", "べきじゃない"}
}, {
    id = "as-soon-as",
    name = "～たとたん (as soon as)",
    meaning = "the moment that; just as",
    variants = {"たとたん", "た途端"}
}, {
    id = "during",
    name = "～うちに (while)",
    meaning = "while; before the situation changes",
    -- うち is also 家/内: 家のうちに… Attachment to い/る/の/た keeps the
    -- temporal reading (若いうちに, 寝ているうちに, 朝のうちに).
    variants = {"うちに"},
    guard = {
        before = "いるのただ"
    }
}, {
    id = "regardless",
    name = "～のに (although)",
    meaning = "although; despite",
    -- のに after a noun is possessive の + に (彼のには). The concessive
    -- reading attaches to a plain predicate or copular な.
    variants = {"のに"},
    guard = {
        before = "うくぐすつぬぶむるいただんな"
    }
}, {
    id = "only",
    name = "～しかない (nothing but)",
    meaning = "there is nothing but; have only to",
    variants = {"しかない", "しかありません"}
}, {
    id = "tendency",
    name = "～がち (tendency)",
    meaning = "tends to; often does (usually undesirable)",
    variants = {"がちだ", "がちです", "がちな"}
}, {
    id = "middle-of",
    name = "～最中に (in the middle of)",
    meaning = "right in the middle of doing",
    variants = {"最中に", "さいちゅうに"}
}, -- ── N2-N1 ───────────────────────────────────────────────────────────
-- Chosen for what actually blocks a reader in news and novels rather than
-- for covering a syllabus. Each is multi-morpheme and unguessable from its
-- parts, which is the whole test for belonging here: ざるを得ない is not
-- "ざる + を + 得る", and に違いない is not a statement about violation.
{
    id = "no-choice",
    name = "～ほかない (no alternative)",
    meaning = "there is nothing for it but to",
    variants = {"ほかない", "ほかはない", "より他ない", "ほかありません"}
}, {
    id = "certainty",
    name = "～に違いない (certainty)",
    meaning = "must be; I am sure that",
    variants = {"に違いない", "にちがいない", "に違いありません"}
}, {
    id = "inability",
    name = "～かねる (cannot bring oneself to)",
    meaning = "is unable to; cannot quite",
    -- Business/formal register: 分かりかねます is a refusal, not ignorance.
    variants = {"かねる", "かねます"}
}, {
    id = "may-well",
    name = "～かねない (might well)",
    meaning = "might well (happen); could easily (something bad)",
    -- かねません is this, politely: not "cannot bring oneself to" (review,
    -- 2026-10-01).
    variants = {"かねない", "かねません", "かねなかった"}
}, {
    id = "immediately-after",
    name = "～次第 (as soon as)",
    meaning = "as soon as; depending on",
    variants = {"次第です", "次第だ", "しだいで"}
}, {
    id = "regardless-of",
    name = "～にかかわらず (regardless of)",
    meaning = "regardless of; irrespective of",
    variants = {"にかかわらず", "に関わらず", "にもかかわらず", "にも関わらず"}
}, {
    id = "from-standpoint",
    name = "～にとって (for; from the standpoint of)",
    meaning = "for someone; from the point of view of",
    variants = {"にとって", "にとっては", "にとっての"}
}, {
    id = "concerning",
    name = "～について・～に関して (concerning)",
    meaning = "about; concerning",
    variants = {"について", "に関して", "につきまして", "に関する"}
}, {
    id = "according-to",
    name = "～によると (according to)",
    meaning = "according to (a source)",
    variants = {"によると", "によれば"}
}, {
    id = "by-means-of",
    name = "～によって (by; depending on)",
    meaning = "by means of; depending on; by (agent)",
    variants = {"によって", "により", "による"}
}, {
    id = "on-the-verge",
    name = "～ところだった (nearly happened)",
    meaning = "was about to; nearly did",
    -- The forms including the preceding る are listed explicitly so they beat
    -- in-progress-point's るところだ. The matcher is non-overlapping and scans
    -- left to right, so the earlier-starting variant wins unless a longer one
    -- also starts there — length alone is not enough when they start at
    -- different positions. 遅れるところだった is "nearly was late", not
    -- "is in the middle of being late" plus a stray past tense.
    variants = {"るところだった", "るところでした", "ところだった", "ところでした"}
}, {
    id = "no-sooner",
    name = "～かと思うと (no sooner than)",
    meaning = "no sooner ... than; hardly ... when",
    variants = {"かと思うと", "かと思ったら", "かとおもうと"}
}, {
    id = "worth-doing",
    name = "～がい (worth doing)",
    meaning = "worth doing; rewarding to do",
    variants = {"がいがある", "甲斐がある", "やりがい", "生きがい"}
}, {
    id = "inclination",
    name = "～ぎみ (a touch of)",
    meaning = "slightly; showing signs of",
    variants = {"ぎみだ", "気味だ", "ぎみで", "気味で"}
}, {
    id = "while-contrary",
    name = "～一方で・～反面 (whereas)",
    meaning = "on the other hand; whereas",
    variants = {"一方で", "反面", "半面"}
}, {
    id = "not-worth",
    name = "～までもない (not worth doing)",
    meaning = "there is no need to; it goes without saying",
    variants = {"までもない", "までもありません"}
}, {
    id = "cannot-help",
    name = "～てたまらない・～てならない (unbearably)",
    meaning = "unbearably; cannot help feeling",
    variants = {"てたまらない", "でたまらない", "てならない", "でならない", "てしょうがない", "てしかたがない"}
}, {
    id = "supposed-to",
    name = "～ことになっている (rule / arrangement)",
    meaning = "it is a rule that; is supposed to",
    variants = {"ことになっています", "ことになっており"}
}, {
    id = "manage-to",
    name = "～きる・～きれない (do completely)",
    meaning = "do thoroughly / cannot finish doing",
    variants = {"きれない", "切れない", "きれる", "り切る"}
}, -- ── Curriculum coverage (#271 x #353) ───────────────────────────────
-- The Manabou! Shokyu 2 grammar list names 59 patterns; these
-- close the catalogue's gaps against that book. Deliberately NOT here:
-- plain conjugation families (可能・命令/禁止・受身・使役・～ば — the
-- deinflection engine's domain, not a chain), お～になります／お～します
-- (two-part prefix+suffix patterns this substring matcher cannot express;
-- a future phase-4 shape), and bare ～と／～か (too ambiguous as
-- substrings to annotate honestly).
{
    id = "reason",
    name = "～ので (reason)",
    meaning = "because; so (objective reason)",
    -- Attaches to a plain predicate, copular な, or past だ (読んだので).
    -- Not のです／のである — that is explanatory のだ, a different thing —
    -- and never after a bare noun, where の+で is possession plus particle
    -- (彼のでいい).
    variants = {"ので"},
    guard = {
        before = "うくぐすつぬぶむるいたなだ",
        not_after = "すあ"
    }
}, {
    id = "conditional-nara",
    name = "～なら (conditional)",
    meaning = "if it is the case that; as for",
    -- Two very common kana, so every neighbour is a trap: ならう／ならぶ
    -- (not_after う/び/わ), ならない (not_after な), さようなら
    -- (not_lexical — JMdict carries 左様なら with a kanji headword).
    variants = {"なら"},
    guard = {
        before = "うくぐすつぬぶむるいた",
        before_kanji = true,
        not_after = "うわびな",
        not_lexical = true
    }
}, {
    id = "volitional-intent",
    name = "～(よ)うと思う (intention)",
    meaning = "think I will do; planning to",
    -- The う of the match must sit on a volitional: the character before
    -- it is an o-row stem (行こ|う, 飲も|う) or ichidan よ (食べよ|う).
    -- A plain form before と思う (行くと思う) is quotative "I think
    -- that ..." and stays unannotated.
    variants = {"うと思います", "うと思って", "うと思った", "うと思う", "うとおもう"},
    guard = {
        before = "おこそとのぼもろごよ"
    }
}, {
    id = "plan",
    name = "～予定だ (scheduled to)",
    meaning = "is scheduled to; plan to",
    -- る-prefixed so only dictionary-form attachment matches (出張する
    -- 予定です); bare 予定 is an ordinary noun best left to its card.
    variants = {"る予定だ", "る予定です", "る予定でした"}
}, {
    id = "seems",
    name = "～ようだ (conjecture)",
    meaning = "it seems that; appears that",
    -- ようにする／ようになる are longer and win where they apply.
    variants = {"ようだ", "ようです", "ようでした"},
    guard = {
        before = "うくぐすつぬぶむるいたのなだ"
    }
}, {
    id = "meaning-is",
    name = "～という意味だ (definition)",
    meaning = "means ...; the meaning is ...",
    variants = {"という意味だ", "という意味です", "という意味でした"}
}, {
    id = "quotative-nominal",
    name = "～ということ (the fact that)",
    meaning = "the fact that; (I hear) that",
    -- not_after: ということわざ／ということば are という + a noun the
    -- dictionary explains, not the nominalizer.
    variants = {"ということだ", "ということです", "ということ", "とのこと"},
    guard = {
        not_after = "わば"
    }
}, {
    id = "direction-come",
    name = "～てくる (coming / beginning)",
    meaning = "do and come back; a change has begun",
    -- て-forms only: the で-attached row (飲んでき…) collides head-on with
    -- できる/出来た, and a wrong "began to" on every できました would be
    -- worse than missing 飲んできた.
    variants = {"てくる", "てきます", "てきました", "てきて", "てこない", "てこなかった"}
}, {
    id = "direction-go",
    name = "～ていく (going / continuing)",
    meaning = "do and go; a change will go on",
    variants = {"ていく", "ていきます", "ていきました", "ていって", "でいく", "でいきます"}
}, {
    id = "request",
    name = "～てください (request)",
    meaning = "please do",
    -- Minor rank like ～ている: it is everywhere, and must not crowd
    -- substantive patterns out of the annotation cap. させてください
    -- ("please let me") shares this surface — the causative before it is
    -- the analyzer's to name, the request part is honestly this.
    rank = 1,
    variants = {"てください", "でください", "てくださいませんか", "て下さい", "で下さい"}
}, {
    id = "favor-give",
    name = "～てくれる・～てくださる (does for me)",
    meaning = "someone does (a favor) for me/us",
    -- not_after ば: 持ってくれば is 来る's conditional after て, not a
    -- favor.
    variants = {"てくれる", "てくれた", "てくれます", "てくれました", "てくれて", "てくれない", "てくれ",
                "でくれる", "でくれた", "でくれ", "てくださる", "てくださった", "てくださいます",
                "てくださいました"},
    guard = {
        not_after = "ば"
    }
}, {
    id = "favor-receive",
    name = "～てもらう・～ていただく (have someone do)",
    meaning = "have someone do; receive the favor of doing",
    variants = {"てもらう", "てもらった", "てもらいます", "てもらいました", "てもらって", "てもらえますか",
                "でもらう", "でもらった", "ていただく", "ていただいた", "ていただきます", "ていただきました",
                "ていただいて", "ていただけませんか", "ていただけますか"}
}, {
    id = "favor-do-for",
    name = "～てあげる・～てやる (do for someone)",
    meaning = "do (a favor) for someone",
    variants = {"てあげる", "てあげた", "てあげます", "てあげました", "てあげて", "であげる", "であげた",
                "てやる", "てやった", "てやります", "てやりました"}
}}

-- ── Matcher ─────────────────────────────────────────────────────────────

local function toCodepointSet(chars)
    if not chars then
        return nil
    end
    local set = {}
    for _, cp in utf8.codes(chars) do
        set[cp] = true
    end
    return set
end

local function isKanji(cp)
    return (cp >= 0x4E00 and cp <= 0x9FFF) or (cp >= 0x3400 and cp <= 0x4DBF) or cp == 0x3005 -- 々
end

-- Flattened variant list, longest first, so the most specific surface wins
-- (なくてもいい must beat the てもいい it contains). Guard character sets
-- are compiled to codepoint sets here, once.
local orderedVariants = nil

local function buildOrderedVariants()
    local list = {}
    for _, entry in ipairs(catalogue) do
        if entry.guard then
            entry.guard.beforeSet = toCodepointSet(entry.guard.before)
            entry.guard.notAfterSet = toCodepointSet(entry.guard.not_after)
        end
        for _, variant in ipairs(entry.variants) do
            table.insert(list, {
                surface = variant,
                cpLen = utf8.len(variant),
                entry = entry
            })
        end
    end
    table.sort(list, function(a, b)
        if #a.surface ~= #b.surface then
            return #a.surface > #b.surface
        end
        return a.surface < b.surface
    end)
    return list
end

--- The ordered variants by their first codepoint, each list in the same
--- order: find() tries only the variants that can start where it stands,
--- not every one of the catalogue's at every codepoint of a line.
local function byFirstCodepoint(list)
    local buckets = {}
    for _, candidate in ipairs(list) do
        local first = utf8.codepoint(candidate.surface, 1)
        buckets[first] = buckets[first] or {}
        table.insert(buckets[first], candidate)
    end
    return buckets
end
local variantsByFirst = nil
local NO_VARIANTS = {}

-- isLexicalWord's answers while one find() runs: its guard asks the same
-- words again from each match it tries. Nil outside find().
local lexical_memo = nil

--- Is @p word plausibly a real dictionary word *as spelled*?
---
--- A kanji-column hit is decisive: the text spells the word the way the
--- headword does. A reading hit is only circumstantial — the text is kana
--- and the reading matches — and it counts as lexical evidence only when
--- BOTH hold:
---
---   * the entry has a kanji headword. JMdict also lists kana-only grammar
---     suffixes (らしい, たらしい, ったらしい) as entries, and treating
---     those as words would reject the very grammar this check exists to
---     keep;
---   * the entry is not a plain noun. A noun that merely shares the reading
---     is no evidence that kana text is that word — しながら is the reading
---     of the obscure noun 品柄, and calling every ～しながら a sighting of
---     品柄 would swallow the ながら after every する compound. Adjectives
---     and expressions that end in the matched surface (可愛らしい,
---     居ながら) are exactly the lexicalizations this check exists to catch.
---     (The JMdict "uk" tag would be the cleaner signal, but this corpus
---     does not surface it for these senses.)
---
--- かわいらしい passes both and is correctly left to its dictionary card.
--- @return lexical, consulted — consulted is false when no lookup succeeded
---         (dictionary unavailable), so the caller can stay conservative.
local isLexicalWordUncached

local function isLexicalWord(word)
    if not lexical_memo then
        return isLexicalWordUncached(word)
    end
    local hit = lexical_memo[word]
    if not hit then
        hit = table.pack(isLexicalWordUncached(word))
        lexical_memo[word] = hit
    end
    return hit[1], hit[2]
end

isLexicalWordUncached = function(word)
    local okKanji, kanjiIds = pcall(function()
        return JmdictSearch.IDbyKanji(word)
    end)
    if okKanji and type(kanjiIds) == "table" and #kanjiIds > 0 then
        return true, true
    end

    local okReading, ids = pcall(function()
        return JmdictSearch.IDbyReading(word)
    end)
    if not okReading then
        return false, okKanji
    end
    if type(ids) == "table" then
        for index, id in ipairs(ids) do
            if index > 4 then
                break
            end
            local okList, kanjiList = pcall(function()
                return JmdictSearch.kanjiByID(id)
            end)
            if okList and type(kanjiList) == "table" and #kanjiList > 0 then
                local okPos, posList = pcall(function()
                    return JmdictSearch.posByID(id)
                end)
                if okPos and type(posList) == "table" then
                    for _, pos in ipairs(posList) do
                        if type(pos) == "string" and not pos:lower():find("noun", 1, true) then
                            return true, true
                        end
                    end
                end
            end
        end
    end
    return false, true
end

--- Evaluate a candidate's guards at match position [firstIndex, lastIndex]
--- (1-based codepoint indices). Guards whose machinery is unavailable fail:
--- no annotation beats a wrong one.
local function passesGuards(candidate, text, starts, codes, firstIndex, lastIndex)
    local guard = candidate.entry.guard
    if not guard then
        return true
    end

    if guard.beforeSet then
        local previous = codes[firstIndex - 1]
        local allowed = previous ~= nil and
                            (guard.beforeSet[previous] or (guard.before_kanji and isKanji(previous)))
        if not allowed then
            return false
        end
    end

    if guard.notAfterSet then
        local following = codes[lastIndex + 1]
        if following and guard.notAfterSet[following] then
            return false
        end
    end

    if guard.confirm then
        if not (Stemmer and Stemmer.endsWithGrammar) then
            return false
        end
        -- Context: up to 10 codepoints before the match, plus the match.
        local contextIndex = math.max(1, firstIndex - 10)
        local context = text:sub(starts[contextIndex], starts[lastIndex + 1] - 1)
        local ok, confirmed = pcall(Stemmer.endsWithGrammar, context, guard.confirm)
        if not (ok and confirmed) then
            return false
        end
    end

    if guard.not_lexical and firstIndex > 1 then
        -- Reject when a strictly longer dictionary word ends exactly where
        -- the match ends: らしい inside かわいらしい belongs to the word.
        local consulted = false
        for back = 1, 6 do
            local wordIndex = firstIndex - back
            if wordIndex < 1 then
                break
            end
            local word = text:sub(starts[wordIndex], starts[lastIndex + 1] - 1)
            local lexical, checked = isLexicalWord(word)
            consulted = consulted or checked
            if lexical then
                return false
            end
        end
        if not consulted then
            return false -- dictionary unavailable: cannot rule it out
        end
    end

    return true
end

--- Every pattern id in the catalogue, sorted and unique (a pattern split
--- into several entries by guard shares one id). What the grammar corpus
--- (spec 030) maps its pattern entries onto.
function Constructions.patternIds()
    local seen, ids = {}, {}
    for _, entry in ipairs(catalogue) do
        if not seen[entry.id] then
            seen[entry.id] = true
            table.insert(ids, entry.id)
        end
    end
    table.sort(ids)
    return ids
end

--- Find known grammar constructions in @p text.
--- @return array of { surface, id, name, meaning, from, to } with 0-based
---         codepoint offsets ([from, to) like the tokenizer). Substantive
---         patterns come before minor ones (～ている), then position order.
function Constructions.find(text)
    local results = {}
    if type(text) ~= "string" or text == "" then
        return results
    end

    orderedVariants = orderedVariants or buildOrderedVariants()
    variantsByFirst = variantsByFirst or byFirstCodepoint(orderedVariants)

    -- Codepoint start offsets, with a sentinel so starts[i + 1] - 1 is
    -- always the byte end of codepoint i.
    local starts, codes = {}, {}
    for pos, cp in utf8.codes(text) do
        starts[#starts + 1] = pos
        codes[#codes + 1] = cp
    end
    starts[#starts + 1] = #text + 1

    local total = #codes
    local index = 1
    lexical_memo = {}
    while index <= total do
        local matched = nil
        for _, candidate in ipairs(variantsByFirst[codes[index]] or NO_VARIANTS) do
            local lastIndex = index + candidate.cpLen - 1
            if lastIndex <= total and text:sub(starts[index], starts[lastIndex + 1] - 1) == candidate.surface and
                passesGuards(candidate, text, starts, codes, index, lastIndex) then
                matched = candidate
                break
            end
        end

        if matched then
            table.insert(results, {
                surface = matched.surface,
                id = matched.entry.id,
                name = matched.entry.name,
                meaning = matched.entry.meaning,
                from = index - 1,
                to = index - 1 + matched.cpLen,
                rank = matched.entry.rank or 0
            })
            index = index + matched.cpLen
        else
            index = index + 1
        end
    end
    lexical_memo = nil

    table.sort(results, function(a, b)
        if a.rank ~= b.rank then
            return a.rank < b.rank
        end
        return a.from < b.from
    end)
    for _, result in ipairs(results) do
        result.rank = nil
    end

    return results
end

return Constructions
