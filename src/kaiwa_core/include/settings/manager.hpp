#pragma once
#include <string>
#include <vector>
#include <shared_mutex>
// YAML_CPP_STATIC_DEFINE used to be defined here on Windows. It tells
// yaml-cpp's generated export header "this library is static", so every symbol
// is emitted into each translation unit that includes it rather than imported
// from the DLL - and yaml-cpp is built SHARED here (yaml-cpp.dll on MSVC,
// libyaml-cpp.dll on MinGW). The define simply described the build wrongly.
//
// MinGW tolerates the duplication; MSVC does not, and reported a dozen
//   error LNK2005: ... already defined in manager.cc.obj
// against yaml-cpp's own import library. yaml-cpp defines the macro itself
// when it really is built static, so the right move is to say nothing (#381).
#include "yaml-cpp/yaml.h"
#include "kaiwa_api.hpp"

namespace Settings
{
KAIWA_API std::string getMainDatabasePath();
[[nodiscard]] KAIWA_API std::string getUserDatabasePath();

/**
 * @brief Point the corpus and user database at explicit paths (#370).
 *
 * The desktop derives both from the settings file and the install layout;
 * a host that owns its storage (a mobile shell handed a sandboxed data
 * directory, a test fixing a corpus) states them instead. Empty strings
 * restore the derived behaviour. Set before anything opens a database —
 * kaiwaCoreInit(KaiwaCoreConfig) is the intended caller.
 */
KAIWA_API void setDatabasePathOverrides(const std::string &corpusPath, const std::string &userDatabaseDir);

struct DictionaryEntry
{
    std::string name;
    std::vector<std::string> urls;
    // Initialised at declaration (#301): these are populated from parsed
    // YAML, and a config missing a key must read as "disabled, never
    // updated" rather than as whatever the stack held.
    bool enabled = false;
    time_t last_update = 0;
};

struct RomanizationEntry
{
    std::string mode;
};

struct AnkiFieldMapping
{
    std::string surface = "Expression";
    std::string reading = "Reading";
    std::string meaning = "Meaning";
    std::string exampleJa = "SentenceJa";
    std::string exampleEn = "SentenceEn";
};

struct AnkiGameSettings
{
    std::string sourceDeck;
    std::string sourceTag;
    int sessionLimit = 30;
    bool includeNew = true;
};

/// The one Anki configuration (owner's decision 2026-09-25, #393): the deck
/// and note type are `anki.save.deck` / `anki.save.model`, the pair Settings >
/// Flashcards edits, used by the card's Save, the library's defaults and the
/// game alike. There is no enable flag and no consent gate: Anki is contacted
/// only when the learner presses Save or opens the deck browser.
struct AnkiSettings
{
    std::string host = "127.0.0.1";
    int port = 8765;
    int timeoutMs = 5000;
    std::string deck = "KaiwaLens";
    std::string model = "Basic";
    std::string tagPrefix = "kaiwalens";
    bool autoTagJlpt = true;
    bool autoTagPos = false;
    AnkiFieldMapping fieldMapping;
    AnkiGameSettings game;
};

struct KotobaBattleSettings
{
    std::string wordSource = "dictionary"; // "anki" or "dictionary"
    std::string jlptFilter;                // "" = any, "N5".."N1"
    std::string deckFilter;                // "" = all decks
    int posFilter = 0;                     // 0=All, 1=Nouns, 2=Verbs, 3=Adj, 4=Adv
    bool excludeLoanWords = false;
    int wordLenMin = 2;
    int wordLenMax = 8;
    int minReviewCount = 0;
    int kanjiDuelPrompt = 0; // 0=mixed, 1=meaning, 2=reading (#350)
    int kanjiForgePlace = 0; // 0=pick, 1=place into slots, 2=recall (#352)
    int lessonFrom = 0;      // curriculum lesson scope (#353); 0 = open end
    int lessonTo = 0;
};

class KAIWA_API SettingsManager
{
  public:
    /// Process-wide settings.
    ///
    /// Threading: SAFE from any thread. Every accessor takes `configMutex`
    /// (shared for reads, unique for writes), so the OCR worker and the UI
    /// may both read and write without external locking (#301).
    ///
    /// Lifetime: function-local static, constructed on first use and
    /// destroyed at exit. Do not call during static destruction.
    static SettingsManager &get();

