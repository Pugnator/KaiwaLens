--[[
    PartsOfSpeech — what class of word a dictionary says an entry is
    (spec 015 C003, spec 032 T048).

    Two dictionaries answer, in their own words. JMdict writes a POS as
    English text ("Godan verb with 'ku' ending", "adjectival nouns or
    quasi-adjectives (keiyodoshi)") or as its bare code ("v5k", "adj-na");
    UniDic writes a morpheme's 品詞 and 活用型 in Japanese ("動詞",
    "五段-カ行"). Both are reduced here to one set of class labels, the ones
    the analyzer and the card show:

        Ichidan verb, Godan verb, Irregular verb, Verb, Auxiliary verb,
        I-adjective, Na-adjective, Noun, Adverb, Particle, Prenominal,
        Interjection

    plus "Unknown" for an empty JMdict text. Anything no rule names comes
    back as given, so a new kind of POS shows up as itself, not as a guess.

    The rules were word_analyzer.cc's normalizePosFromJmdict and
    normalizePosFromUniDic until 2026-10-02 (AGENTS.md: all language rules
    go through Lua). The order of each list is the order the C++ asked its
    questions in, and it matters: "irregular nu verb" is a godan verb, and
    must be asked before "irregular"; "adverbial noun" is asked as an adverb
    before a noun.

    Two things changed in the move, both answers the C++ never gave though
    it meant to:

    - It asked "動詞" (verb) first, and 助動詞 (auxiliary verb), 感動詞
      (interjection) and 形容動詞 (the older name for a na-adjective) all
      contain "動詞": UniDic's 2198 interjections came back as "Verb", and
      the auxiliary and interjection rules were never reached. Those three
      are now asked before the verbs (unidicBeforeVerbs).
    - It knew the irregular verbs as "サ変", "カ変", "ザ変" and "不変化",
      which UniDic never writes: its 活用型 are サ行変格 (9486 rows), カ行変格
      (714) and the classical 文語サ行変格, 文語カ行変格, 文語ラ行変格, so
      する and 来る came back as "Verb". "変格" names them all (corpus,
      2026-10-02).

    And JMdict gained two classes for the card's comparison (spec 032
    T050): "pre-noun adjectival" and "noun or verb acting prenominally"
    were nouns, by the "noun" in them, and an interjection was its own text;
    they are Prenominal and Interjection, as UniDic's 連体詞 and 感動詞 are,
    so この and ええ do not show a disagreement that was ours.

    tests/lua/test_parts_of_speech.lua proves each rule by a case.
]]

local PartsOfSpeech = {}

--- JMdict, asked in order: the first rule whose text the lower-cased POS
--- contains, or whose code it equals, names the class.
PartsOfSpeech.jmdict = {
    { label = "Ichidan verb", contains = { "ichidan" } },
    { label = "Godan verb", contains = { "godan", "irregular nu verb" } },
    { label = "Irregular verb", contains = { "irregular", "suru verb", "kuru verb", "vs-" }, codes = { "vs" } },
    {
        label = "Na-adjective",
        contains = { "keiyodoshi", "na-adjective", "adjectival nouns", "quasi-adjective", "adj-na" },
    },
    { label = "I-adjective", contains = { "keiyoushi", "i-adjective", "adj-i" } },
    { label = "Adverb", contains = { "adverb" }, codes = { "adv", "adv-to" } },
    { label = "Particle", contains = { "particle" }, codes = { "prt", "pt" } },
    -- Before Noun: "pre-noun" and "noun or verb acting prenominally" contain it.
    {
        label = "Prenominal",
        contains = { "pre-noun adjectival", "acting prenominally" },
        codes = { "adj-pn", "adj-f" },
    },
    { label = "Interjection", contains = { "interjection" }, codes = { "int" } },
    { label = "Noun", contains = { "noun", "counter" }, codes = { "n", "n-suf", "n-pref", "n-t", "n-adv", "pn" } },
}

--- UniDic's 活用形 for a word in its own base form: uninflected ("*") or
--- the terminal form a dictionary cites (終止形-一般).
PartsOfSpeech.baseForms = { "*", "終止形" }

--- UniDic's 品詞 that contain "動詞" without being verbs, asked first. An
--- auxiliary whose lemma is する conjugates as する does.
PartsOfSpeech.unidicBeforeVerbs = {
    { label = "Auxiliary verb", contains = { "助動詞" } },
    { label = "Interjection", contains = { "感動詞" } },
    { label = "Na-adjective", contains = { "形容動詞" } },
}

--- UniDic's verbs, by 活用型, asked in order; a verb none names is "Verb".
PartsOfSpeech.unidicVerbs = {
    { label = "Ichidan verb", contains = { "一段", "二段" } },
    { label = "Irregular verb", contains = { "変格" } },
    { label = "Godan verb", contains = { "五段", "四段", "子音" } },
}

