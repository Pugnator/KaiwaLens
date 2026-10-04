#include "logger/log.hpp"
#include "kaiwalens.hh"
#include "answers.hh"
#include "lines.hh"
#include "serve.hh"
#include "verbs.hh"
#include "kaiwa_runtime.hh"
#include "kaiwa/platform/fatal.hh"
#include "kaiwa/platform/locations.hh"
#include "kaiwa/platform/migration.hh"
#include "nihongo/unicode_convert.hh"
#include <iostream>
#include <algorithm>
#include <ranges>
#include "dict_search.hh"
#include "nihongo/tokenizer.hh"
#include "nihongo/tokenizer_dicts.hh"
#include "nihongo/tokenizer_factory.hh"
#include "nihongo/segmenter.hh"
#include "nihongo/kanji_similarity.hh"
#include "nihongo/grammar/lemmatizer.hh"
#include "nihongo/grammar/unidic_lemmatizer_source.hh"
#include "nihongo/grammar/stemmer.hh"
#include <filesystem>
#include <fstream>
#include <map>
#include <thread>
#include <chrono>
#include <optional>
#include <random>
#include <CLI/CLI.hpp>
#include <nihongo/anki/ankiconnect_api.h>

using enum AcErrorCode;
using enum AcStatus;
using enum AcLogLevel;

// The YAML_CPP_STATIC_DEFINE that used to sit here is gone for the same
// reason it left settings/manager.hh: yaml-cpp is built shared, and claiming
// otherwise duplicates its symbols into every translation unit (#381).
#include "settings/manager.hh"
#include "update/model_updater.hh"
#include "dicts/published_corpus.hh"

#if ((defined(WIN32) || defined(__MINGW32__) || defined(__MINGW64__)))
#include <windows.h>

BOOL WINAPI ctrlCHandler(DWORD ctrlType)
{
    if (ctrlType == CTRL_C_EVENT)
    {
        LOG_DEBUG("User pressed Ctrl-C.\n");
        exit(0);
    }
    return FALSE;
}
#endif

namespace
{
/// The settings of a run with --no-settings: the shipped defaults, in a file
/// of the run's own, removed when it ends.
struct DefaultSettings
{
    std::string path;

    DefaultSettings() = default;
    DefaultSettings(const DefaultSettings &) = delete;
    DefaultSettings &operator=(const DefaultSettings &) = delete;
    ~DefaultSettings()
    {
        if (!path.empty())
        {
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
    }
};

/// Answers @p verb: @p text, or each line of the standard input when there
/// is none (contracts/cli.md). The exit code: 0 when every line was
/// answered, 3 when the corpus could not be used, 1 otherwise.
int runVerb(const KaiwaCli::Verb &verb, const std::optional<std::string> &text, const KaiwaCli::Json &options,
            bool json, const std::string &userDataDir)
{
    KaiwaCli::binaryStandardStreams();
    int exitCode = 0;
    const auto emit = [&](const KaiwaCli::Answered &answered)
    {
        if (json)
        {
            KaiwaCli::writeLine(std::cout, KaiwaCli::toLine(answered.answer));
            if (answered.error)
            {
                std::cerr << "kaiwa_cli: " << answered.answer["error"]["message"].get<std::string>() << '\n';
            }
        }
        else
        {
            KaiwaCli::printReadable(verb, answered.answer, std::cout, std::cerr);
        }
        if (answered.error)
        {
            exitCode = std::max(exitCode, KaiwaCli::exitCodeOf(*answered.error));
        }
    };
    try
    {
        KaiwaCli::prepare(verb, userDataDir);
    }
    catch (const KaiwaCli::VerbError &e)
    {
        emit({KaiwaCli::failure(e.code(), e.what()), e.code()});
        return exitCode;
    }
    if (text)
    {
        emit(KaiwaCli::answerOf(verb, *text, options));
        return exitCode;
    }
    KaiwaCli::LineReader reader(std::cin, std::size_t{1} << 20, true);
    std::string line;
    bool first = true;
    for (auto status = reader.next(line); status != KaiwaCli::LineReader::Status::End; status = reader.next(line))
    {
        if (!json && !first)
        {
            std::cout << '\n'; // a blank line between the answers, for eyes
        }
        first = false;
        if (status == KaiwaCli::LineReader::Status::TooLong)
        {
            emit({KaiwaCli::failure(KaiwaCli::ErrorCode::BadText, "The line is longer than 1 MiB"),
                  KaiwaCli::ErrorCode::BadText});
            continue;
        }
        emit(KaiwaCli::answerOf(verb, line, options));
    }
    return exitCode;
}
} // namespace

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

