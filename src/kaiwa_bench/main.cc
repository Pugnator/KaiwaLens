/**
 * @file main.cc
 * @brief kaiwa_bench — the human-visible path, timed and scored (#380).
 *
 * What a user waits for is not one function. It is: capture a region, read it,
 * split it into words, and put a card on screen. This runs that sequence over
 * a corpus of real screenshots and reports each stage's p50/p95 **and** how
 * much of the text was actually recognised.
 *
 * Accuracy is here because without it the benchmark rewards the wrong thing.
 * An engine that finds fewer regions is faster and worse; a detector tuned
 * until it drops the small print would show up as a win. Character error rate
 * against known text makes that trade visible in the same table as the timing.
 *
 * Not a gtest on purpose. This measures rather than asserts: it has no notion
 * of pass, it prints numbers and writes JSON for a baseline to be diffed
 * against. Turning it into a regression gate is the next step (#380), and it
 * needs a committed baseline first.
 *
 *     kaiwa_bench [--cases DIR] [--iterations N] [--json PATH] [--case NAME]
 */
#include "ocr/paddleocr_engine.hh"
#include "ocr/ocr_engine_factory.hh"
#include "settings/manager.hh"
#include <nlohmann/json.hpp>
#include <optional>
#include "kaiwa_snippet.hh"
#include "popup_text.hh"

#include "dict_search.hh"
#include "dicts/dict_mgmt.hh"
#include "kaiwa_runtime.hh"
#include "nihongo/tokenizer.hh"
#include "nihongo/segmenter.hh"
#include "nihongo/tokenizer_dicts.hh"
#include "nihongo/tokenizer_factory.hh"
#include "nihongo/unicode_convert.hh"

#include <cstdint>
#include "ocr/png_read.hh"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

#include "screen_text_replay.hh"
#include "watch_latency.hh"

namespace
{
namespace fs = std::filesystem;

/// @p text as a count, at least 1; 1 when it is not a number.
int32_t atLeastOne(const std::string &text)
{
    int32_t value = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} ? std::max(1, value) : 1;
}

struct Stage
{
    double p50 = 0.0;
    double p95 = 0.0;
    double mean = 0.0;
};

Stage summarise(std::vector<double> samples)
{
    Stage out;
    if (samples.empty())
    {
        return out;
    }
    std::sort(samples.begin(), samples.end());
    const auto at = [&samples](double fraction)
    {
        const auto index = static_cast<std::size_t>(std::lround(fraction * static_cast<double>(samples.size() - 1)));
        return samples[std::min(index, samples.size() - 1)];
    };
    out.p50 = at(0.50);
    out.p95 = at(0.95);
    out.mean = std::accumulate(samples.begin(), samples.end(), 0.0) / static_cast<double>(samples.size());
    return out;
}

template <typename Fn> std::vector<double> timeIterations(int32_t iterations, Fn &&body)
{
    std::vector<double> samples;
    samples.reserve(static_cast<std::size_t>(iterations));
    for (int32_t i = 0; i < iterations; ++i)
    {
        const auto started = std::chrono::steady_clock::now();
        body();
        const auto elapsed = std::chrono::steady_clock::now() - started;
        samples.push_back(std::chrono::duration<double, std::milli>(elapsed).count());
    }
    return samples;
}

/// Everything that is layout rather than recognition: spaces, tabs, newlines.
/// Where the engine breaks a line is its business; which characters it read is
/// what this scores.
std::u32string normalise(const std::string &utf8)
{
    std::u32string out;
    for (const char32_t cp : UnicodeConvert::detail::utf8ToUtf32(utf8))
    {
        if (cp == U' ' || cp == U'\n' || cp == U'\r' || cp == U'\t' || cp == U'　')
        {
            continue;
        }
        out.push_back(cp);
    }
    return out;
}