--- UniDic, by 品詞 (pos1), asked in order after the verbs.
PartsOfSpeech.unidic = {
    { label = "Noun", contains = { "名詞" } },
    { label = "I-adjective", contains = { "形容詞" } },
    { label = "Na-adjective", contains = { "形状詞" } },
    { label = "Particle", contains = { "助詞" } },
    { label = "Adverb", contains = { "副詞" } },
    { label = "Prenominal", contains = { "連体詞" } },
}

--- Which labels are verbs: UniDic's bare "Verb" agrees with any of them.
PartsOfSpeech.verbs = {
    ["Ichidan verb"] = true,
    ["Godan verb"] = true,
    ["Irregular verb"] = true,
    ["Verb"] = true,
}

--- Every label a rule can give: compare() speaks only of these.
PartsOfSpeech.labels = { Verb = true }
for _, list in ipairs({ PartsOfSpeech.jmdict, PartsOfSpeech.unidicBeforeVerbs, PartsOfSpeech.unidicVerbs,
    PartsOfSpeech.unidic }) do
    for _, rule in ipairs(list) do
        PartsOfSpeech.labels[rule.label] = true
    end
end

local function containsAny(text, needles)
    for _, needle in ipairs(needles or {}) do
        if string.find(text, needle, 1, true) then
            return true
        end
    end
    return false
end

local function equalsAny(text, codes)
    for _, code in ipairs(codes or {}) do
        if text == code then
            return true
        end
    end
    return false
end

--- A JMdict POS, as text or as a bare code, to its class label.
--- @param posText string
--- @return string the label; "Unknown" for nothing; the text itself when no rule names it
function PartsOfSpeech.fromJmdict(posText)
    if posText == nil or posText == "" then
        return "Unknown"
    end
    -- ASCII only: JMdict's POS texts are English.
    local lower = posText:gsub("%u", string.lower)
    for _, rule in ipairs(PartsOfSpeech.jmdict) do
        if containsAny(lower, rule.contains) or equalsAny(lower, rule.codes) then
            return rule.label
        end
    end
    return posText
end

--- A UniDic morpheme's 品詞 and 活用型 to its class label.
--- @param pos1 string the 品詞, e.g. "動詞"
--- @param conjugationType string|nil the 活用型, e.g. "五段-カ行"
--- @param lemma string|nil the morpheme's lemma: an auxiliary する is a する verb
--- @return string the label; pos1 itself when no rule names it
function PartsOfSpeech.fromUnidic(pos1, conjugationType, lemma)
    pos1 = pos1 or ""
    conjugationType = conjugationType or ""
    for _, rule in ipairs(PartsOfSpeech.unidicBeforeVerbs) do
        if containsAny(pos1, rule.contains) then
            if rule.label == "Auxiliary verb" and lemma and string.find(lemma, "する", 1, true) then
                return "Irregular verb"
            end
            return rule.label
        end
    end
    if string.find(pos1, "動詞", 1, true) then
        for _, rule in ipairs(PartsOfSpeech.unidicVerbs) do
            if containsAny(conjugationType, rule.contains) then
                return rule.label
            end
        end
        return "Verb"
    end
    for _, rule in ipairs(PartsOfSpeech.unidic) do
        if containsAny(pos1, rule.contains) then
            return rule.label
        end
    end
    return pos1
end

