--[[
    The inflector methods and the grammar each one's form carries (spec 030,
    Phase 8; GRAMMAR-CPP-SWEEP 2026-09-29, finding 3).

    Every `*Form` method of the ichidan, godan and irregular inflectors has
    an entry: the tense, polarity and formality of the form it makes, and
    the label the interface shows. C++ (WordAnalyzer's conjugationFromStemmer)
    reads this table once through Stemmer.inflectionForms() and holds no
    copy of its own; before, it carried the same table as C++ and the two
    drifted. tests/lua/test_stemmer.lua holds the two lists to each other.

    The eight tense-grid labels and "te-form" are the legacy strings the
    interface translates (spec 001 data-model); they stay exactly as they are.
    `dictionary = true` marks the dictionary form itself: C++ asks this flag,
    not the wording of the label (AGENTS.md). `stem = true` marks the bare
    stem (し, 読み), which the card shows as itself (spec 030 T045).
]] return {
    presentSimpleForm = {tense = "present", polarity = "positive", formality = "plain", label = "dictionary form", dictionary = true},
    presentPoliteForm = {tense = "present", polarity = "positive", formality = "polite", label = "polite present"},
    presentSimpleNegativeForm = {tense = "present", polarity = "negative", formality = "plain", label = "plain negative"},
    presentNegativePoliteForm = {tense = "present", polarity = "negative", formality = "polite", label = "polite negative"},
    pastSimpleForm = {tense = "past", polarity = "positive", formality = "plain", label = "plain past"},
    pastPoliteForm = {tense = "past", polarity = "positive", formality = "polite", label = "polite past"},
    pastSimpleNegativeForm = {tense = "past", polarity = "negative", formality = "plain", label = "plain past negative"},
    pastNegativePoliteForm = {tense = "past", polarity = "negative", formality = "polite", label = "polite past negative"},
    conjunctiveForm = {tense = "present", polarity = "positive", formality = "plain", label = "te-form"},
    gerundForm = {tense = "present", polarity = "positive", formality = "plain", label = "te-form"},
    gerundNegativeForm = {tense = "present", polarity = "negative", formality = "plain", label = "negative te-form (～なくて)"},
    formalConjunctiveForm = {tense = "present", polarity = "positive", formality = "plain", label = "conjunctive stem (連用形)", stem = true},
    conditionalForm = {tense = "present", polarity = "positive", formality = "plain", label = "conditional (～ば)"},
    imperativeForm = {tense = "present", polarity = "positive", formality = "plain", label = "imperative"},
    imperativeNegativeForm = {tense = "present", polarity = "negative", formality = "plain", label = "negative imperative (～な)"},
    politeImperativeForm = {tense = "present", polarity = "positive", formality = "polite", label = "polite imperative (～なさい)"},
    imperativePoliteForm = {tense = "present", polarity = "positive", formality = "polite", label = "polite imperative (～なさい)"},
    volitionalSuggestiveForm = {tense = "present", polarity = "positive", formality = "plain", label = "volitional (～よう)"},
    potentialForm = {tense = "present", polarity = "positive", formality = "plain", label = "potential (～られる/～える)"},
    passiveForm = {tense = "present", polarity = "positive", formality = "plain", label = "passive (～られる/～れる)"},
    causativeForm = {tense = "present", polarity = "positive", formality = "plain", label = "causative (～させる/～せる)"},
    causativePassiveForm = {tense = "present", polarity = "positive", formality = "plain", label = "causative-passive (～させられる)"},
    desireForm = {tense = "present", polarity = "positive", formality = "plain", label = "desiderative (～たい)"},
    easeOfActionForm = {tense = "present", polarity = "positive", formality = "plain", label = "ease of action (～易い)"},
    difficultyOfActionForm = {tense = "present", polarity = "positive", formality = "plain", label = "difficulty of action (～難い)"},
    excessiveActionForm = {tense = "present", polarity = "positive", formality = "plain", label = "excessive (～過ぎる)"},
    simultaneousActionForm = {tense = "present", polarity = "positive", formality = "plain", label = "simultaneous (～ながら)"},
    presentContinuousForm = {tense = "present", polarity = "positive", formality = "plain", label = "progressive (～ている)"},
    presentContinuousNegativeForm = {tense = "present", polarity = "negative", formality = "plain", label = "negative progressive (～ていない)"},
    presentContinuousPoliteForm = {tense = "present", polarity = "positive", formality = "polite", label = "polite progressive (～ています)"},
    presentContinuousNegativePoliteForm = {tense = "present", polarity = "negative", formality = "polite", label = "polite negative progressive (～ていません)"},
    pastContinuousForm = {tense = "past", polarity = "positive", formality = "plain", label = "past progressive (～ていた)"},
    pastContinuousPoliteForm = {tense = "past", polarity = "positive", formality = "polite", label = "polite past progressive (～ていました)"},
    presentContinuousCasualForm = {tense = "present", polarity = "positive", formality = "plain", label = "progressive, contracted (～てる)"},
    presentContinuousPoliteCasualForm = {tense = "present", polarity = "positive", formality = "polite", label = "polite progressive, contracted (～てます)"},
    pastContinuousCasualForm = {tense = "past", polarity = "positive", formality = "plain", label = "past progressive, contracted (～てた)"},
    preparednessForm = {tense = "present", polarity = "positive", formality = "plain", label = "preparatory (～ておく)"},
    completedAndRemainsForm = {tense = "present", polarity = "positive", formality = "plain", label = "resultative (～てある)"},
    attemptForm = {tense = "present", polarity = "positive", formality = "plain", label = "attempt (～てみる)"},
    emphatizedCompletedForm = {tense = "present", polarity = "positive", formality = "plain", label = "completive (～てしまう)"},
    accidentalForm = {tense = "present", polarity = "positive", formality = "plain", label = "completive casual (～ちゃう)"},
    pastPresumptiveForm = {tense = "past", polarity = "positive", formality = "plain", label = "presumptive (～たらしい)"},
    -- The irregular inflector's own names for two forms above.
    negativeForm = {tense = "present", polarity = "negative", formality = "plain", label = "plain negative"},
    pastForm = {tense = "past", polarity = "positive", formality = "plain", label = "plain past"}
}