    // The command line is read before the library starts (spec 038): where
    // the library logs and which settings it reads depend on it.
    CLI::App app{"kaiwa_cli - the KaiwaLens engine from the command line", "kaiwa_cli"};
    app.footer("Answers are UTF-8; for Japanese on a Windows console, run chcp 65001 first.\n"
               "'kaiwa_cli <verb> --help' explains a verb with an example; docs/ENGINE-CLI.md lists every field.");
    app.require_subcommand(0, 1);
    bool jsonOut = false, noSettings = false, verbose = false, showVersion = false;
    app.add_flag("--json", jsonOut, "Answer as JSON, one object a line (docs/ENGINE-CLI.md)");
    app.add_flag("--no-settings", noSettings, "Ignore the settings file: the defaults, as shipped");
    app.add_flag("--verbose", verbose, "Log at debug level, to the log file (never to the output)");
    app.add_flag("--version", showVersion, "The engine's version, and the corpus's");
    std::string luaScript, dictName, userInput, configOverride, tokenizeInput;
    std::string lemmaInput, morphInput, explainInput;
    bool doUpdate = false, force = false;
    std::string similarKanjiOut;
    bool similarByLevel = false;
    bool findSentences = false;
    std::string sentenceKanji;
    uint32_t sentenceJlptFloor = 0;
    float sentenceKnownRatio = 0.0f;
    std::size_t sentenceLimit = 20;
    bool doUpdateModels = false;
    bool deriveWordJoins = false;
    bool deriveEngineTables = false;
    std::string unidicDir;
    std::string modelsManifestUrl;
    bool tokenizeBidirectional = false, tokenizeFreqWeighted = false, tokenizeMorphRecheck = false;
    bool tokenizeEngine = false;
    bool listDictionaries = false;
    std::string readerCorpusOut;
    std::string corpusManifestUrl;
    std::string corpusOverride;
    std::string fetchCorpusTo;
    bool toKatakana = false, toHiragana = false, toRomaji = false, toKiriji = false;

    app.add_option("--corpus", corpusOverride, "Use this corpus file instead of the configured one");
    app.add_option("--config", configOverride, "Use this settings file instead of the configured one");

    // The flags the commands replaced (spec 038): hidden, still working, each
    // saying what it is now, until its last caller has moved (research R7).
    app.add_option("--script", luaScript)->group("");
    app.add_option("--string", userInput)->group("");
    app.add_flag("--katakana", toKatakana)->group("");
    app.add_flag("--hiragana", toHiragana)->group("");
    app.add_flag("--romaji", toRomaji)->group("");
    app.add_flag("--kiriji", toKiriji)->group("");
    app.add_flag("-u,--update", doUpdate)->group("");
    app.add_flag("--update-models", doUpdateModels)->group("");
    app.add_option("--models-manifest", modelsManifestUrl)->group("");
    app.add_option("--dict", dictName)->group("");
    app.add_flag("-f,--force", force)->group("");
    app.add_flag("--derive-word-joins", deriveWordJoins)->group("");
    app.add_flag("--derive-engine-tables", deriveEngineTables)->group("");
    app.add_option("--unidic-dir", unidicDir)->group("");
    app.add_flag("--list-dicts", listDictionaries)->group("");
    app.add_option("--fetch-corpus", fetchCorpusTo)->group("");
    app.add_option("--corpus-manifest", corpusManifestUrl)->group("");
    app.add_option("--make-reader-corpus", readerCorpusOut)->group("");
    app.add_option("--tokenize", tokenizeInput)->group("");
    app.add_flag("--engine-tokens", tokenizeEngine)->group("");
    app.add_flag("--bidirectional", tokenizeBidirectional)->group("");
    app.add_flag("--frequency-weighted,--freq-weighted", tokenizeFreqWeighted)->group("");
    app.add_flag("--morph-recheck", tokenizeMorphRecheck)->group("");
    app.add_option("--similar-kanji-pack", similarKanjiOut)->group("");
    app.add_flag("--by-level", similarByLevel)->group("");
    app.add_flag("--find-sentences", findSentences)->group("");
    app.add_option("--containing", sentenceKanji)->group("");
    app.add_option("--jlpt-floor", sentenceJlptFloor)->group("");
    app.add_option("--known-ratio", sentenceKnownRatio)->group("");
    app.add_option("--max-results", sentenceLimit)->group("");
    app.add_option("--lemma", lemmaInput)->group("");
    app.add_option("--morph", morphInput)->group("");
    app.add_option("--explain", explainInput)->group("");

