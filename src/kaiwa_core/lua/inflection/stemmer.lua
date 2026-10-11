local utf = require("UtfChars")
local utf8 = require("utf8")
local inflectors = require("Inflector")

-- Rule-chain deinflector (#286). Optional: pure-Lua test environments that do
-- not preload it degrade to catalog-only behaviour.
local deinflectorOk, deinflector = pcall(require, "Deinflector")
if not deinflectorOk then
    deinflector = nil
end

-- Screen-text spelling variants (#289). Also optional, for the same reason;
-- without it lookups simply lose the extra spellings.
local normalizeOk, TextNormalize = pcall(require, "TextNormalize")
if not normalizeOk then
    TextNormalize = {
        variants = function()
            return {}
        end
    }
end

local Stemmer = {}
Stemmer.__index = Stemmer

local ichidan_suffix_source = {}
if inflectors.ichidan and inflectors.ichidan.getSuffixes then
    ichidan_suffix_source = inflectors.ichidan:getSuffixes() or {}
end

local ichidan_conjunctive_suffix = ichidan_suffix_source.conjunctiveForm or ""

local function ends_with(word, suffix)
    if not suffix or suffix == "" then
        return false
    end
    if #suffix > #word then
        return false
    end
    return word:sub(-#suffix) == suffix
end

local function shallow_copy(source)
    local target = {}
    for key, value in pairs(source) do
        target[key] = value
    end
    return target
end

local function create_collection()
    return {
        list = {},
        index = {}
    }
end

local function collection_add(collection, base, matchedForm)
    if not base or base == "" then
        return
    end
    local position = collection.index[base]
    if not position then
        local matches = nil
        if matchedForm then
            matches = {matchedForm}
        end
        table.insert(collection.list, {
            base = base,
            matches = matches
        })
        collection.index[base] = #collection.list
    else
        local entry = collection.list[position]
        entry.matches = entry.matches or {}
        if matchedForm then
            local alreadyPresent = false
            for _, existing in ipairs(entry.matches) do
                if existing == matchedForm then
                    alreadyPresent = true
                    break
                end
            end
            if not alreadyPresent then
                table.insert(entry.matches, matchedForm)
            end
        end
    end
end

local function to_plain_list(collection)
    local result = {}
    for _, entry in ipairs(collection.list) do
        table.insert(result, entry.base)
    end
    -- The collectors walk their catalogs with pairs(), so the insertion
    -- order differs between runs; the legacy fallback below takes the first
    -- entry, and an answer must not depend on the hash seed.
    table.sort(result)
    return result
end

local function load_irregular_catalog()
    local catalog = {}
    if not inflectors.irregular then
        return catalog
    end

    local irregularBases = {"する", "くる", "ある"}
    for _, base in ipairs(irregularBases) do
        local instance = inflectors.irregular:new(base)
        if instance then
            catalog[base] = {}
            local methods = getmetatable(instance) and getmetatable(instance).__index or {}
            for methodName, fn in pairs(methods) do
                if type(fn) == "function" and methodName ~= "new" then
                    local ok, value = pcall(fn, instance)
                    if ok and type(value) == "string" and value ~= "" then
                        local bucket = catalog[base][value]
                        if bucket == nil then
                            bucket = {}
                            catalog[base][value] = bucket
                        end
                        table.insert(bucket, methodName)
                    end
                end
            end
        end
    end

    return catalog
end

local function build_ichidan_catalog()
    local suffixes = {}
    if not inflectors.ichidan or not inflectors.ichidan.getSuffixes then
        return suffixes
    end

    local rawSuffixes = shallow_copy(ichidan_suffix_source)
    for methodName, suffix in pairs(rawSuffixes) do
        if suffix ~= nil and suffix ~= "" then
            suffixes[suffix] = suffixes[suffix] or {}
            table.insert(suffixes[suffix], methodName)
        end
    end

    return suffixes
end

local godan_samples = {"書く", -- く group
"泳ぐ", -- ぐ group
"話す", -- す group
"待つ", -- つ group
"死ぬ", -- ぬ group
"遊ぶ", -- ぶ group
"読む", -- む group
"走る", -- る group
"買う", -- う group
"行く" -- special く te/ta
}

local function build_godan_catalog()
    local catalog = {}
    if not inflectors.godan then
        return catalog
    end

    -- 行く is the Iku/Yuku class: its って and った are not the く row's
    -- (書いて). A suffix only that class has is marked, and collect_godan
    -- confirms a base it makes with the inflector, which knows the class's
    -- spellings; otherwise every って word was offered a く verb, and なって
    -- became なく (泣く), やった やく (2026-10-03).
    local kuSuffixes = {}
    for _, base in ipairs(godan_samples) do
        local instance = inflectors.godan:new(base)
        if instance and instance.getSuffixes then
            local suffixes = instance:getSuffixes()
            local lastKana = utf.getPostfix(base)
            local iku = base == "行く"
            if lastKana == "く" and not iku then
                kuSuffixes = suffixes
            end
            for methodName, suffix in pairs(suffixes) do
                if suffix ~= nil and suffix ~= "" then
                    catalog[suffix] = catalog[suffix] or {}
                    table.insert(catalog[suffix], {
                        method = methodName,
                        ending = lastKana,
                        confirm = iku and kuSuffixes[methodName] ~= suffix or nil
                    })
                end
            end
        end
    end

    return catalog
end

-- Kana spelling variants: real-world text (subtitles especially) writes
-- すぎる/やすい/にくい in kana while the inflector data uses 過ぎる/易い/難い.
-- Register both spellings so either form is recognized. The catalog value is
-- shared — the matched method (and therefore the label) is identical.
local kana_suffix_variants = {
    ["過ぎる"] = "すぎる",
    ["易い"] = "やすい",
    ["難い"] = "にくい"
}

local function expand_kana_variants(catalog)
    local additions = {}
    for suffix, entry in pairs(catalog) do
        for kanji, kana in pairs(kana_suffix_variants) do
            if suffix:find(kanji, 1, true) then
                local variant = suffix:gsub(kanji, kana)
                if variant ~= suffix and catalog[variant] == nil then
                    additions[variant] = entry
                end
            end
        end
    end
    for suffix, entry in pairs(additions) do
        catalog[suffix] = entry
    end
end

local irregular_catalog = load_irregular_catalog()
local ichidan_suffix_catalog = build_ichidan_catalog()
local godan_suffix_catalog = build_godan_catalog()
expand_kana_variants(ichidan_suffix_catalog)
expand_kana_variants(godan_suffix_catalog)

local inflector_cache = {
    ichidan = {},
    godan = {}
}

local function get_inflector_instance(group, base)
    local cache = inflector_cache[group]
    if not cache then
        return nil
    end

    if cache[base] ~= nil then
        return cache[base]
    end

    local constructor = inflectors[group]
    if not constructor or type(constructor.new) ~= "function" then
        cache[base] = false
        return nil
    end

    local ok, instance = pcall(function()
        return constructor:new(base)
    end)

    if not ok or not instance then
        cache[base] = false
        return nil
    end

    cache[base] = instance
    return instance
end

local function method_matches(instance, methodName, target)
    if not instance then
        return false
    end
    local method = instance[methodName]
    if type(method) ~= "function" then
        return false
    end
    local ok, value = pcall(method, instance)
    if not ok or type(value) ~= "string" then
        return false
    end
    return value == target
end

local function collect_ichidan(word, collection)
    local stemSuffixMap = {}
    for suffix, methods in pairs(ichidan_suffix_catalog) do
        if ends_with(word, suffix) then
            local candidateStem = word:sub(1, #word - #suffix)
            local descriptors = stemSuffixMap[candidateStem]
            if not descriptors then
                descriptors = {}
                stemSuffixMap[candidateStem] = descriptors
            end
            for _, methodName in ipairs(methods) do
                table.insert(descriptors, {
                    method = methodName,
                    suffix = suffix
                })
            end
        end
    end

    for stem, descriptors in pairs(stemSuffixMap) do
        for _, descriptor in ipairs(descriptors) do
            local baseStemCandidates = {stem}
            if ichidan_conjunctive_suffix ~= "" then
                if stem:sub(-#ichidan_conjunctive_suffix) == ichidan_conjunctive_suffix then
                    local trimmed = stem:sub(1, #stem - #ichidan_conjunctive_suffix)
                    if trimmed ~= stem then
                        table.insert(baseStemCandidates, trimmed)
                    end
                end
            end

            local added = false
            for _, baseStem in ipairs(baseStemCandidates) do
                local base = baseStem .. "る"
                local instance = get_inflector_instance("ichidan", base)
                if instance and method_matches(instance, descriptor.method, word) then
                    collection_add(collection, base, descriptor.method)
                    added = true
                    break
                end
            end

            if not added and word == (stem .. descriptor.suffix) then
                local fallbackStem = baseStemCandidates[#baseStemCandidates]
                collection_add(collection, fallbackStem .. "る", descriptor.method)
            end
        end
    end

    local lastKana = utf.getPostfix(word)
    -- Only try the bare-stem → ichidan formalConjunctiveForm heuristic when the
    -- word could plausibly be an ichidan verb stem (i.e. the part before る).
    -- Legitimate ichidan stems either end in kana (食べ → 食べる, 起き → 起きる)
    -- or are a single kanji (見 → 見る).  Multi-character words ending in kanji
    -- like お茶 or 日本 are nouns, not verb stems.
    local lastIsKana = false
    if lastKana and lastKana ~= "" then
        local cp = utf8.codepoint(lastKana)
        if cp then
            lastIsKana = (cp >= 0x3040 and cp <= 0x309F) or (cp >= 0x30A0 and cp <= 0x30FF)
        end
    end
    local wordLen = utf8.len(word) or 0
    if (lastIsKana or wordLen == 1) and lastKana ~= "る" then
        local bareCandidate = word .. "る"
        local instance = get_inflector_instance("ichidan", bareCandidate)
        if instance and method_matches(instance, "formalConjunctiveForm", word) then
            collection_add(collection, bareCandidate, "formalConjunctiveForm")
        end
    end
end

local function collect_godan(word, collection)
    local stemCandidates = {}
    for suffix, descriptors in pairs(godan_suffix_catalog) do
        if ends_with(word, suffix) then
            local baseStem = word:sub(1, #word - #suffix)
            stemCandidates[baseStem] = stemCandidates[baseStem] or {}
            for _, descriptor in ipairs(descriptors) do
                table.insert(stemCandidates[baseStem], {
                    method = descriptor.method,
                    ending = descriptor.ending,
                    suffix = suffix,
                    confirm = descriptor.confirm
                })
            end
        end
    end

    -- Every stem here is the word less a suffix it ends with, so each
    -- descriptor's form is the word: an inflector built to confirm it only
    -- ever agreed (review, 2026-10-01) - except for a suffix only the
    -- Iku/Yuku class has, which the inflector confirms by the base's class.
    for stem, descriptors in pairs(stemCandidates) do
        for _, descriptor in ipairs(descriptors) do
            local base = stem .. descriptor.ending
            local confirmed = true
            if descriptor.confirm then
                local instance = get_inflector_instance("godan", base)
                confirmed = instance ~= nil and instance.getSuffixes ~= nil
                    and instance:getSuffixes()[descriptor.method] == descriptor.suffix
            end
            if confirmed then
                collection_add(collection, base, descriptor.method)
            end
        end
    end
end

-- Rule-chain candidates (#286): arbitrarily deep auxiliary stacks resolved by
-- the composable deinflection engine. Each entry: base text, the
-- dictionary-form classes its chain ended in, and the applied-rule trace.
local function collect_chains(word)
    local candidates = {}
    if not deinflector then
        return candidates
    end

    local ok, results = pcall(deinflector.deinflect, word)
    if not ok or type(results) ~= "table" then
        return candidates
    end

    for _, result in ipairs(results) do
        if result.text ~= word then
            local classes = deinflector.conditionNames(result.conditions)
            if #classes > 0 then
                table.insert(candidates, {
                    base = result.text,
                    classes = classes,
                    trace = result.trace,
                    ids = result.ids,
                    features = deinflector.features(result.ids)
                })
            end
        end
    end

    -- Deterministic order: fewest rule applications first (least-stripped
    -- candidates are the most lexicalized), then by text.
    table.sort(candidates, function(a, b)
        if #a.trace ~= #b.trace then
            return #a.trace < #b.trace
        end
        return a.base < b.base
    end)
    return candidates
end

local function collect_irregular(word, collection)
    for base, forms in pairs(irregular_catalog) do
        for _, methodName in ipairs(forms[word] or {}) do
            collection_add(collection, base, methodName)
        end
    end
end

-- Whether the dictionary files @p base as a kuru or suru verb; defined with
-- the dictionary checks below.
local filed_as_irregular

function Stemmer.getPlainForms(word)
    if not word or word == "" then
        return {
            ichidan = {},
            godan = {},
            irregular = {},
            all = {},
            details = {
                ichidan = {},
                godan = {},
                irregular = {}
            }
        }
    end

    local results = {
        ichidan = create_collection(),
        godan = create_collection(),
        irregular = create_collection()
    }

    collect_ichidan(word, results.ichidan)
    collect_godan(word, results.godan)
    collect_irregular(word, results.irregular)
    local chainCandidates = collect_chains(word)

    local ichidanList = to_plain_list(results.ichidan)
    local godanList = to_plain_list(results.godan)
    local irregularList = to_plain_list(results.irregular)
    -- 来させる matches the ichidan suffixes as 来 + させる, and 来る in kanji
    -- is written like an ichidan verb (来た, 来ない), but the dictionary
    -- files 来る as a kuru verb and the forms are 来る's. A base it files as
    -- a kuru or suru verb is listed as irregular too, as the catalog lists
    -- くる and する; the card weighs it in that class (spec 037).
    do
        local listed = {}
        for _, base in ipairs(irregularList) do
            listed[base] = true
        end
        for _, list in ipairs({ichidanList, godanList}) do
            for _, base in ipairs(list) do
                if not listed[base] and filed_as_irregular(base) then
                    table.insert(irregularList, base)
                    listed[base] = true
                end
            end
        end
    end

    local all = {}
    local seen = {}
    local function append_all(list)
        for _, base in ipairs(list) do
            if not seen[base] then
                table.insert(all, base)
                seen[base] = true
            end
        end
    end

    append_all(ichidanList)
    append_all(godanList)
    append_all(irregularList)
    -- Chain candidates are deliberately NOT merged into `all`: they include
    -- legitimate-but-secondary readings (食べさせられる → 食べさす via the
    -- short causative) that would compete with the primary analysis in
    -- downstream candidate scoring. They surface through `chains` and through
    -- getBestPlainForm's validated selection instead.

    if #all == 0 then
        table.insert(all, word)
    end

    local chainDetails = {}
    for _, candidate in ipairs(chainCandidates) do
        -- Always the three values: C++ keeps no defaults of its own.
        local features = candidate.features or (deinflector and deinflector.features(candidate.ids)) or {}
        table.insert(chainDetails, {
            base = candidate.base,
            matches = candidate.trace,
            ids = candidate.ids,
            tense = features.tense,
            polarity = features.polarity,
            formality = features.formality
        })
    end

    return {
        ichidan = ichidanList,
        godan = godanList,
        irregular = irregularList,
        chains = chainCandidates,
        all = all,
        details = {
            ichidan = results.ichidan.list,
            godan = results.godan.list,
            irregular = results.irregular.list,
            chains = chainDetails
        }
    }
end

-- ── Dictionary-validated ranking (#260) ─────────────────────────────
--
-- The collectors deliberately over-generate: the ichidan inflector accepts any
-- string ending in る, so 行った proposes the fabricated base 行っる alongside
-- the real godan 行く. Picking ichidan[1] unconditionally therefore returned
-- non-words for most godan/irregular conjugations. JMdict is the arbiter: a
-- candidate that exists in the dictionary *as a verb of the class that
-- proposed it* outranks every guess. When no dictionary is available (pure-Lua
-- unit tests) every check fails and the legacy priority order still applies.

local function pos_matches_ichidan(pos)
    return pos:find("ichidan", 1, true) ~= nil
end

local function pos_matches_godan(pos)
    return pos:find("godan", 1, true) ~= nil
end

local function pos_matches_suru(pos)
    return pos:find("suru verb", 1, true) ~= nil
end

local function pos_matches_kuru(pos)
    return pos:find("kuru verb", 1, true) ~= nil
end

-- JMdict's "Ichidan verb - zuru verb (alternative form of -jiru verbs)":
-- 論ずる, which conjugates as する on a voiced stem.
local function pos_matches_zuru(pos)
    return pos:find("zuru verb", 1, true) ~= nil
end

local function pos_matches_iadjective(pos)
    return pos:find("keiyoushi", 1, true) ~= nil and pos:find("keiyodoshi", 1, true) == nil
end

local function pos_matches_naadjective(pos)
    return pos:find("keiyodoshi", 1, true) ~= nil
end

local group_pos_matchers = {
    ichidan = pos_matches_ichidan,
    godan = pos_matches_godan,
    irregular = function(pos)
        return pos_matches_suru(pos) or pos_matches_kuru(pos)
            or pos:find("irregular", 1, true) ~= nil
    end
}

-- Deinflection-chain classes (#286) → dictionary POS matchers.
local chain_class_matchers = {
    ["v1"] = pos_matches_ichidan,
    ["v5"] = pos_matches_godan,
    ["vs"] = pos_matches_suru,
    ["vk"] = pos_matches_kuru,
    ["vz"] = pos_matches_zuru,
    ["adj-i"] = pos_matches_iadjective,
    ["adj-na"] = pos_matches_naadjective
}

local MAX_IDS_CHECKED = 8

-- Katakana → hiragana (codepoint shift −0x60 over ァ..ヶ). JMdict readings are
-- hiragana, so katakana-spelled text (stylized subtitles, OCR) needs the
-- converted form for reading lookups.
-- Half-width katakana (U+FF61..U+FF9F) → full-width. OCR of stylized or
-- narrow subtitle fonts emits these; dictionary text is full-width (#286).
local halfwidth_map = {
    ["ｱ"] = "ア", ["ｲ"] = "イ", ["ｳ"] = "ウ", ["ｴ"] = "エ", ["ｵ"] = "オ",
    ["ｶ"] = "カ", ["ｷ"] = "キ", ["ｸ"] = "ク", ["ｹ"] = "ケ", ["ｺ"] = "コ",
    ["ｻ"] = "サ", ["ｼ"] = "シ", ["ｽ"] = "ス", ["ｾ"] = "セ", ["ｿ"] = "ソ",
    ["ﾀ"] = "タ", ["ﾁ"] = "チ", ["ﾂ"] = "ツ", ["ﾃ"] = "テ", ["ﾄ"] = "ト",
    ["ﾅ"] = "ナ", ["ﾆ"] = "ニ", ["ﾇ"] = "ヌ", ["ﾈ"] = "ネ", ["ﾉ"] = "ノ",
    ["ﾊ"] = "ハ", ["ﾋ"] = "ヒ", ["ﾌ"] = "フ", ["ﾍ"] = "ヘ", ["ﾎ"] = "ホ",
    ["ﾏ"] = "マ", ["ﾐ"] = "ミ", ["ﾑ"] = "ム", ["ﾒ"] = "メ", ["ﾓ"] = "モ",
    ["ﾔ"] = "ヤ", ["ﾕ"] = "ユ", ["ﾖ"] = "ヨ",
    ["ﾗ"] = "ラ", ["ﾘ"] = "リ", ["ﾙ"] = "ル", ["ﾚ"] = "レ", ["ﾛ"] = "ロ",
    ["ﾜ"] = "ワ", ["ｦ"] = "ヲ", ["ﾝ"] = "ン",
    ["ｧ"] = "ァ", ["ｨ"] = "ィ", ["ｩ"] = "ゥ", ["ｪ"] = "ェ", ["ｫ"] = "ォ",
    ["ｬ"] = "ャ", ["ｭ"] = "ュ", ["ｮ"] = "ョ", ["ｯ"] = "ッ",
    ["ｰ"] = "ー", ["｡"] = "。", ["｢"] = "「", ["｣"] = "」", ["､"] = "、", ["･"] = "・"
}

-- A half-width voiced mark (ﾞ) or semi-voiced mark (ﾟ) after these.
local halfwidth_voiced = {
    ["カ"] = "ガ", ["キ"] = "ギ", ["ク"] = "グ", ["ケ"] = "ゲ", ["コ"] = "ゴ",
    ["サ"] = "ザ", ["シ"] = "ジ", ["ス"] = "ズ", ["セ"] = "ゼ", ["ソ"] = "ゾ",
    ["タ"] = "ダ", ["チ"] = "ヂ", ["ツ"] = "ヅ", ["テ"] = "デ", ["ト"] = "ド",
    ["ハ"] = "バ", ["ヒ"] = "ビ", ["フ"] = "ブ", ["ヘ"] = "ベ", ["ホ"] = "ボ",
    ["ウ"] = "ヴ"
}
local halfwidth_semivoiced = {
    ["ハ"] = "パ", ["ヒ"] = "ピ", ["フ"] = "プ", ["ヘ"] = "ペ", ["ホ"] = "ポ"
}

--- Convert half-width kana to full-width; returns nil when nothing changed.
--- Combining voiced marks (ﾞ/ﾟ) merge into the preceding kana.
local function halfwidth_to_fullwidth(text)
    -- Everything this rewrites is U+FF61..U+FF9F, which UTF-8 writes as
    -- EF BD or EF BE then a byte: without those the answer is nil.
    if not text:find("\239[\189\190]") then
        return nil
    end
    local voiced, semivoiced = halfwidth_voiced, halfwidth_semivoiced
    local out = {}
    local changed = false
    for _, cp in utf8.codes(text) do
        local ch = utf8.char(cp)
        if ch == "ﾞ" and #out > 0 and voiced[out[#out]] then
            out[#out] = voiced[out[#out]]
            changed = true
        elseif ch == "ﾟ" and #out > 0 and semivoiced[out[#out]] then
            out[#out] = semivoiced[out[#out]]
            changed = true
        else
            local mapped = halfwidth_map[ch]
            if mapped then
                changed = true
                table.insert(out, mapped)
            else
                table.insert(out, ch)
            end
        end
    end

    if not changed then
        return nil
    end
    return table.concat(out)
end

-- Each katakana U+30A1..U+30F6 to the hiragana 0x60 below it.
local katakana_hiragana = {}
for cp = 0x30A1, 0x30F6 do
    katakana_hiragana[utf8.char(cp)] = utf8.char(cp - 0x60)
end

local function katakana_to_hiragana(text)
    -- Katakana (U+30A1..U+30F6) is E3 82 A1..BF or E3 83 80..B6 in UTF-8,
    -- and E3 is a lead byte, so these patterns find exactly those
    -- characters; nil when there are none.
    local out, low = text:gsub("\227\130[\161-\191]", katakana_hiragana)
    local high
    out, high = out:gsub("\227\131[\128-\182]", katakana_hiragana)
    if low + high == 0 then
        return nil
    end
    return out
end

local SPELLING_LOOKUPS = {"IDbyKanji", "IDbyReading"}

--- JmdictSearch[@p name], or a function that fails when the binding is not
--- there: pcall(jmdict_function(name), ...) answers as a closure calling
--- JmdictSearch[name] would, without making one per call.
local function missing_binding()
    error("JmdictSearch is not available")
end
local function jmdict_function(name)
    local binding = type(JmdictSearch) == "table" and JmdictSearch[name]
    return binding or missing_binding
end

-- What the scan has learned of a position's prefixes (see learn_prefixes):
-- a spelling to its ids, or false for no word. Nil outside a scan, as
-- scan_memo is.
local known_spellings = nil

--- The ids of a spelling's two lookups, headword first, then reading.
local function first_of(kanji, reading)
    if type(kanji) == "table" and #kanji > 0 then
        return kanji
    end
    if type(reading) == "table" and #reading > 0 then
        return reading
    end
    return nil
end

--- JMdict ids for one exact spelling, by headword then by reading: in one
--- crossing (idsOfSpelling, from the corpus's map), or, without it, the
--- two lookups. A prefix the scan has asked about at its position is
--- answered from that, with no crossing at all.
local function ids_by_spelling(text)
    if not text or text == "" then
        return nil
    end
    if known_spellings then
        local known = known_spellings[text]
        if known ~= nil then
            return known or nil
        end
    end
    local both = type(JmdictSearch) == "table" and JmdictSearch.idsOfSpelling
    if both then
        local ok, kanji, reading = pcall(both, text)
        if ok then
            return first_of(kanji, reading)
        end
    end
    -- No table and no closure per call: the scan asks this a few hundred
    -- times a line.
    for _, lookup in ipairs(SPELLING_LOOKUPS) do
        local ok, ids = pcall(jmdict_function(lookup), text)
        if ok and type(ids) == "table" and #ids > 0 then
            return ids
        end
    end
    return nil
end

--- As above, and again as hiragana when the spelling is katakana (ダメ, ネコ):
--- kana-spelled bases are only findable by reading.
---
--- Accepts nil so callers can pass a rewrite straight through: every rewriter
--- here reports "nothing changed" as nil, and making each call site test for
--- that first is how the nil reached utf8.codes.
local function ids_by_spelling_or_reading(text)
    if not text or text == "" then
        return nil
    end
    local ids = ids_by_spelling(text)
    if ids then
        return ids, text
    end
    local hiragana = katakana_to_hiragana(text)
    ids = ids_by_spelling(hiragana)
    if ids then
        return ids, hiragana
    end
    return nil
end

-- The answers of jmdict_ids_for while one scan runs (see with_scan_memo):
-- a line's prefixes and their deinflections ask the same spellings again,
-- about a quarter of the time. Nil outside a scan, so nothing is kept
-- between lookups and a dictionary that changes is never answered from an
-- old copy.
local scan_memo = nil

local jmdict_ids_uncached

--- @return ids, why, spelled — `why` is nil when the candidate matched as
--- written, and otherwise a short phrase naming what had to change for it
--- to match. The caller shows that to the user rather than presenting a
--- rewritten hit as a plain one (#290). `spelled` is the spelling the
--- dictionary has (ながい for ながーい, だめ for ダメ).
local function jmdict_ids_for(candidate)
    if not scan_memo then
        return jmdict_ids_uncached(candidate)
    end
    local hit = scan_memo[candidate]
    if not hit then
        hit = table.pack(jmdict_ids_uncached(candidate))
        scan_memo[candidate] = hit
    end
    return hit[1], hit[2], hit[3]
end

-- Marked, not done (owner, 2026-10-01): the spellings below are also tried
-- for every form a deinflection produces, not only for the text as written.
-- Skipping them there would make the scan faster, but a stretched spelling
-- that is also inflected (ながーかった) would then find nothing. Dangerous
-- for now; decide with cases in the grammar corpus.
jmdict_ids_uncached = function(candidate)
    local ids, spelled = ids_by_spelling_or_reading(candidate)
    if ids then
        return ids, nil, spelled
    end

    -- Half-width kana from OCR (ｱｲｳ, ﾀﾞ) — retry as full-width.
    ids, spelled = ids_by_spelling_or_reading(halfwidth_to_fullwidth(candidate))
    if ids then
        return ids, "after converting half-width kana", spelled
    end

    -- Screen-text spellings (#289): a decomposed voiced mark, full-width
    -- digits, or emphasis stretched across the word (すっごーい, ながーい).
    -- Deliberately last: the candidate as written always wins, so a word that
    -- genuinely contains っ or a doubled vowel is never reinterpreted.
    for _, variant in ipairs(TextNormalize.variants(candidate)) do
        ids, spelled = ids_by_spelling_or_reading(variant.text)
        if ids then
            return ids, variant.why, spelled
        end
    end
    return nil, nil, nil
end

--- True when @p candidate exists in JMdict at all (any POS).
local function exists_in_jmdict(candidate)
    return jmdict_ids_for(candidate) ~= nil
end

-- Whether JMdict answers at all (食べる is in every copy): asked once. Without
-- it the stemmer falls back to its catalog guesses, as it did before the
-- dictionaries were downloaded on first start.
local dictionary_present_cache = nil
local function dictionary_present()
    if dictionary_present_cache == nil then
        local ok, ids = pcall(function()
            return JmdictSearch.IDbyKanji("食べる")
        end)
        dictionary_present_cache = ok and type(ids) == "table" and #ids > 0
    end
    return dictionary_present_cache
end

local validates_suru_compound

local function validates_with(matcher, candidate)
    local ids = jmdict_ids_for(candidate)
    if matcher == pos_matches_suru and not ids then
        return validates_suru_compound(candidate)
    end
    if not matcher or not ids then
        return false
    end

    for index, id in ipairs(ids) do
        if index > MAX_IDS_CHECKED then
            break
        end
        local ok, posList = pcall(jmdict_function("posByID"), id)
        if ok and type(posList) == "table" then
            for _, pos in ipairs(posList) do
                if type(pos) == "string" and matcher(pos:lower()) then
                    return true
                end
            end
        end
    end
    return false
end

-- 勉強する: JMdict has no such headword, only 勉強, a noun "which takes the
-- aux. verb suru". Without this a conjugated サ変 compound (勉強した) had no
-- validated plain form at all (GRAMMAR-CPP-SWEEP 2026-09-29, finding 1).
validates_suru_compound = function(candidate)
    local suru = "する"
    if #candidate <= #suru or candidate:sub(-#suru) ~= suru then
        return false
    end
    local ids = jmdict_ids_for(candidate:sub(1, -#suru - 1))
    if not ids then
        return false
    end
    for index, id in ipairs(ids) do
        if index > MAX_IDS_CHECKED then
            break
        end
        local ok, posList = pcall(jmdict_function("posByID"), id)
        if ok and type(posList) == "table" then
            for _, pos in ipairs(posList) do
                if type(pos) == "string" and pos:lower():find("takes the aux. verb suru", 1, true) then
                    return true
                end
            end
        end
    end
    return false
end

local function validates_as(group, candidate)
    return validates_with(group_pos_matchers[group], candidate)
end

filed_as_irregular = function(base)
    return validates_with(pos_matches_kuru, base) or validates_with(pos_matches_suru, base)
end

-- UniDic emission cost as a frequency proxy (#322): lower means more likely.
-- Absent UniDic (or an unknown surface) yields nil, and the caller treats that
-- as "no evidence" rather than as "infinitely rare".
local cost_cache = {}

local function surface_cost(candidate)
    local cached = cost_cache[candidate]
    if cached ~= nil then
        if cached == false then
            return nil
        end
        return cached
    end

    local ok, cost = pcall(function()
        return UnidicSearch.surfaceCost(candidate)
    end)
    if ok and type(cost) == "number" then
        cost_cache[candidate] = cost
        return cost
    end
    cost_cache[candidate] = false
    return nil
end

local function first_validated(group, list)
    -- Order the candidates before validating, because the FIRST one that
    -- validates wins and several may.
    --
    -- Sorting alphabetically alone made codepoint order the tiebreaker between
    -- two equally-real analyses: 行った is genuinely both 行く (いった) and
    -- 行う (おこなった), and う sorts before く, so every 行っ… form resolved
    -- to 行う — the formal verb almost nobody means (#322). Alphabetical order
    -- is deterministic, which is why it was there, but it is not evidence.
    --
    -- Corpus frequency is. Candidates UniDic knows sort first, cheapest cost
    -- (most frequent) first; unknown ones keep the alphabetical order after
    -- them, so behaviour without UniDic is exactly what it was.
    local sorted = {}
    for _, candidate in ipairs(list) do
        table.insert(sorted, candidate)
    end
    table.sort(sorted)

    local ranked = {}
    for index, candidate in ipairs(sorted) do
        ranked[index] = {
            text = candidate,
            cost = surface_cost(candidate),
            order = index
        }
    end
    table.sort(ranked, function(a, b)
        if (a.cost ~= nil) ~= (b.cost ~= nil) then
            return a.cost ~= nil
        end
        if a.cost ~= nil and a.cost ~= b.cost then
            return a.cost < b.cost
        end
        return a.order < b.order
    end)

    for _, entry in ipairs(ranked) do
        if validates_as(group, entry.text) then
            return entry.text
        end
    end
    return nil
end

-- Chain candidates least-stripped first, the more frequent first at one
-- depth (#322); see getBestPlainForm for why that order carries meaning.
--- Whether @p candidate is the alternative of a twin also among the chains
--- (@p bases), and so ranks after it (2026-10-02):
---   - a ～ずる verb beside its ～じる twin, 信ずる beside 信じる: JMdict
---     files the ～ずる verbs as the alternative form, the books teach the
---     ～じる one, and UniDic, which lemmatises 信じる as 信ずる, would pull
---     the reading over;
---   - いい beside よい: いい has no forms of its own, so よかった is よい's.
local function is_zuru_alternative(candidate, bases)
    local base = candidate.base or ""
    if base == "いい" then
        return bases["よい"] == true
    end
    if #base <= #"ずる" or base:sub(-#"ずる") ~= "ずる" then
        return false
    end
    for _, class in ipairs(candidate.classes or {}) do
        if class ~= "vz" then
            return false
        end
    end
    return bases[base:sub(1, -#"ずる" - 1) .. "じる"] == true
end

local function ranked_chains(chains)
    local ranked = {}
    local bases = {}
    for _, candidate in ipairs(chains or {}) do
        bases[candidate.base or ""] = true
    end
    for index, candidate in ipairs(chains or {}) do
        ranked[index] = {
            candidate = candidate,
            depth = #(candidate.trace or {}),
            cost = surface_cost(candidate.base),
            order = index,
            alternative = is_zuru_alternative(candidate, bases)
        }
    end
    table.sort(ranked, function(a, b)
        if a.alternative ~= b.alternative then
            return b.alternative
        end
        if a.depth ~= b.depth then
            return a.depth < b.depth
        end
        if (a.cost ~= nil) ~= (b.cost ~= nil) then
            return a.cost ~= nil
        end
        if a.cost ~= nil and a.cost ~= b.cost then
            return a.cost < b.cost
        end
        return a.order < b.order
    end)
    return ranked
end

-- The class of a compound the dictionary lacks, read by the analyser;
-- defined with the analyser's reading below.
local compound_class

local function chain_class_validates(class, base)
    if validates_with(chain_class_matchers[class], base) then return true end
    return compound_class and compound_class(base) == class or false
end

local function chain_validates(candidate)
    for _, class in ipairs(candidate.classes) do
        if chain_class_validates(class, candidate.base) then
            return true
        end
    end
    return false
end

-- ── By the book (spec 030 T045) ─────────────────────────────────────────
--
-- 読める, 打たれる, すんな and 不思議がる are JMdict headwords, and the books
-- teach each as a form of another word: the potential of 読む, the passive of
-- 打つ, the prohibitive of する, がる on 不思議. Dictionary-first ranking
-- (#290) answered the headword. The owner's decision, 2026-09-29: "by the
-- book" - the word the form belongs to leads, the headword comes second.
--
-- #290 was right about the words it protected, and they stay protected:
--   - は, に, で, と reach a verb only through masu_stem (で -> 出る), and a
--     chain of masu_stem alone never counts: a bare stem is a noun as often
--     as it is a verb (話, 帰り).
--   - 開ける, 売れる, 割れる, 取れる are verbs in their own right that look
--     like the potential of 開く, 売る, 割る, 取る. JMdict cannot tell them
--     apart (取れる carries a cross-reference to 取る, 読める none). UniDic
--     can: it files 読める under one lemma, 読む, and 開ける under two, 開ける
--     and 開く, with 開ける the cheaper - the commoner reading. So where
--     UniDic names the chain's lemma for the surface, that lemma leads only
--     when it is UniDic's cheapest reading of it: くれ is 呉れる before it is
--     来る, so the chain to くる does not lead.
--   - Where UniDic has the surface only as itself (生まれる, 改めて, 決して),
--     it stays itself: the adverb 改めて is not the te-form of 改める.
--   - Otherwise UniDic takes the surface apart, or has it only as a
--     homophone (した as 下), and its segmentation decides: 食べ|られる is
--     食べる's, し|た is する's, に|つい|て is not につく's. Its segmentation
--     misreads a few (飛|ん|だ, す|ん|な), and those stay headwords.
-- Without UniDic there is no evidence either way, and #290 stands.

local function hiragana_or_same(text)
    if type(text) ~= "string" then
        return nil
    end
    return katakana_to_hiragana(text) or text
end

local function names_lemma(lemma, reading, wanted)
    return Stemmer.dictionarySpelling(lemma) == wanted or hiragana_or_same(reading) == hiragana_or_same(wanted)
end

local function only_masu_stem(candidate)
    local ids = candidate.ids or {}
    if #ids == 0 then
        return false
    end
    for _, id in ipairs(ids) do
        if id ~= "masu_stem" then
            return false
        end
    end
    return true
end

-- How much more than the analyser's cheapest reading, in UniDic's costs, a
-- reading of a word looked up on its own may cost and still be believed
-- (spec 037). Chosen on UD GSDLUW's development cases and reported on its
-- test cases (tools/reading_margin.lua, tests/data/grammar/README.md).
Stemmer.readingMargin = 8000

-- What a word looked up on its own cannot open with.
local not_first = {["助動詞"] = true, ["助詞"] = true, ["接尾辞"] = true}

--- The first unit of the analyser's reading of @p word alone, when the
--- word is more than one unit: a table with lemma, reading and pos; nil
--- when the analyser cannot say.
---
--- A word does not open with an auxiliary, so a reading that does is no
--- reading of the word: せず comes back as せ (the causative せる) + ず
--- (2026-10-02), したがる as し (the past き) + たがる. The analyser's
--- other readings within the margin are asked instead, cheapest first
--- (spec 037), and the first that opens with a word - not an auxiliary,
--- a particle or a suffix - is the reading: したがる's し as 為る costs
--- 193 more, せず's せ as 為る 7059 more. When none does, there is no
--- evidence.
local function analyser_units(word)
    if type(Morph) ~= "table" or type(Morph.analyze) ~= "function" then
        return nil
    end
    local analysed, morphemes = pcall(Morph.analyze, word)
    if not analysed or type(morphemes) ~= "table" or #morphemes == 0 then
        return nil
    end
    if morphemes[1].pos ~= "助動詞" then
        return morphemes
    end
    if type(Morph.readings) ~= "function" then
        return nil
    end
    local near_ok, readings = pcall(Morph.readings, word, Stemmer.readingMargin)
    if not near_ok or type(readings) ~= "table" then
        return nil
    end
    for _, reading in ipairs(readings) do
        local parts = reading.morphemes
        if type(parts) == "table" and #parts >= 2 and not not_first[parts[1].pos] then
            return parts
        end
    end
    return nil
end

local function analyser_first_unit(word)
    local units = analyser_units(word)
    if units == nil or #units < 2 then
        return nil
    end
    return units[1]
end

--- Every reading of @p word the analyser has within its margin (spec 037),
--- cheapest first, as lists of units; those opening with an auxiliary, a
--- particle or a suffix left out. The cheapest alone when the margin is
--- not to be had.
local function analyser_readings(word)
    if type(Morph) ~= "table" or type(Morph.readings) ~= "function" then
        local units = analyser_units(word)
        return units and {units} or {}
    end
    local ok, readings = pcall(Morph.readings, word, Stemmer.readingMargin)
    if not ok or type(readings) ~= "table" then
        return {}
    end
    local out = {}
    for _, reading in ipairs(readings) do
        local parts = reading.morphemes
        if type(parts) == "table" and #parts > 0 and not not_first[parts[1].pos] then
            out[#out + 1] = parts
        end
    end
    return out
end

--- Whether the analyser's @p units read @p word as @p candidate: the first
--- unit's word (呼ば of 呼ぶ), or the units joined up to a verb, an adjective
--- or a suffix that inflects, with no particle or auxiliary between - a
--- compound (持ち + 続ける, 闘い + 抜く, 追加編制 + する, 分かり + やすい,
--- 可愛 + がる), which the analyser reads in its parts.
local function reading_lemma(unit)
    local lemma = Stemmer.dictionarySpelling(unit.lemma)
    -- UniDic files both サ変 and 五段 variants under ～する, even when
    -- this reading uses the 五段 paradigm (称す -> 称される).
    if (unit.conj_type or ""):find("^五段") and lemma:sub(-#"する") == "する" then
        return lemma:sub(1, -#"る" - 1)
    end
    return lemma
end

local function suru_twin(a, b)
    local function short_of(short, long)
        return short:sub(-#"す") == "す" and short .. "る" == long
    end
    return short_of(a, b) or short_of(b, a)
end

local function analyser_supports(units, candidate)
    if names_lemma(reading_lemma(units[1]), units[1].reading, candidate) then
        return true
    end
    local wanted = hiragana_or_same(candidate)
    local prefix = ""
    for k, unit in ipairs(units) do
        if k > 1 and (unit.pos == "動詞" or unit.pos == "形容詞" or unit.pos == "接尾辞") then
            if hiragana_or_same(prefix .. reading_lemma(unit)) == wanted
                or hiragana_or_same(prefix .. (unit.reading or "")) == wanted then
                return true
            end
        end
        if unit.pos == "助詞" or unit.pos == "助動詞" or unit.pos == "記号" or unit.pos == "補助記号" then
            return false
        end
        prefix = prefix .. unit.surface
    end
    return false
end

-- Whether UniDic reads @p word as a form of @p lemma rather than as itself;
-- nil when UniDic cannot say.
local function unidic_reads_as(word, lemma)
    if type(UnidicSearch) ~= "table" or type(UnidicSearch.lemmaCosts) ~= "function" then
        return nil
    end
    local ok, lemmas = pcall(UnidicSearch.lemmaCosts, word)
    if not ok or type(lemmas) ~= "table" then
        return nil
    end
    -- lemmaCosts answers cheapest first.
    for index, row in ipairs(lemmas) do
        if names_lemma(row.lemma, row.reading, lemma) then
            return index == 1
        end
        if row.lemma == word then
            return false
        end
    end
    local first = analyser_first_unit(word)
    if first == nil then
        return nil
    end
    return names_lemma(first.lemma, first.reading, lemma)
end

-- The rule classes of UniDic's conjugation types, for the last part of a
-- compound: 五段 v5, 上一段 and 下一段 v1, サ行変格 vs, ザ行変格 vz, カ行変格 vk,
-- 形容詞 adj-i.
local unidic_classes = {
    {"^五段", "v5"}, {"^上一段", "v1"}, {"^下一段", "v1"}, {"^サ行変格", "vs"}, {"^ザ行変格", "vz"},
    {"^カ行変格", "vk"}, {"^形容詞", "adj-i"}
}
local function unit_class(unit)
    local conjugation = unit.conj_type or ""
    for _, entry in ipairs(unidic_classes) do
        if conjugation:find(entry[1]) then
            return entry[2]
        end
    end
    return nil
end

--- The class of @p candidate when it is a compound the dictionary lacks
--- and the analyser reads as one of two shapes, its last unit in its
--- dictionary form (2026-10-03):
---   - a verb's stem and a verb, an adjective or a suffix that inflects:
---     闘い抜く, 伝えきる, 分かりやすい, お悔やみ申し上げる, 加速しかねる;
---   - nouns, or a verb's stem, and する or できる: 追加編制する, 口コミする,
---     お伝えする.
--- nil otherwise: 赤いる (赤 + 居る), 実施さる (実施 + 去る) and 併記す
--- (併 + 記す) are the chains' guesses, not words. JMdict has no entry for
--- such a compound and its chain was refused for that: 闘い抜いた had no
--- dictionary form, nor did 154 of UD GSDLUW's 5172 forms. Mirrors
--- validates_suru_compound for the noun + する compounds JMdict lists the
--- noun of. Cached: the chains offer a few guesses a word.
local before_a_verb = {["動詞"] = true, ["名詞"] = true, ["接頭辞"] = true, ["接尾辞"] = true, ["形状詞"] = true}
local before_suru = {["動詞"] = true, ["名詞"] = true, ["接頭辞"] = true, ["接尾辞"] = true, ["形状詞"] = true}
-- Deictic manner + する is a productive pro-verb (こうする/どうする),
-- not an arbitrary adverb + verb compound. Both units must be known.
local deictic_manner = {["こう"] = true, ["そう"] = true, ["ああ"] = true, ["どう"] = true}
-- Dictionary register labels validate humble noun + verb compounds; a
-- generic noun followed by an ordinary verb remains insufficient evidence.
local function register_label(word, label)
    for _, id in ipairs(jmdict_ids_for(word) or {}) do
        local ok, misc = pcall(jmdict_function("miscByID"), id)
        if ok and type(misc) == "table" then
            for _, value in ipairs(misc) do
                if type(value) == "string" and value:find(label, 1, true) then
                    return true
                end
            end
        end
    end
    return false
end

local function honorific_compound(candidate, units)
    -- お + verb stem + に + なる (the existing honorific rule, S1 §152–159).
    -- Require both prefix and final verb to carry dictionary register evidence.
    if not (#units == 4 and units[1].pos == "接頭辞"
        and units[2].pos == "動詞" and (units[2].conj_form or ""):find("連用形", 1, true)
        and units[3].pos == "助詞" and units[3].surface == "に"
        and register_label(units[1].lemma, "honorific")
        and register_label(units[4].lemma, "honorific")) then
        return false
    end
    -- Reuse the rule catalogue's shape; register evidence alone must not
    -- license every respectful verb after an internal particle.
    for _, chain in ipairs(collect_chains(candidate) or {}) do
        for _, id in ipairs(chain.ids or {}) do
            if id == "honorific" then return true end
        end
    end
    return false
end

local compound_cache = {}
compound_class = function(candidate)
    local cached = compound_cache[candidate]
    if cached ~= nil then
        if cached then
            return cached.class, cached.last
        end
        return nil
    end
    local class = nil
    local units = analyser_units(candidate)
    -- UniDic has lexical verbs that JMdict lacks (寄り倒す, 兼ね揃える).
    -- One known dictionary-form unit is evidence, not a fallback's guess.
    -- The deinflection chain must still license this exact conjugation class.
    if units and #units == 1 and units[1].found and not units[1].via_fallback
        and units[1].surface == candidate and names_lemma(units[1].lemma, units[1].reading, candidate)
        and (units[1].pos == "動詞" or units[1].pos == "形容詞") then
        class = unit_class(units[1])
        -- UniDic-only short causatives must not displace the underlying
        -- dictionary verb (蘇らす/蘇る, さびさす/さびる). Existing JMdict
        -- headwords still take the dictionary-first path above this helper.
        if deinflector then
            for _, result in ipairs(deinflector.deinflect(candidate)) do
                if result.text ~= candidate then
                    for _, id in ipairs(result.ids or {}) do
                        if id == "short_causative" then
                            for _, allowed in ipairs(deinflector.conditionNames(result.conditions)) do
                                if validates_with(chain_class_matchers[allowed], result.text) then class = nil end
                            end
                        end
                    end
                end
            end
        end
    elseif units and #units >= 2 and not not_first[units[1].pos] then
        local last, before = units[#units], units[#units - 1]
        local inflects = last.pos == "動詞" or last.pos == "形容詞" or last.pos == "接尾辞"
        if inflects and names_lemma(last.lemma, last.reading, last.surface) then
            local suru = last.pos == "動詞" and (names_lemma(last.lemma, last.reading, "する")
                or names_lemma(last.lemma, last.reading, "できる"))
            local humble = before.pos == "名詞" and register_label(last.lemma, "humble")
                and (validates_suru_compound(before.lemma .. "する")
                    or register_label(before.lemma, "honorific"))
            local honorific = honorific_compound(candidate, units)
            local deictic = #units == 2 and suru and before.pos == "副詞" and deictic_manner[before.surface]
                and before.found and not before.via_fallback and last.found and not last.via_fallback
            local allowed = (suru or humble) and before_suru
                or (before.pos == "動詞" and before_a_verb) or nil
            if allowed then
                for k = 1, #units - 1 do
                    if not allowed[units[k].pos] then
                        allowed = nil
                        break
                    end
                end
            end
            if allowed or honorific or deictic then
                class = unit_class(last)
            end
        end
    end
    compound_cache[candidate] = class and {class = class, last = units[#units]} or false
    if class then
        return class, units[#units]
    end
    return nil
end

--- The part of speech, in the interface's names, of a compound the
--- dictionary lacks (compound_class), for the card's analysis; "" when
--- @p candidate is no such compound. C++ asks through BaseStemmer.
function Stemmer.compoundPos(candidate)
    if type(candidate) ~= "string" or candidate == "" then
        return ""
    end
    local class, last = compound_class(candidate)
    if not class then
        return ""
    end
    local ok, parts = pcall(require, "PartsOfSpeech")
    if not ok or type(parts) ~= "table" or type(parts.fromUnidic) ~= "function" then
        return ""
    end
    return parts.fromUnidic(last.pos, last.conj_type, last.lemma) or ""
end

--- @p candidate, unless it is a ～ずる verb whose ～じる twin is among
--- @p chains and validates: UniDic lemmatises 信じる as 信ずる; the books
--- teach 信じる, and JMdict files 信ずる as its alternative (2026-10-02).
local function prefer_jiru(candidate, chains)
    local base = candidate.base
    if base:sub(-#"ずる") == "ずる" then
        local jiru = base:sub(1, -#"ずる" - 1) .. "じる"
        for _, other in ipairs(chains or {}) do
            if other.base == jiru and chain_validates(other) then
                return other
            end
        end
    end
    return candidate
end

-- Whether @p candidate's chain passes through the short causative (待たす
-- from 待つ). The books read a short causative as a form of its verb
-- (lavrentiev:causative_short, p. 209, §93), while JMdict and UniDic list
-- 待たす and 歩かす as verbs of their own, so UniDic's word is not asked for
-- these (spec 032 T027). Named by the rule group, never by a list of verbs.
local function through_short_causative(candidate)
    for _, id in ipairs(candidate.ids or {}) do
        if id == "short_causative" then
            return true
        end
    end
    return false
end

-- Whether UniDic lists @p word as a lemma of its own (歩かす, 待たす).
local function unidic_lists_as_lemma(word)
    if type(UnidicSearch) ~= "table" or type(UnidicSearch.lemmaCosts) ~= "function" then
        return false
    end
    local ok, rows = pcall(UnidicSearch.lemmaCosts, word)
    if not ok or type(rows) ~= "table" then
        return false
    end
    for _, row in ipairs(rows) do
        if row.lemma == word then
            return true
        end
    end
    return false
end

local function book_reading(word, chains)
    if type(word) ~= "string" or word == "" then
        return nil
    end
    -- A surface the dictionary has as an entry; or, for a short causative,
    -- one UniDic alone lists as a verb of its own (歩かす): the books read
    -- both as forms. Not any surface a chain happens to cross: しました
    -- parses as the short causative of しむ, and UniDic has no such verb.
    local headword = exists_in_jmdict(word)
    local unidicVerb = nil
    for _, entry in ipairs(ranked_chains(chains)) do
        local candidate = entry.candidate
        local short = through_short_causative(candidate)
        if short and not headword and unidicVerb == nil then
            unidicVerb = unidic_lists_as_lemma(word)
        end
        if (headword or (short and unidicVerb)) and candidate.base ~= word and not only_masu_stem(candidate)
            and chain_validates(candidate) and (short or unidic_reads_as(word, candidate.base)) then
            return prefer_jiru(candidate, chains)
        end
    end
    return nil
end

--- When @p word is a headword AND a form the books name of another verb or
--- adjective, that word (読める -> 読む); "" otherwise. The analyzer and the
--- card lead with it, the headword second (spec 030 T045).
function Stemmer.bookLemma(word)
    if type(word) ~= "string" or word == "" then
        return ""
    end
    local book = book_reading(word, collect_chains(word))
    return book and book.base or ""
end


function Stemmer.getBestPlainForm(word)
    local results = Stemmer.getPlainForms(word)

    -- Dictionary-first: any validated candidate beats any guess. Irregulars
    -- are consulted first — that collector matches exact surfaces from a
    -- closed three-verb catalog (する/くる/ある), so its evidence outranks the
    -- suffix-derived guesses (e.g. しない must resolve to する, not to the
    -- rare-but-real godan 撓う whose conjunctive form is also しない).
    do
        local validated = first_validated("irregular", results.irregular)
        if validated then
            return validated
        end
    end
    -- When both the ichidan and the godan guess are words, and neither is a
    -- form of the other, the more frequent wins: おいておく is 置く's, not
    -- 老いる's (2026-10-02; it was ichidan first, always). When one is a form
    -- of the other (向いている of 向く), the lexicalised one stays.
    local catalog
    do
        local ichidan, godan = first_validated("ichidan", results.ichidan), first_validated("godan", results.godan)
        catalog = ichidan or godan
        local function form_of(word, lemma)
            local ok, found = pcall(function()
                for _, result in ipairs(deinflector.candidates(word)) do
                    if result.text == lemma then
                        return true
                    end
                end
                return false
            end)
            return ok and found
        end
        if ichidan and godan and ichidan ~= godan and deinflector and not form_of(ichidan, godan)
            and not form_of(godan, ichidan) then
            local ichidanCost, godanCost = surface_cost(ichidan), surface_cost(godan)
            if godanCost ~= nil and (ichidanCost == nil or godanCost < ichidanCost) then
                catalog = godan
            end
        end
    end
    if catalog == word then
        -- The word is a headword as it is (読める, 打たれる, 持っていく), and
        -- unless the books read it as a form of another word, that is the
        -- answer (T045).
        local book = book_reading(word, results.chains)
        return book and book.base or catalog
    end

    -- A chain through the short causative and the passive names the verb
    -- the books do, not the short causative a catalog would stop at
    -- (待たされる is 待つ's, not 待たす's: spec 032 T027) - and only over that
    -- short causative: it was taken for any word, so いました was 忌む's
    -- (います + た) before it was 居る's (2026-10-03). The passive is the
    -- book's case; a す verb's own tenses are its own (明かした is 明かす's,
    -- 減らして 減らす's), whatever verb it could be the contraction of.
    do
        local function passive_of_short_causative(candidate)
            local short, passive = false, false
            for _, id in ipairs(candidate.ids or {}) do
                short = short or id == "short_causative"
                passive = passive or id == "passive"
            end
            return short and passive
        end
        local function short_causative_of(verb, base)
            local ok, found = pcall(function()
                for _, result in ipairs(deinflector.deinflect(verb)) do
                    if result.text == base then
                        for _, id in ipairs(result.ids or {}) do
                            if id == "short_causative" then
                                return true
                            end
                        end
                    end
                end
                return false
            end)
            return ok and found
        end
        for _, entry in ipairs(ranked_chains(results.chains)) do
            local candidate = entry.candidate
            if passive_of_short_causative(candidate) and chain_validates(candidate)
                and (catalog == nil or short_causative_of(catalog, candidate.base)) then
                return candidate.base
            end
        end
    end

    -- Among the readings the dictionary confirms, the one the analyser reads
    -- the word as wins, when it reads it one way (2026-10-03): いました is
    -- 居る's polite past, not the past of 忌む's short causative; 呼ばれ is
    -- 呼ぶ's passive stem, not the imperative of 呼ばる; された is する's,
    -- where the headword される led. Its cheapest reading names the word;
    -- where that reading supports two candidates (持ち続けて: 持つ and
    -- 持ち続ける), or another reading within the margin supports a different
    -- one (あつかった: 扱う, then 厚い and 暑い; 掛け合わせて: 掛け合う, then
    -- 掛け合わせる 784 dearer), the word is ambiguous on its own and the
    -- heuristics below decide, as they do where it supports none (混ぜて,
    -- which UniDic spells 交ぜる). A headword among the candidates that is a
    -- lexicalised form of the chosen word keeps the word (向いています is
    -- 向いている's, 出てきた 出てくる's: dictionary-first, #290), unless the
    -- form is a voice form, which the books read as the verb's (された is
    -- する's: T045). The book check already trusts the analyser's reading of
    -- a headword (unidic_reads_as). A chain of the bare stem alone never
    -- counts (T045).
    do
        local function lexicalised_form_of(headword, base)
            if not exists_in_jmdict(headword) then
                return false
            end
            local ok, found = pcall(function()
                for _, result in ipairs(deinflector.deinflect(headword)) do
                    if result.text == base and deinflector.features(result.ids).voice == nil then
                        return true
                    end
                end
                return false
            end)
            return ok and found
        end
        local readings = analyser_readings(word)
        if readings[1] then
            -- One entry a word, whichever script it is spelt in; the spelling
            -- kept is the one that shares most of the word (リンクする for
            -- リンクしており, not its twin りんくする).
            local candidates, seen = {}, {}
            local function shared(base)
                local n = 0
                for i = 1, math.min(#base, #word) do
                    if base:byte(i) ~= word:byte(i) then
                        break
                    end
                    n = i
                end
                return n
            end
            local function consider(base, candidate)
                local key = hiragana_or_same(base)
                local entry = seen[key]
                if not entry then
                    entry = {base = base, key = key, candidate = candidate}
                    seen[key] = entry
                    candidates[#candidates + 1] = entry
                elseif shared(base) > shared(entry.base) then
                    entry.base, entry.candidate = base, candidate
                elseif base == entry.base and not entry.candidate then
                    entry.candidate = candidate
                end
            end
            if catalog then
                consider(catalog)
            end
            for _, entry in ipairs(ranked_chains(results.chains)) do
                local candidate = entry.candidate
                if not only_masu_stem(candidate) and chain_validates(candidate) then
                    consider(candidate.base, candidate)
                end
            end
            local chosen = nil
            for _, entry in ipairs(candidates) do
                if analyser_supports(readings[1], entry.base) then
                    if chosen then
                        chosen = false
                        break
                    end
                    chosen = entry
                end
            end
            if chosen then
                local contested = false
                local paradigmEvidence = chosen.candidate and (#(chosen.candidate.ids or {}) > 1
                    or deinflector.features(chosen.candidate.ids).voice ~= nil)
                for i = 2, #readings do
                    for _, entry in ipairs(candidates) do
                        if entry.key ~= chosen.key and not (paradigmEvidence and suru_twin(entry.base, chosen.base))
                            and analyser_supports(readings[i], entry.base) then
                            contested = true
                        end
                    end
                end
                local lexicalised = false
                for _, entry in ipairs(candidates) do
                    if entry.key ~= chosen.key and not suru_twin(entry.base, chosen.base)
                        and lexicalised_form_of(entry.base, chosen.base) then
                        lexicalised = true
                    end
                end
                if not contested and not lexicalised then
                    if chosen.candidate then
                        return prefer_jiru(chosen.candidate, results.chains).base
                    end
                    return chosen.base
                end
            end
        end
    end

    -- The book's reading of a headword carries to its forms (2026-10-03):
    -- 打たれる leads with 打つ (T045), so 打たれた does; された is する's,
    -- 行われた 行う's, 知らせない 知る's. For the voice forms only - passive,
    -- causative, potential - where the books and UD GSDLUW agree; 出てきた
    -- is 出てくる's unless the analyser reads it otherwise above.
    local voiceHead = catalog
    if not voiceHead then
        for _, entry in ipairs(ranked_chains(results.chains)) do
            if chain_validates(entry.candidate) then
                voiceHead = entry.candidate.base
                break
            end
        end
    end
    if voiceHead and voiceHead ~= word and deinflector then
        local book = book_reading(voiceHead, collect_chains(voiceHead))
        if book and deinflector.features(book.ids).voice ~= nil then
            for _, candidate in ipairs(results.chains or {}) do
                if candidate.base == book.base and not only_masu_stem(candidate) and chain_validates(candidate) then
                    return book.base
                end
            end
        end
    end

    -- Rule-chain candidates (#286): deep auxiliary stacks the catalogs cannot
    -- enumerate. Each candidate is validated against the dictionary classes
    -- its chain's final conditions permit.
    --
    -- Chain order is least-stripped first, so lexicalized forms like 向いている
    -- win over deeper bases — that ordering carries real meaning and is kept.
    -- Frequency only breaks ties WITHIN one strip depth (#322): 行っちまう
    -- yields 行う and 行く at the same depth, and without a tiebreak the winner
    -- was whichever the collector happened to emit first.
    --
    -- A catalog answer is one inflection stripped, like a depth-one chain, and
    -- it used to win outright. The books' forms showed where that misleads
    -- (spec 030, lavrentiev:te_form, desiderative_tai, causative, imperative):
    -- 来て read as the stem of 来てる, したい as 慕う, 来させる as 来す, 読め as
    -- 読める - each a real headword, each rarer than the verb the form belongs
    -- to. So a catalog answer UniDic has never seen loses to a chain answer
    -- it knows, and at one strip depth the more frequent of the two wins;
    -- deeper chains still lose to a catalog word UniDic knows (来たり → 来たる).
    do
        local chain, chainDepth = nil, nil
        for _, entry in ipairs(ranked_chains(results.chains)) do
            if chain_validates(entry.candidate) then
                chain, chainDepth = entry.candidate.base, entry.depth
                break
            end
        end
        -- A catalog answer the chains reach only as a bare stem - したり as
        -- the stem of したる, 来たり of 来たる - is no evidence against a chain
        -- that reads the word as a form (する, 来る, through ～たり): a bare
        -- stem is a noun as often as a verb, as the book check holds. Where
        -- no such chain exists (話し, 読み) the catalog answer stands.
        if catalog then
            local reached, onlyAsStem = false, true
            for _, candidate in ipairs(results.chains or {}) do
                if candidate.base == catalog then
                    reached = true
                    onlyAsStem = onlyAsStem and only_masu_stem(candidate)
                end
            end
            if reached and onlyAsStem then
                for _, entry in ipairs(ranked_chains(results.chains)) do
                    local candidate = entry.candidate
                    if candidate.base ~= catalog and not only_masu_stem(candidate) and chain_validates(candidate) then
                        return candidate.base
                    end
                end
            end
        end
        if catalog and chain and chain ~= catalog then
            local catalogCost, chainCost = surface_cost(catalog), surface_cost(chain)
            if chainCost ~= nil and (catalogCost == nil or (chainDepth == 1 and chainCost < catalogCost)) then
                return chain
            end
        end
        if catalog then
            return catalog
        end
        if chain then
            return chain
        end
    end

    -- A word the dictionary has as an inflecting word as it is - a bare
    -- adjective (赤い), an imperative that is also a headword - is its own
    -- plain form; a guessed ichidan base (赤いる) is not (spec 030,
    -- lavrentiev:adj_i_predicative). A noun stays nil: it has no plain form.
    for _, class in ipairs({"adj-i", "v1", "v5", "vs", "vk", "vz"}) do
        if validates_with(chain_class_matchers[class], word) then
            return word
        end
    end

    -- With the dictionary present, nothing validated means the word is not an
    -- inflected verb or adjective the dictionary knows: no answer, rather than
    -- an ichidan guess (本 → 本る, から → からる) for a consumer to display.
    if dictionary_present() then
        return nil
    end

    -- Legacy fallback for unknown verbs and dictionary-less environments.
    if #results.ichidan > 0 then
        return results.ichidan[1]
    end
    if #results.godan > 0 then
        return results.godan[1]
    end
    if #results.irregular > 0 then
        return results.irregular[1]
    end
    return nil
end

-- ── Scan-based lookup (#286) ────────────────────────────────────────────
--
-- Yomitan-style: given text starting at a click/cursor position, find the
-- longest prefix that is either a dictionary word as-is or deinflects (via
-- the rule-chain engine) to a validated dictionary word. Replaces heuristic
-- token-chain reassembly: 向いています wins over 向い regardless of how the
-- display tokenizer split the line.

local SCAN_MAX_CODEPOINTS = 16

--- The characters a word can be made of. What the spelling cascade reads
--- must be here, or the scan never hands it a word containing it: half-width
--- katakana (ｶﾀｶﾅ from OCR) and the wave dash stretching speech (すご～い)
--- were outside, and so were 〇 and the kanji beyond the main blocks (𠮟る)
--- (review, 2026-10-01). Digits and punctuation stay out: 3～4 is still
--- text no word takes.
local function is_japanese_cp(cp)
    return (cp >= 0x3040 and cp <= 0x30FF) -- kana
        or (cp >= 0x4E00 and cp <= 0x9FFF) -- kanji
        or (cp >= 0x3400 and cp <= 0x4DBF) -- kanji ext A
        or (cp >= 0x20000 and cp <= 0x3134F) -- kanji ext B-G (𠮟)
        or (cp >= 0xF900 and cp <= 0xFAFF) -- compatibility ideographs
        or cp == 0x3005 -- 々
        or cp == 0x3007 -- 〇
        or (cp >= 0xFF66 and cp <= 0xFF9F) -- half-width katakana, ﾞ and ﾟ
        or cp == 0x301C or cp == 0xFF5E -- 〜 ～, stretched speech
end

--- The dictionary headword that makes @p prefix worth looking up: @p
--- prefix itself when it is a dictionary word as written (nouns, compounds,
--- expressions), or the form it deinflects to when the dictionary confirms
--- that form in the class the rule chain says (食べたら → 食べる; 勉強した →
--- 勉強, the noun a サ変 compound is listed under). False when neither.
local function lookup_worthy(prefix)
    -- The headword as the dictionary spells it: a word found only after a
    -- rewrite (ながーい, found as ながい) has no entry under its own spelling,
    -- and the entry is what the words carry (review, 2026-10-01).
    local ids, _, spelled = jmdict_ids_for(prefix)
    if ids then
        return spelled or prefix
    end
    if deinflector then
        local ok, results = pcall(deinflector.candidates, prefix)
        if ok and type(results) == "table" then
            for _, result in ipairs(results) do
                -- A weak reading (静かに through the particle-like rules
                -- alone) does not make the prefix a word.
                if result.text ~= prefix and not result.weak then
                    for _, class in ipairs(deinflector.conditionNames(result.conditions)) do
                        if validates_with(chain_class_matchers[class], result.text) then
                            -- 勉強する validates as a サ変 compound, and its
                            -- entry is the noun's: JMdict has 勉強 only.
                            local found, _, headword = jmdict_ids_for(result.text)
                            if not found and class == "vs" then
                                return result.text:sub(1, -#"する" - 1)
                            end
                            return headword or result.text
                        end
                    end
                end
            end
        end
    end
    return false
end

--- The codepoint offsets (0 = the start) at which UniDic's best
--- segmentation of @p run ends a morpheme, as a set; nil when there is no
--- Morph binding or its morphemes do not spell the run. Without UniDic data
--- every codepoint is a morpheme of its own, which makes every offset a
--- boundary: the guard below then changes nothing. The set's field
--- `unknown` maps the offset where a word the dictionary lacks starts
--- (an unknown katakana name, a Latin word: spec 034) to its length.
local function morpheme_boundaries(run)
    if type(Morph) ~= "table" or type(Morph.analyze) ~= "function" then
        return nil
    end
    local ok, morphemes = pcall(Morph.analyze, run)
    if not ok or type(morphemes) ~= "table" then
        return nil
    end
    local boundaries, offset, spelled = {[0] = true, unknown = {}}, 0, {}
    for _, morpheme in ipairs(morphemes) do
        local surface = morpheme.surface
        if type(surface) ~= "string" or surface == "" then
            return nil
        end
        table.insert(spelled, surface)
        local length = utf8.len(surface)
        if morpheme.found == false and length > 1 then
            boundaries.unknown[offset] = length
        end
        offset = offset + length
        boundaries[offset] = true
    end
    if table.concat(spelled) ~= run then
        return nil
    end
    return boundaries
end

--- One Japanese run, as codepoints, with its lookups remembered and its
--- UniDic boundaries asked for only when a word could end inside a morpheme.
local function scan_run(run)
    local offsets = {}
    for pos in utf8.codes(run) do
        table.insert(offsets, pos)
    end
    local state = {length = #offsets, worthy = {}, learned = {}}
    function state.text(first, count)
        local stop = offsets[first + count]
        return run:sub(offsets[first], (stop or (#run + 1)) - 1)
    end
    --- Every prefix at @p first up to @p window codepoints, in one
    --- crossing (JmdictSearch.idsOfPrefixes): each is then known to be a
    --- word, with its ids, or not to be one, and its lookups as written
    --- cross no more. Once a position, and only during a scan.
    function state.learnPrefixes(first, window)
        if not known_spellings or state.learned[first] then
            return
        end
        state.learned[first] = true
        local find = type(JmdictSearch) == "table" and JmdictSearch.idsOfPrefixes
        if not find then
            return
        end
        local ok, found = pcall(find, state.text(first, state.length - first + 1), window)
        if not ok or type(found) ~= "table" then
            return
        end
        for count = 1, window do
            local text = state.text(first, count)
            if known_spellings[text] == nil then
                local hit = found[count]
                known_spellings[text] = hit and first_of(hit.kanji, hit.reading) or false
            end
        end
    end
    --- The dictionary form that validates the word (see lookup_worthy),
    --- or false.
    function state.baseOf(first, count)
        local text = state.text(first, count)
        local base = state.worthy[text]
        if base == nil then
            base = lookup_worthy(text)
            state.worthy[text] = base
        end
        return base
    end
    function state.isWorthy(first, count)
        return state.baseOf(first, count) ~= false
    end
    function state.isBoundary(offset)
        if offset == state.length then
            return true
        end
        if state.boundaries == nil then
            state.boundaries = morpheme_boundaries(run) or false
        end
        return state.boundaries == false or state.boundaries[offset] == true
    end
    --- The length of the word the dictionary lacks that the analyser reads
    --- starting at @p offset, or nil.
    function state.unknownAt(offset)
        if state.boundaries == nil then
            state.boundaries = morpheme_boundaries(run) or false
        end
        return state.boundaries and state.boundaries.unknown[offset] or nil
    end
    return state
end

--- The word starting at codepoint @p first of @p state's run, as a count of
--- codepoints (nil when none is lookup-worthy): the longest lookup-worthy
--- prefix, unless it ends inside a UniDic morpheme and a shorter one ends on
--- a boundary. 3～4個食べたら: the longest word at 個 is 個食 ("eating
--- alone"), which ends inside 食べ and strands べ; the guard takes 個, and
--- 食べたら follows whole. 所です likewise reads 所 | です, not 所で | す.
--- A word that ends where UniDic's morpheme does (元気 in 元気になる) is
--- kept, and when no shorter word ends on a boundary the longest stays.
---
--- That is: the longest worthy prefix ending on a boundary, else a word the
--- dictionary lacks that the analyser reads here, else the longest worthy
--- prefix. The lengths that end on a boundary are asked first, so the
--- others are only asked when none of those is a word - which is rare, and
--- they were most of what a line cost. Without UniDic every length ends on
--- a boundary and the first walk is the whole of it.
---
--- The word the dictionary lacks (spec 034): グレズリー has no entry, and
--- the longest word inside it is グレズ; the analyser keeps the katakana
--- run whole, so the strip does too, as an unknown word, rather than
--- showing a fragment the reader never wrote. @return count, and true when
--- the word is one the dictionary lacks.
local function word_at(state, first)
    local window = math.min(SCAN_MAX_CODEPOINTS, state.length - first + 1)
    state.learnPrefixes(first, window)
    for count = window, 1, -1 do
        if state.isBoundary(first - 1 + count) and state.isWorthy(first, count) then
            return count
        end
    end
    local unknown = state.unknownAt(first - 1)
    if unknown and unknown <= window then
        return unknown, true
    end
    for count = window, 1, -1 do
        if not state.isBoundary(first - 1 + count) and state.isWorthy(first, count) then
            return count
        end
    end
    return nil
end

--- @p fn run with jmdict_ids_for remembering its answers (scan_memo), and
--- forgetting them after, also when @p fn fails.
local function with_scan_memo(fn, ...)
    local outer, outer_spellings = scan_memo, known_spellings
    scan_memo = outer or {}
    known_spellings = outer_spellings or {}
    local results = table.pack(pcall(fn, ...))
    scan_memo, known_spellings = outer, outer_spellings
    if not results[1] then
        error(results[2], 0)
    end
    return table.unpack(results, 2, results.n)
end

--- @p text in runs: Japanese ones, which are scanned, and the rest.
local function runs_of(text)
    local runs = {}
    local start, japanese = nil, nil
    for at, cp in utf8.codes(text) do
        local here = is_japanese_cp(cp)
        if start == nil then
            start, japanese = at, here
        elseif here ~= japanese then
            table.insert(runs, {text = text:sub(start, at - 1), japanese = japanese})
            start, japanese = at, here
        end
    end
    if start ~= nil then
        table.insert(runs, {text = text:sub(start), japanese = japanese})
    end
    return runs
end

--- @param text UTF-8 text beginning at the scan position.
--- @return the word the text starts with, as word_at chooses it ("" when no
--- prefix validates).
function Stemmer.scanPrefix(text)
    if type(text) ~= "string" or text == "" then
        return ""
    end
    local first = runs_of(text)[1]
    if not first or not first.japanese then
        return ""
    end
    return with_scan_memo(function()
        local state = scan_run(first.text)
        local count = word_at(state, 1)
        return count and state.text(1, count) or ""
    end)
end

--- A line of text as the words the overlay shows: each Japanese run walked
--- word by word as scanPrefix chooses them, so that what is shown and what
--- a click looks up agree. Until 2026-09-30 the overlay built this in C++
--- from the plain longest match, which read 3～4個食べたら as 個食 | べ | たら.
--- Every place that shows a line as words reads it from here, through
--- Segmenter::words in C++ (the overlay, the watch strip, the card's
--- examples, kaiwa_cli split); until 2026-10-01 each of them but the
--- overlay ran the C++ tokenizer with options of its own, and one sentence
--- came out three ways.
--- @return array of {text = string, known = boolean, base = string}. base,
--- on known words only, is the headword that validated the word (see
--- lookup_worthy): the word itself, or what it deinflects to (食べたら →
--- 食べる, 勉強しています → 勉強). Characters no
--- word takes and everything that is not Japanese (digits, latin,
--- punctuation) come as unknown entries, adjacent ones joined.
function Stemmer.segment(text)
    local words = {}
    if type(text) ~= "string" or text == "" then
        return words
    end
    local function add(piece, known, base)
        local last = words[#words]
        if not known and last and not last.known then
            last.text = last.text .. piece
        else
            table.insert(words, {text = piece, known = known, base = base})
        end
    end
    with_scan_memo(function()
        for _, run in ipairs(runs_of(text)) do
            if not run.japanese then
                add(run.text, false)
            else
                local state = scan_run(run.text)
                local first = 1
                while first <= state.length do
                    local count, lacked = word_at(state, first)
                    if count and lacked then
                        -- One word the dictionary does not have: shown whole,
                        -- not joined to the unknown text around it.
                        table.insert(words, {text = state.text(first, count), known = false})
                        first = first + count
                    elseif count then
                        add(state.text(first, count), true, state.baseOf(first, count))
                        first = first + count
                    else
                        add(state.text(first, 1), false)
                        first = first + 1
                    end
                end
            end
        end
    end)
    return words
end

-- ── Construction confirmation (#271 phase 3) ────────────────────────────
--
-- The construction finder matches surfaces like たら or ている, which are
-- also substrings of ordinary words (あたらしい, 勝てる). Deciding whether
-- such a match is real grammar requires morphology, and the deinflection
-- engine plus dictionary validation *is* a morphology oracle: if the text
-- ending at the match deinflects — through a chain that actually uses the
-- construction's rule — to a word the dictionary confirms, the construction
-- is real. あたらしい fails because its only たら-chain lands on ある typed
-- as ichidan, which JMdict refutes; 食べたら passes through 食べる.

--- True when some suffix of @p text deinflects to a dictionary-validated
--- base through a chain that applies the rule group @p groupId.
---
--- The needle is checked against the whole trace, not just the outermost
--- rule: in 住んでいます the outermost strip is ～ます and ～ている appears
--- mid-chain, yet the progressive reading is exactly right.
---
--- Conservative on missing infrastructure: without the deinflector or the
--- dictionary nothing validates, so this returns false and the caller drops
--- the match — no annotation rather than a wrong one.
function Stemmer.endsWithGrammar(text, groupId)
    if not deinflector or type(text) ~= "string" or text == "" or type(groupId) ~= "string" or groupId == "" then
        return false
    end

    local starts = {}
    for pos in utf8.codes(text) do
        table.insert(starts, pos)
    end
    -- Suffixes only: the construction sits at the end of the context the
    -- finder hands us, and 12 codepoints is deeper than any auxiliary stack
    -- the rule table can strip.
    local firstIndex = math.max(1, #starts - 12 + 1)

    for index = firstIndex, #starts do
        local suffix = text:sub(starts[index])
        local ok, results = pcall(deinflector.deinflect, suffix)
        if ok and type(results) == "table" then
            for _, result in ipairs(results) do
                if result.text ~= suffix and #result.trace > 0 then
                    -- By id: matching the group's display name meant a
                    -- rename could turn a construction's guard off.
                    local named = false
                    for _, id in ipairs(result.ids) do
                        if id == groupId then
                            named = true
                            break
                        end
                    end
                    if named then
                        for _, class in ipairs(deinflector.conditionNames(result.conditions)) do
                            if validates_with(chain_class_matchers[class], result.text) then
                                return true
                            end
                        end
                    end
                end
            end
        end
    end
    return false
end

--- The inflector methods and the grammar of their forms (inflection/forms.lua):
--- method name -> { tense, polarity, formality, label }. C++ reads this once
--- and holds no table of its own (spec 030, Phase 8).
function Stemmer.inflectionForms()
    return require("InflectionForms")
end

--- Whether @p word is a form of する itself - した, しない, させる, される -
--- rather than a word that ends in it (愛する) or its bare stem し, which
--- the card shows as itself (spec 030 T045): the irregular inflector's
--- forms of する. The analyzer offers する for it and reads it as する.
function Stemmer.isSuruForm(word)
    local methods = irregular_catalog["する"] and irregular_catalog["する"][word]
    if not methods then
        return false
    end
    local ok, forms = pcall(require, "InflectionForms")
    for _, method in ipairs(methods) do
        local form = ok and type(forms) == "table" and forms[method] or nil
        if not (form and form.stem) then
            return true
        end
    end
    return false
end

-- UniDic's lemmas that the dictionary writes otherwise: する as 為る, and in
-- katakana as スル.
local dictionary_spellings = {["為る"] = "する", ["スル"] = "する"}

--- The dictionary's spelling of a UniDic lemma: する for 為る and スル; any
--- other lemma as it is.
function Stemmer.dictionarySpelling(lemma)
    return dictionary_spellings[lemma] or lemma
end

--- Whether する is worth offering as @p word's dictionary form: a form of
--- する itself, or a word ending in it (勉強する, 愛する). A candidate only;
--- the dictionary validates.
function Stemmer.mayBeSuru(word)
    if type(word) ~= "string" or word == "" then
        return false
    end
    return Stemmer.isSuruForm(word) or word:sub(-#"する") == "する"
end

--- する when @p word is a form of する itself or @p lemma is する in any
--- spelling; "" otherwise. A word that merely ends in する keeps the lemma it
--- was validated with: 愛する and 関する are headwords (GRAMMAR-CPP-SWEEP
--- 2026-09-29, finding 1).
function Stemmer.suruLemma(word, lemma)
    if Stemmer.isSuruForm(word) or Stemmer.dictionarySpelling(lemma or "") == "する" then
        return "する"
    end
    return ""
end

--- Whether @p word is a passive or causative form by the rule table: one of
--- its chains passes through a group whose voice is passive or causative
--- (食べられる, 打たれる, 読ませる). A potential is not one: 開ける looks
--- like 開く's potential and is a verb in its own right. The analyzer then
--- names the inflection where the word is also a headword (食べられる is
--- JMdict's, and a learner needs 食べる, passive).
function Stemmer.isVoiceForm(word)
    if not deinflector or type(word) ~= "string" or word == "" then
        return false
    end
    for _, candidate in ipairs(collect_chains(word)) do
        local voice = deinflector.features(candidate.ids).voice
        if voice == "passive" or voice == "causative" then
            return true
        end
    end
    return false
end

--- The stem of @p text when it can be an inflected form, else "": a word
--- whose last codepoint is not hiragana (bare kanji, katakana) is not
--- conjugated, and no stemming is tried on it. The CLI's UniDic fallback
--- policy, here rather than in C++ (spec 030, Phase 8).
function Stemmer.stemIfInflected(text)
    if type(text) ~= "string" or text == "" then
        return ""
    end
    local last
    for _, cp in utf8.codes(text) do
        last = cp
    end
    if not last or last < 0x3040 or last > 0x309F then
        return ""
    end
    local best = Stemmer.getBestPlainForm(text)
    if best and best ~= "" then
        return best
    end
    local forms = Stemmer.getPlainForms(text)
    return forms and forms.all and forms.all[1] or ""
end

--- What the engine makes of @p word, as data: `best`, the best plain form
--- (nil when none); `deinflector`, whether the rule table is loaded; and
--- `chains`, every chain candidate with its rule ids in strip order, the
--- classes it may validate as, `validated` - the class the dictionary
--- validates it as, nil when none does or there is no dictionary - and the
--- grammar it carries (tense, polarity, formality, and voice when it has
--- one). The dictionary's answers first, in the engine's own order (least
--- stripped first); then everything the engine over-generated, which is
--- what a person debugging a rule wants to see too. `kaiwa_cli explain`
--- reads it (spec 038); explainText says it for a person.
function Stemmer.explainChains(word)
    local out = {chains = {}, deinflector = deinflector ~= nil}
    if type(word) ~= "string" or word == "" then
        return out
    end
    local best = Stemmer.getBestPlainForm(word)
    if best ~= nil and best ~= "" then
        out.best = best
    end
    if not deinflector then
        return out
    end
    local rows = {}
    for index, candidate in ipairs(collect_chains(word)) do
        local validated = nil
        for _, class in ipairs(candidate.classes) do
            if chain_class_validates(class, candidate.base) then
                validated = class
                break
            end
        end
        table.insert(rows, {candidate = candidate, validated = validated, order = index})
    end
    table.sort(rows, function(a, b)
        if (a.validated ~= nil) ~= (b.validated ~= nil) then
            return a.validated ~= nil
        end
        return a.order < b.order
    end)
    for _, row in ipairs(rows) do
        local candidate = row.candidate
        local features = candidate.features or {}
        table.insert(out.chains, {
            base = candidate.base,
            ids = candidate.ids or {},
            classes = candidate.classes,
            validated = row.validated,
            tense = features.tense,
            polarity = features.polarity,
            formality = features.formality,
            voice = features.voice
        })
    end
    return out
end

--- What the engine makes of @p word, as text for a person: explainChains,
--- one chain a line, `*` marking what the dictionary validates. For
--- `kaiwa_cli explain` (GRAMMAR-CPP-SWEEP 2026-09-29, finding 3).
function Stemmer.explainText(word)
    if type(word) ~= "string" or word == "" then
        return ""
    end
    local explained = Stemmer.explainChains(word)
    local lines = {word}
    table.insert(lines, "  best plain form: " .. (explained.best or "(none)"))
    if not explained.deinflector then
        table.insert(lines, "  (no deinflector loaded)")
        return table.concat(lines, "\n")
    end
    if #explained.chains == 0 then
        table.insert(lines, "  no rule chain reaches a dictionary-form state")
    end
    for _, chain in ipairs(explained.chains) do
        table.insert(lines, string.format("  %s %s  <- %s  [%s]  %s %s %s", chain.validated and "*" or " ",
            chain.base, table.concat(chain.ids, " <- "), table.concat(chain.classes, ","), chain.tense or "?",
            chain.polarity or "?", chain.formality or "?"))
    end
    table.insert(lines, "  * = the dictionary validates it")
    return table.concat(lines, "\n")
end

return Stemmer