--- Whether a UniDic morpheme is a word in its own base form, by its 活用形.
--- Empty counts: a caller with no 活用形 asks of the word as given.
function PartsOfSpeech.isBaseForm(conjugationForm)
    if conjugationForm == nil or conjugationForm == "" then
        return true
    end
    for _, form in ipairs(PartsOfSpeech.baseForms) do
        if conjugationForm == form or string.sub(conjugationForm, 1, #form) == form then
            return true
        end
    end
    return false
end

local function agrees(jmdictLabel, unidicLabel)
    return jmdictLabel == unidicLabel or (unidicLabel == "Verb" and PartsOfSpeech.verbs[jmdictLabel] == true)
end

--- Whether the two dictionaries agree on what an entry is.
---
--- UniDic is asked through every morpheme spelled as the word in its base
--- form (an inflected row of another word that happens to share the
--- spelling is not this word), and it agrees when any of them names a
--- class one of the entry's JMdict POS names: これ is both a pronoun and an
--- interjection in UniDic. They disagree only when both name a class and
--- none match; a text no rule knows (an expression, a suffix) is nothing to
--- disagree about. UniDic's bare "Verb" agrees with any verb.
--- @param jmdictTexts string[] the entry's JMdict POS texts, in order
--- @param morphemes table[] UniDic's rows for the word, cheapest first, each
---        {pos1, conjugationType, conjugationForm, lemma}; one row alone may
---        be given as itself
--- @return table {agree = boolean, jmdict = string, unidic = string}: the
---         first JMdict label that is a class, and the first of UniDic's
function PartsOfSpeech.compare(jmdictTexts, morphemes)
    morphemes = morphemes or {}
    if morphemes.pos1 ~= nil then
        morphemes = { morphemes }
    end
    local unidicLabels = {}
    for _, morpheme in ipairs(morphemes) do
        if PartsOfSpeech.isBaseForm(morpheme.conjugationForm) then
            local label = PartsOfSpeech.fromUnidic(morpheme.pos1, morpheme.conjugationType, morpheme.lemma)
            if PartsOfSpeech.labels[label] then
                unidicLabels[#unidicLabels + 1] = label
            end
        end
    end
    local first = nil
    local agree = false
    for _, text in ipairs(jmdictTexts or {}) do
        local label = PartsOfSpeech.fromJmdict(text)
        if PartsOfSpeech.labels[label] then
            first = first or label
            for _, unidicLabel in ipairs(unidicLabels) do
                agree = agree or agrees(label, unidicLabel)
            end
        end
    end
    if first == nil or #unidicLabels == 0 then
        agree = true
    end
    return { agree = agree, jmdict = first or "", unidic = unidicLabels[1] or "" }
end

-- Candidate kinds are the transport values of WordAnalyzer::CandidateType.
-- The labels, compatibility and linguistic preferences belong here (spec 040).
local kinds = { ichidan = 0, godan = 1, irregular = 2, generic = 3, original = 4 }
local candidateLabels = { [0] = "Ichidan verb", [1] = "Godan verb", [2] = "Irregular verb" }
function PartsOfSpeech.candidateLabel(kind)
    return candidateLabels[kind] or ""
end

function PartsOfSpeech.compatible(kind, label)
    if not label or label == "" then return false end
    local lower = label:gsub("%u", string.lower)
    if kind == kinds.ichidan then return containsAny(lower, {"ichidan"}) end
    if kind == kinds.godan then return containsAny(lower, {"godan"}) end
    if kind == kinds.irregular then return containsAny(lower, {"irregular", "suru", "kuru"}) end
    return true
end

-- Preserve the former C++ scores, including their ordered text matching;
-- changing a preference requires its own corpus measurement.
function PartsOfSpeech.jmdictScore(kind, label)
    if not label or label == "" then return 0 end
    local lower, score = label:gsub("%u", string.lower), 0
    for _, rule in ipairs({
        {"particle", 180}, {"adverb", 160}, {"verb", 140}, {"noun", 120}, {"adj", 150}
    }) do
        if containsAny(lower, {rule[1]}) then score = rule[2]; break end
    end
    if kind == kinds.irregular and containsAny(lower, {"irregular"}) then score = score + 200 end
    if kind == kinds.ichidan and containsAny(lower, {"ichidan"}) then score = score + 120 end
    if kind == kinds.godan and containsAny(lower, {"godan"}) then score = score + 120 end
    if kind == kinds.original and containsAny(lower, {"particle", "adverb"}) then score = score + 60 end
    return score
end

local priorities = {
    ["Irregular verb"] = 6, ["Godan verb"] = 5, ["Ichidan verb"] = 5, ["Particle"] = 5,
    ["Na-adjective"] = 4, ["Adverb"] = 4, ["I-adjective"] = 3, ["Noun"] = 2, ["Verb"] = 1
}
function PartsOfSpeech.jmdictPriority(label)
    return priorities[label] or 0
end

function PartsOfSpeech.unidicScore(kind, pos, conjugation)
    pos, conjugation = pos or "", conjugation or ""
    local score = 0
    for _, rule in ipairs({
        {{"助詞"}, 260}, {{"副詞"}, 200}, {{"形容詞", "形状詞"}, 190}, {{"動詞"}, 90}, {{"名詞"}, 120}
    }) do
        if containsAny(pos, rule[1]) then score = rule[2]; break end
    end
    -- Legacy score spellings are retained during the move; fromUnidic()
    -- separately understands the corpus's full irregular-class spelling.
    if kind == kinds.irregular and containsAny(pos, {"動詞"}) and containsAny(conjugation, {"サ変", "カ変"}) then
        score = score + 220
    end
    return score
end

function PartsOfSpeech.unidicLemma(kind, surface, pos, lemma)
    if not lemma or lemma == "" then return surface end
    local dash = lemma:find("-", 1, true)
    if dash and dash > 1 then lemma = lemma:sub(1, dash - 1) end
    if containsAny(pos or "", {"助詞", "副詞", "感動詞"}) then return surface end
    if kind == kinds.irregular then return require("Stemmer").dictionarySpelling(lemma) end
    return lemma
end

function PartsOfSpeech.suruCandidate(surface)
    return require("Stemmer").mayBeSuru(surface) and "する" or ""
end

function PartsOfSpeech.suruCompoundStem(surface)
    if type(surface) ~= "string" or #surface <= #"する" or surface:sub(-#"する") ~= "する" then return "" end
    return surface:sub(1, -#"する" - 1)
end

function PartsOfSpeech.suruNoun(pos)
    return containsAny((pos or ""):gsub("%u", string.lower), {"takes the aux. verb suru"})
end

return PartsOfSpeech