    DictionaryEntry getDictionarySettings(const std::string &dictionaryName) const;
    bool save();
    bool setDictionarySettings(const std::string &dictionaryName, const DictionaryEntry &entry);
    std::vector<DictionaryEntry> getDictionaries() const;
    RomanizationEntry getRomanizationSettings() const;
    int getLoggingLevelSettings() const;
    int getLoggingTypeSettings() const;
    int getConfigVersion() const;
    std::string getAppKey() const;
    std::string getAppDir() const;
    std::string getDictDir() const;
    std::string getDictFile() const;
    bool reloadFromFile(const std::string &path, bool createIfMissing = true);
    std::string getConfigPath() const;

    // Generic value accessors (dot-notation keys, e.g. "ocr.engine")
    std::string getString(const std::string &key, const std::string &defaultValue = "") const;
    /// A YAML sequence of scalars, empty when absent. A lone scalar counts
    /// as a one-element list.
    std::vector<std::string> getStringList(const std::string &key) const;
    int getInt(const std::string &key, int defaultValue = 0) const;
    bool getBool(const std::string &key, bool defaultValue = false) const;
    float getFloat(const std::string &key, float defaultValue = 0.f) const;

    // Generic value setters (dot-notation keys, e.g. "ocr.det_threshold")
    void setFloat(const std::string &key, float value);
    void setInt(const std::string &key, int value);
    /// The two that were missing. getString and getBool have been here since
    /// the generic accessors were added; anything that wanted to WRITE a
    /// string or a flag had to grow a typed accessor of its own, which is
    /// how a settings API ends up with forty methods.
    void setString(const std::string &key, const std::string &value);
    void setBool(const std::string &key, bool value);

    // Anki settings
    AnkiSettings getAnkiSettings() const;
    bool setAnkiSettings(const AnkiSettings &settings);

    /// Whether the user has accepted the dictionary data licences (#311).
    /// The corpus is downloaded, not bundled, and carries CC BY-SA / CC BY
    /// terms that the application's own MIT licence does not cover, so the
    /// terms are shown before anything is fetched.
    bool isDictionaryLicenceAccepted() const;
    void setDictionaryLicenceAccepted(bool accepted);

    /// UI theme: "light" (default) or "dark". A string rather than a bool
    /// because a third choice - following the OS - is a plausible next step,
    /// and a persisted `false` would be a poor place to grow one from.
    std::string getUiTheme() const;
    void setUiTheme(const std::string &theme);

    // KotobaBattle settings
    KotobaBattleSettings getKotobaBattleSettings() const;
    bool setKotobaBattleSettings(const KotobaBattleSettings &settings);

    /// Directory containing the running executable — the base for
    /// exe-relative resources (config file, models/). Public so consumers
    /// resolve resource paths the same way the settings file itself is
    /// resolved (issues #280/#281).
    std::string getRunningProcessDirectory() const;

  private:
    SettingsManager();

    SettingsManager(const SettingsManager &) = delete;
    SettingsManager &operator=(const SettingsManager &) = delete;
    SettingsManager(SettingsManager &&) = delete;
    SettingsManager &operator=(SettingsManager &&) = delete;

    std::string getInstallationPathFromRegistry(const std::string &appKey) const;
    bool loadConfigFromPath(const std::string &path, bool createIfMissing);

    YAML::Node config_;
    std::string configPath_;
    mutable std::shared_mutex configMutex;
    bool wasChanged = false;
};
} // namespace Settings