#pragma once
#include <memory>
#include <cstdint>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

#include "dict_search.hpp"
#include "search_request.hpp"
#include "kana_proc.hpp"
#include "nihongo/grammar/stemmer.hpp"

using ProgressCallback = std::function<void(int, const char *)>;

enum class SearchErrorCode
{
    KanjiNotFound = 99000
};

enum class WordOrder
{
    Tategaki,
    Yokogaki
};

enum class Mode
{
    ReadingOnly,
    JapaneseOnly,
    CyrOnly,
    LatOnly,
    Any
};

// DictManagement lives in dicts/dict_mgmt.hpp. It used to be re-declared here
// by hand, without the KAIWA_API export markers and with duplicated default
// arguments — so including both headers in the same TU was a hard error, and
// whichever declaration won depended on include order (same defect class as
// #261). Include the real header instead.
#include "dicts/dict_mgmt.hpp"

// Notes used to be re-declared here by hand, all 21 functions, without the
// KAIWA_API export markers that user_notes.hpp gives them. Same defect class
// as DictManagement above and as #261: two declarations of one function that
// disagree about linkage. GCC accepts it; MSVC rejects the pair outright
// ("redefinition; different linkage"), which is how it was found (#381).
// Include the real header instead.
#include "user_notes.hpp"

bool runScriptFromTextFile(const char *fileName);
// getMainDatabasePath() was declared here too, without KAIWA_API, while
// settings/manager.hpp declares it with - the same two-declarations-one-
// function defect as the Notes block above. The real header now supplies it.
#include "settings/manager.hpp"

namespace Settings
{
// These seven are declared ONLY here while being defined in
// settings/manager.cc WITH KAIWA_API - declaration and definition disagreeing
// about linkage, which GCC accepts and MSVC rejects outright. The markers
// below make the pair consistent.
//
// They belong in settings/manager.hpp beside the rest of the settings API;
// living in the umbrella header is how they came to disagree in the first
// place. Moving them is a settings-API change, not an MSVC one (#381).
KAIWA_API std::vector<std::string> getDictionaryNames();
KAIWA_API std::vector<std::string> getDictionaryUrls(const std::string &dictionaryName);
KAIWA_API bool isDictionaryEnabled(const std::string &dictionaryName);
KAIWA_API void setDictionaryEnabled(const std::string &dictionaryName, bool enabled);
KAIWA_API time_t getDictionaryLastUpdate(const std::string &dictionaryName);
KAIWA_API bool setDictionaryLastUpdate(const std::string &dictionaryName, time_t updateTime);
KAIWA_API std::string getRomanizationMode();
} // namespace Settings

// UnicodeConvert used to be re-declared here by hand, including a
// toUTF32(std::wstring) overload that was never defined anywhere — any call
// would have resolved to it and failed at link. Include the real header.
#include "nihongo/unicode_convert.hpp"

// Training::JlptTraining lived here (first as a hand-copied definition that
// under-allocated by a pointer — #301 — then as the real include). The whole
// chain went with the orphaned Lua training modules in #298: nothing outside
// the Lua wrapper ever called it, and the wrapper existed only for those
// modules. Git has it if it is ever wanted back.

// Issue #261: these declarations were previously hand-copied here with
// diverging enumerator values (Copula=2 vs the real 5) — an ODR violation
// that made the Lua-facing Copula constructor dispatch as IrregVerb.
// Include the real headers instead, exactly as this file already does for
// the stemmer.
#include "nihongo/grammar/inflector_base.hpp"
#include "nihongo/grammar/ichidan.hpp"
#include "nihongo/grammar/godan.hpp"
#include "nihongo/grammar/adjective.hpp"
#include "nihongo/grammar/adverb.hpp"
#include "nihongo/grammar/copula.hpp"