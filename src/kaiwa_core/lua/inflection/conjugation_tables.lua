--[[
    What a word's class is, which forms the analyzer generates for it, in
    which order and under which name, and what the word card calls the form
    it read (AGENTS.md: all language rules go through Lua).

    Until 2026-09-30 C++ held all of this. WordAnalyzer decided from the
    part of speech which words conjugate and which verb records to read,
    wrote the note that says a noun does not conjugate, built its rows by
    hand for verbs, adjectives and i-adjectives, and renamed them for the
    table ("plain past" is "past" for an adjective); the word card joined
    "polite", "negative" and "past" into the key of its bracket. C++ now
    reads the answers here, through classOf, rows and cardLabel, and holds
    no list of its own.

    The tables are checked when the module loads (check() below): every row
    names a form whose grammar is known, every class a part of speech maps
    to has both lists, every value is one the analyzer knows.
    tests/lua/test_conjugation_tables.lua proves each rule by a case;
    tests/cpp/grammar/tst_conjugation_tables.cc holds the analyzer to them.
]] local forms = require("InflectionForms")

local ConjugationTables = {}

--- The part of speech the analyzer reports -> the word's class. The first
--- entry whose `pos` is a substring of the lowercased name wins. "Adverb"
--- contains "verb", so the words that do not conjugate come first.
---   class      the rows the word conjugates by (rows below)
---   inflectors the backends that generate the forms, tried in order until
---              one takes the word: "ichidan", "godan" and "irregular" are
---              the verb classes; "any" tries the ichidan class, then the
---              godan one, for a verb whose class is unknown; "adjective"
---              dispatches between the i- and na-adjective classes
---   records    which of the stemmer's per-class records may name the form
---              of an inflected word (Stemmer.getPlainForms), in order
---   note       for a word that does not conjugate: what the analysis says
ConjugationTables.classes = {
    {pos = "noun", conjugates = false, note = "Nouns do not conjugate"},
    {pos = "particle", conjugates = false, note = "Particles do not conjugate"},
    {pos = "adverb", conjugates = false, note = "Adverbs do not conjugate"},
    {pos = "i-adjective", conjugates = true, class = "i_adjective", inflectors = {"adjective"}, records = {}},
    {pos = "adjective", conjugates = true, class = "adjective", inflectors = {"adjective"}, records = {}},
    -- A verb conjugates by the class the dictionary gave it. Until
    -- 2026-09-30 every verb went to "any", and the ichidan class takes any
    -- word in る: 分かる came out as 分かた, 死ぬ as 死た, する as すた.
    {pos = "ichidan", conjugates = true, class = "verb", inflectors = {"ichidan"}, records = {"ichidan"}},
    {pos = "godan", conjugates = true, class = "verb", inflectors = {"godan"}, records = {"godan"}},
    -- する, くる and their compounds; the irregular class refuses 来る in
    -- kanji, which is written like an ichidan verb (来た, 来ない).
    {pos = "irregular", conjugates = true, class = "verb", inflectors = {"irregular", "any"}, records = {"irregular"}},
    -- The class unknown (a UniDic compound, say): every record may answer;
    -- the base still has to be the validated dictionary form.
    {pos = "verb", conjugates = true, class = "verb", inflectors = {"any"}, records = {"ichidan", "godan", "irregular"}}
}

--- The backends C++ knows how to build, and the stemmer records it reads.
ConjugationTables.inflectors = {any = true, ichidan = true, godan = true, irregular = true, adjective = true}
ConjugationTables.recordKinds = {ichidan = true, godan = true, irregular = true}

