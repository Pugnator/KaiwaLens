/**
 * @file game_corpus.hpp
 * @brief Build a trimmed corpus containing only what the games read (#360).
 *
 * The full corpus is ~720 MB because it serves an OCR reading tool: every
 * JMdict gloss language, every Tatoeba sentence and its Russian
 * translations, raw KanjiVG SVG, morphology. A game shell needs a fraction
 * of that, and on mobile the difference decides whether the app ships at
 * all — so the trimming happens here, on a desktop or in CI, and the phone
 * only ever downloads the result. Nothing compiles dictionaries on a phone.
 *
 * Every cut below is a measured one, not a guess; the numbers in the
 * comments come from the real corpus this was developed against.
 */

#pragma once

#include "kaiwa_api.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace DictManagement
{

struct GameCorpusOptions
{
    /**
     * @brief Sentences kept per indexed word (0 = keep all).
     *
     * The single biggest lever. The corpus averages ~40 sentences per word;
     * the games sample a handful and stop. Keeping 12 (best examples first)
     * costs no vocabulary coverage — all ~29k indexed words survive — and
     * cascades into the sentence and translation tables.
     */
    int sentencesPerWord = 12;
    /// Drop non-English glosses. 70% of GLOSS is German/Dutch/Hungarian/…,
    /// and the app only ever displays English (gloss_by_id hardcodes it).
    bool englishGlossesOnly = true;
    /// Blank KanjiVG's raw SVG column (38 MB): the games draw from the
    /// parsed stroke table. The column stays so the schema is identical.
    bool dropRawSvg = true;
    /**
     * @brief Tatoeba ids that must survive the cap, whatever it says.
     *
     * The level-filtered modes need sentences where nearly every word is
     * N5/N4, and those are rare — a few hundred in a quarter-million. Which
     * sentences those are cannot be decided in SQL: the test counts
     * TOKENIZER tokens (particles included), and a plain-SQL approximation
     * over the index table picks a different, largely disjoint set — it
     * measured 142 survivors where the real rig found 13. So the caller
     * tokenizes and says; kaiwa_cli --make-game-corpus does this.
     */
    std::vector<std::uint32_t> protectSentences;
};

struct GameCorpusResult
{
    bool ok = false;
    std::string error;
    std::uint64_t sourceBytes = 0;
    std::uint64_t outputBytes = 0;
};

/**
 * @brief Write a game-sized copy of @p sourcePath to @p destPath.
 *
 * The source is opened read-only and never modified. @p destPath is
 * overwritten if it exists. @p progress, when set, receives one line per
 * step for CLI reporting.
 */
KAIWA_API GameCorpusResult makeGameCorpus(const std::string &sourcePath, const std::string &destPath,
                                          const GameCorpusOptions &options = {},
                                          const std::function<void(const std::string &)> &progress = {});

struct GameCorpusFetch
{
    bool ok = false;
    std::string error;
    std::string path;    ///< The installed corpus, when ok.
    std::string version; ///< Manifest version that was installed.
};

/**
 * @brief Download the published game corpus and install it at @p destPath.
 *
 * The counterpart to makeGameCorpus: that one builds the artifact on a
 * desktop, this one fetches it. The standalone game and the phone then
 * provision identically — neither compiles a dictionary, both read the
 * same manifest from the same host.
 *
 * Verifies the SHA-256 the manifest declares BEFORE decompressing: a
 * truncated SQLite file does not announce itself, it fails strangely
 * later, deep inside a game.
 *
 * @param progress Receives (stage, percent); percent is -1 when unknown.
 * @param cancelled Polled during the transfer; returning true aborts.
 *
 * Blocking — network and disk. Call from a worker thread.
 */
KAIWA_API GameCorpusFetch fetchGameCorpus(const std::string &manifestUrl, const std::string &destPath,
                                          const std::function<void(const std::string &, int)> &progress = {},
                                          const std::function<bool()> &cancelled = {});

} // namespace DictManagement
