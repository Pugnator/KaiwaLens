local utf = require("UtfChars")
local utf8 = require("utf8")
local inflectors = require("Inflector")

local Stemmer = {}
Stemmer.__index = Stemmer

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
    return {list = {}, index = {}}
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
        table.insert(collection.list, {base = base, matches = matchedForm and {matchedForm}})
        collection.index[base] = #collection.list
    else
        local entry = collection.list[position]
        entry.matches = entry.matches or {}
        if matchedForm then
            table.insert(entry.matches, matchedForm)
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
                        catalog[base][value] = methodName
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

    local rawSuffixes = shallow_copy(inflectors.ichidan:getSuffixes())
    for methodName, suffix in pairs(rawSuffixes) do
        if suffix ~= nil and suffix ~= "" then
            suffixes[suffix] = suffixes[suffix] or {}
            table.insert(suffixes[suffix], methodName)
        end
    end

    return suffixes
end

local godan_samples = {
    "書く", -- く group
    "泳ぐ", -- ぐ group
    "話す", -- す group
    "待つ", -- つ group
    "死ぬ", -- ぬ group
    "遊ぶ", -- ぶ group
    "読む", -- む group
    "走る", -- る group
    "買う", -- う group
    "行く"  -- special く te/ta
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

local irregular_catalog = load_irregular_catalog()
local ichidan_suffix_catalog = build_ichidan_catalog()
local godan_suffix_catalog = build_godan_catalog()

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
        local base = stem .. "る"
        local instance = get_inflector_instance("ichidan", base)
        for _, descriptor in ipairs(descriptors) do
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

    local lastKana = utf.getPostfix(word)
    if contains_kana(word) and lastKana ~= "る" then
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
        local methodName = forms[word]
        if methodName then
            collection_add(collection, base, methodName)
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

function Stemmer.getBestPlainForm(word)
    local results = Stemmer.getPlainForms(word)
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

