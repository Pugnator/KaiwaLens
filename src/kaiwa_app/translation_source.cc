/**
 * @file translation_source.cc
 * @brief The translation line's one invariant, enforced (spec 022, US4).
 */
#include "translation_source.hpp"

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
        line.sourceName = "example sentence corpus";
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
    line.failure = translatorName + (translatorError.empty() ? " was unreachable" : " failed: " + translatorError);
    return line;
}

std::string noTranslationMessage()
{
    return "No translation available for this line. Sentences from the example corpus are translated; for anything "
           "else, set a translator in Settings.";
}

std::string describeTranslation(const TranslationLine &line)
{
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