    // ──────── The verbs (spec 038, contracts/cli.md) ────────
    std::map<std::string_view, std::vector<std::string>> verbTexts;
    std::map<std::string_view, std::map<std::string_view, std::int64_t>> verbOptions;
    for (const auto &verb : KaiwaCli::verbs())
    {
        auto *command = app.add_subcommand(std::string(verb.name), std::string(verb.summary));
        command->fallthrough();
        command->add_option("text", verbTexts[verb.name],
                            std::string(verb.text) + "; without it, each line of the standard input is one");
        for (const auto &option : verb.options)
        {
            command
                ->add_option("--" + std::string(option.name), verbOptions[verb.name][option.name],
                             std::string(option.help))
                ->check(CLI::NonNegativeNumber);
        }
        command->footer("Example: " + std::string(verb.example));
    }

    // ──────── serve: one engine for another program (contracts/protocol.md) ────────
    bool serveTiming = false;
    auto *serveCmd =
        app.add_subcommand("serve", "Answer requests, one JSON object a line, until the input ends: for programs");
    serveCmd->fallthrough();
    serveCmd->add_flag("--timing", serveTiming, "Add ms to each answer: how long it took, in milliseconds");
    serveCmd->footer(R"(Example: echo {"do": "lemma", "text": "来させる", "id": 1} | kaiwa_cli serve)");

    // ──────── The management groups (contracts/cli.md) ────────
    // Each sets what its old flag set, and the same code below runs it.
    auto *dictCmd = app.add_subcommand("dict", "The dictionaries: import, list, derive, publish, fetch");
    dictCmd->require_subcommand(1);
    auto *dictUpdate =
        dictCmd->add_subcommand("update", "Import the dictionaries from their sources: all, or one with --dict");
    dictUpdate->add_option("--dict", dictName, "One dictionary, as 'kaiwa_cli dict list' names it");
    dictUpdate->add_flag("-f,--force", force, "Import even a dictionary that is current");
    auto *dictList = dictCmd->add_subcommand("list", "The dictionaries the settings configure");
    auto *dictJoins = dictCmd->add_subcommand(
        "derive-joins", "Write UniDic's joining costs and unknown words into the corpus, without importing UniDic");
    dictJoins->add_option("--unidic-dir", unidicDir,
                          "Read matrix.bin and unk.def from this unpacked UniDic folder, not the downloaded archive");
    auto *dictTables = dictCmd->add_subcommand(
        "derive-tables", "Derive the engine's tables into the corpus from its dictionaries (after an import by hand)");
    auto *dictMake =
        dictCmd->add_subcommand("make-corpus", "Write the published corpus - everything, verified - to a file");
    dictMake->add_option("path", readerCorpusOut, "Where to write it")->required();
    auto *dictFetch =
        dictCmd->add_subcommand("fetch-corpus", "Download the published corpus, as the application does, to a file");
    dictFetch->add_option("path", fetchCorpusTo, "Where to put it")->required();
    dictFetch->add_option("--manifest", corpusManifestUrl, "Which corpus (default: KaiwaLens's)");

    auto *modelsCmd = app.add_subcommand("models", "The text recognition models");
    modelsCmd->require_subcommand(1);
    auto *modelsUpdate = modelsCmd->add_subcommand("update", "Download the current models, verified, over these");
    modelsUpdate->add_option("--manifest", modelsManifestUrl, "Which models (default: KaiwaLens's)");

    auto *scriptCmd = app.add_subcommand("script", "Run a Lua script with the engine loaded: the test suites");
    scriptCmd->add_option("file", luaScript, "The script")->required();

