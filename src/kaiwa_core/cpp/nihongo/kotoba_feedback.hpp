/**
 * @file kotoba_feedback.hpp
 * @brief Wordle-style kana feedback algorithm for ことばバトル.
 *
 * Internal header — not part of the public API.
 */

#pragma once

#include <nihongo/kotoba_battle.hpp>
#include <string>
#include <vector>

namespace Kotoba
{

    /**
     * @brief Compute per-character feedback for a kana guess against a target.
     *
     * Two-pass algorithm:
     *   1) Mark exact positional matches as Correct (green).
     *   2) For remaining characters, mark those present in the target as
     *      WrongPosition (yellow), consuming one target char per match.
     *   3) Mark everything else as NotInWord (grey).
     *
     * Operates on full-width kana codepoints (UTF-8 input is split into
     * individual kana characters before comparison).
     *
     * @param guess   The player's guess (kana string, UTF-8).
     * @param target  The target word's reading (kana string, UTF-8).
     * @return        Per-character feedback vector.
     */
    std::vector<CharFeedback> computeFeedback(const std::string &guess,
                                              const std::string &target);

} // namespace Kotoba
