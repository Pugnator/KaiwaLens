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

namespace Notes
{
bool notesAddWord(const uint32_t jmid, int64_t userId);
bool notesRmWord(const uint32_t jmid, int64_t userId);
bool notesAddKanji(const uint32_t kanjiId, int64_t userId);
bool notesRmKanji(const uint32_t kanjiId, int64_t userId);
bool notesAddSentence(const uint32_t tatoebaId, int64_t userId);
bool notesRmSentence(const uint32_t tatoebaId, int64_t userId);
bool notesIsWordAdded(const uint32_t jmid, int64_t userId);
bool notesIsKanjiAdded(const uint32_t kanjiId, int64_t userId);
bool notesIsSentenceAdded(const uint32_t tatoebaId, int64_t userId);

void notesWordNotesListClear(int64_t userId);
void notesKanjiNotesListClear(int64_t userId);
void notesSentenceNotesListClear(int64_t userId);

bool notesExportWordList(int64_t userId, const std::string &filename);
bool notesExportKanjiList(int64_t userId, const std::string &filename);
bool notesExportSentenceList(int64_t userId, const std::string &filename);
bool notesImportWordList(int64_t userId, const std::string &filename);
bool notesImportKanjiList(int64_t userId, const std::string &filename);
bool notesImportSentenceList(int64_t userId, const std::string &filename);
std::vector<uint32_t> notesGetUserWordNotesList(int64_t userId);
std::vector<uint32_t> notesGetUserKanjiNotesList(int64_t userId);
std::vector<uint32_t> notesGetUserSentenceNotesList(int64_t userId);
} // namespace Notes

bool runScriptFromTextFile(const char *fileName);
namespace Settings
{
std::vector<std::string> getDictionaryNames();
std::vector<std::string> getDictionaryUrls(const std::string &dictionaryName);
bool isDictionaryEnabled(const std::string &dictionaryName);
void setDictionaryEnabled(const std::string &dictionaryName, bool enabled);
time_t getDictionaryLastUpdate(const std::string &dictionaryName);
bool setDictionaryLastUpdate(const std::string &dictionaryName, time_t updateTime);
std::string getRomanizationMode();
std::string getMainDatabasePath();
} // namespace Settings

// UnicodeConvert used to be re-declared here by hand, including a
// toUTF32(std::wstring) overload that was never defined anywhere — any call
// would have resolved to it and failed at link. Include the real header.
#include "nihongo/unicode_convert.hpp"

// Training::JlptTraining used to be a hand-copied class DEFINITION here —
// without the pimpl_ member the real class has. TUs including this header
// (the Lua training wrapper) computed sizeof from the member-less copy, so
// `new JlptTraining` under-allocated by a pointer and the real constructor
// wrote pimpl_ past the end of the block; the copy's trivial destructor then
// leaked the Impl on every delete. Same defect class as #261, worse payload
// (#301). Include the real header instead.
#include "nihongo/training/jlpt_training.hpp"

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