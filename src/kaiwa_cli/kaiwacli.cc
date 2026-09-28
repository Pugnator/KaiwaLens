#include "logger/log.hpp"
#include "kaiwalens.hpp"
#include "kaiwa_runtime.hpp"
#include "kaiwa/platform/fatal.hpp"
#include "kaiwa/platform/locations.hpp"
#include "kaiwa/platform/migration.hpp"
#include "nihongo/unicode_convert.hpp"
#include <iostream>
#include <algorithm>
#include <ranges>
#include "dict_search.hpp"
#include "learn_cli.hpp"
#include "proto_cli.hpp"
#include "nihongo/tokenizer.hpp"
#include "nihongo/tokenizer_dicts.hpp"
#include "nihongo/tokenizer_factory.hpp"
#include "nihongo/kanji_similarity.hpp"
#include "nihongo/grammar/lemmatizer.hpp"
#include "nihongo/grammar/unidic_lemmatizer_source.hpp"
#include "nihongo/grammar/stemmer.hpp"
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>
#include <chrono>
#include <CLI/CLI.hpp>
#include <nihongo/anki/ankiconnect_api.h>

using enum AcErrorCode;
using enum AcStatus;
using enum AcLogLevel;

// The YAML_CPP_STATIC_DEFINE that used to sit here is gone for the same
// reason it left settings/manager.hpp: yaml-cpp is built shared, and claiming
// otherwise duplicates its symbols into every translation unit (#381).
#include "settings/manager.hpp"
#include "update/model_updater.hpp"
#include "dicts/game_corpus.hpp"

#if ((defined(WIN32) || defined(__MINGW32__) || defined(__MINGW64__)))
#include <windows.h>

BOOL WINAPI ctrlCHandler(DWORD ctrlType)
{
    if (ctrlType == CTRL_C_EVENT)
    {
        /*
        LOG_DEBUG("OUCH, did you hit Ctrl-C?\n"
                  "Do you really want to quit? [y/n] ");

        auto c = getchar();
        if (c == 'y' || c == 'Y')
        {
          exit(0);
        }
        else
          return FALSE;

        getchar();
        return TRUE;
        */
        LOG_DEBUG("User pressed Ctrl-C.\n");
        exit(0);
    }
    return FALSE;
}
#endif

