/**
 * @file familiarity.cc
 * @brief The familiarity rule (spec 022, US2). No queries, no window.
 */
#include "familiarity.hpp"

#include <algorithm>
#include <string>

namespace KaiwaUI
{
namespace
{
/// The thresholds as they will actually be applied. A learner who sets
/// `known` below `learning` has said something contradictory; rather than
/// crash or silently pick one, the stricter reading wins - Known is never
/// easier to reach than Learning - and `familiarityLegend` reports these
/// repaired numbers, so the legend describes what the code does.
FamiliarityRule effective(const FamiliarityRule &rule)
{
    FamiliarityRule out = rule;
    out.learningDays = (std::max)(0, out.learningDays);
    out.knownDays = (std::max)(out.knownDays, out.learningDays);
    return out;
}
} // namespace

Familiarity familiarityOf(int distinctDays, bool savedToFlashcards, const FamiliarityRule &rule)
{
    const FamiliarityRule r = effective(rule);
    if (distinctDays >= r.knownDays && r.knownDays > 0)
    {
        return Familiarity::Known;
    }
    // Saving a word is a deliberate act of study. It cannot make a word Known
    // - the learner has not met it again yet - but it is not New either.
    if (distinctDays >= r.learningDays || savedToFlashcards)
    {
        return Familiarity::Learning;
    }
    return Familiarity::New;
}

const char *familiarityName(Familiarity f)
{
    switch (f)
    {
    case Familiarity::Known:
        return "known";
    case Familiarity::Learning:
        return "learning";
    case Familiarity::New:
        break;
    }
    return "new";
}

std::string familiarityLegend(const FamiliarityRule &rule)
{
    const FamiliarityRule r = effective(rule);
    std::string out;
    out += "new - you have not looked this up yet\n";
    out += "learning - looked up on " + std::to_string(r.learningDays) +
           (r.learningDays == 1 ? " day, or saved to your flashcards\n"
                                : " different days, or saved to your flashcards\n");
    out += "known - looked up on " + std::to_string(r.knownDays) + (r.knownDays == 1 ? " day\n" : " different days\n");
    out += "Different days, not repeats: five lookups in a minute say less than one on each of five days.";
    return out;
}

} // namespace KaiwaUI
