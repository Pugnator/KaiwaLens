/**
 * @file translation_source.cc
 * @brief The translation line's one invariant, enforced (spec 022, US4).
 */
#include "translation_source.hpp"

#include "ui_text.hpp"

namespace KaiwaUI
{

TranslationLine buildTranslationLine(const std::string &corpusText, const std::string &translatorName,
                                     const std::string &translatorText, const std::string &translatorError,
                                     std::time_t now)
{
    TranslationLine line;

    // The corpus first: offline, exact, and named the same way every time.
    if (!corpusText.empty())
    {
        line.source = TranslationSourceKind::Corpus;
        line.sourceName = KaiwaUI::Text::tr("watch.source.examples");
        line.text = corpusText;
        line.at = now;
        return line;
    }

    // No configured translator means no translator was contacted, so nothing
    // it "returned" can be shown - whatever a caller passes here.
    if (translatorName.empty())
    {
        return line;
    }

    if (!translatorText.empty())
    {
        line.source = TranslationSourceKind::External;
        line.sourceName = translatorName;
        line.text = translatorText;
        line.at = now;
        return line;
    }

    // A configured translator that produced nothing. Say which one and why,
    // and do NOT substitute another source: a silent fall back would show one
    // source's text under another source's name.
    // Whole sentences with the values in them; the error is the
    // translator's own, shown as it came (spec 024, research R17 F11).
    line.failure =
        translatorError.empty()
            ? KaiwaUI::Text::fill("watch.translator.unreachable", {{"name", translatorName}})
            : KaiwaUI::Text::fill("watch.translator.failed", {{"name", translatorName}, {"detail", translatorError}});
    return line;
}

std::string noTranslationMessage()
{
    return KaiwaUI::Text::tr("watch.no_translation");
}

std::string translationRowText(const TranslationLine &line)
{
    if (line.pending)
    {
        return KaiwaUI::Text::tr("watch.translation.pending");
    }
    if (line.source == TranslationSourceKind::None || line.text.empty())
    {
        return line.failure.empty() ? noTranslationMessage() : line.failure;
    }
    return KaiwaUI::Text::fill("watch.translation_from", {{"text", line.text}, {"source", line.sourceName}});
}

std::string translationNote(const TranslationLine &line)
{
    if (line.pending)
    {
        return {};
    }
    if (line.source == TranslationSourceKind::None || line.text.empty())
    {
        return KaiwaUI::Text::tr(line.failure.empty() ? KaiwaUI::Text::key("watch.no_translation.how")
                                                      : KaiwaUI::Text::key("watch.translator.how"));
    }
    return KaiwaUI::Text::fill(line.source == TranslationSourceKind::Corpus
                                   ? KaiwaUI::Text::key("watch.translation.note.examples")
                                   : KaiwaUI::Text::key("watch.translation.note.translator"),
                               {{"source", line.sourceName}, {"time", KaiwaUI::Text::shortTime(line.at)}});
}

std::string describeTranslation(const TranslationLine &line)
{
    if (line.pending)
    {
        return "pending";
    }
    switch (line.source)
    {
    case TranslationSourceKind::Corpus:
    case TranslationSourceKind::External:
        return "from " + line.sourceName;
    case TranslationSourceKind::None:
        break;
    }
    return line.failure.empty() ? "no source" : line.failure;
}

} // namespace KaiwaUI
