/**
 * @file tst_locale_posix.cc
 * @brief The learner's languages and the interface's number and date
 * formats on Linux (spec 026 T037, research R11).
 *
 * The language tests are Linux's: macOS answers from System Settings first
 * (macos/locale_macos.cc, spec 032 T034) and the variables set here are its
 * fallback, so there they skip. The formats are the same code on both and
 * run on both.
 *
 * Formats follow the INTERFACE language, not the system's locale (spec 024
 * research R10), so they must come out the same whatever locales the
 * system has generated - C.UTF-8 in a container, en_US.UTF-8 on a desktop.
 */

#include <gtest/gtest.h>

#include "kaiwa/platform/locale.hh"

#include <clocale>
#include <cstdlib>
#include <ctime>
#include <map>
#include <optional>
#include <string>

using namespace Kaiwa::Platform;

namespace
{
/// Sets the locale variables for one test and puts every one back.
class Environment
{
  public:
    explicit Environment(const std::map<std::string, std::string> &values)
    {
        for (const char *name : {"LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"})
        {
            // NOLINTNEXTLINE(concurrency-mt-unsafe) tests set variables only on the test thread
            const char *old = std::getenv(name);
            saved_[name] = old != nullptr ? std::optional<std::string>(old) : std::nullopt;
            ::unsetenv(name); // NOLINT(concurrency-mt-unsafe) test thread; nothing else reads the environment meanwhile
        }
        for (const auto &[name, value] : values)
        {
            // NOLINTNEXTLINE(concurrency-mt-unsafe) test thread; nothing else reads the environment meanwhile
            ::setenv(name.c_str(), value.c_str(), 1);
        }
    }
    ~Environment()
    {
        for (const auto &[name, value] : saved_)
        {
            if (value)
            {
                // NOLINTNEXTLINE(concurrency-mt-unsafe) test thread; nothing else reads the environment meanwhile
                ::setenv(name.c_str(), value->c_str(), 1);
            }
            else
            {
                // NOLINTNEXTLINE(concurrency-mt-unsafe) test thread; nothing else reads the environment meanwhile
                ::unsetenv(name.c_str());
            }
        }
    }

  private:
    std::map<std::string, std::optional<std::string>> saved_;
};

/// macOS takes the learner's languages from System Settings before the
/// environment (locale_macos.cc): what these tests set is not its answer.
#ifdef __APPLE__
#define SKIP_WHERE_THE_SYSTEM_DECIDES() GTEST_SKIP() << "macOS answers from System Settings first"
#else
#define SKIP_WHERE_THE_SYSTEM_DECIDES() (void)0
#endif

/// 2026-09-23 15:04 local time.
std::time_t aTuesdayAfternoon()
{
    std::tm when{};
    when.tm_year = 2026 - 1900;
    when.tm_mon = 8;
    when.tm_mday = 23;
    when.tm_hour = 15;
    when.tm_min = 4;
    when.tm_isdst = -1;
    return std::mktime(&when);
}
} // namespace

TEST(LocalePosix, LanguageListsEveryPreferenceInOrder)
{
    SKIP_WHERE_THE_SYSTEM_DECIDES();
    Environment env({{"LANGUAGE", "ru_RU:en_GB:en"}, {"LANG", "de_DE.UTF-8"}});
    const auto languages = Locale::uiLanguages();
    ASSERT_GE(languages.size(), 3u);
    EXPECT_EQ(languages[0], "ru-RU");
    EXPECT_EQ(languages[1], "en-GB");
    EXPECT_EQ(languages[2], "en");
}

TEST(LocalePosix, WithoutLanguageTheFirstSetVariableDecides)
{
    SKIP_WHERE_THE_SYSTEM_DECIDES();
    {
        Environment env({{"LC_ALL", "ja_JP.UTF-8"}, {"LC_MESSAGES", "fr_FR.UTF-8"}, {"LANG", "de_DE.UTF-8"}});
        EXPECT_EQ(Locale::uiLanguages(), std::vector<std::string>{"ja-JP"});
    }
    {
        Environment env({{"LC_MESSAGES", "fr_FR.UTF-8@euro"}, {"LANG", "de_DE.UTF-8"}});
        EXPECT_EQ(Locale::uiLanguages(), std::vector<std::string>{"fr-FR"});
    }
    {
        Environment env({{"LANG", "ru_RU.UTF-8"}});
        EXPECT_EQ(Locale::uiLanguages(), std::vector<std::string>{"ru-RU"});
    }
}

TEST(LocalePosix, CAndPosixNameNoLanguage)
{
    SKIP_WHERE_THE_SYSTEM_DECIDES();
    // A container's C.UTF-8, or no variable at all: nothing to prefer, so
    // the application falls back to English, as on Windows without a
    // released match.
    {
        Environment env({{"LANG", "C.UTF-8"}});
        EXPECT_TRUE(Locale::uiLanguages().empty());
    }
    {
        Environment env({{"LC_ALL", "POSIX"}});
        EXPECT_TRUE(Locale::uiLanguages().empty());
    }
    {
        Environment env({});
        EXPECT_TRUE(Locale::uiLanguages().empty());
    }
}

TEST(LocalePosix, NumbersFollowTheInterfaceLanguageWhateverTheSystemLocale)
{
    for (const char *system : {"C", "C.UTF-8", "en_US.UTF-8"})
    {
        // A locale the system has not generated leaves the old one: the
        // formats must not depend on which it is.
        (void)std::setlocale(LC_ALL, system); // NOLINT(concurrency-mt-unsafe) no other thread runs in this test
        EXPECT_EQ(Locale::formatNumber("en", "1234567.5", 1), "1,234,567.5") << system;
        EXPECT_EQ(Locale::formatNumber("ru", "1234.5", 1), "1\xC2\xA0"
                                                           "234,5")
            << system;
        EXPECT_EQ(Locale::formatNumber("en", "-42", 0), "-42") << system;
        EXPECT_EQ(Locale::formatNumber("de", "1234.25", 2), "1.234,25") << system;
    }
    (void)std::setlocale(LC_ALL, "C"); // NOLINT(concurrency-mt-unsafe) no other thread runs in this test
}

TEST(LocalePosix, DatesAndTimesAsTheLanguageWritesThem)
{
    const std::time_t when = aTuesdayAfternoon();
    EXPECT_EQ(Locale::shortDate("en", when), "September 23");
    EXPECT_EQ(Locale::shortDate("ru", when),
              "23 \xD1\x81\xD0\xB5\xD0\xBD\xD1\x82\xD1\x8F\xD0\xB1\xD1\x80\xD1\x8F"); // 23 сентября
    EXPECT_EQ(Locale::shortTime("en", when), "3:04 PM");
    EXPECT_EQ(Locale::shortTime("ru", when), "15:04");
    // A language without its own table gets the ISO date the Windows code
    // falls back to.
    EXPECT_EQ(Locale::shortDate("xx", when), "2026-9-23");
}