--- The forms of each class, in order. A row names an inflector method; its
--- tense, polarity, formality and label come from inflection/forms.lua
--- unless the row gives its own (adverbialForm is an adjective's method,
--- and forms.lua lists the verb inflectors' only). `dictionary = true`: the
--- dictionary form itself, which needs no inflector.
---   detect  what an inflected word is compared against, first match wins
---           (WordAnalyzer, when the stemmer's own record names no form)
---   table   the conjugation table the grammar window shows; `label` there
---           is the row's name in the table
local adverbial = {
    method = "adverbialForm",
    tense = "present",
    polarity = "positive",
    formality = "plain",
    label = "adverbial"
}

ConjugationTables.classRows = {
    verb = {
        detect = {
            {method = "presentSimpleForm", dictionary = true},
            {method = "pastSimpleForm"},
            {method = "presentSimpleNegativeForm"},
            {method = "pastSimpleNegativeForm"},
            {method = "presentPoliteForm"},
            {method = "conjunctiveForm"}
        },
        table = {
            {method = "presentSimpleForm", dictionary = true},
            {method = "pastSimpleForm"},
            {method = "presentSimpleNegativeForm"},
            {method = "pastSimpleNegativeForm", label = "past negative"},
            {method = "presentPoliteForm"},
            {method = "conjunctiveForm"},
            {method = "potentialForm", label = "potential"},
            {method = "passiveForm", label = "passive"},
            {method = "causativeForm", label = "causative"}
        }
    },
    -- な-adjectives, and an adjective of no known kind.
    adjective = {
        detect = {
            {method = "presentSimpleForm", dictionary = true},
            {method = "pastSimpleForm"},
            {method = "presentSimpleNegativeForm"},
            {method = "pastSimpleNegativeForm"},
            {method = "presentPoliteForm"},
            {method = "conjunctiveForm"},
            adverbial
        },
        table = {
            {method = "presentSimpleForm", dictionary = true, label = "present"},
            {method = "pastSimpleForm", label = "past"},
            {method = "presentSimpleNegativeForm", label = "negative"},
            {method = "pastSimpleNegativeForm", label = "past negative"},
            {method = "presentPoliteForm"},
            {method = "conjunctiveForm"},
            -- 静かに. Until 2026-09-30 this row made the te-form again (静かで).
            adverbial
        }
    },
    i_adjective = {
        detect = {
            {method = "presentSimpleForm", dictionary = true},
            {method = "pastSimpleForm"},
            {method = "presentSimpleNegativeForm"},
            {method = "pastSimpleNegativeForm"},
            {method = "conjunctiveForm"},
            adverbial,
            {method = "presentPoliteForm"}
        },
        table = {
            {method = "presentSimpleForm", dictionary = true, label = "present"},
            {method = "pastSimpleForm", label = "past"},
            {method = "presentSimpleNegativeForm", label = "negative"},
            {method = "pastSimpleNegativeForm", label = "past negative"},
            {method = "conjunctiveForm"},
            adverbial
        }
    }
}

--- The bracket after the word on the card (spec 024, research R17 F9): the
--- parts of the grammar the form carries, joined in this order into one key
--- the interface translates as a whole phrase (card.inflection.polite_past),
--- since each language orders them its own way. With no part, the form's own
--- name (a grammar.term.* phrase), unless it has none or is only "plain".
ConjugationTables.card = {
    parts = {
        {field = "formality", value = "polite"},
        {field = "polarity", value = "negative"},
        {field = "tense", value = "past"}
    },
    separator = "_",
    unnamed = {[""] = true, plain = true}
}

local grammarValues = {
    tense = {present = true, past = true},
    polarity = {positive = true, negative = true},
    formality = {plain = true, polite = true}
}

--- A row with everything filled in: the grammar and label from forms.lua
--- where the row gives none. Nil and a reason when something is missing.
local function resolve(row)
    local form = forms[row.method] or {}
    local resolved = {method = row.method, dictionary = row.dictionary == true}
    for _, field in ipairs({"tense", "polarity", "formality", "label"}) do
        resolved[field] = row[field] or form[field]
        if type(resolved[field]) ~= "string" or resolved[field] == "" then
            return nil, string.format("%s has no %s", tostring(row.method), field)
        end
    end
    for field, known in pairs(grammarValues) do
        if not known[resolved[field]] then
            return nil, string.format("%s: unknown %s '%s'", row.method, field, resolved[field])
        end
    end
    return resolved
end

local resolvedRows = {}

--- The tables' own consistency, raised as an error when the module loads so
--- that a malformed entry never reaches the analyzer.
function ConjugationTables.check()
    local problems = {}
    local function problem(...)
        table.insert(problems, string.format(...))
    end
    local resolved = {}
    for className, lists in pairs(ConjugationTables.classRows) do
        resolved[className] = {}
        for _, purpose in ipairs({"detect", "table"}) do
            local list = lists[purpose]
            if type(list) ~= "table" or #list == 0 then
                problem("class %s has no %s rows", className, purpose)
            else
                resolved[className][purpose] = {}
                for index, row in ipairs(list) do
                    if type(row.method) ~= "string" or row.method == "" then
                        problem("class %s, %s row %d names no method", className, purpose, index)
                    else
                        local entry, why = resolve(row)
                        if entry then
                            table.insert(resolved[className][purpose], entry)
                        else
                            problem("class %s, %s row %d: %s", className, purpose, index, why)
                        end
                    end
                end
            end
        end
    end
    for index, entry in ipairs(ConjugationTables.classes) do
        if type(entry.pos) ~= "string" or entry.pos == "" or entry.pos ~= entry.pos:lower() then
            problem("classes[%d] needs a lowercase pos", index)
        elseif entry.conjugates == false then
            if type(entry.note) ~= "string" or entry.note == "" then
                problem("classes[%d] (%s) does not conjugate and says nothing about it", index, entry.pos)
            end
        elseif entry.conjugates == true then
            if not ConjugationTables.classRows[entry.class] then
                problem("classes[%d] (%s) names class '%s', which has no rows", index, entry.pos, tostring(entry.class))
            end
            if type(entry.inflectors) ~= "table" or #entry.inflectors == 0 then
                problem("classes[%d] (%s) names no inflector", index, entry.pos)
            else
                for _, name in ipairs(entry.inflectors) do
                    if not ConjugationTables.inflectors[name] then
                        problem("classes[%d] (%s) names inflector '%s'", index, entry.pos, tostring(name))
                    end
                end
            end
            if type(entry.records) ~= "table" then
                problem("classes[%d] (%s) has no records list", index, entry.pos)
            else
                for _, kind in ipairs(entry.records) do
                    if not ConjugationTables.recordKinds[kind] then
                        problem("classes[%d] (%s) names record '%s'", index, entry.pos, tostring(kind))
                    end
                end
            end
        else
            problem("classes[%d] (%s) does not say whether it conjugates", index, tostring(entry.pos))
        end
    end
    for index, part in ipairs(ConjugationTables.card.parts) do
        local known = grammarValues[part.field]
        if not known or not known[part.value] then
            problem("card part %d: %s = %s is not grammar the analyzer reports", index, tostring(part.field),
                tostring(part.value))
        end
    end
    if #problems > 0 then
        table.sort(problems)
        return false, problems
    end
    resolvedRows = resolved
    return true
end

do
    local ok, problems = ConjugationTables.check()
    if not ok then
        error("inflection/conjugation_tables.lua is malformed:\n  " .. table.concat(problems, "\n  "))
    end
end

--- The class entry for a part of speech, or an empty table when none
--- matches (Unknown, Prenominal, Interjection: no rows, and no note).
function ConjugationTables.classOf(pos)
    local lowered = type(pos) == "string" and pos:lower() or ""
    for _, entry in ipairs(ConjugationTables.classes) do
        if lowered:find(entry.pos, 1, true) then
            return entry
        end
    end
    return {}
end

--- The part of speech an entry conjugates by, from all its JMdict parts of
--- speech in order: the first whose class conjugates, as PartsOfSpeech
--- names it ("Godan verb"), or nil when none does (spec 032 T052). 勉強,
--- "noun" then "suru verb", conjugates as an irregular verb; 食べる,
--- "Ichidan verb" then "transitive verb", as an ichidan one.
function ConjugationTables.entryPos(posTexts)
    local PartsOfSpeech = require("PartsOfSpeech")
    for _, text in ipairs(posTexts or {}) do
        local label = PartsOfSpeech.fromJmdict(text)
        if ConjugationTables.classOf(label).conjugates then
            return label
        end
    end
    return nil
end

--- The rows of @p class for @p purpose ("detect" or "table"), each with its
--- method, label, tense, polarity, formality and whether it is the
--- dictionary form. Empty for a class or purpose that has none.
function ConjugationTables.rows(class, purpose)
    local lists = resolvedRows[class]
    return lists and lists[purpose] or {}
end

--- What the card calls a form: `family` "combination" with the parts'
--- key (polite_negative_past), "form" with the form's own name, or ""
--- when it gets no bracket.
function ConjugationTables.cardLabel(tense, polarity, formality, formType)
    local grammar = {tense = tense or "", polarity = polarity or "", formality = formality or ""}
    local parts = {}
    for _, part in ipairs(ConjugationTables.card.parts) do
        if grammar[part.field] == part.value then
            table.insert(parts, part.value)
        end
    end
    if #parts > 0 then
        return {family = "combination", key = table.concat(parts, ConjugationTables.card.separator)}
    end
    formType = formType or ""
    if not ConjugationTables.card.unnamed[formType] then
        return {family = "form", key = formType}
    end
    return {family = "", key = ""}
end

return ConjugationTables