    auto *toolsCmd = app.add_subcommand("tools", "Tools for the corpus and the engine");
    toolsCmd->require_subcommand(1);
    auto *toolsSimilar = toolsCmd->add_subcommand(
        "similar-kanji", "Write a YAML pack of visually similar kanji, by KanjiVG's component overlap");
    toolsSimilar->add_option("file", similarKanjiOut, "Where to write it; a folder with --by-level")->required();
    toolsSimilar->add_flag("--by-level", similarByLevel, "n1.yaml ... n4.yaml in the folder, by KANJIDIC's JLPT level");
    auto *toolsSentences = toolsCmd->add_subcommand("find-sentences", "Tatoeba sentences by what they hold (#138)");
    toolsSentences->add_option("--containing", sentenceKanji, "Every one of these characters appears");
    toolsSentences->add_option("--jlpt-floor", sentenceJlptFloor,
                               "Words of JLPT level N and easier are known (5: N5 only; 1: every one listed)");
    toolsSentences->add_option("--known-ratio", sentenceKnownRatio,
                               "At least this share of the dictionary words is known (0 to 1; needs --jlpt-floor)");
    toolsSentences->add_option("--max-results", sentenceLimit, "At most this many sentences (default 20)");
    auto *toolsTokens = toolsCmd->add_subcommand(
        "tokens", "The tokenizer engine's own tokens, for comparing its profiles ('split' is what a reader sees)");
    toolsTokens->add_option("text", tokenizeInput, "The line")->required();
    toolsTokens->add_flag("--bidirectional", tokenizeBidirectional, "Forward and backward, the cleaner kept");
    toolsTokens->add_flag("--frequency-weighted,--freq-weighted", tokenizeFreqWeighted,
                          "The more frequent word on a tie");
    toolsTokens->add_flag("--morph-recheck", tokenizeMorphRecheck,
                          "Split all-hiragana tokens before verb auxiliaries again, by UniDic");

    auto *convertCmd = app.add_subcommand("convert", "Romaji to kana, and kana to romaji or kiriji");
    convertCmd->add_option("text", userInput, "The text")->required();
    auto *convertInto = convertCmd->add_option_group("into", "Into which");
    convertInto->add_flag("--katakana", toKatakana, "Katakana, from romaji");
    convertInto->add_flag("--hiragana", toHiragana, "Hiragana, from romaji");
    convertInto->add_flag("--romaji", toRomaji, "Romaji (Hepburn)");
    convertInto->add_flag("--kiriji", toKiriji, "Kiriji (Polivanov)");
    convertInto->require_option(1);

    // ──────── Anki subcommand ────────
    auto *ankiCmd = app.add_subcommand("anki", "AnkiConnect integration commands");
    ankiCmd->require_subcommand(1);

    // Its default is beside the corpus, known once the library has started.
    std::string ankiDbPath;
    ankiCmd->add_option("--db", ankiDbPath, "AnkiConnect database path (default: ankiconnect.db3 beside the corpus)");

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

    try
    {
        app.parse(argc, argv);
    }
    catch (const CLI::ParseError &e)
    {
        // --help is no error; anything the tool does not have is a usage
        // error, 2 (contracts/cli.md).
        return app.exit(e) == 0 ? 0 : 2;
    }
    if (argc < 2)
    {
        // Nothing asked: what can be, before anything starts.
        std::cout << app.help();
        return 0;
    }
    const KaiwaCli::Verb *verb = nullptr;
    CLI::App *verbCommand = nullptr;
    for (const auto &candidate : KaiwaCli::verbs())
    {
        if (auto *command = app.get_subcommand(std::string(candidate.name)); command->parsed())
        {
            verb = &candidate;
            verbCommand = command;
        }
    }

