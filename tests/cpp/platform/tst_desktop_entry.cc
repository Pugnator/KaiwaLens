/**
 * @file tst_desktop_entry.cc
 * @brief An AppImage's own desktop entry and icons (spec 026 T042,
 * FR-019). Linux only; every test works in a temporary home.
 */

#include <gtest/gtest.h>

#include "linux/desktop_entry.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace Kaiwa::Platform;
using namespace Kaiwa::Platform::Linux;
namespace fs = std::filesystem;

namespace
{
Desktop::AppInfo kotoba()
{
    return {"org.kaiwalens.KotobaBattle",
            "Kotoba Battle",
            "Japanese vocabulary game",
            "Learn Japanese words by playing",
            {"Education", "Game"}};
}

std::string read(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

void write(const fs::path &path, const std::string &text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

class DesktopEntry : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        char pattern[] = "/tmp/kaiwa-desktop-XXXXXX";
        ASSERT_NE(::mkdtemp(pattern), nullptr);
        root_ = pattern;
        home_ = root_ / "share";
        appDir_ = root_ / "mount";
        for (const char *size : {"32x32", "128x128"})
        {
            write(appDir_ / "usr/share/icons/hicolor" / size / "apps/org.kaiwalens.KotobaBattle.png",
                  std::string("png ") + size);
        }
    }
    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(root_, ec);
    }
    fs::path entry() const
    {
        return home_ / "applications/org.kaiwalens.KotobaBattle.desktop";
    }
    fs::path root_, home_, appDir_;
};
} // namespace

TEST(DesktopEntryText, ExecIsQuotedAndEscapedTwice)
{
    EXPECT_EQ(quoteExec("/home/aki/Apps/Kotoba.AppImage"), "\"/home/aki/Apps/Kotoba.AppImage\"");
    // A space needs only the quotes.
    EXPECT_EQ(quoteExec("/home/aki/My Apps/K.AppImage"), "\"/home/aki/My Apps/K.AppImage\"");
    // $, " and ` get a backslash inside the quotes, which the string
    // escaping then doubles; % is a field code's start and is doubled.
    EXPECT_EQ(quoteExec("/a/$HOME/\"q\"/`x`/50%.AppImage"), "\"/a/\\\\$HOME/\\\\\"q\\\\\"/\\\\`x\\\\`/50%%.AppImage\"");
    // A backslash becomes \\ inside the quotes, then \\\\ in the file.
    EXPECT_EQ(quoteExec("/a\\b"), "\"/a\\\\\\\\b\"");
}

TEST(DesktopEntryText, TheEntryNamesTheAppImageAndTheIcon)
{
    const std::string text = renderDesktopEntry(kotoba(), "/home/aki/Apps/Kotoba Battle.AppImage");
    EXPECT_EQ(text.rfind("[Desktop Entry]\n", 0), 0u);
    EXPECT_NE(text.find("\nName=Kotoba Battle\n"), std::string::npos);
    EXPECT_NE(text.find("\nExec=\"/home/aki/Apps/Kotoba Battle.AppImage\"\n"), std::string::npos);
    EXPECT_NE(text.find("\nTryExec=/home/aki/Apps/Kotoba Battle.AppImage\n"), std::string::npos);
    EXPECT_NE(text.find("\nIcon=org.kaiwalens.KotobaBattle\n"), std::string::npos);
    EXPECT_NE(text.find("\nCategories=Education;Game;\n"), std::string::npos);
    EXPECT_NE(text.find("\nStartupWMClass=org.kaiwalens.KotobaBattle\n"), std::string::npos);
    EXPECT_NE(text.find("\nX-KaiwaLens-Generated=true\n"), std::string::npos);
}

TEST(DesktopEntryText, DataHomeFollowsXdg)
{
    const auto env = [](const std::string &xdg, const std::string &home)
    {
        return [xdg, home](const char *name) -> const char *
        {
            const std::string n(name);
            if (n == "XDG_DATA_HOME")
            {
                return xdg.empty() ? nullptr : xdg.c_str();
            }
            if (n == "HOME")
            {
                return home.c_str();
            }
            return nullptr;
        };
    };
    EXPECT_EQ(dataHome(env("", "/home/aki")), fs::path("/home/aki/.local/share"));
    EXPECT_EQ(dataHome(env("/data", "/home/aki")), fs::path("/data"));
    EXPECT_EQ(dataHome(env("relative", "/home/aki")), fs::path("/home/aki/.local/share"));
}

TEST_F(DesktopEntry, FirstStartWritesTheEntryAndEveryIcon)
{
    std::string error;
    EXPECT_EQ(integrate(kotoba(), "/home/aki/Apps/K.AppImage", appDir_, home_, error), Desktop::Result::Written)
        << error;
    EXPECT_EQ(read(entry()), renderDesktopEntry(kotoba(), "/home/aki/Apps/K.AppImage"));
    EXPECT_EQ(read(home_ / "icons/hicolor/32x32/apps/org.kaiwalens.KotobaBattle.png"), "png 32x32");
    EXPECT_EQ(read(home_ / "icons/hicolor/128x128/apps/org.kaiwalens.KotobaBattle.png"), "png 128x128");

    // The next start finds everything in place and touches nothing.
    EXPECT_EQ(integrate(kotoba(), "/home/aki/Apps/K.AppImage", appDir_, home_, error), Desktop::Result::Unchanged);
}

TEST_F(DesktopEntry, AMovedAppImageRewritesTheEntry)
{
    std::string error;
    ASSERT_EQ(integrate(kotoba(), "/home/aki/Downloads/K.AppImage", appDir_, home_, error), Desktop::Result::Written);
    EXPECT_EQ(integrate(kotoba(), "/home/aki/Apps/K.AppImage", appDir_, home_, error), Desktop::Result::Updated);
    EXPECT_NE(read(entry()).find("Exec=\"/home/aki/Apps/K.AppImage\""), std::string::npos);
    EXPECT_EQ(read(entry()).find("Downloads"), std::string::npos);
}

TEST_F(DesktopEntry, RemoveTakesTheEntryAndTheIcons)
{
    std::string error;
    ASSERT_EQ(integrate(kotoba(), "/a/K.AppImage", appDir_, home_, error), Desktop::Result::Written);
    EXPECT_TRUE(removeIntegration("org.kaiwalens.KotobaBattle", home_, error)) << error;
    EXPECT_FALSE(fs::exists(entry()));
    EXPECT_FALSE(fs::exists(home_ / "icons/hicolor/32x32/apps/org.kaiwalens.KotobaBattle.png"));
}

TEST_F(DesktopEntry, AnEntryItDidNotWriteIsLeftAlone)
{
    // A distribution package's entry under the same name is not ours.
    write(entry(), "[Desktop Entry]\nType=Application\nName=Kotoba Battle\nExec=kotoba_app\n");
    const std::string theirs = read(entry());
    std::string error;
    EXPECT_EQ(integrate(kotoba(), "/a/K.AppImage", appDir_, home_, error), Desktop::Result::Unchanged);
    EXPECT_EQ(read(entry()), theirs);
    EXPECT_FALSE(removeIntegration("org.kaiwalens.KotobaBattle", home_, error));
    EXPECT_TRUE(fs::exists(entry()));
    EXPECT_FALSE(error.empty());
}
