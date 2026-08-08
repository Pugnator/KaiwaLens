#include <luabind/module_config.hpp>
#define INCBIN_PREFIX lua_
#include "incbin.h"

INCBIN(LuaUnit, "kaiwa_core/lua/luaunit/luaunit.luac");
INCBIN(TableHelpers, "kaiwa_core/lua/training/helpers.luac");

INCBIN(DictManager, "kaiwa_core/lua/dictionary/manager.luac");
INCBIN(SearchRequest, "kaiwa_core/lua/dictionary/requests.luac");
INCBIN(UtfChars, "kaiwa_core/lua/morphology/utf_chars.luac");

INCBIN(Inflector, "kaiwa_core/lua/inflection/main.luac");
INCBIN(IchidanInflector, "kaiwa_core/lua/inflection/ichidan.luac");
INCBIN(GodanInflector, "kaiwa_core/lua/inflection/godan.luac");
INCBIN(IrregularInflector, "kaiwa_core/lua/inflection/irregular.luac");
INCBIN(IAdjectiveInflector, "kaiwa_core/lua/inflection/adjective_i.luac");
INCBIN(NaAdjectiveInflector, "kaiwa_core/lua/inflection/adjective_na.luac");
INCBIN(AdjectiveInflector, "kaiwa_core/lua/inflection/adjective.luac");
INCBIN(CopulaInflector, "kaiwa_core/lua/inflection/copula.luac");
INCBIN(AdverbInflector, "kaiwa_core/lua/inflection/adverb.luac");
INCBIN(Stemmer, "kaiwa_core/lua/inflection/stemmer.luac");
INCBIN(Vowels, "kaiwa_core/lua/inflection/vowels.luac");

INCBIN(Deinflector, "kaiwa_core/lua/deinflection/main.luac");
INCBIN(MayBePosDeinflector, "kaiwa_core/lua/deinflection/maybe_pos.luac");
INCBIN(JapaneseTransforms, "kaiwa_core/lua/deinflection/transforms_ja.luac");
INCBIN(Constructions, "kaiwa_core/lua/grammar/constructions.luac");

INCBIN(TrainingTranslation, "kaiwa_core/lua/training/training_translation.luac");
INCBIN(TrainingReading, "kaiwa_core/lua/training/training_reading.luac");
INCBIN(TrainingKana, "kaiwa_core/lua/training/training_kana.luac");
INCBIN(TrainingExamples, "kaiwa_core/lua/training/training_examples.luac");
INCBIN(TrainingNumeral, "kaiwa_core/lua/training/training_numeral.luac");
INCBIN(JlptTraining, "kaiwa_core/lua/training/main_logic.luac");

INCBIN(Lexicon, "kaiwa_core/lua/lexicon/main.luac");
INCBIN(LexiconPOS, "kaiwa_core/lua/lexicon/word_pos.luac");
INCBIN(LexiconNumerals, "kaiwa_core/lua/lexicon/numerals.luac");

const std::vector<std::string> modulesToPreload =
    {
        "LuaUnit",
        "DictManager",
        "UtfChars",
        "SearchRequest",
        "Inflector",
        "IchidanInflector",
        "GodanInflector",
        "JapaneseTransforms",
        "Deinflector",
        "MayBePosDeinflector",
        "IrregularInflector",
        "Stemmer",
        "IAdjectiveInflector",
        "NaAdjectiveInflector",
        "AdjectiveInflector",
        "CopulaInflector",
        "AdverbInflector",
        "Constructions",
        "Vowels",
        "JlptTraining",
        "TrainingExamples",
        "TrainingTranslation",
        "TrainingReading",
        "TrainingKana",
        "TrainingNumeral",
        "TableHelpers",
        "Lexicon",
        "LexiconPOS",
        "LexiconNumerals",
};