    KaiwaCoreConfig coreConfig;
    coreConfig.configPath = folders.configFile;
    coreConfig.appDir = folders.appDir;
    coreConfig.resourcesDir = folders.resourcesDir;
    coreConfig.modelsDir = folders.modelsDir;
    coreConfig.stateDir = folders.stateDir;
    // Files still in the old install folder are used there (FR-008).
    coreConfig.corpusPath = folders.corpusPath;
    coreConfig.userDataDir = folders.userDataDir;
    DefaultSettings defaults;
    if (noSettings)
    {
        // Read from the embedded defaults into a file no one else reads.
        std::random_device random;
        defaults.path =
            (std::filesystem::temp_directory_path() / std::format("kaiwa_cli-{:08x}{:08x}.yml", random(), random()))
                .string();
        coreConfig.configPath = defaults.path;
    }
    // Who logs where. The old flags, the suites, anki and the imports keep the
    // console, where their progress has always been; every other command's
    // output is its answer, and the library logs to a file of its own from
    // its first line (contracts/cli.md).
    const bool consoleLog = (app.get_subcommands().empty() && !showVersion) || scriptCmd->parsed() ||
                            dictUpdate->parsed() || dictJoins->parsed() || ankiCmd->parsed();
    const bool outputIsTheAnswer = !consoleLog;
    if (outputIsTheAnswer)
    {
        coreConfig.logFileName = "log.cli.txt";
    }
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
    if (outputIsTheAnswer)
    {
        Log::get().set_level(verbose ? TraceSeverity::debug : TraceSeverity::info);
    }
    else
    {
        Log::get().configure(TraceType::console);
        // A script through `script` runs at the application's level, so what
        // a suite or a profile times is what the application runs (every
        // lookup's debug line with --verbose); the old flags as they were.
        Log::get().set_level(scriptCmd->parsed() && !verbose ? TraceSeverity::info : TraceSeverity::debug);
    }
#if ((defined(WIN32) || defined(__MINGW32__) || defined(__MINGW64__)))
    if (!SetConsoleCtrlHandler(ctrlCHandler, TRUE))
    {
        LOG_DEBUG("Error setting Ctrl-C handler.\n");
    }
#endif

#ifdef KAIWA_DEBUG
    LOG_DEBUG("The tool is running in debug mode.\n");
#endif
    if (ankiDbPath.empty())
    {
        ankiDbPath =
            (std::filesystem::path(Settings::getMainDatabasePath()).parent_path() / "ankiconnect.db3").string();
    }

    // The groups set what their flags set; the code below runs them.
    doUpdate = doUpdate || dictUpdate->parsed();
    listDictionaries = listDictionaries || dictList->parsed();
    deriveWordJoins = deriveWordJoins || dictJoins->parsed();
    deriveEngineTables = deriveEngineTables || dictTables->parsed();
    doUpdateModels = doUpdateModels || modelsUpdate->parsed();
    findSentences = findSentences || toolsSentences->parsed();
    tokenizeEngine = tokenizeEngine || toolsTokens->parsed();
    // The flags, still answered, each saying what it is now (contracts/cli.md).
    {
        const bool tokenize = app.get_option("--tokenize")->count() > 0;
        const std::pair<const char *, const char *> aliases[] = {
            {"--update", "kaiwa_cli dict update"},
            {"--list-dicts", "kaiwa_cli dict list"},
            {"--derive-word-joins", "kaiwa_cli dict derive-joins"},
            {"--derive-engine-tables", "kaiwa_cli dict derive-tables"},
            {"--make-reader-corpus", "kaiwa_cli dict make-corpus <path>"},
            {"--fetch-corpus", "kaiwa_cli dict fetch-corpus <path>"},
            {"--update-models", "kaiwa_cli models update"},
            {"--script", "kaiwa_cli script <file>"},
            {"--similar-kanji-pack", "kaiwa_cli tools similar-kanji <file>"},
            {"--find-sentences", "kaiwa_cli tools find-sentences"},
            {"--tokenize", tokenizeEngine ? "kaiwa_cli tools tokens <text>" : "kaiwa_cli split <text>"},
            {"--lemma", "kaiwa_cli lemma <word>"},
            {"--morph", "kaiwa_cli analyze <line>"},
            {"--explain", "kaiwa_cli explain <word>"},
            {"--string", "kaiwa_cli convert --katakana|--hiragana|--romaji|--kiriji <text>"},
        };
        for (const auto &[flag, now] : aliases)
        {
            if (app.get_option(flag)->count() > 0 && (std::string_view(flag) != "--tokenize" || tokenize))
            {
                std::cerr << "kaiwa_cli: " << flag << " is now '" << now << "'\n";
            }
        }
    }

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
    // (#370). Inspecting a corpus that is not the installed one needs no
    // settings surgery.
    if (!corpusOverride.empty())
    {
        // A verb says what a missing corpus means for it (no_corpus, or
        // none needed); the other commands stop here, as they always have.
        if (verb == nullptr && !std::filesystem::exists(corpusOverride))
        {
            std::cerr << "Corpus '" << corpusOverride << "' not found." << std::endl;
            return 1;
        }
        Settings::setDatabasePathOverrides(corpusOverride, folders.userDataDir);
    }

