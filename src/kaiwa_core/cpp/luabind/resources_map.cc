#include <luabind/module_config.hh>
#define INCBIN_PREFIX lua_
#include "incbin.h"

INCBIN(ReadingAnnotations, "kaiwa_core/lua/reading_annotations.luac");

INCBIN(LuaUnit, "kaiwa_core/lua/luaunit/luaunit.luac");

INCBIN(UtfChars, "kaiwa_core/lua/morphology/utf_chars.luac");
INCBIN(TextNormalize, "kaiwa_core/lua/morphology/text_normalize.luac");
INCBIN(CharClasses, "kaiwa_core/lua/analysis/char_classes.luac");

INCBIN(Inflector, "kaiwa_core/lua/inflection/main.luac");
INCBIN(IchidanInflector, "kaiwa_core/lua/inflection/ichidan.luac");
INCBIN(GodanInflector, "kaiwa_core/lua/inflection/godan.luac");
INCBIN(IrregularInflector, "kaiwa_core/lua/inflection/irregular.luac");
INCBIN(IAdjectiveInflector, "kaiwa_core/lua/inflection/adjective_i.luac");
INCBIN(NaAdjectiveInflector, "kaiwa_core/lua/inflection/adjective_na.luac");
INCBIN(InflectionForms, "kaiwa_core/lua/inflection/forms.luac");
INCBIN(ConjugationTables, "kaiwa_core/lua/inflection/conjugation_tables.luac");
INCBIN(AdjectiveInflector, "kaiwa_core/lua/inflection/adjective.luac");
INCBIN(CopulaInflector, "kaiwa_core/lua/inflection/copula.luac");
INCBIN(AdverbInflector, "kaiwa_core/lua/inflection/adverb.luac");
INCBIN(Stemmer, "kaiwa_core/lua/inflection/stemmer.luac");

INCBIN(Deinflector, "kaiwa_core/lua/deinflection/main.luac");
INCBIN(JapaneseTransforms, "kaiwa_core/lua/deinflection/transforms_ja.luac");
INCBIN(Constructions, "kaiwa_core/lua/grammar/constructions.luac");
INCBIN(PartsOfSpeech, "kaiwa_core/lua/grammar/parts_of_speech.luac");
INCBIN(SpeechVoice, "kaiwa_core/lua/speech/voice.luac");
INCBIN(SentenceSearch, "kaiwa_core/lua/sentences/sentence_search.luac");

INCBIN(Lexicon, "kaiwa_core/lua/lexicon/main.luac");
INCBIN(LexiconParticles, "kaiwa_core/lua/lexicon/particles.luac");
INCBIN(LexiconNumerals, "kaiwa_core/lua/lexicon/numerals.luac");

const std::vector<std::string> modulesToPreload = {
    "LuaUnit",
    "UtfChars",
    "TextNormalize",
    "CharClasses",
    "Inflector",
    "IchidanInflector",
    "GodanInflector",
    "JapaneseTransforms",
    "Deinflector",
    "IrregularInflector",
    "Stemmer",
    "IAdjectiveInflector",
    "NaAdjectiveInflector",
    "AdjectiveInflector",
    "CopulaInflector",
    "AdverbInflector",
    "InflectionForms",
    "ConjugationTables",
    "Constructions",
    "PartsOfSpeech",
    "SpeechVoice",
    "Lexicon",
    "LexiconNumerals",
    "LexiconParticles",
    "SentenceSearch",
    "ReadingAnnotations",
};

const std::map<std::string, Resource, std::less<>> resourceMap = {
    {"ReadingAnnotations", {reinterpret_cast<const char *>(lua_ReadingAnnotationsData), lua_ReadingAnnotationsSize}},
    {"LuaUnit", {reinterpret_cast<const char *>(lua_LuaUnitData), lua_LuaUnitSize}},
    {"UtfChars", {reinterpret_cast<const char *>(lua_UtfCharsData), lua_UtfCharsSize}},
    {"TextNormalize", {reinterpret_cast<const char *>(lua_TextNormalizeData), lua_TextNormalizeSize}},
    {"CharClasses", {reinterpret_cast<const char *>(lua_CharClassesData), lua_CharClassesSize}},
    {"Inflector", {reinterpret_cast<const char *>(lua_InflectorData), lua_InflectorSize}},
    {"IchidanInflector", {reinterpret_cast<const char *>(lua_IchidanInflectorData), lua_IchidanInflectorSize}},
    {"GodanInflector", {reinterpret_cast<const char *>(lua_GodanInflectorData), lua_GodanInflectorSize}},
    {"IrregularInflector", {reinterpret_cast<const char *>(lua_IrregularInflectorData), lua_IrregularInflectorSize}},
    {"Stemmer", {reinterpret_cast<const char *>(lua_StemmerData), lua_StemmerSize}},
    {"Deinflector", {reinterpret_cast<const char *>(lua_DeinflectorData), lua_DeinflectorSize}},
    {"JapaneseTransforms", {reinterpret_cast<const char *>(lua_JapaneseTransformsData), lua_JapaneseTransformsSize}},
    {"IAdjectiveInflector", {reinterpret_cast<const char *>(lua_IAdjectiveInflectorData), lua_IAdjectiveInflectorSize}},
    {"NaAdjectiveInflector",
     {reinterpret_cast<const char *>(lua_NaAdjectiveInflectorData), lua_NaAdjectiveInflectorSize}},
    {"AdjectiveInflector", {reinterpret_cast<const char *>(lua_AdjectiveInflectorData), lua_AdjectiveInflectorSize}},
    {"CopulaInflector", {reinterpret_cast<const char *>(lua_CopulaInflectorData), lua_CopulaInflectorSize}},
    {"AdverbInflector", {reinterpret_cast<const char *>(lua_AdverbInflectorData), lua_AdverbInflectorSize}},
    {"InflectionForms", {reinterpret_cast<const char *>(lua_InflectionFormsData), lua_InflectionFormsSize}},
    {"ConjugationTables", {reinterpret_cast<const char *>(lua_ConjugationTablesData), lua_ConjugationTablesSize}},
    {"Constructions", {reinterpret_cast<const char *>(lua_ConstructionsData), lua_ConstructionsSize}},
    {"PartsOfSpeech", {reinterpret_cast<const char *>(lua_PartsOfSpeechData), lua_PartsOfSpeechSize}},
    {"SpeechVoice", {reinterpret_cast<const char *>(lua_SpeechVoiceData), lua_SpeechVoiceSize}},
    {"Lexicon", {reinterpret_cast<const char *>(lua_LexiconData), lua_LexiconSize}},
    {"LexiconNumerals", {reinterpret_cast<const char *>(lua_LexiconNumeralsData), lua_LexiconNumeralsSize}},
    {"LexiconParticles", {reinterpret_cast<const char *>(lua_LexiconParticlesData), lua_LexiconParticlesSize}},
    {"SentenceSearch", {reinterpret_cast<const char *>(lua_SentenceSearchData), lua_SentenceSearchSize}},
};