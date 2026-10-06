/**
 * @file familiarity.cc
 * @brief The familiarity rule (spec 022, US2). No queries, no window.
 */
#include "familiarity.hh"

#include "ui_text.hh"

#include <cstdint>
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

Familiarity familiarityOf(int32_t distinctDays, bool savedToFlashcards, const FamiliarityRule &rule)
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
    // One whole phrase per line, each in the learner's language, and the
    // day counts as plurals: "1 day" was chosen in code before, which only
    // English grammar survives (spec 024, research R17 F3).
    namespace ui = KaiwaUI::Text;
    std::string out;
    out += ui::tr("card.familiarity.new");
    out += '\n';
    out += ui::plural("card.familiarity.learning", r.learningDays);
    out += '\n';
    out += ui::plural("card.familiarity.known", r.knownDays);
    out += '\n';
    out += ui::tr("card.familiarity.note");
    return out;
}

} // namespace KaiwaUI