    if (showVersion)
    {
        const std::string corpus = Settings::getMainDatabasePath();
        const std::string corpusVersion = DictManagement::installedCorpusVersion(corpus);
        std::cout << "kaiwa_cli " << KAIWA_VERSION << "\ncorpus "
                  << (corpusVersion.empty() ? "(version not recorded)" : corpusVersion) << " at " << corpus
                  << std::endl;
        return 0;
    }

    if (serveCmd->parsed())
    {
        KaiwaCli::binaryStandardStreams();
        const int code = KaiwaCli::serve(std::cin, std::cout, std::cerr, folders.userDataDir, serveTiming);
        // While logging still works (kaiwa_runtime.cc, afterMain).
        kaiwaCoreShutdown();
        return code;
    }

    if (verb != nullptr)
    {
        std::optional<std::string> text;
        if (const auto &words = verbTexts[verb->name]; !words.empty())
        {
            // Words given apart are one text, as a shell splits them.
            text.emplace();
            for (const auto &word : words)
            {
                *text += (text->empty() ? "" : " ") + word;
            }
        }
        KaiwaCli::Json options = KaiwaCli::Json::object();
        for (const auto &option : verb->options)
        {
            if (verbCommand->get_option("--" + std::string(option.name))->count() > 0)
            {
                options[std::string(option.name)] = verbOptions[verb->name][option.name];
            }
        }
        const int code = runVerb(*verb, text, options, jsonOut, folders.userDataDir);
        // While logging still works (kaiwa_runtime.cc, afterMain).
        kaiwaCoreShutdown();
        return code;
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
                // decks, so report those rather than nothing.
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
                    for (const auto &tok : Segmenter::words(sentence, *search))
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
        // Similar-kanji pack generator (#176), from the same pool the card's
        // Kanji page reads (Nihongo::LookAlikes, spec 032 T044). Offline;
        // ties are broken by codepoint, so two runs emit identical files.
        // With --by-level, one file per KANJIDIC JLPT level (spec 011 C003).
        // The files inherit KanjiVG's CC BY-SA 3.0 and are never committed.
        try
        {
            Nihongo::LookAlikes lookAlikes;
            if (!lookAlikes.load(Settings::getMainDatabasePath()))
            {
                std::cerr << "No KanjiVG decompositions in the corpus" << std::endl;
                return 1;
            }
            const auto pool = lookAlikes.pool();
            std::cout << "Scoring " << pool.size() << " decomposed kanji..." << std::endl;

            const auto header = "# Visually similar kanji, generated by kaiwa_cli --similar-kanji-pack.\n"
                                "# Score: multiset Jaccard over KanjiVG components, damped by stroke distance.\n"
                                "# Data: KanjiVG (CC BY-SA 3.0, Ulrich Apel) - this file inherits that licence.\n";
            std::map<std::string, std::ofstream> files; // file name -> stream
            std::map<std::string, std::size_t> counts;
            const auto streamFor = [&](int level) -> std::ofstream *
            {
                std::string name = similarKanjiOut;
                if (similarByLevel)
                {
                    if (level <= 0)
                    {
                        return nullptr; // only the levels were asked for
                    }
                    std::filesystem::create_directories(similarKanjiOut);
                    name = (std::filesystem::path(similarKanjiOut) / ("n" + std::to_string(level) + ".yaml")).string();
                }
                auto [it, inserted] = files.try_emplace(name);
                if (inserted)
                {
                    it->second.open(name, std::ios::binary);
                    it->second << header;
                }
                ++counts[name];
                return it->second ? &it->second : nullptr;
            };
            for (const auto &target : pool)
            {
                const auto similar = lookAlikes.find(target.codepoint);
                if (similar.empty())
                {
                    continue;
                }
                std::ofstream *out = streamFor(lookAlikes.jlptLevel(target.codepoint));
                if (out == nullptr)
                {
                    continue;
                }
                *out << lookAlikes.literal(target.codepoint) << ":\n";
                for (const auto &s : similar)
                {
                    char buf[16];
                    (void)std::snprintf(buf, sizeof(buf), "%.3f", static_cast<double>(s.score));
                    *out << "  - {kanji: " << s.literal << ", score: " << buf << "}\n";
                }
            }
            for (const auto &[name, count] : counts)
            {
                std::cout << "Wrote " << count << " entries to " << name << std::endl;
            }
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
            corpusManifestUrl.empty() ? "https://kaiwalens.org/corpus/kaiwa_corpus_manifest.json" : corpusManifestUrl;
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
        // trimming happens here: the reader queries every table, so the
        // artifact is a snapshot of this machine's corpus, checked first for
        // the dictionaries the reader needs.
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

    if (deriveEngineTables)
    {
        std::string why;
        if (!DictManagement::deriveEngineTables(why))
        {
            std::cerr << "The engine tables were not written: " << why << std::endl;
            return 1;
        }
        std::cout << "Engine tables written into the corpus." << std::endl;
        return 0;
    }

    if (deriveWordJoins)
    {
        if (!DictManagement::deriveWordJoins(unidicDir))
        {
            std::cerr << "The joining tables were not written; the log says why." << std::endl;
            return 1;
        }
        std::cout << "Joining tables written into the corpus." << std::endl;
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
    else if (!tokenizeInput.empty() && !tokenizeEngine)
    {
        // What the app shows for this line (Segmenter::words), so a report
        // about a popup can be reproduced here; until 2026-10-01 this printed
        // the engine's tokens, which no surface but the strip showed.
        try
        {
            auto search = Search::DictSearch::sharedInstance();
            if (!search->jmdict)
            {
                std::cerr << "Tokenize failed: no JMdict (are the dictionaries built?)" << std::endl;
                return 1;
            }
            // One line a word, tab-separated: the word; its dictionary form,
            // or (known) when it is its own, or (unknown) when the
            // dictionary does not have it (spec 034, contracts/
            // analyser-boundary.md); then its offsets and entry id.
            const auto words = Segmenter::words(tokenizeInput, *search);
            for (const auto &t : words)
            {
                std::cout << t.text << '\t'
                          << (!t.known         ? "(unknown)"
                              : t.base.empty() ? "(known)"
                                               : t.base)
                          << "\t[" << t.start << '-' << t.end << ']';
                if (t.dict_id)
                {
                    std::cout << " id=" << *t.dict_id;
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
    else if (!explainInput.empty())
    {
        // The stemmer validates through the dictionary when it is there;
        // without one it still prints the chains, marked unvalidated.
        try
        {
            (void)Search::DictSearch::sharedInstance();
        }
        catch (const std::exception &e)
        {
            std::cerr << "No dictionary: chains are shown unvalidated (" << e.what() << ")" << std::endl;
        }
        const Grammar::Stemmer stemmer(explainInput);
        std::cout << stemmer.explain() << std::endl;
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
            // No preload(): it reads every table of the corpus to warm the
            // cache, 3.3 s, where a one-off command reads a handful of rows
            // (spec 038, T013).
            auto search = Search::DictSearch::sharedInstance();
            Grammar::UniDicLemmatizerSource src(search->unidict.get());
            // Fallback: the rule-based Stemmer, when the word can be an
            // inflected form. Which words can is Lua's policy
            // (Stemmer.stemIfInflected: the last codepoint is hiragana), not
            // this file's (spec 030, Phase 8).
            Grammar::Lemmatizer::OovFallback fallback = [](std::string_view s) -> std::string
            {
                if (s.empty())
                {
                    return {};
                }
                Grammar::Stemmer st{std::string(s)};
                return st.stemIfInflected();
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
        // The result on the output: it was only ever in a debug log line.
        else if (toKatakana)
        {
            std::cout << KanaProc::fromRomaji(userInput, KanaProc::KanaType::Katakana) << std::endl;
        }
        else if (toHiragana)
        {
            std::cout << KanaProc::fromRomaji(userInput, KanaProc::KanaType::Hiragana) << std::endl;
        }
        else if (toRomaji)
        {
            std::cout << KanaProc::toRomaji(userInput, KanaProc::RomanizationType::Hepburn) << std::endl;
        }
        else if (toKiriji)
        {
            std::cout << KanaProc::toKiriji(userInput) << std::endl;
        }
        else
        {
            LOG_DEBUG("No conversion type was specified.\n");
            return 1;
        }
    }
    else
    {
        // Nothing asked: what can be.
        std::cout << app.help();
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
