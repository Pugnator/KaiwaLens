/**
 * @file familiarity.hh
 * @brief How well the learner knows a word, from their own lookup history
 *        (spec 022, US2).
 *
 * The signal already exists: Notes::LookupLog records, per word, how many
 * DISTINCT DAYS it was looked up, alongside the raw count. Distinct days is
 * the honest measure - five lookups in one minute say less than one lookup on
 * each of five days - and it is why the log stores both.
 *
 * The rule is a total function of that number and two thresholds. It queries
 * nothing, so the learner can be shown exactly the rule that coloured their
 * screen, and a wrong colour is either a wrong count or a wrong threshold,
 * never a mystery. The legend text is built from the same struct, so the words
 * on screen and the behaviour cannot drift apart.
 *
 * Renderer-free on purpose, like popup_text and furigana_layout: kaiwa_app has
 * no GUI test harness, so anything that must be asserted lives here.
 */
#pragma once

#include <cstdint>
#include <string>

namespace KaiwaUI
{

/// What the strip says about a word. Never stored: recomputed per render from
/// the log, so it cannot fall out of date.
enum class Familiarity
{
    New,
    Learning,
    Known
};

/// The thresholds, in distinct days. Defaults are `[H]` until playtested and
/// are persisted under `strip.familiarity.learning_days` / `.known_days`.
struct FamiliarityRule
{
    int32_t learningDays = 2; ///< [H]
    int32_t knownDays = 5;    ///< [H]
};

/**
 * @brief Classify one word.
 *
 * @param distinctDays  Distinct days looked up (Notes::LookupStats).
 * @param savedToFlashcards True once the learner exported it - a deliberate
 *        act of study, which is worth at least Learning whatever the count
 *        says (spec US3 scenario 2).
 *
 * Boundaries are inclusive: exactly `learningDays` is Learning, exactly
 * `knownDays` is Known. A rule with `knownDays < learningDays` is not a
 * crash - the stricter reading wins and the legend states what is in force.
 */
Familiarity familiarityOf(int32_t distinctDays, bool savedToFlashcards, const FamiliarityRule &rule);

/// The legend's own words, built from the rule so the screen cannot describe
/// a rule the code is not applying (constitution IV).
std::string familiarityLegend(const FamiliarityRule &rule);

/// The name shown to the learner. Never an internal term.
const char *familiarityName(Familiarity f);

} // namespace KaiwaUI
