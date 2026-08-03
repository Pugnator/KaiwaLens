local utf = require("UtfChars")
local utf8 = require("utf8")
local inflectors = require("Inflector")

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

local function contains_kana(text)
    if type(text) ~= "string" or text == "" then
        return false
    end
    for _, codepoint in utf8.codes(text) do
        if (codepoint >= 0x3040 and codepoint <= 0x309F) or (codepoint >= 0x30A0 and codepoint <= 0x30FF) then
            return true
        end
    end
    return false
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

    for _, base in ipairs(godan_samples) do
        local instance = inflectors.godan:new(base)
        if instance and instance.getSuffixes then
            local suffixes = instance:getSuffixes()
            local lastKana = utf.getPostfix(base)
            for methodName, suffix in pairs(suffixes) do
                if suffix ~= nil and suffix ~= "" then
                    catalog[suffix] = catalog[suffix] or {}
                    table.insert(catalog[suffix], {
                        method = methodName,
                        ending = lastKana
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
                    suffix = suffix
                })
            end
        end
    end

    for stem, descriptors in pairs(stemCandidates) do
        for _, descriptor in ipairs(descriptors) do
            local base = stem .. descriptor.ending
            local instance = get_inflector_instance("godan", base)
            local matched = false
            if instance then
                matched = method_matches(instance, descriptor.method, word)
            end
            if not matched then
                matched = word == (stem .. descriptor.suffix)
            end
            if matched then
                collection_add(collection, base, descriptor.method)
            end
        end
    end
end

local function collect_irregular(word, collection)
    for base, forms in pairs(irregular_catalog) do
        local entries = forms[word]
        if type(entries) == "table" then
            for _, methodName in ipairs(entries) do
                collection_add(collection, base, methodName)
            end
        elseif type(entries) == "string" then
            collection_add(collection, base, entries)
        end
    end
end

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

    local ichidanList = to_plain_list(results.ichidan)
    local godanList = to_plain_list(results.godan)
    local irregularList = to_plain_list(results.irregular)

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

    if #all == 0 then
        table.insert(all, word)
    end

    return {
        ichidan = ichidanList,
        godan = godanList,
        irregular = irregularList,
        all = all,
        details = {
            ichidan = results.ichidan.list,
            godan = results.godan.list,
            irregular = results.irregular.list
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

local group_pos_matchers = {
    ichidan = function(pos)
        return pos:find("ichidan", 1, true) ~= nil
    end,
    godan = function(pos)
        return pos:find("godan", 1, true) ~= nil
    end,
    irregular = function(pos)
        return pos:find("suru verb", 1, true) ~= nil
            or pos:find("kuru verb", 1, true) ~= nil
            or pos:find("irregular", 1, true) ~= nil
    end
}

local MAX_IDS_CHECKED = 8

local function jmdict_ids_for(candidate)
    local ok, ids = pcall(function()
        return JmdictSearch.IDbyKanji(candidate)
    end)
    if ok and type(ids) == "table" and #ids > 0 then
        return ids
    end
    -- Kana-spelled bases (する, くる, ...) are only findable by reading.
    local okReading, kanaIds = pcall(function()
        return JmdictSearch.IDbyReading(candidate)
    end)
    if okReading and type(kanaIds) == "table" and #kanaIds > 0 then
        return kanaIds
    end
    return nil
end

local function validates_as(group, candidate)
    local matcher = group_pos_matchers[group]
    local ids = jmdict_ids_for(candidate)
    if not matcher or not ids then
        return false
    end

    for index, id in ipairs(ids) do
        if index > MAX_IDS_CHECKED then
            break
        end
        local ok, posList = pcall(function()
            return JmdictSearch.posByID(id)
        end)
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

local function first_validated(group, list)
    -- Collection order inherits pairs() hash order from the collectors; sort a
    -- copy so the chosen lemma is deterministic across runs.
    local sorted = {}
    for _, candidate in ipairs(list) do
        table.insert(sorted, candidate)
    end
    table.sort(sorted)

    for _, candidate in ipairs(sorted) do
        if validates_as(group, candidate) then
            return candidate
        end
    end
    return nil
end

function Stemmer.getBestPlainForm(word)
    local results = Stemmer.getPlainForms(word)

    -- Dictionary-first: any validated candidate beats any guess. Irregulars
    -- are consulted first — that collector matches exact surfaces from a
    -- closed three-verb catalog (する/くる/ある), so its evidence outranks the
    -- suffix-derived guesses (e.g. しない must resolve to する, not to the
    -- rare-but-real godan 撓う whose conjunctive form is also しない).
    for _, group in ipairs({"irregular", "ichidan", "godan"}) do
        local validated = first_validated(group, results[group])
        if validated then
            return validated
        end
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

return Stemmer