static int runCli(int argc, char *argv[])
{
    // KaiwaLens's own folders (spec 027 T008a): the CLI ships beside the
    // application and works on the same settings and databases. A build
    // tree names none, and everything stays beside the executable.
    Kaiwa::Platform::Locations::init("KaiwaLens");
    // The CLI can be the first thing to start after an update from the old
    // layout, so it moves the learner's files as the application would
    // (spec 027 T021), and says so on its own output.
    const auto moved = Kaiwa::Platform::Migration::runAtStart("KaiwaLens");
    const auto folders = Kaiwa::Platform::Locations::coreFolders();
    KaiwaCoreConfig coreConfig;
    coreConfig.configPath = folders.configFile;
    coreConfig.appDir = folders.appDir;
    coreConfig.resourcesDir = folders.resourcesDir;
    coreConfig.modelsDir = folders.modelsDir;
    coreConfig.stateDir = folders.stateDir;
    // Files still in the old install folder are used there (FR-008).
    coreConfig.corpusPath = folders.corpusPath;
    coreConfig.userDataDir = folders.userDataDir;
    kaiwaCoreInit(coreConfig); // explicit — loading the DLL no longer configures anything (#366)
    for (const auto &step : moved.steps)
    {
        std::cerr << step << "\n";
    }
    if (moved.announce)
    {
        std::cerr << "Your KaiwaLens files now live in " << folders.appDir << " and " << folders.configFile << "\n";
    }
    else if (!moved.finished)
    {
        std::cerr << moved.pending << " file(s) stay in the old install folder until the next start\n";
    }
    Log::get().configure(TraceType::console);
    Log::get().set_level(TraceSeverity::debug);
#if ((defined(WIN32) || defined(__MINGW32__) || defined(__MINGW64__)))
    if (!SetConsoleCtrlHandler(ctrlCHandler, TRUE))
    {
        LOG_DEBUG("Error setting Ctrl-C handler.\n");
    }
#endif

#ifdef KAIWA_DEBUG
    LOG_DEBUG("The tool is running in debug mode.\n");
#endif
    /*
    try
    {

      auto inflector = std::make_unique<Grammar::AnyInflector>("食べる")->createInflector();
      if (!inflector)
      {
        LOG_DEBUG("Failed to create inflector.\n");
        return 1;
      }

      inflector->presentNegative();
      inflector->pastPlain();
      inflector->presentNegative();
      inflector->presentPlain();
      inflector->pastPlain();
      inflector->pastNegative();
      inflector->presentNegativeContinous();
      inflector->presumptiveVolitional();
      inflector->pastPresumptive();
      inflector->passive();
      inflector->potential();
      inflector->causative();
      inflector->causativePassive();
      inflector->imperative();
      inflector->politeForm();
      inflector->desire();
      inflector->easyToDo();
      inflector->difficultyToDo();
      inflector->excessiveness();
      inflector->simultaneous();
      inflector->politeImparative();
      LOG_DEBUG("Result: {}\n", inflector->String());
    }
    catch (std::runtime_error &e)
    {
      LOG_DEBUG("Inflector failed: {}\n", e.what());
    }

    return 0;
    */

    CLI::App app{"Kaiwa_cli - Japanese language tool"};
    std::string luaScript, dictName, userInput, configOverride, tokenizeInput;
    std::string lemmaInput, morphInput;
    bool doUpdate = false, force = false;
    bool fetchMecabDic = false;
    std::string similarKanjiOut;
    bool findSentences = false;
    std::string sentenceKanji;
    uint32_t sentenceJlptFloor = 0;
    float sentenceKnownRatio = 0.0f;
    std::size_t sentenceLimit = 20;
    bool doUpdateModels = false;
    std::string modelsManifestUrl;
    bool tokenizeBidirectional = false, tokenizeFreqWeighted = false, tokenizeMorphRecheck = false;
    bool listDictionaries = false;
    std::string gameCorpusOut;
    std::string readerCorpusOut;
    int gameCorpusSentences = 12;
    std::string corpusManifestUrl;
    std::string corpusOverride;
    std::string fetchCorpusTo;
    bool toKatakana = false, toHiragana = false, toRomaji = false, toKiriji = false;

    app.add_option("--script", luaScript, "Run a Lua script from a file");
    app.add_option("--string", userInput, "Input string for conversion");
    app.add_flag("--katakana", toKatakana, "Convert input to katakana");
    app.add_flag("--hiragana", toHiragana, "Convert input to hiragana");
    app.add_flag("--romaji", toRomaji, "Convert input to romaji");
    app.add_flag("--kiriji", toKiriji, "Convert input to kiriji");
    app.add_flag("-u,--update", doUpdate, "Update databases");
    app.add_flag("--update-models", doUpdateModels, "Update OCR models from the bundle manifest");
    app.add_option("--models-manifest", modelsManifestUrl, "Override the OCR models manifest URL");
    app.add_option("--dict", dictName, "Input dictionary name to update");
    app.add_flag("-f,--force", force, "Force update");
    app.add_flag("--fetch-mecab-dic", fetchMecabDic,
                 "Download the UniDic archive for its MeCab tokenizer files only, without "
                 "touching the corpus");
    app.add_flag("--list-dicts", listDictionaries, "List available dictionaries and exit");
    app.add_option("--corpus", corpusOverride, "Use this corpus file instead of the configured one (#370)");
    app.add_option("--fetch-corpus,--fetch-game-corpus", fetchCorpusTo,
                   "Download a published corpus to this path (the same artifact the apps use)");
    app.add_option("--corpus-manifest", corpusManifestUrl,
                   "Which corpus --fetch-corpus downloads (default: the game corpus manifest)");
    app.add_option("--make-game-corpus", gameCorpusOut,
                   "Write a trimmed, game-only copy of the corpus to this path (#360)");
    app.add_option("--make-reader-corpus", readerCorpusOut,
                   "Write the reader's published corpus - everything, verified - to this path");
    app.add_option("--game-corpus-sentences", gameCorpusSentences,
                   "Sentences kept per word when making a game corpus (0 = all, default 12)");
    app.add_option("--config", configOverride, "Override configuration file path");
    app.add_option("--tokenize", tokenizeInput, "Tokenize a Japanese string into dictionary words");
    app.add_flag("--bidirectional", tokenizeBidirectional,
                 "Tokenize: run forward+backward and keep the cleaner result");
    app.add_flag("--frequency-weighted,--freq-weighted", tokenizeFreqWeighted,
                 "Tokenize: prefer higher-frequency words on ties");
    app.add_flag("--morph-recheck", tokenizeMorphRecheck,
                 "Tokenize: re-segment all-hiragana tokens before verb auxiliaries using UniDic");
    app.add_option("--similar-kanji-pack", similarKanjiOut,
                   "Generate a YAML pack of visually similar kanji (KanjiVG component overlap) to the given file");
    app.add_flag("--find-sentences", findSentences,
                 "Search Tatoeba example sentences by criteria (#138); combine with the options below");
    app.add_option("--containing", sentenceKanji, "Find sentences: every given character must appear");
    app.add_option("--jlpt-floor", sentenceJlptFloor,
                   "Find sentences: treat words of JLPT level >= N as known (5 = N5 only, 1 = everything listed)");
    app.add_option("--known-ratio", sentenceKnownRatio,
                   "Find sentences: minimum fraction of dictionary words that are known (0..1, needs --jlpt-floor)");
    app.add_option("--max-results", sentenceLimit, "Find sentences: stop after this many matches (default 20)");
    app.add_option("--lemma", lemmaInput, "Lemmatize a single Japanese word (UniDic surface → dictionary form)");
    app.add_option("--morph", morphInput, "Morpheme-segment and lemmatize a Japanese phrase");

    // ──────── Anki subcommand ────────
    auto *ankiCmd = app.add_subcommand("anki", "AnkiConnect integration commands");
    ankiCmd->require_subcommand(1);

    std::string ankiDbPath =
        (std::filesystem::path(Settings::getMainDatabasePath()).parent_path() / "ankiconnect.db3").string();
    ankiCmd->add_option("--db", ankiDbPath, "AnkiConnect database path");

    // anki check
    auto *ankiCheck = ankiCmd->add_subcommand("check", "Check AnkiConnect connection");

    // anki decks
    auto *ankiDecks = ankiCmd->add_subcommand("decks", "List available Anki decks");

    // anki models
    auto *ankiModels = ankiCmd->add_subcommand("models", "List available note types");

    // anki fields <model>
    std::string ankiModelName;
    auto *ankiFields = ankiCmd->add_subcommand("fields", "List fields for a note type");
    ankiFields->add_option("model", ankiModelName, "Note type name")->required();

    // anki import [--query Q] [--limit N]
    std::string ankiImportQuery;
    int ankiImportLimit = 0;
    auto *ankiImport = ankiCmd->add_subcommand("import", "Import due items from Anki");
    ankiImport->add_option("--query,-q", ankiImportQuery, "Anki search query (default: is:due)");
    ankiImport->add_option("--limit,-n", ankiImportLimit, "Max items to import (0 = all)");

    // anki add <surface> [--reading R] [--meaning M] [--deck D] [--model M]
    std::string ankiAddSurface, ankiAddReading, ankiAddMeaning, ankiAddDeck, ankiAddModel, ankiAddTags;
    auto *ankiAdd = ankiCmd->add_subcommand("add", "Add a note to Anki");
    ankiAdd->add_option("surface", ankiAddSurface, "Expression to add")->required();
    ankiAdd->add_option("--reading,-r", ankiAddReading, "Reading");
    ankiAdd->add_option("--meaning,-m", ankiAddMeaning, "Meaning");
    ankiAdd->add_option("--deck,-d", ankiAddDeck, "Target deck");
    ankiAdd->add_option("--model", ankiAddModel, "Note type");
    ankiAdd->add_option("--tags,-t", ankiAddTags, "Space-separated tags");

    // anki status
    auto *ankiStatus = ankiCmd->add_subcommand("status", "Show local DB stats");

    // anki card <id>
    int64_t ankiCardId = 0;
    auto *ankiCard = ankiCmd->add_subcommand("card", "Get a study item by local DB ID");
    ankiCard->add_option("id", ankiCardId, "Local DB row ID")->required();

    // anki create-deck <name>
    std::string ankiNewDeckName;
    auto *ankiCreateDeck = ankiCmd->add_subcommand("create-deck", "Create a new deck in Anki");
    ankiCreateDeck->add_option("name", ankiNewDeckName, "Deck name (use :: for nesting)")->required();

    // ── proto: the card-game prototype lab (GAME_RESEARCH/) ─────────────
    // Headless on purpose. These are experiments that exist to answer the
    // questions in GAME_RESEARCH/FINALISTS.md before any of them costs a UI.
    std::string protoGame = "scopa";
    int protoSeed = 1;
    int protoPlayers = 2;
    int protoWorld = 48;
    int protoFreq = 800;
    int protoAuto = 0;
    int protoDegree = 8;
    auto *protoCmd = app.add_subcommand("proto", "Play a card-game prototype (GAME_RESEARCH)");
    protoCmd->add_option("game", protoGame, "scopa | gofish | trick | claim | blind");
    protoCmd->add_option("--seed", protoSeed, "Deal seed (same seed = same deal)");
    protoCmd->add_option("--players,-p", protoPlayers, "Seats, including you");
    protoCmd->add_option("--world", protoWorld, "Kanji in the world (deck size)");
    protoCmd->add_option("--freq", protoFreq, "Keep kanji at or under this frequency rank (0 = all)");
    protoCmd->add_option("--degree", protoDegree,
                         "Thin the world to this average compound degree (0 = leave it dense)");
    protoCmd->add_option("--auto", protoAuto, "Bot self-play this many games and print statistics");

    // ── learn: a day's run of new words (acquisition, not review) ────────
    // Headless for the same reason as proto: the question is whether meeting
    // a word next to a kanji you hold, inside a sentence, and guessing it
    // before the reveal, is worth a screen. The terminal answers that.
    std::string learnLevels = "N5";
    int learnCount = 30;
    int learnSeed = 0;
    // Relative to where the command runs, as a file named on a command line
    // is: not the application's own learn_progress.txt (Data), which a test
    // run from the build tree would otherwise overwrite (spec 027 T018).
    std::string learnProgress = "learn_progress.txt";
    int learnAuto = 0;
    auto *learnCmd = app.add_subcommand("learn", "Meet a day's batch of new JLPT words");
    learnCmd->add_option("--level,-l", learnLevels, "N5 | 5,4,3 (tried in that order)");
    learnCmd->add_option("--count,-n", learnCount, "Words per day");
    learnCmd->add_option("--seed", learnSeed, "Deal seed (0 = derived from progress)");
    learnCmd->add_option("--progress", learnProgress, "File of words met so far");
    learnCmd->add_option("--auto", learnAuto, "Simulate this many days and print how the ordering did");

    CLI11_PARSE(app, argc, argv);

    if (!configOverride.empty())
    {
        std::filesystem::path overridePath(reinterpret_cast<const char8_t *>(configOverride.c_str()));
        if (!std::filesystem::exists(overridePath))
        {
            LOG_DEBUG("Configuration override '{}' not found.\n", overridePath.string());
            std::cerr << "Configuration file '" << overridePath.string() << "' not found." << std::endl;
            return 1;
        }

        if (!Settings::SettingsManager::get().reloadFromFile(overridePath.string(), false))
        {
            std::cerr << "Failed to load configuration file '" << overridePath.string() << "'." << std::endl;
            return 1;
        }
    }

    // After the config so it wins over it: point every lookup at one file
    // (#370). Inspecting a game corpus, or any corpus that is not the
    // installed one, needs no settings surgery.
    if (!corpusOverride.empty())
    {
        if (!std::filesystem::exists(corpusOverride))
        {
            std::cerr << "Corpus '" << corpusOverride << "' not found." << std::endl;
            return 1;
        }
        Settings::setDatabasePathOverrides(corpusOverride, "");
    }

    // ──────── Daily run ────────
    if (learnCmd->parsed())
    {
        return runLearn(learnLevels, learnCount, static_cast<uint32_t>(learnSeed), learnProgress, learnAuto);
    }

    // ──────── Prototype lab ────────
    if (protoCmd->parsed())
    {
        return runProtoLab(protoGame, static_cast<uint32_t>(protoSeed), protoPlayers, protoWorld, protoFreq, protoAuto,
                           protoDegree);
    }

    // ──────── Anki subcommand handlers ────────
    if (ankiCmd->parsed())
    {
        AcHandle anki = ac_create(ankiDbPath.c_str());
        if (!anki)
        {
            std::cerr << "Error: Failed to create AnkiConnect context (db: " << ankiDbPath << ")" << std::endl;
            return 1;
        }

        // Wire a simple log callback so operations print diagnostics
        ac_set_log_callback(
            anki,
            [](int level, const char *msg, void *)
            {
                const char *tag = "???";
                switch (static_cast<AcLogLevel>(level))
                {
                case AC_LOG_ERROR:
                    tag = "ERR";
                    break;
                case AC_LOG_WARN:
                    tag = "WRN";
                    break;
                case AC_LOG_INFO:
                    tag = "INF";
                    break;
                case AC_LOG_DEBUG:
                    tag = "DBG";
                    break;
                }
                std::cerr << "[anki:" << tag << "] " << msg << std::endl;
            },
            nullptr);

        int exitCode = 0;

        if (ankiCheck->parsed())
        {
            std::cout << "Checking AnkiConnect connection..." << std::endl;
            AcStatus status = ac_check_connection(anki);
            int ver = ac_get_version(anki);

            switch (status)
            {
            case AC_STATUS_CONNECTED:
                std::cout << "Connected (AnkiConnect v" << ver << ")" << std::endl;
                break;
            case AC_STATUS_DISCONNECTED:
                std::cout << "Disconnected — is Anki running with AnkiConnect installed?" << std::endl;
                exitCode = 1;
                break;
            case AC_STATUS_VERSION_MISMATCH:
                std::cout << "Version mismatch (v" << ver << "). Need AnkiConnect v6+." << std::endl;
                exitCode = 1;
                break;
            default:
                std::cout << "Unknown status." << std::endl;
                exitCode = 1;
                break;
            }
        }
        else if (ankiDecks->parsed())
        {
            char **names = nullptr;
            int count = ac_get_deck_names(anki, &names);
            bool fromCache = false;
            if (count < 0)
            {
                // Anki is not answering. The imported cards still name their
                // decks, and that is what the game filters on, so report
                // those rather than nothing.
                count = ac_get_cached_deck_names(anki, &names);
                fromCache = count > 0;
            }
            if (count < 0)
            {
                std::cerr << "Error: Could not fetch deck names. Is Anki running?" << std::endl;
                exitCode = 1;
            }
            else if (count == 0)
            {
                std::cout << "No decks found." << std::endl;
            }
            else
            {
                std::cout << "Decks (" << count << ")"
                          << (fromCache ? ", from the local cache — Anki not reachable" : "") << ":" << std::endl;
                for (int i = 0; i < count; ++i)
                {
                    std::cout << "  " << (i + 1) << ". " << names[i] << std::endl;
                }
                ac_free_strings(names, count);
            }
        }
        else if (ankiModels->parsed())
        {
            char **names = nullptr;
            int count = ac_get_model_names(anki, &names);
            if (count < 0)
            {
                std::cerr << "Error: Could not fetch model names. Is Anki running?" << std::endl;
                exitCode = 1;
            }
            else if (count == 0)
            {
                std::cout << "No models found." << std::endl;
            }
            else
            {
                std::cout << "Models (" << count << "):" << std::endl;
                for (int i = 0; i < count; ++i)
                {
                    std::cout << "  " << (i + 1) << ". " << names[i] << std::endl;
                }
                ac_free_strings(names, count);
            }
        }
        else if (ankiFields->parsed())
        {
            char **fields = nullptr;
            int count = ac_get_model_fields(anki, ankiModelName.c_str(), &fields);
            if (count < 0)
            {
                std::cerr << "Error: Could not fetch fields for \"" << ankiModelName << "\". Is Anki running?"
                          << std::endl;
                exitCode = 1;
            }
            else if (count == 0)
            {
                std::cout << "No fields found for \"" << ankiModelName << "\"." << std::endl;
            }
            else
            {
                std::cout << "Fields for \"" << ankiModelName << "\" (" << count << "):" << std::endl;
                for (int i = 0; i < count; ++i)
                {
                    std::cout << "  " << (i + 1) << ". " << fields[i] << std::endl;
                }
                ac_free_strings(fields, count);
            }
        }
        else if (ankiImport->parsed())
        {
            // Wire progress callback for import
            ac_set_progress_callback(
                anki, [](int pct, const char * /*stage*/, const char *msg, void *)
                { std::cout << "\r[" << pct << "%] " << msg << std::flush; }, nullptr);

            const char *q = ankiImportQuery.empty() ? nullptr : ankiImportQuery.c_str();
            AcErrorCode err = ac_import_due(anki, q, ankiImportLimit);
            if (err == AC_ERR_BUSY)
            {
                std::cerr << "Error: Another operation is already in progress." << std::endl;
                exitCode = 1;
            }
            else if (err != AC_OK)
            {
                std::cerr << "Error: Failed to start import (code " << static_cast<int>(err) << ")." << std::endl;
                exitCode = 1;
            }
            else
            {
                // Wait for async completion
                while (ac_is_busy(anki))
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }

                std::cout << std::endl;
                AcResult result = ac_get_last_result(anki);
                if (result.error_code == AC_OK)
                {
                    std::cout << "Imported " << result.count << " items." << std::endl;
                }
                else
                {
                    std::cerr << "Import failed (code " << static_cast<int>(result.error_code)
                              << "): " << ac_get_last_error(anki) << std::endl;
                    exitCode = 1;
                }
            }
        }
        else if (ankiAdd->parsed())
        {
            ac_set_progress_callback(
                anki, [](int, const char *, const char *msg, void *) { std::cout << msg << std::endl; }, nullptr);

            AcNoteFields note{};
            note.surface = ankiAddSurface.c_str();
            note.reading = ankiAddReading.empty() ? nullptr : ankiAddReading.c_str();
            note.meaning = ankiAddMeaning.empty() ? nullptr : ankiAddMeaning.c_str();
            note.deck = ankiAddDeck.empty() ? nullptr : ankiAddDeck.c_str();
            note.model = ankiAddModel.empty() ? nullptr : ankiAddModel.c_str();
            note.tags = ankiAddTags.empty() ? nullptr : ankiAddTags.c_str();
            note.example_ja = nullptr;
            note.example_en = nullptr;

            AcErrorCode err = ac_add_note(anki, &note);
            if (err == AC_ERR_BUSY)
            {
                std::cerr << "Error: Another operation is already in progress." << std::endl;
                exitCode = 1;
            }
            else if (err != AC_OK)
            {
                std::cerr << "Error: Failed to enqueue add-note (code " << static_cast<int>(err) << ")." << std::endl;
                exitCode = 1;
            }
            else
            {
                while (ac_is_busy(anki))
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }

                AcResult result = ac_get_last_result(anki);
                if (result.error_code == AC_OK)
                {
                    std::cout << "Added note (ID: " << result.note_id << ")." << std::endl;
                }
                else if (result.error_code == AC_ERR_DUPLICATE)
                {
                    std::cout << "Already in Anki (duplicate)." << std::endl;
                }
                else
                {
                    std::cerr << "Add failed (code " << static_cast<int>(result.error_code)
                              << "): " << ac_get_last_error(anki) << std::endl;
                    exitCode = 1;
                }
            }
        }
        else if (ankiStatus->parsed())
        {
            int total = ac_get_item_count(anki, nullptr);
            std::cout << "Local DB: " << ankiDbPath << std::endl;
            std::cout << "Total study items: " << total << std::endl;

            // Try to check connection too
            AcStatus status = ac_check_connection(anki);
            int ver = ac_get_version(anki);
            std::cout << "Connection: ";
            if (status == AC_STATUS_CONNECTED)
            {
                std::cout << "Connected (v" << ver << ")" << std::endl;
            }
            else if (status == AC_STATUS_DISCONNECTED)
            {
                std::cout << "Disconnected" << std::endl;
            }
            else if (status == AC_STATUS_VERSION_MISMATCH)
            {
                std::cout << "Version mismatch (v" << ver << ")" << std::endl;
            }
            else
            {
                std::cout << "Unknown" << std::endl;
            }
        }
        else if (ankiCard->parsed())
        {
            AcStudyItem *item = ac_get_item(anki, ankiCardId);
            if (!item)
            {
                std::cerr << "No item found with ID " << ankiCardId << std::endl;
                exitCode = 1;
            }
            else
            {
                std::cout << "ID:       " << item->local_id << std::endl;
                std::cout << "Surface:  " << (item->surface ? item->surface : "") << std::endl;
                std::cout << "Reading:  " << (item->reading ? item->reading : "") << std::endl;
                std::cout << "Meaning:  " << (item->meaning ? item->meaning : "") << std::endl;
                if (item->example_ja)
                {
                    std::cout << "例文(JP): " << item->example_ja << std::endl;
                }
                if (item->example_en)
                {
                    std::cout << "例文(EN): " << item->example_en << std::endl;
                }
                if (item->tags)
                {
                    std::cout << "Tags:     " << item->tags << std::endl;
                }
                if (item->deck)
                {
                    std::cout << "Deck:     " << item->deck << std::endl;
                }
                if (item->model)
                {
                    std::cout << "Model:    " << item->model << std::endl;
                }
                if (item->jlpt_level)
                {
                    std::cout << "JLPT:     " << item->jlpt_level << std::endl;
                }
                if (item->anki_note_id)
                {
                    std::cout << "Anki ID:  " << item->anki_note_id << std::endl;
                }
                ac_free_item(item);
            }
        }
        else if (ankiCreateDeck->parsed())
        {
            int ok = ac_create_deck(anki, ankiNewDeckName.c_str());
            if (ok)
            {
                std::cout << "Deck \"" << ankiNewDeckName << "\" created (or already exists)." << std::endl;
            }
            else
            {
                std::cerr << "Failed to create deck \"" << ankiNewDeckName << "\". Is Anki running?" << std::endl;
                exitCode = 1;
            }
        }

        ac_destroy(anki);
        return exitCode;
    }

    if (listDictionaries)
    {
        auto dictionaries = DictManagement::getAvailableDictionaryNames();
        if (dictionaries.empty())
        {
            std::cout << "No dictionaries are currently configured." << std::endl;
        }
        else
        {
            std::cout << "Available dictionaries:" << std::endl;
            for (const auto &name : dictionaries)
            {
                std::cout << "  - " << name << std::endl;
            }
        }
        return 0;
    }

    if (doUpdateModels)
    {
        // Runtime OCR model update (#281): manifest-driven download + verify +
        // atomic swap into <models dir>/ppocr (beside the executable on Windows).
        const auto &settingsManager = Settings::SettingsManager::get();
        const std::string manifestUrl =
            !modelsManifestUrl.empty()
                ? modelsManifestUrl
                : settingsManager.getString("ocr.models.manifest_url", "https://kaiwalens.org/update/models.json");
        const std::string modelsDir = Settings::getModelsDir() + "/ppocr";

        std::string message;
        const auto status = Update::updateModels(manifestUrl, modelsDir, message);
        std::cout << message << std::endl;
        return (status == Update::ModelUpdateStatus::Updated || status == Update::ModelUpdateStatus::UpToDate) ? 0 : 1;
    }

    if (findSentences)
    {
        // Sentence search by criteria (#138). Two criteria the corpus can
        // answer without a product decision: kanji containment, and "how much
        // of this will a learner at JLPT level N recognise" — with known
        // defined as listed in the JLPT table at the floor level or easier.
        // Deliberately a CLI surface first: the GUI home for this is the
        // redesigned card/window work in #338, and criteria are cheaper to
        // iterate on here than behind a layout.
        try
        {
            auto search = std::make_unique<Search::DictSearch>();
            SQLite::Database db(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);

            // JLPT word -> level, loaded once. Eight thousand rows; a query
            // per token over thousands of sentences would be the slow way.
            std::map<std::string, uint32_t> jlptLevel;
            {
                SQLite::Statement q(db, "SELECT word, level FROM JLPT;");
                while (q.executeStep())
                {
                    jlptLevel[q.getColumn(0).getString()] = static_cast<uint32_t>(q.getColumn(1).getInt());
                }
            }

            const bool useRatio = sentenceKnownRatio > 0.0f;
            if (useRatio && sentenceJlptFloor == 0)
            {
                std::cerr << "--known-ratio needs --jlpt-floor to say what counts as known." << std::endl;
                return 1;
            }

            std::string sql = "SELECT ID, example FROM TatoebaJPNExamples";
            // Kanji containment in SQL so the scan only tokenizes candidates.
            std::vector<std::string> likes;
            for (const char32_t cp : UnicodeConvert::detail::utf8ToUtf32(sentenceKanji))
            {
                likes.push_back(UnicodeConvert::toUTF8(std::u32string(1, cp)));
            }
            for (std::size_t i = 0; i < likes.size(); ++i)
            {
                sql += (i == 0 ? " WHERE" : " AND");
                sql += " example LIKE '%' || ? || '%'";
            }
            SQLite::Statement q(db, sql);
            for (std::size_t i = 0; i < likes.size(); ++i)
            {
                q.bind(static_cast<int>(i + 1), likes[i]);
            }

            Tokenizer::JMDictTokenizerDict tokDict(search->jmdict.get());
            Tokenizer::Options opts;
            opts.morph_recheck = search->unidict && !DictManagement::isUniDicEmpty();
            Grammar::UniDicLemmatizerSource morphSrc(search->unidict.get());
            const auto tk = Tokenizer::makeTokenizer(tokDict, opts, opts.morph_recheck ? &morphSrc : nullptr);

            std::size_t shown = 0;
            std::size_t scanned = 0;
            while (q.executeStep() && shown < sentenceLimit)
            {
                const std::string sentence = q.getColumn(1).getString();
                ++scanned;
                float ratio = -1.0f;
                if (useRatio)
                {
                    // Known = the token or its dictionary form is in the JLPT
                    // table at the floor or an easier level. Tokens with no
                    // JLPT listing at all count as unknown — for a learner
                    // that is what they are.
                    std::size_t words = 0;
                    std::size_t known = 0;
                    for (const auto &tok : tk->tokenize(sentence))
                    {
                        if (!tok.known)
                        {
                            continue; // punctuation, numbers, OOV noise
                        }
                        ++words;
                        const auto it = jlptLevel.find(tok.text);
                        if (it != jlptLevel.end() && it->second >= sentenceJlptFloor)
                        {
                            ++known;
                        }
                    }
                    if (words == 0)
                    {
                        continue;
                    }
                    ratio = static_cast<float>(known) / static_cast<float>(words);
                    if (ratio < sentenceKnownRatio)
                    {
                        continue;
                    }
                }
                if (ratio >= 0.0f)
                {
                    std::printf("[%3.0f%%] %s\n", static_cast<double>(ratio * 100.0f), sentence.c_str());
                }
                else
                {
                    std::printf("%s\n", sentence.c_str());
                }
                ++shown;
            }
            std::cout << shown << " sentence(s) of " << scanned << " scanned." << std::endl;
            return 0;
        }
        catch (const std::exception &e)
        {
            std::cerr << "Sentence search failed: " << e.what() << std::endl;
            return 1;
        }
    }

    if (!similarKanjiOut.empty())
    {
        // Similar-kanji pack generator (#176). Offline batch tool: walks the
        // KanjiVG decomposition of every kanji, scores component overlap
        // (kanjiSimilarity), and writes the neighbourhoods as YAML. Brute
        // force over ~7k kanji is a couple of minutes nobody waits on
        // interactively; determinism matters more, so ties are broken by
        // codepoint and two runs emit identical files.
        try
        {
            auto search = std::make_unique<Search::DictSearch>();
            SQLite::Database db(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);

            // Decompositions: every group row of a kanji is one component;
            // the row whose element is the kanji itself is the whole, not a
            // part, and one such instance is skipped.
            std::map<uint32_t, Nihongo::KanjiComponents> byCp;
            {
                SQLite::Statement q(db, "SELECT groupID, element FROM KanjiVG_group WHERE element != '';");
                while (q.executeStep())
                {
                    const std::string gid = q.getColumn(0).getString();
                    const std::string element = q.getColumn(1).getString();
                    const auto cp = static_cast<uint32_t>(std::strtoul(gid.c_str(), nullptr, 16));
                    if (cp == 0)
                    {
                        continue;
                    }
                    auto &entry = byCp[cp];
                    entry.codepoint = cp;
                    entry.parts.push_back(element);
                }
            }
            // Stroke counts, and the set of characters KANJIDIC considers
            // kanji at all — KanjiVG also decomposes kana and punctuation,
            // which have no business in a confusion pack.
            std::map<uint32_t, std::string> literals;
            {
                SQLite::Statement q(db, "SELECT cp_value, literal, stroke_count FROM KanjiDict;");
                while (q.executeStep())
                {
                    const auto cp =
                        static_cast<uint32_t>(std::strtoul(q.getColumn(0).getString().c_str(), nullptr, 16));
                    if (const auto it = byCp.find(cp); it != byCp.end())
                    {
                        it->second.strokes = static_cast<uint32_t>(q.getColumn(2).getInt());
                        literals[cp] = q.getColumn(1).getString();
                    }
                }
            }

            std::vector<Nihongo::KanjiComponents> pool;
            pool.reserve(literals.size());
            for (const auto &[cp, comps] : byCp)
            {
                // Keep only real kanji, and drop the self-element: 語 is not
                // a part of 語, and leaving it in dilutes every score.
                if (!literals.count(cp))
                {
                    continue;
                }
                auto entry = comps;
                const std::string &self = literals[cp];
                if (auto it = std::find(entry.parts.begin(), entry.parts.end(), self); it != entry.parts.end())
                {
                    entry.parts.erase(it);
                }
                if (!entry.parts.empty())
                {
                    pool.push_back(std::move(entry));
                }
            }
            std::cout << "Scoring " << pool.size() << " decomposed kanji..." << std::endl;

            std::ofstream out(similarKanjiOut, std::ios::binary);
            if (!out)
            {
                std::cerr << "Cannot write " << similarKanjiOut << std::endl;
                return 1;
            }
            out << "# Visually similar kanji, generated by kaiwa_cli --similar-kanji-pack.\n"
                << "# Score: multiset Jaccard over KanjiVG components, damped by stroke distance.\n"
                << "# Data: KanjiVG (CC BY-SA 3.0, Ulrich Apel) — this file inherits that licence.\n";
            std::size_t emitted = 0;
            for (const auto &target : pool)
            {
                const auto similar = Nihongo::mostSimilarKanji(target, pool, 8);
                if (similar.empty())
                {
                    continue;
                }
                out << literals[target.codepoint] << ":\n";
                for (const auto &s : similar)
                {
                    char buf[16];
                    (void)std::snprintf(buf, sizeof(buf), "%.3f", static_cast<double>(s.score));
                    out << "  - {kanji: " << literals[s.codepoint] << ", score: " << buf << "}\n";
                }
                ++emitted;
            }
            std::cout << "Wrote " << emitted << " entries to " << similarKanjiOut << std::endl;
            return 0;
        }
        catch (const std::exception &e)
        {
            std::cerr << "Similar-kanji generation failed: " << e.what() << std::endl;
            return 1;
        }
    }

    if (!fetchCorpusTo.empty())
    {
        const std::string manifest =
            corpusManifestUrl.empty() ? "https://kaiwalens.org/corpus/corpus_manifest.json" : corpusManifestUrl;
        const auto result = DictManagement::fetchPublishedCorpus(
            manifest, fetchCorpusTo,
            [](const std::string &stage, int percent)
            {
                static std::string last;
                if (stage != last || percent % 10 == 0)
                {
                    last = stage;
                    std::cout << "  " << stage << (percent >= 0 ? " " + std::to_string(percent) + "%" : "")
                              << std::endl;
                }
            });
        if (!result.ok)
        {
            std::cerr << "Fetch failed: " << result.error << std::endl;
            return 1;
        }
        std::cout << "Installed corpus " << result.version << " at " << result.path << std::endl;
        return 0;
    }

    if (!readerCorpusOut.empty())
    {
        // What KaiwaLens downloads instead of compiling dictionaries. No
        // trimming happens here: the reader queries everything the game
        // trimmer removes, so the artifact is a snapshot of this machine's
        // corpus, checked first for the dictionaries the reader needs.
        const std::string source = Settings::getMainDatabasePath();
        std::cout << "Building the reader corpus from " << source << std::endl;

        const auto result = DictManagement::makeReaderCorpus(source, readerCorpusOut, [](const std::string &line)
                                                             { std::cout << "  " << line << std::endl; });
        if (!result.ok)
        {
            std::cerr << result.error << std::endl;
            return 1;
        }
        std::cout << "Wrote " << readerCorpusOut << " (" << (result.outputBytes / (std::uint64_t{1024} * 1024))
                  << " MB from " << (result.sourceBytes / (std::uint64_t{1024} * 1024)) << " MB)" << std::endl;
        return 0;
    }

    if (!gameCorpusOut.empty())
    {
        // The mobile shells never compile dictionaries; they download the
        // output of this command (#360 phase 2, #370 phase 0).
        const std::string source = Settings::getMainDatabasePath();
        std::cout << "Building a game corpus from " << source << std::endl;

        DictManagement::GameCorpusOptions options;
        options.sentencesPerWord = gameCorpusSentences;

        // Which sentences the beginner modes can actually use is a question
        // only the tokenizer can answer — the games count recognized TOKENS,
        // particles and all, and no SQL approximation over the index table
        // agrees with it. So scan the source with the real rig (#138) and
        // hand the generator the ids that must survive its cap.
        {
            std::cout << "  scanning for beginner-level sentences (the level filters need them)" << std::endl;
            Search::DictSearch search;
            Tokenizer::JMDictTokenizerDict tokDict(search.jmdict.get());
            Tokenizer::Options tokOptions;
            const auto tk = Tokenizer::makeTokenizer(tokDict, tokOptions, nullptr);

            // Floor N4: a superset of the N5-only sentences, so one pass
            // protects the pool for every level the games offer.
            constexpr uint32_t kFloor = 4;
            constexpr float kRatio = 0.75f;
            for (const uint32_t id : search.example->random_translated_examples(1'000'000))
            {
                const std::string sentence = search.example->tatoeba_example(id);
                if (sentence.empty())
                {
                    continue;
                }
                const auto tokens = tk->tokenize(sentence);
                if (tokens.size() < 4 || tokens.size() > 14)
                {
                    continue; // never a puzzle, whatever its vocabulary
                }
                std::size_t words = 0;
                std::size_t known = 0;
                for (const auto &tok : tokens)
                {
                    if (!tok.known)
                    {
                        continue;
                    }
                    ++words;
                    if (search.jlpt->level_by_word(tok.text) >= kFloor)
                    {
                        ++known;
                    }
                }
                if (words != 0 && static_cast<float>(known) >= kRatio * static_cast<float>(words))
                {
                    options.protectSentences.push_back(id);
                }
            }
            std::cout << "  " << options.protectSentences.size() << " beginner sentences will be kept whole"
                      << std::endl;
        }
        const auto result = DictManagement::makeGameCorpus(source, gameCorpusOut, options, [](const std::string &line)
                                                           { std::cout << "  " << line << std::endl; });

        if (!result.ok)
        {
            std::cerr << "Game corpus failed: " << result.error << std::endl;
            return 1;
        }
        const double srcMb = static_cast<double>(result.sourceBytes) / 1e6;
        const double outMb = static_cast<double>(result.outputBytes) / 1e6;
        std::cout << std::format("Wrote {} — {:.1f} MB from {:.1f} MB ({:.0f}% smaller)", gameCorpusOut, outMb, srcMb,
                                 srcMb > 0.0 ? (1.0 - outMb / srcMb) * 100.0 : 0.0)
                  << std::endl;
        return 0;
    }

    if (fetchMecabDic)
    {
        // Deliberately not folded into --update: this must not be reachable
        // by accident, and its whole point is that it does NOT rebuild the
        // corpus (#335).
        if (!DictManagement::meCabDictionaryFetchable())
        {
            if (DictManagement::isUniDicEmpty())
            {
                std::cerr << "UniDic is not installed yet; a normal update will retain the MeCab "
                             "dictionary on its own.\n"
                          << "  Run: kaiwa_cli --update --dict=UNIDIC" << std::endl;
                return 1;
            }
            std::cout << "MeCab dictionary is already present; nothing to do." << std::endl;
            return 0;
        }

        std::cout << "Downloading the UniDic archive for its MeCab files. The corpus is not "
                     "modified."
                  << std::endl;
        if (!DictManagement::fetchMeCabDictionary())
        {
            std::cerr << "Failed to fetch the MeCab dictionary." << std::endl;
            return 1;
        }
        std::cout << "MeCab dictionary installed. The tokenizer will use it from the next run." << std::endl;
        return 0;
    }

    if (doUpdate)
    {
        if (dictName.empty())
        {
            LOG_DEBUG("No dictionary name specified, updating all\n");
            DictManagement::updateDatabases();
        }
        else
        {
            LOG_DEBUG("Updating dictionary: {}\n", dictName);
            if (!DictManagement::updateOneDictionary(dictName, force))
            {
                LOG_DEBUG("Failed to update dictionary {}\n", dictName);
                return 1;
            }
        }

        return 0;
    }
    else if (!tokenizeInput.empty())
    {
        try
        {
            auto search = Search::DictSearch::sharedInstance();
            Tokenizer::JMDictTokenizerDict dict(search->jmdict.get());
            Tokenizer::Options opts;
            opts.bidirectional = tokenizeBidirectional;
            // Default to the shipping profile (corpus-verified, see
            // tst_tokenizer_corpus.cc); --frequency-weighted stays available to
            // force it on when comparing profiles.
            opts.frequency_weighted = tokenizeFreqWeighted || !tokenizeBidirectional;
            // UniDic verb-chain recheck: on automatically when UniDic is populated.
            // --morph-recheck forces it on and reports when it cannot be honoured,
            // instead of being silently ignored (#264).
            const bool unidicAvailable = !DictManagement::isUniDicEmpty();
            if (tokenizeMorphRecheck && !unidicAvailable)
            {
                std::cerr << "Warning: --morph-recheck requested but UniDic is not populated.\n"
                          << "  Run: kaiwa_cli --update --dict=UNIDIC" << std::endl;
            }
            opts.morph_recheck = unidicAvailable;

            std::unique_ptr<Grammar::UniDicLemmatizerSource> morphSrc;
            if (opts.morph_recheck)
            {
                morphSrc = std::make_unique<Grammar::UniDicLemmatizerSource>(search->unidict.get());
            }

            const auto tk = Tokenizer::makeTokenizer(dict, opts, morphSrc.get());
            const auto tokens = tk->tokenize(tokenizeInput);
            std::cout << tokens.size() << " token(s) [engine: " << tk->engine() << "]:" << std::endl;
            for (const auto &t : tokens)
            {
                std::cout << "  [" << t.start << '-' << t.end << "] " << t.text << (t.known ? "  known" : "  unknown");
                if (t.dict_id)
                {
                    std::cout << " id=" << *t.dict_id
                              << " freq=" << dict.frequency(UnicodeConvert::detail::utf8ToUtf32(t.text));
                }
                std::cout << std::endl;
            }
        }
        catch (const std::exception &e)
        {
            std::cerr << "Tokenize failed: " << e.what() << " (are the dictionaries built?)" << std::endl;
            return 1;
        }
    }
    else if (!lemmaInput.empty() || !morphInput.empty())
    {
        try
        {
            if (DictManagement::isUniDicEmpty())
            {
                std::cerr << "Error: UniDic dictionary is not populated.\n"
                          << "  Run: kaiwa_cli --update --dict=UNIDIC" << std::endl;
                return 1;
            }
            auto search = Search::DictSearch::sharedInstance();
            search->preload();
            Grammar::UniDicLemmatizerSource src(search->unidict.get());
            // Fallback: only apply the rule-based Stemmer when the input ends in
            // hiragana — bare kanji / katakana are not conjugated forms.
            Grammar::Lemmatizer::OovFallback fallback = [](std::string_view s) -> std::string
            {
                if (s.empty())
                {
                    return {};
                }
                const auto cp32 = UnicodeConvert::detail::utf8ToUtf32(s);
                if (cp32.empty())
                {
                    return {};
                }
                const char32_t last = cp32.back();
                // Hiragana: U+3040–U+309F
                if (last < U'\u3040' || last > U'\u309f')
                {
                    return {};
                }
                Grammar::Stemmer st{std::string(s)};
                return st.getStemmed();
            };
            Grammar::Lemmatizer lem(src, std::move(fallback));

            auto printResult = [](const Grammar::LemmaResult &r)
            {
                std::cout << "  surface=" << r.surface << "  lemma=" << r.lemma << "  pos=" << r.pos
                          << "  conj_type=" << r.conjugation_type << "  conj_form=" << r.conjugation_form
                          << (r.found ? "  found" : "  not-found") << (r.via_fallback ? "  [fallback]" : "")
                          << std::endl;
            };

            if (!lemmaInput.empty())
            {
                const auto r = lem.lemmatize(lemmaInput);
                printResult(r);
            }
            else
            {
                const auto tokens = lem.analyze(morphInput);
                std::cout << tokens.size() << " morpheme(s):" << std::endl;
                for (const auto &r : tokens)
                {
                    printResult(r);
                }
            }
        }
        catch (const std::exception &e)
        {
            std::cerr << "Lemmatize failed: " << e.what() << " (are the dictionaries built?)" << std::endl;
            return 1;
        }
    }
    else if (!luaScript.empty())
    {
        LOG_DEBUG("Running script: {}\n", luaScript);
        if (!runScriptFromTextFile(luaScript.c_str()))
        {
            LOG_DEBUG("Error occurred while running script.\n");
            return 1;
        }
    }
    else if (!userInput.empty())
    {
        if ((toKatakana + toHiragana + toRomaji + toKiriji) > 1)
        {
            LOG_DEBUG("Only one conversion type can be specified.\n");
            return 1;
        }
        else if (toKatakana)
        {
            LOG_DEBUG("Converting to katakana.\n");
            LOG_DEBUG("Katakana: {}", KanaProc::fromRomaji(userInput, KanaProc::KanaType::Katakana));
        }
        else if (toHiragana)
        {
            LOG_DEBUG("Converting to hiragana.\n");
            LOG_DEBUG("Hiragana: {}", KanaProc::fromRomaji(userInput, KanaProc::KanaType::Hiragana));
        }
        else if (toRomaji)
        {
            LOG_DEBUG("Converting to romaji.\n");
            LOG_DEBUG("Romaji: {}", KanaProc::toRomaji(userInput, KanaProc::RomanizationType::Hepburn));
        }
        else if (toKiriji)
        {
            LOG_DEBUG("Converting to kiriji.\n");
            LOG_DEBUG("Kiriji: {}", KanaProc::toKiriji(userInput));
        }
        else
        {
            LOG_DEBUG("No conversion type was specified.\n");
            return 1;
        }
    }
    else
    {
        LOG_DEBUG("No command was specified.\n");
    }

    // While logging still works (kaiwa_runtime.cc, afterMain).
    kaiwaCoreShutdown();
    return 0;
}

int main(int argc, char *argv[])
{
    // An error nothing else handles is said on stderr, logged, and ends the
    // command with 1, never as a bare crash (Kaiwa::Platform::Fatal).
    Kaiwa::Platform::Fatal::install([](const std::string &detail)
                                    { std::cerr << "kaiwa_cli: an error nothing handled: " << detail << "\n"; });
    return Kaiwa::Platform::Fatal::guard([&] { return runCli(argc, argv); });
}
