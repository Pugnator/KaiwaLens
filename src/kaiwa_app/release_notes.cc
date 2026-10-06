/// @file release_notes.cc
/// @brief Parsing the changelog, and deciding which greeting a launch earns.

#include "release_notes.hh"

#include <cstdint>
#include <algorithm>
#include <cctype>
#include <sstream>

#define INCBIN_PREFIX notes_
#include "../kaiwa_core/cpp/incbin.h"

/// The changelog at the repository root, compiled in. Not downloaded and not
/// installed beside the executable: the notes must be there on the very first
/// launch, before any network call and before the corpus exists.
INCTXT(ReleaseNotes, "RELEASE-NOTES.md");

namespace KaiwaUI::Release
{

namespace
{

std::string trim(const std::string &s)
{
    std::size_t b = 0;
    std::size_t e = s.size();
    const auto space = [](uint8_t c) { return std::isspace(c) != 0; };
    while (b < e && space(static_cast<uint8_t>(s[b])))
    {
        ++b;
    }
    while (e > b && space(static_cast<uint8_t>(s[e - 1])))
    {
        --e;
    }
    return s.substr(b, e - b);
}

/// Strip the separator a headline is written with: "0.40.28 — The strip".
/// Both the em dash and the plain hyphen, because both get typed.
std::string stripLeadingDash(const std::string &s)
{
    static const std::string kEmDash = "\xe2\x80\x94"; // —
    static const std::string kEnDash = "\xe2\x80\x93"; // –
    std::string out = trim(s);
    for (const std::string &dash : {kEmDash, kEnDash, std::string("-")})
    {
        if (out.rfind(dash, 0) == 0)
        {
            return trim(out.substr(dash.size()));
        }
    }
    return out;
}

/// One dotted component as a number. Anything that is not a number is 0,
/// which is what keeps a hand-edited version out of the exception path.
int32_t componentAt(const std::string &version, std::size_t index)
{
    std::size_t start = 0;
    for (std::size_t i = 0; i < index; ++i)
    {
        const std::size_t dot = version.find('.', start);
        if (dot == std::string::npos)
        {
            return 0;
        }
        start = dot + 1;
    }
    int32_t value = 0;
    bool any = false;
    for (std::size_t i = start; i < version.size() && version[i] != '.'; ++i)
    {
        if (std::isdigit(static_cast<uint8_t>(version[i])) == 0)
        {
            break;
        }
        value = value * 10 + (version[i] - '0');
        any = true;
    }
    return any ? value : 0;
}

std::size_t componentCount(const std::string &version)
{
    if (version.empty())
    {
        return 0;
    }
    return static_cast<std::size_t>(std::count(version.begin(), version.end(), '.')) + 1;
}

} // namespace

int32_t compareVersions(const std::string &a, const std::string &b)
{
    const std::size_t n = std::max(componentCount(a), componentCount(b));
    for (std::size_t i = 0; i < n; ++i)
    {
        const int32_t x = componentAt(a, i);
        const int32_t y = componentAt(b, i);
        if (x != y)
        {
            return x < y ? -1 : 1;
        }
    }
    return 0;
}

std::vector<Entry> parseNotes(const std::string &markdown)
{
    std::vector<Entry> out;
    std::istringstream in(markdown);
    std::string line;
    // Whether the last line was a change, so that an indented line under
    // it continues it. The notes wrap at 80 columns; reading only the
    // "- " line showed every longer change cut off mid-sentence.
    bool inItem = false;
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        const std::string text = trim(line);

        const bool indented = !line.empty() && (line.front() == ' ' || line.front() == '\t');
        if (inItem && indented && !text.empty() && text.rfind("- ", 0) != 0)
        {
            out.back().items.back() += ' ' + text;
            continue;
        }
        inItem = false;

        if (text.rfind("## ", 0) == 0)
        {
            const std::string rest = trim(text.substr(3));
            if (rest.empty())
            {
                continue;
            }
            Entry entry;
            const std::size_t space = rest.find(' ');
            if (space == std::string::npos)
            {
                entry.version = rest;
            }
            else
            {
                entry.version = rest.substr(0, space);
                entry.headline = stripLeadingDash(rest.substr(space + 1));
            }
            out.push_back(std::move(entry));
            continue;
        }

        // A bullet before any heading belongs to no release, so it is
        // dropped rather than attached to whatever comes next.
        if (!out.empty() && text.rfind("- ", 0) == 0)
        {
            const std::string item = trim(text.substr(2));
            if (!item.empty())
            {
                out.back().items.push_back(item);
                inItem = true;
            }
        }
    }
    return out;
}

Greeting decideGreeting(const std::string &current, const std::string &lastSeen, bool tourDone)
{
    if (lastSeen.empty())
    {
        // Nobody has run this copy. A changelog against a version they never
        // had says nothing; show them the product instead.
        return tourDone ? Greeting::None : Greeting::Tour;
    }
    if (compareVersions(lastSeen, current) < 0)
    {
        return Greeting::WhatsNew;
    }
    return tourDone ? Greeting::None : Greeting::Tour;
}

bool offerNewTour(bool oldTourDone, bool alreadyOffered, bool newTourStarted)
{
    return oldTourDone && !alreadyOffered && !newTourStarted;
}

std::vector<Entry> entriesSince(const std::vector<Entry> &all, const std::string &lastSeen, const std::string &current,
                                std::size_t max)
{
    std::vector<Entry> out;
    for (const Entry &entry : all)
    {
        if (out.size() >= max)
        {
            break;
        }
        if (!lastSeen.empty() && compareVersions(entry.version, lastSeen) <= 0)
        {
            continue;
        }
        if (!current.empty() && compareVersions(entry.version, current) > 0)
        {
            // A release the running build does not contain. The notes file
            // travels with the source and can be ahead of an installed
            // binary; announcing those would promise what is not there.
            continue;
        }
        out.push_back(entry);
    }
    std::sort(out.begin(), out.end(),
              [](const Entry &a, const Entry &b) { return compareVersions(a.version, b.version) > 0; });
    return out;
}

const std::vector<Entry> &embeddedNotes()
{
    static const std::vector<Entry> parsed = parseNotes(std::string(notes_ReleaseNotesData, notes_ReleaseNotesSize));
    return parsed;
}

} // namespace KaiwaUI::Release