const std::map<std::string, Resource, std::less<>> resourceMap =
    {
        {"LuaUnit", {reinterpret_cast<const char *>(lua_LuaUnitData), lua_LuaUnitSize}},
        {"UtfChars", {reinterpret_cast<const char *>(lua_UtfCharsData), lua_UtfCharsSize}},
        {"DictManager", {reinterpret_cast<const char *>(lua_DictManagerData), lua_DictManagerSize}},
        {"SearchRequest", {reinterpret_cast<const char *>(lua_SearchRequestData), lua_SearchRequestSize}},
        {"Inflector", {reinterpret_cast<const char *>(lua_InflectorData), lua_InflectorSize}},
        {"IchidanInflector", {reinterpret_cast<const char *>(lua_IchidanInflectorData), lua_IchidanInflectorSize}},
        {"GodanInflector", {reinterpret_cast<const char *>(lua_GodanInflectorData), lua_GodanInflectorSize}},
        {"IrregularInflector", {reinterpret_cast<const char *>(lua_IrregularInflectorData), lua_IrregularInflectorSize}},
        {"Stemmer", {reinterpret_cast<const char *>(lua_StemmerData), lua_StemmerSize}},
        {"Deinflector", {reinterpret_cast<const char *>(lua_DeinflectorData), lua_DeinflectorSize}},
        {"MayBePosDeinflector", {reinterpret_cast<const char *>(lua_MayBePosDeinflectorData), lua_MayBePosDeinflectorSize}},
        {"JapaneseTransforms", {reinterpret_cast<const char *>(lua_JapaneseTransformsData), lua_JapaneseTransformsSize}},
        {"IAdjectiveInflector", {reinterpret_cast<const char *>(lua_IAdjectiveInflectorData), lua_IAdjectiveInflectorSize}},
        {"NaAdjectiveInflector", {reinterpret_cast<const char *>(lua_NaAdjectiveInflectorData), lua_NaAdjectiveInflectorSize}},
        {"AdjectiveInflector", {reinterpret_cast<const char *>(lua_AdjectiveInflectorData), lua_AdjectiveInflectorSize}},
        {"CopulaInflector", {reinterpret_cast<const char *>(lua_CopulaInflectorData), lua_CopulaInflectorSize}},
        {"AdverbInflector", {reinterpret_cast<const char *>(lua_AdverbInflectorData), lua_AdverbInflectorSize}},
        {"Constructions", {reinterpret_cast<const char *>(lua_ConstructionsData), lua_ConstructionsSize}},
        {"Vowels", {reinterpret_cast<const char *>(lua_VowelsData), lua_VowelsSize}},
        {"JlptTraining", {reinterpret_cast<const char *>(lua_JlptTrainingData), lua_JlptTrainingSize}},
        {"TableHelpers", {reinterpret_cast<const char *>(lua_TableHelpersData), lua_TableHelpersSize}},
        {"TrainingTranslation", {reinterpret_cast<const char *>(lua_TrainingTranslationData), lua_TrainingTranslationSize}},
        {"TrainingReading", {reinterpret_cast<const char *>(lua_TrainingReadingData), lua_TrainingReadingSize}},
        {"TrainingKana", {reinterpret_cast<const char *>(lua_TrainingKanaData), lua_TrainingKanaSize}},
        {"TrainingExamples", {reinterpret_cast<const char *>(lua_TrainingExamplesData), lua_TrainingExamplesSize}},
        {"TrainingNumeral", {reinterpret_cast<const char *>(lua_TrainingNumeralData), lua_TrainingNumeralSize}},
        {"Lexicon", {reinterpret_cast<const char *>(lua_LexiconData), lua_LexiconSize}},
        {"LexiconPOS", {reinterpret_cast<const char *>(lua_LexiconPOSData), lua_LexiconPOSSize}},
        {"LexiconNumerals", {reinterpret_cast<const char *>(lua_LexiconNumeralsData), lua_LexiconNumeralsSize}},
};