/// Levenshtein distance, two rows rather than a full matrix: the dense case is
/// 915 characters and a full matrix would be a megabyte for no reason.
std::size_t editDistance(const std::u32string &a, const std::u32string &b)
{
    if (a.empty())
    {
        return b.size();
    }
    if (b.empty())
    {
        return a.size();
    }
    std::vector<std::size_t> previous(b.size() + 1);
    std::vector<std::size_t> current(previous.size());
    std::iota(previous.begin(), previous.end(), std::size_t{0});

    for (std::size_t i = 1; i <= a.size(); ++i)
    {
        current[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j)
        {
            const std::size_t substitution = previous[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1);
            current[j] = std::min({previous[j] + 1, current[j - 1] + 1, substitution});
        }
        previous.swap(current);
    }
    return previous[b.size()];
}

std::string readFile(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
    {
        return {};
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

/// The regions in reading order: rows top to bottom and left to right, or
/// for vertical writing columns right to left - by the rule the popups lay
/// themselves out by (PopupText::readingOrder). The engine returns regions
/// in its own order, and comparing that against text a human wrote in
/// reading order would score the sort, not the recognition. The bench
/// sorted rows itself before, which read a tategaki page backwards
/// (tests/data/ocr/tategaki, 2026-09-25).
std::vector<const std::string *> orderedRegions(const Kaiwa::OCR::OCREngineResult &result, bool japaneseOnly = false)
{
    std::vector<PopupText::TextBox> boxes;
    boxes.reserve(result.items.size());
    for (const auto &item : result.items)
    {
        std::vector<std::pair<float, float>> corners;
        corners.reserve(item.polygon.size());
        for (const auto &point : item.polygon)
        {
            corners.emplace_back(point.x, point.y);
        }
        boxes.push_back(PopupText::boxAround(corners));
        boxes.back().vertical = item.vertical; // the engine's decision (spec 025 R8)
    }
    std::vector<const std::string *> out;
    out.reserve(result.items.size());
    for (const std::size_t index : PopupText::readingOrder(boxes))
    {
        if (japaneseOnly && !PopupText::hasJapanese(result.items[index].text))
        {
            continue;
        }
        out.push_back(&result.items[index].text);
    }
    return out;
}

std::string inReadingOrder(const Kaiwa::OCR::OCREngineResult &result, bool japaneseOnly = false)
{
    std::string joined;
    for (const std::string *text : orderedRegions(result, japaneseOnly))
    {
        joined += *text;
    }
    return joined;
}

/// The same ordering, kept as separate regions. A concatenated string
/// cannot show that two boxes covered the same words, which is exactly the
/// question a duplicated overlay raises.
std::vector<std::string> regionsInReadingOrder(const Kaiwa::OCR::OCREngineResult &result, bool japaneseOnly = false)
{
    std::vector<std::string> out;
    for (const std::string *text : orderedRegions(result, japaneseOnly))
    {
        out.push_back(*text);
    }
    return out;
}

struct CaseResult
{
    std::string name;
    std::size_t expectedChars = 0;
    std::size_t recognisedChars = 0;
    std::size_t regions = 0;
    double characterErrorRate = 0.0;
    Stage ocr;
    Stage det; ///< The detector's share of ocr.
    Stage rec; ///< Recognition's share of ocr.
    /// The work each stage held and where it ran (the last repeat's).
    int64_t detPixels = 0;
    bool detOnGpu = false;
    int64_t recColumns = 0;
    bool recOnGpu = false;
    bool detRaced = false, recRaced = false;
    double firstCaseMs = 0.0;
    Stage tokenize;
    std::size_t tokens = 0;
    /// The card for the first dictionary word on the line - what a hover
    /// costs after the popups are up (hover-to-card).
    Stage card;
    std::string cardWord;
    std::size_t cardEntries = 0;
};

void printUsage()
{
    std::printf("kaiwa_bench — times the human-visible path over a corpus of known screenshots\n\n"
                "  --cases DIR       corpus directory (default: the built-in test corpus)\n"
                "  --case NAME       run one case only\n"
                "  --iterations N    timed repeats per stage (default 10)\n"
                "  --threads N       OCR CPU threads (default: application settings)\n"
                "  --profile NAME    capture or watch; uses application settings (default capture)\n"
                "  --spinning on|off override the application's worker spin policy\n"
                "  --provider NAME   execution provider: auto, cpu, directml, coreml, or openvino\n"
                "  --gpu-min-det-pixels N   least detector input that goes to the accelerator\n"
                "  --gpu-min-rec-columns N  least total line width that goes to the accelerator\n"
                "                           (auto defaults to the measured sizes; 0 sends all)\n"
                "  --max-side N      detector longest side (default: application profile)\n"
                "  --json PATH       write the results as JSON\n"
                "  --text            print each region's recognised text, in reading order\n"
                "  --japanese-only   score and tokenize Japanese regions only (Watch path)\n"
                "  --det PATH        detection model instead of the bundled one\n"
                "  --rec PATH        recognition model instead of the bundled one\n"
                "  --dict PATH       character dictionary instead of the bundled one (one entry per line)\n"
                "  --screen-text-replay VIDEO  play a video into the screen text cache and report (with\n"
                "                    --srt FILE, --start S, --seconds S, --windowed, --size WxH,\n"
                "                    --read-captions: also read captions over the picture, as decision 004 tried)\n");
}
} // namespace

int main(int32_t argc, char **argv)
{
    std::string casesDir = KAIWA_BENCH_CASES_DIR;
    std::string only;
    std::string jsonPath;
    int32_t iterations = 10;
    // The app's default (ocr.paddleocr.cpu_threads). Overridable so the
    // question "is 4 right on this machine?" can be answered with numbers.
    int32_t threads = 0;
    int32_t maxSide = 0;
    std::string provider;
    std::optional<bool> spinning;
    std::string profile = "capture";
    int64_t gpuMinDetPixels = -1;
    int64_t gpuMinRecColumns = -1;
    // Off by default: the table is the report, and dumping every region
    // would bury it. On when the question is what the engine read rather
    // than how fast it read it.
    bool showText = false;
    bool japaneseOnly = false;
    // Models other than the bundled ones, so a candidate (the PP-OCRv5
    // server models, #399) is measured on the same corpus the same way.
    std::string detModel, recModel, dictFile;
    // Spec 067 T038: a video played into the screen text cache instead of the corpus.
    Kaiwa::Bench::ReplayOptions replay;
    bool replaying = false;
    // How soon Watch shows a subtitle that appeared or changed, at several settings.
    std::string watchLatencyVideo;
    double watchBand = 0.70;
    double watchLeft = 0.0;
    double watchRight = 1.0;

    for (int32_t i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        const auto next = [&]() -> std::string { return (i + 1 < argc) ? argv[++i] : std::string{}; };
        if (arg == "--cases")
        {
            casesDir = next();
        }
        else if (arg == "--case")
        {
            only = next();
        }
        else if (arg == "--iterations")
        {
            iterations = atLeastOne(next());
        }
        else if (arg == "--threads")
        {
            threads = atLeastOne(next());
        }
        else if (arg == "--max-side")
        {
            maxSide = atLeastOne(next());
        }
        else if (arg == "--profile")
        {
            profile = next();
            if (profile != "capture" && profile != "watch")
            {
                std::printf("kaiwa_bench: --profile must be capture or watch\n");
                return 2;
            }
        }
        else if (arg == "--spinning")
        {
            const auto value = next();
            if (value != "on" && value != "off")
            {
                std::printf("kaiwa_bench: --spinning must be on or off\n");
                return 2;
            }
            spinning = value == "on";
        }
        else if (arg == "--provider")
        {
            provider = next();
            if (provider != "auto" && provider != "cpu" && provider != "directml" && provider != "coreml" &&
                provider != "openvino")
            {
                std::printf("kaiwa_bench: --provider must be auto, cpu, directml, coreml, or openvino\n");
                return 2;
            }
        }
        else if (arg == "--gpu-min-det-pixels" || arg == "--gpu-min-rec-columns")
        {
            const std::string text = next();
            int64_t &target = arg == "--gpu-min-det-pixels" ? gpuMinDetPixels : gpuMinRecColumns;
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), target);
            if (parsed.ec != std::errc{} || target < 0)
            {
                std::printf("kaiwa_bench: %s takes a count, 0 or more\n", arg.c_str());
                return 2;
            }
        }
        else if (arg == "--json")
        {
            jsonPath = next();
        }
        else if (arg == "--text")
        {
            showText = true;
        }
        else if (arg == "--japanese-only")
        {
            japaneseOnly = true;
        }
        else if (arg == "--det")
        {
            detModel = next();
        }
        else if (arg == "--rec")
        {
            recModel = next();
        }
        else if (arg == "--dict")
        {
            dictFile = next();
        }
        else if (arg == "--screen-text-replay")
        {
            replay.video = next();
            replaying = true;
        }
        else if (arg == "--watch-latency")
        {
            watchLatencyVideo = next();
        }
        else if (arg == "--band")
        {
            watchBand = std::atof(next().c_str());
        }
        else if (arg == "--band-x")
        {
            std::sscanf(next().c_str(), "%lf,%lf", &watchLeft, &watchRight);
        }
        else if (arg == "--srt")
        {
            replay.srt = next();
        }
        else if (arg == "--seconds")
        {
            replay.seconds = std::atof(next().c_str());
        }
        else if (arg == "--start")
        {
            replay.startAt = std::atof(next().c_str());
        }
        else if (arg == "--windowed")
        {
            replay.windowed = true;
        }
        else if (arg == "--read-captions")
        {
            replay.readCaptions = true;
        }
        else if (arg == "--size")
        {
            std::sscanf(next().c_str(), "%dx%d", &replay.width, &replay.height);
        }
        else
        {
            printUsage();
            return arg == "--help" || arg == "-h" ? 0 : 2;
        }
    }

    kaiwaCoreInit();

    if (DictManagement::isJmDictEmpty())
    {
        std::printf("kaiwa_bench: JMdict is empty — install the dictionaries first.\n");
        return 1;
    }

    // ── Stage 0: model load, reported once. Off the hotkey path in the app,
    // and off the timed path here for the same reason.
    auto &settings = Settings::SettingsManager::get();
    auto config = Kaiwa::OCR::paddleConfig(settings);
    if (!detModel.empty())
    {
        config.det_model_path = detModel;
    }
    if (!recModel.empty())
    {
        config.rec_model_path = recModel;
    }
    if (!dictFile.empty())
    {
        config.dict_path = dictFile;
    }
    if (threads > 0)
    {
        config.cpu_threads = threads;
    }
    if (!provider.empty())
    {
        config.execution_provider = provider;
    }
    if (spinning)
    {
        config.allow_spinning = *spinning;
    }
    if (profile == "watch" || !watchLatencyVideo.empty())
    {
        profile = "watch";
        config.max_side = settings.getInt("ocr.watch.max_side", 480);
    }
    if (maxSide > 0)
    {
        config.max_side = maxSide;
    }
    threads = config.cpu_threads;
    provider = config.execution_provider;
    detModel = config.det_model_path;
    recModel = config.rec_model_path;
    config.gpu_min_det_pixels = gpuMinDetPixels;
    config.gpu_min_rec_columns = gpuMinRecColumns;

    Kaiwa::OCR::PaddleOCREngine engine(config);
    const auto load = timeIterations(1, [&] { (void)engine.init(); });
    std::printf("[bench] model load            %8.1f ms   (once, at startup, %d thread(s))\n", load[0], threads);
    std::printf("[bench] requested provider: %s (active: %s)\n", provider.c_str(), engine.executionProvider().c_str());
    std::printf("[bench] models: %s + %s\n", detModel.c_str(), recModel.c_str());

    const auto warmup = timeIterations(1, [&] { Kaiwa::OCR::warmUpEngine(engine); });
    const nlohmann::json effective = {
        {"profile", profile},
        {"threads", threads},
        {"max_side", engine.maxSide()},
        {"allow_spinning", config.allow_spinning},
        {"requested_provider", provider},
        {"active_provider", engine.executionProvider()},
        {"precision", config.precision},
        {"det_threshold", engine.detThreshold()},
        {"rec_threshold", engine.recThreshold()},
        {"det_model", detModel},
        {"rec_model", recModel},
        {"dictionary", config.dict_path},
        {"load_ms", load[0]},
        {"app_warmup_ms", warmup[0]},
        {"gpu_min_det_pixels", engine.gpuMinDetPixels()},
        {"gpu_min_rec_columns", engine.gpuMinRecColumns()},
        {"timing_scope", "engine plus separately timed language stages; no capture or UI queue"}};
    std::printf("[bench] effective: %s\n", effective.dump().c_str());

    if (!watchLatencyVideo.empty())
    {
        Kaiwa::Bench::WatchLatencyOptions latency;
        latency.video = watchLatencyVideo;
        latency.bandTop = watchBand;
        latency.bandLeft = watchLeft;
        latency.bandRight = watchRight;
        latency.startAt = replay.startAt;
        latency.seconds = replay.seconds;
        latency.width = replay.width;
        latency.height = replay.height;
        return Kaiwa::Bench::measureWatchLatency(latency, engine);
    }
    if (replaying)
    {
        return Kaiwa::Bench::replayScreenText(replay, engine);
    }

    auto search = Search::DictSearch::sharedInstance();
    // The words the overlay shows (Segmenter::words), timed as it runs them.
    const auto tokenize = [&](const std::string &text) { return Segmenter::words(text, *search); };
    // The surface index builds once per process; the app builds it at startup.
    (void)tokenize("\xe6\x97\xa5\xe6\x9c\xac");

    std::vector<fs::path> cases;
    std::error_code ec;
    for (const auto &entry : fs::directory_iterator(casesDir, ec))
    {
        if (entry.is_directory() && fs::exists(entry.path() / "image.png"))
        {
            cases.push_back(entry.path());
        }
    }
    std::sort(cases.begin(), cases.end());
    if (cases.empty())
    {
        std::printf("kaiwa_bench: no cases in %s\n", casesDir.c_str());
        return 1;
    }

    std::vector<CaseResult> results;
    for (const auto &caseDir : cases)
    {
        const std::string name = caseDir.filename().string();
        if (!only.empty() && name != only)
        {
            continue;
        }

        const Kaiwa::OCR::Raster::Image image = Kaiwa::OCR::readPngAsBgr((caseDir / "image.png").string());
        if (image.empty())
        {
            std::printf("[bench] %-16s SKIPPED (unreadable image)\n", name.c_str());
            continue;
        }
        const std::u32string expected = normalise(readFile(caseDir / "expected.txt"));
        if (expected.empty())
        {
            // Skipped rather than scored. A case with no expected text reads
            // as 0% accuracy, which looks exactly like a total recognition
            // failure - so a fixture added without its expected.txt would
            // show up as a regression in the engine.
            std::printf("[bench] %-16s SKIPPED (no expected.txt)\n", name.c_str());
            continue;
        }

        Kaiwa::OCR::OCREngineResult recognised;
        std::vector<double> detSamples;
        std::vector<double> recSamples;
        // Report the first encounter separately, then measure warmed repeats.
        const auto firstCase = timeIterations(1, [&] { recognised = engine.recognize(image.view()); });
        const auto ocrSamples = timeIterations(iterations,
                                               [&]
                                               {
                                                   recognised = engine.recognize(image.view());
                                                   detSamples.push_back(recognised.det_ms);
                                                   recSamples.push_back(recognised.rec_ms);
                                               });

        const std::string joined = inReadingOrder(recognised, japaneseOnly);
        const std::u32string actual = normalise(joined);

        if (showText)
        {
            std::printf("[text] %s: %zu region(s), in reading order\n", name.c_str(), recognised.items.size());
            int32_t index = 0;
            for (const auto &region : regionsInReadingOrder(recognised, japaneseOnly))
            {
                std::printf("  %2d | %s\n", index++, region.c_str());
            }
        }

        std::vector<Tokenizer::Token> tokens;
        std::size_t tokenCount = 0;
        const auto tokenizeSamples = timeIterations(iterations,
                                                    [&]
                                                    {
                                                        tokenCount = 0;
                                                        for (const auto &item : recognised.items)
                                                        {
                                                            tokens = tokenize(item.text);
                                                            tokenCount += tokens.size();
                                                        }
                                                    });

        // Stage 3: the card. The first word the tokenizer resolved, built the
        // way the hover builds it - examples included, no abandon signal.
        std::string cardWord;
        for (const auto &item : recognised.items)
        {
            for (const auto &token : tokenize(item.text))
            {
                if (token.known)
                {
                    cardWord = token.text;
                    break;
                }
            }
            if (!cardWord.empty())
            {
                break;
            }
        }
        std::size_t cardEntries = 0;
        std::vector<double> cardSamples;
        if (!cardWord.empty())
        {
            cardSamples = timeIterations(iterations,
                                         [&]
                                         {
                                             const SnippetInfo info = buildSnippetCard(*search, cardWord, true);
                                             cardEntries = info.getWords().size();
                                         });
        }

        CaseResult result;
        result.name = name;
        result.expectedChars = expected.size();
        result.recognisedChars = actual.size();
        result.regions = recognised.items.size();
        // Never divides by zero: a case without expected text was skipped above.
        result.characterErrorRate =
            static_cast<double>(editDistance(expected, actual)) / static_cast<double>(expected.size());
        result.firstCaseMs = firstCase[0];
        result.ocr = summarise(ocrSamples);
        result.det = summarise(detSamples);
        result.rec = summarise(recSamples);
        result.detPixels = recognised.det_pixels;
        result.detOnGpu = recognised.det_on_gpu;
        result.recColumns = recognised.rec_columns;
        result.recOnGpu = recognised.rec_on_gpu;
        result.detRaced = recognised.det_raced;
        result.recRaced = recognised.rec_raced;
        result.tokenize = summarise(tokenizeSamples);
        result.tokens = tokenCount;
        result.card = summarise(cardSamples);
        result.cardWord = cardWord;
        result.cardEntries = cardEntries;
        results.push_back(result);
    }

    std::printf("\n%-16s %7s %7s %8s %9s %9s %9s %9s %9s %9s %9s %9s\n", "case", "chars", "regions", "CER", "ocr p50",
                "ocr p95", "det p50", "rec p50", "tok p50", "card p50", "card p95", "total p50");
    for (const auto &result : results)
    {
        std::printf("%-16s %7zu %7zu %7.1f%% %9.1f %9.1f %9.1f %9.1f %9.2f %9.1f %9.1f %9.1f\n", result.name.c_str(),
                    result.expectedChars, result.regions, result.characterErrorRate * 100.0, result.ocr.p50,
                    result.ocr.p95, result.det.p50, result.rec.p50, result.tokenize.p50, result.card.p50,
                    result.card.p95, result.ocr.p50 + result.tokenize.p50 + result.card.p50);
    }
    // Where each stage ran, beside the work that decided it.
    std::printf("\n%-16s %12s %8s %12s %8s\n", "case", "det pixels", "det on", "rec columns", "rec on");
    for (const auto &result : results)
    {
        std::printf("%-16s %12lld %8s %12lld %8s\n", result.name.c_str(), static_cast<long long>(result.detPixels),
                    result.detOnGpu ? "GPU" : "CPU", static_cast<long long>(result.recColumns),
                    result.recOnGpu ? "GPU" : "CPU");
    }
    for (const auto &result : results)
    {
        if (!result.cardWord.empty())
        {
            std::printf("  card for %-16s word %s, %zu entries\n", result.name.c_str(), result.cardWord.c_str(),
                        result.cardEntries);
        }
    }

    // Two fixed words, off any image: a particle a reader points at by
    // accident every minute, and the chain #336 measured at 92 s before the
    // candidate cap. Their cost is the card's floor and its worst case.
    struct FixedWord
    {
        const char *word = nullptr;
        const char *note = nullptr;
        Stage first{}; ///< The fast pass: what the hover shows first, no examples.
        Stage stage{};
        Stage words{}; ///< The examples cut into words, when their page is opened.
        std::size_t entries = 0;
    };
    FixedWord fixedWords[] = {
        {"\xE3\x81\xA6", "a kana particle"}, // ã¦
        {"\xE3\x81\x97\xE3\x81\xA6\xE3\x81\x84\xE3\x81\xBE\xE3\x81\x99",
         "the #336 chain"}, // ãã¦ãã¾ã
        {"\xE9\xA3\x9F\xE3\x81\xB9\xE3\x82\x8B", "a common verb"},
        {"\xE3\x81\x99\xE3\x82\x8B", "the commonest reading: 28,678 example rows"}, // é£ã¹ã
    };
    std::printf("\ncard build, fixed words   %9s %9s %9s %9s %8s\n", "first", "p50", "p95", "words", "entries");
    for (auto &fixed : fixedWords)
    {
        // The worker publishes the card without examples first and fills
        // them in after (kaiwa_snippet.cc): "first" is that first view.
        fixed.first =
            summarise(timeIterations(iterations, [&] { (void)buildSnippetCard(*search, fixed.word, false); }));
        const auto samples = timeIterations(iterations,
                                            [&]
                                            {
                                                const SnippetInfo info = buildSnippetCard(*search, fixed.word, true);
                                                fixed.entries = info.getWords().size();
                                            });
        fixed.stage = summarise(samples);
        // The examples' words are made when the card's Examples page is
        // opened (SnippetProcessor::requestExampleWords), not with the card.
        const SnippetInfo card = buildSnippetCard(*search, fixed.word, true);
        fixed.words = summarise(timeIterations(iterations,
                                               [&]
                                               {
                                                   SnippetInfo described = card;
                                                   (void)describeExampleWords(*search, described);
                                               }));
        std::printf("  %-24s %9.1f %9.1f %9.1f %9.1f %8zu   (%s)\n", fixed.word, fixed.first.p50, fixed.stage.p50,
                    fixed.stage.p95, fixed.words.p50, fixed.entries, fixed.note);
    }
    std::printf("\nCER is character error rate against the case's expected text: 0%% is perfect,\n"
                "and it rises when the engine misreads OR drops text. Read it beside the timing:\n"
                "recognising less is always faster.\n");

    if (!jsonPath.empty())
    {
        std::ofstream out(jsonPath);
        if (out)
        {
            out << "{\n  \"configuration\": " << effective.dump() << ",\n  \"iterations\": " << iterations
                << ",\n  \"threads\": " << threads << ",\n  \"cases\": [\n";
            for (std::size_t i = 0; i < results.size(); ++i)
            {
                const auto &r = results[i];
                out << "    {\"case\": \"" << r.name << "\", \"expected_chars\": " << r.expectedChars
                    << ", \"recognised_chars\": " << r.recognisedChars << ", \"regions\": " << r.regions
                    << ", \"first_case_ms\": " << r.firstCaseMs << ", \"cer\": " << r.characterErrorRate
                    << ", \"ocr_p50_ms\": " << r.ocr.p50 << ", \"ocr_p95_ms\": " << r.ocr.p95
                    << ", \"det_p50_ms\": " << r.det.p50 << ", \"rec_p50_ms\": " << r.rec.p50
                    << ", \"det_pixels\": " << r.detPixels << ", \"det_gpu\": " << (r.detOnGpu ? "true" : "false")
                    << ", \"rec_columns\": " << r.recColumns << ", \"rec_gpu\": " << (r.recOnGpu ? "true" : "false")
                    << ", \"det_raced\": " << (r.detRaced ? "true" : "false")
                    << ", \"rec_raced\": " << (r.recRaced ? "true" : "false")
                    << ", \"tokenize_p50_ms\": " << r.tokenize.p50 << ", \"tokens\": " << r.tokens
                    << ", \"card_word\": \"" << r.cardWord << "\", \"card_p50_ms\": " << r.card.p50
                    << ", \"card_p95_ms\": " << r.card.p95 << ", \"card_entries\": " << r.cardEntries << "}"
                    << (i + 1 < results.size() ? "," : "") << "\n";
            }
            out << "  ],\n  \"card_fixed_words\": [\n";
            for (std::size_t i = 0; i < std::size(fixedWords); ++i)
            {
                const auto &f = fixedWords[i];
                out << "    {\"word\": \"" << f.word << "\", \"first_p50_ms\": " << f.first.p50
                    << ", \"p50_ms\": " << f.stage.p50 << ", \"p95_ms\": " << f.stage.p95
                    << ", \"words_p50_ms\": " << f.words.p50 << ", \"entries\": " << f.entries << "}"
                    << (i + 1 < std::size(fixedWords) ? "," : "") << "\n";
            }
            out << "  ]\n}\n";
            std::printf("\n[bench] results written to %s\n", jsonPath.c_str());
        }
    }

    kaiwaCoreShutdown();
    return 0;
}
