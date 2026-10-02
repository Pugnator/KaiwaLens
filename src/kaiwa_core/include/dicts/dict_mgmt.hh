#pragma once

#include <cstddef>
#include <string>
#include <memory>
#include <vector>

#define USEKAIWALIBRARY
#include "kaiwa_api.hh"

#include <functional>
using ProgressCallback = std::function<void(int, const char *)>;

class BaseDictCompiler;
// UpdateResult lives with the compiler base class; declared here rather than
// including that header, which drags in libxml and SQLiteCpp for consumers
// that only want the management API.
enum class UpdateResult;

namespace DictManagement
{
std::string getFilePath(const std::string &url);
KAIWA_API bool updateOneDictionary(const std::string &dictName, bool force = false);
KAIWA_API std::vector<std::string> getAvailableDictionaryNames();

/**
 * @brief Whether the MeCab dictionary is missing but recoverable (#335).
 *
 * True only when fetching it would change something: the corpus already has
 * UniDic (so this is an install that predates #317 rather than a fresh one
 * still downloading), and <dict_dir>/unidic-mecab is absent or incomplete.
 * Callers use it to offer the download rather than to perform it — the
 * archive is large, and starting that unasked is not a courtesy.
 */
KAIWA_API bool meCabDictionaryFetchable();

/**
 * @brief Download the UniDic archive for its MeCab files alone (#335).
 *
 * The corpus database is never written — no table is created, dropped or
 * rewritten — so an install with a working corpus cannot lose it here, and
 * UniDic's last_update is left alone because the lexicon genuinely is still
 * current. (meCabDictionaryFetchable above does read it, to ask whether
 * UniDic is present at all.)
 *
 * @return true once the dicdir is complete, including when it already was.
 */
KAIWA_API bool fetchMeCabDictionary();

/**
 * @brief Write UniDic's joining tables into the corpus without re-importing
 * UniDic (spec 033): from the retained MeCab dictionary's matrix.bin when
 * there is one, else from the archive, downloaded for that file alone.
 * @return true once the tables are written.
 */
KAIWA_API bool deriveWordJoins();

/**
 * @brief Whether pitch-accent data is absent from a populated UniDic (#342).
 *
 * True for installs whose UniDic predates the accent columns (#341): the
 * date-based update check correctly reports "up to date" (abdbaec), so the
 * normal path will never fill them. The remedy is updateUniDic(force=true),
 * offered rather than started — it is a full archive download and an 879k-row
 * re-parse, and starting that unasked is not a courtesy (#335 precedent).
 *
 * False on a fresh install (its first import fills the columns itself), and
 * false when the check cannot run — unknown is not grounds to offer a
 * half-gigabyte download.
 */
KAIWA_API bool accentDataMissing();

/**
 * @brief What an update run actually did, per dictionary (issue #318).
 *
 * updateDatabases() returns true when nothing *failed*, which is not the same
 * as everything being installed: a dictionary that is disabled in settings, or
 * already current, also reports success. A caller that reads the bool as
 * "the corpus is complete now" is wrong, and the first-run screen was — it
 * announced "Dictionaries are ready" after a run that installed JMdict and
 * skipped the rest.
 *
 * The bool keeps its meaning (nothing failed). This says which dictionaries
 * were actually written, which were skipped and why, so callers that care
 * about completeness can ask instead of assuming.
 */
struct UpdateSummary
{
    bool ok = false;                         ///< No step failed or was cancelled.
    bool cancelled = false;                  ///< The run stopped at the user's request.
    std::vector<std::string> updated;        ///< Compiled and merged during this run.
    std::vector<std::string> alreadyCurrent; ///< Present and up to date; nothing to do.
    std::vector<std::string> disabled;       ///< Turned off in settings, deliberately skipped.
    std::vector<std::string> failed;         ///< Attempted and failed.

    /// True when nothing was skipped for any reason — the only honest basis
    /// for telling a user the corpus is complete.
    bool everythingInstalled() const
    {
        return ok && failed.empty() && disabled.empty();
    }
};

/// What updateDatabases() reports through its ProgressCallback is a TOKEN -
/// "dict.jmdict", "settings", "done" - never a sentence. The screen that
/// shows progress turns the token into a phrase in the learner's language
/// (spec 024, research R17 F11); a sentence made here could only ever be
/// English. describeProgress() is that English, for logs and the CLI.
KAIWA_API const char *describeProgress(const char *token);

/// Every token updateDatabases() can report, in the order it reports them.
KAIWA_API std::vector<std::string> progressTokens();

KAIWA_API bool updateDatabases(const ProgressCallback &progressCallback = nullptr);

/// As updateDatabases(), reporting what each dictionary actually did (#318).
KAIWA_API UpdateSummary updateDatabasesDetailed(const ProgressCallback &progressCallback = nullptr);
KAIWA_API void cancelUpdate();
KAIWA_API bool isUpdateCancelled();

/// Cancellation check cheap enough to sit inside a row loop.
///
/// The import loops run to millions of iterations, so the flag is read
/// every `stride` rows rather than every row. 512 bounds the wait at a few
/// milliseconds of work while costing one predictable branch - and the
/// point is responsiveness, not exactness: nobody can tell 512 rows from 1.
///
/// Callers are parse functions returning bool, where false means "roll the
/// transaction back", which is exactly the right thing to do on cancel.
inline bool cancelledDuringImport(std::size_t row, std::size_t stride = 512)
{
    return (row % stride) == 0 && isUpdateCancelled();
}
KAIWA_API bool reindexDatabases();
bool updateDictionary(BaseDictCompiler *compiler, bool forceUpdate = false);
/// As updateDictionary(), reporting the outcome instead of collapsing
/// "disabled" and "already current" into the same true as "installed" (#318).
UpdateResult updateDictionaryDetailed(BaseDictCompiler *compiler, bool forceUpdate = false);
KAIWA_API bool updateKanji(bool force = false);
KAIWA_API bool updateKanjiVG(bool force = false);
KAIWA_API bool updateJmDict(bool force = false);
KAIWA_API bool updateTatoebaDict(bool force = false);
KAIWA_API bool updateTatoebaAudio(bool force = false);
KAIWA_API bool updateJLPTdict();
KAIWA_API bool updateUniDic(bool force = false);
KAIWA_API bool updateWordNetSynonyms(bool force = false);

KAIWA_API bool removeDictionaries();

KAIWA_API bool isKanjiVGEmpty();
KAIWA_API bool isKanjiEmpty();
KAIWA_API bool isJmDictEmpty();
KAIWA_API bool isTatoebaDictEmpty();
KAIWA_API bool isTatoebaAudioEmpty();
KAIWA_API bool isJLPTdictEmpty();
KAIWA_API bool isUniDicEmpty();
KAIWA_API bool isWordNetSynonymsEmpty();
/// ConjugatedForms (spec 032 T052) holds no row, or is not in the corpus.
KAIWA_API bool isConjugationsEmpty();
} // namespace DictManagement