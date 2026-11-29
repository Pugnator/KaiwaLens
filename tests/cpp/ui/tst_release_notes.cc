/**
 * @file tst_release_notes.cc
 * @brief What the application greets you with, and what it says changed.
 *
 * Two things here can be wrong in ways nobody would notice until a release:
 * the version arithmetic, which decides whether you are greeted at all, and
 * the changelog parser, which decides what you are told. Both are total
 * functions of their inputs, so both are asserted here rather than found in
 * the field.
 *
 * The case that motivated the version comparison: 0.40.9 against 0.40.28.
 * String comparison puts "0.40.9" AFTER "0.40.28", so an update from 9 to 28
 * would have shown nothing at all.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "release_notes.hh"

using namespace KaiwaUI::Release;

TEST(ReleaseVersions, OrdersNumericallyNotAlphabetically)
{
    EXPECT_LT(compareVersions("0.40.9", "0.40.28"), 0) << "the whole reason this function exists";
    EXPECT_GT(compareVersions("0.40.28", "0.40.9"), 0);
    EXPECT_EQ(compareVersions("0.40.28", "0.40.28"), 0);
    EXPECT_LT(compareVersions("0.39.99", "0.40.0"), 0);
    EXPECT_GT(compareVersions("1.0.0", "0.99.99"), 0);
}

TEST(ReleaseVersions, MissingAndMalformedComponentsAreZeroNotAThrow)
{
    EXPECT_EQ(compareVersions("1.2", "1.2.0"), 0) << "a missing component is zero";
    EXPECT_LT(compareVersions("1.2", "1.2.1"), 0);
    // A hand-edited settings file must not be able to stop the greeting.
    EXPECT_NO_THROW((void)compareVersions("nonsense", "1.0.0"));
    EXPECT_LT(compareVersions("nonsense", "1.0.0"), 0);
    EXPECT_EQ(compareVersions("", ""), 0);
}

TEST(ReleaseVersions, ACandidateComesBeforeItsRelease)
{
    EXPECT_LT(compareVersions("1.0.0-rc.2", "1.0.0"), 0);
    EXPECT_LT(compareVersions("1.0.0-rc.2", "1.0.0-rc.10"), 0);
    EXPECT_GT(compareVersions("1.0.0-rc.1", "0.99.12"), 0);
}

TEST(ReleaseGreeting, AFreshInstallGetsTheTourAndNotAChangelog)
{
    // Nothing recorded: nobody has run this copy. A list of changes against
    // a version they never had says nothing to them.
    EXPECT_EQ(decideGreeting("0.40.31", "", false), Greeting::Tour);
    // Tour already done, still no version recorded: nothing to say.
    EXPECT_EQ(decideGreeting("0.40.31", "", true), Greeting::None);
}

TEST(ReleaseGreeting, AnUpdateGetsTheNotes)
{
    EXPECT_EQ(decideGreeting("0.40.31", "0.40.28", true), Greeting::WhatsNew);
    EXPECT_EQ(decideGreeting("0.40.28", "0.40.9", true), Greeting::WhatsNew) << "numeric, not alphabetical";
}

TEST(ReleaseGreeting, AnOrdinaryLaunchSaysNothing)
{
    EXPECT_EQ(decideGreeting("0.40.31", "0.40.31", true), Greeting::None);
    // A downgrade, or a settings file carried back to an older install.
    // Announcing changes that are not in the running build would be a lie.
    EXPECT_EQ(decideGreeting("0.40.28", "0.40.31", true), Greeting::None);
}

TEST(ReleaseNotesParser, ReadsVersionsHeadlinesAndItems)
{
    const std::string md = "# What's new\n"
                           "\n"
                           "Prose that belongs to nobody.\n"
                           "\n"
                           "## 0.40.31 \xe2\x80\x94 Learn new words\n"
                           "- Deals a day's words you have not met.\n"
                           "- Words you miss come back once.\n"
                           "\n"
                           "## 0.40.28 - The word card lands where you are looking\n"
                           "- The card opens beside the text you captured.\n";

    const auto entries = parseNotes(md);
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0].version, "0.40.31");
    EXPECT_EQ(entries[0].headline, "Learn new words") << "the em dash is a separator, not part of the headline";
    ASSERT_EQ(entries[0].items.size(), 2u);
    EXPECT_EQ(entries[0].items[0], "Deals a day's words you have not met.");
    EXPECT_EQ(entries[1].version, "0.40.28");
    EXPECT_EQ(entries[1].headline, "The word card lands where you are looking") << "a plain hyphen separates too";
    EXPECT_EQ(entries[1].items.size(), 1u);
}

TEST(ReleaseNotesParser, AnIndentedLineContinuesTheChangeAboveIt)
{
    // The notes wrap at 80 columns. Reading only the "- " line cut every
    // longer change off mid-sentence on the What's New screen.
    const auto entries = parseNotes("## 1.0.0\n"
                                    "- The first launch downloads about 280 MB\n"
                                    "  instead of roughly 800 MB.\n"
                                    "- A second change.\n"
                                    "\n"
                                    "  An indented line after a blank one is prose, not the change.\n"
                                    "Unindented prose ends it too.\n"
                                    "  So this is not joined either.\n");
    ASSERT_EQ(entries.size(), 1u);
    ASSERT_EQ(entries[0].items.size(), 2u);
    EXPECT_EQ(entries[0].items[0], "The first launch downloads about 280 MB instead of roughly 800 MB.");
    EXPECT_EQ(entries[0].items[1], "A second change.");
}

TEST(ReleaseNotesParser, MalformedInputLosesEntriesRatherThanThrowing)
{
    // A broken changelog must not stop the application starting.
    EXPECT_NO_THROW((void)parseNotes(""));
    EXPECT_TRUE(parseNotes("").empty());
    // A bullet before any heading belongs to no release.
    EXPECT_TRUE(parseNotes("- orphan item\n").empty());
    // A heading with no version is not a release.
    EXPECT_TRUE(parseNotes("## \n- item\n").empty());
    // A different heading level is not a release either.
    EXPECT_TRUE(parseNotes("### 1.0.0\n- item\n").empty());
    // A version with no items is still a release.
    const auto bare = parseNotes("## 1.0.0\n");
    ASSERT_EQ(bare.size(), 1u);
    EXPECT_TRUE(bare[0].items.empty());
}

TEST(ReleaseNotesSelection, ADevBuildShowsTheNotesOfTheReleaseItIsBuiltTowards)
{
    const auto all = parseNotes("## 1.0.0\n- final\n"
                                "## 1.0.0-rc.1\n- candidate\n"
                                "## 0.99.3\n- beta\n");
    // 1.0.0-rc.1-dev ranks below 1.0.0-rc.1, but it holds that release's work.
    const auto dev = entriesSince(all, "0.99.3", "1.0.0-rc.1-dev");
    ASSERT_EQ(dev.size(), 1u);
    EXPECT_EQ(dev[0].version, "1.0.0-rc.1");
    // A candidate does not announce the release after it.
    const auto rc = entriesSince(all, "0.99.3", "1.0.0-rc.1");
    ASSERT_EQ(rc.size(), 1u);
    EXPECT_EQ(rc[0].version, "1.0.0-rc.1");
}

TEST(ReleaseNotesSelection, ShowsWhatWasMissedAndNothingUnreleased)
{
    const auto all = parseNotes("## 0.40.33\n- unreleased\n"
                                "## 0.40.31\n- newer\n"
                                "## 0.40.28\n- older\n"
                                "## 0.40.9\n- oldest\n");
    ASSERT_EQ(all.size(), 4u);

    // Skipped two releases: told about both.
    const auto since = entriesSince(all, "0.40.9", "0.40.31");
    ASSERT_EQ(since.size(), 2u);
    EXPECT_EQ(since[0].version, "0.40.31") << "newest first";
    EXPECT_EQ(since[1].version, "0.40.28");

    // 0.40.33 is in the notes but not in this build. Never announced.
    for (const auto &e : since)
    {
        EXPECT_NE(e.version, "0.40.33");
    }

    // Up to date: nothing to read.
    EXPECT_TRUE(entriesSince(all, "0.40.31", "0.40.31").empty());

    // Past a point this is a changelog, not a greeting.
    EXPECT_LE(entriesSince(all, "", "0.40.33", 2).size(), 2u);
}

TEST(ReleaseNotesSelection, TheShippedChangelogParses)
{
    // The file is compiled in, so a format mistake is a build that greets
    // people with an empty panel. This is the check that would catch it.
    const auto &notes = embeddedNotes();
    ASSERT_FALSE(notes.empty()) << "RELEASE-NOTES.md produced no entries — check the '## <version>' headings";
    for (const auto &entry : notes)
    {
        EXPECT_FALSE(entry.version.empty());
        EXPECT_EQ(entry.version.find(' '), std::string::npos) << "version carried a space: " << entry.version;
        EXPECT_FALSE(entry.items.empty()) << entry.version << " has a heading and nothing under it";
        for (const auto &item : entry.items)
        {
            EXPECT_FALSE(item.empty());
        }
    }
}

TEST(ReleaseNotesSelection, TheShippedNotesAreScreenTextNotMarkdown)
{
    // What's New draws every line as it is written, and the lines are
    // held to docs/UI-WRITING.md: "**Installing now asks...**" showed its
    // asterisks, and a change said "corpus" to people who never need the
    // word. The never-words are the English terms table's.
    const char *never[] = {"ocr", "snippet", "corpus", "popup", "token", "tokenizer", "unidic", "mecab"};
    const auto lower = [](std::string s)
    {
        for (char &c : s)
        {
            c = static_cast<char>(std::tolower(static_cast<uint8_t>(c)));
        }
        return s;
    };
    const auto hasWord = [](const std::string &text, const std::string &word)
    {
        for (std::size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1))
        {
            const std::size_t end = at + word.size();
            const bool startOk = at == 0 || !std::isalpha(static_cast<uint8_t>(text[at - 1]));
            const bool endOk = end >= text.size() || !std::isalpha(static_cast<uint8_t>(text[end]));
            if (startOk && endOk)
            {
                return true;
            }
        }
        return false;
    };
    for (const auto &entry : embeddedNotes())
    {
        std::vector<std::string> lines = entry.items;
        lines.push_back(entry.headline);
        for (const auto &line : lines)
        {
            EXPECT_EQ(line.find("**"), std::string::npos) << entry.version << ": markdown on screen: " << line;
            EXPECT_EQ(line.find('`'), std::string::npos) << entry.version << ": markdown on screen: " << line;
            for (const char *word : never)
            {
                EXPECT_FALSE(hasWord(lower(line), word)) << entry.version << " says '" << word << "': " << line;
            }
        }
    }
}

// ──────────────────────────────────────────────────────────────────────
// Spec 031 FR-017: whoever finished the old tour is offered the new one,
// once, and never has it started for them.
// ──────────────────────────────────────────────────────────────────────
TEST(ReleaseNotes, TheNewTourIsOfferedOnceToAnOldTourGraduate)
{
    EXPECT_TRUE(offerNewTour(true, false, false));
    EXPECT_FALSE(offerNewTour(true, true, false)) << "once";
    EXPECT_FALSE(offerNewTour(true, false, true)) << "not to someone already in it";
    EXPECT_FALSE(offerNewTour(false, false, false)) << "a newcomer gets the tour itself, not an offer";
    // An old graduate's update is What's New, not a tour that starts itself.
    EXPECT_EQ(decideGreeting("0.70.47", "0.70.46", true), Greeting::WhatsNew);
}
