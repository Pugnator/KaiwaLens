/**
 * @file tst_watch_hearing.cc
 * @brief Hearing in Watch (spec 065): the worker that sends one program's
 * sound to the speech helper and brings its lines back, against a fake
 * helper (a shell script that answers in kaiwa_asr's JSON lines) and a fake
 * sound. Nothing here touches the real sound or a real model.
 */

#include "watch_hearing.hh"
#include "ui_text.hh"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <thread>
#include <vector>

#if !defined(_WIN32)
#include <sys/stat.h>
#endif

using namespace KaiwaUI::WatchHearing;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace
{
bool eventually(const std::function<bool()> &condition, std::chrono::milliseconds limit = 4000ms)
{
    const auto until = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < until)
    {
        if (condition())
        {
            return true;
        }
        std::this_thread::sleep_for(20ms);
    }
    return condition();
}

/// A helper that says ready, partial and final lines and a skip as soon as it
/// starts, reads its input until it ends, then says one more line: what
/// kaiwa_asr does at the end of a stream.
struct FakeHelper
{
    fs::path dir = fs::temp_directory_path() / ("kaiwa_hearing_test_" + std::to_string(std::rand()));
    fs::path script = dir / "fake_asr.sh";
    fs::path model = dir / "model";

    FakeHelper()
    {
        fs::create_directories(model);
        std::ofstream(model / "model.json") << "{}";
        std::ofstream out(script);
        out << "#!/bin/sh\n"
               "echo '{\"v\":1,\"ok\":true,\"result\":{\"event\":\"ready\",\"model\":\"fake\"}}'\n"
               "echo "
               "'{\"v\":1,\"ok\":true,\"result\":{\"event\":\"line\",\"t0\":0.1,\"t1\":1,\"text\":\"部分\",\"final\":"
               "false}}'\n"
               "echo "
               "'{\"v\":1,\"ok\":true,\"result\":{\"event\":\"line\",\"t0\":0.1,\"t1\":1,\"text\":"
               "\"今日はいい天気ですね\","
               "\"final\":true}}'\n"
               "echo '{\"v\":1,\"ok\":true,\"result\":{\"event\":\"dropped\",\"seconds\":1.5}}'\n"
               "cat >/dev/null\n"
               "echo "
               "'{\"v\":1,\"ok\":true,\"result\":{\"event\":\"line\",\"t0\":2,\"t1\":3,\"text\":\"最後の行\",\"final\":"
               "true}}'\n";
        out.close();
#if !defined(_WIN32)
        ::chmod(script.c_str(), 0755);
#endif
    }
    ~FakeHelper()
    {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    Options options() const
    {
        Options o;
        o.helper = script.string();
        o.modelDir = model.string();
        return o;
    }
};

/// The final lines among those heard so far, added to @p into.
std::vector<std::string> collect(std::vector<std::string> into = {})
{
    for (auto &line : takeLines())
    {
        if (line.final)
        {
            into.push_back(std::move(line.text));
        }
    }
    return into;
}
} // namespace

#if !defined(_WIN32)

TEST(WatchHearing, AnUnfinishedLineComesBeforeTheFinalOneAndIsMarked)
{
    FakeHelper helper;
    Options o = helper.options();
    o.startSound = [](Kaiwa::Platform::Hearing::Sink, std::string &application, std::string &)
    {
        application = "Fake Player";
        return true;
    };
    int stopped = 0;
    o.stopSound = [&] { ++stopped; };
    beginWith(std::move(o));

    std::vector<Heard> heard;
    ASSERT_TRUE(eventually(
        [&]
        {
            for (auto &line : takeLines())
            {
                heard.push_back(std::move(line));
            }
            return heard.size() >= 2;
        }));
    EXPECT_EQ(heard[0].text, "部分");
    EXPECT_FALSE(heard[0].final); // said as unfinished, never as final
    EXPECT_EQ(heard[1].text, "今日はいい天気ですね");
    EXPECT_TRUE(heard[1].final);
    EXPECT_TRUE(eventually([] { return status().active; }));
    EXPECT_EQ(status().key, KaiwaUI::Text::key("watch.hearing.ready"));
    EXPECT_EQ(status().detail, "Fake Player");
    EXPECT_TRUE(eventually([] { return status().droppedSeconds >= 1.5; }));

    end();
    shutdown();
    EXPECT_EQ(stopped, 1);
    EXPECT_FALSE(status().active);
}

TEST(WatchHearing, TheLastLineIsStillDeliveredWhenWatchEnds)
{
    FakeHelper helper;
    Options o = helper.options();
    o.startSound = [](Kaiwa::Platform::Hearing::Sink, std::string &application, std::string &)
    {
        application = "Fake Player";
        return true;
    };
    beginWith(std::move(o));
    std::vector<std::string> heard;
    ASSERT_TRUE(eventually(
        [&]
        {
            heard = collect(heard);
            return !heard.empty();
        }));
    end();
    shutdown(); // the session finishes: the helper's input ended, and it spoke once more
    heard = collect(heard);
    ASSERT_EQ(heard.size(), 2u);
    EXPECT_EQ(heard.back(), "最後の行");
}

TEST(WatchHearing, SoundGoesToTheHelperAtItsRate)
{
    FakeHelper helper;
    Options o = helper.options();
    Kaiwa::Platform::Hearing::Sink sink;
    o.startSound = [&](Kaiwa::Platform::Hearing::Sink s, std::string &application, std::string &)
    {
        sink = std::move(s);
        application = "Fake Player";
        return true;
    };
    beginWith(std::move(o));
    ASSERT_TRUE(eventually([&] { return static_cast<bool>(sink); }));
    const std::vector<std::int16_t> samples(1600, 1000);
    for (int i = 0; i < 20; ++i)
    {
        sink(samples, 16000); // 100 ms each; the fake helper reads and discards
    }
    sink(samples, 44100); // a rate the helper was not started for is not sent
    end();
    shutdown();
    SUCCEED();
}

TEST(WatchHearing, ARefusedSoundSaysWhyInTheLearnersPhrase)
{
    FakeHelper helper;
    Options o = helper.options();
    o.startSound = [](Kaiwa::Platform::Hearing::Sink, std::string &, std::string &failureKey)
    {
        failureKey = "hearing.permission";
        return false;
    };
    beginWith(std::move(o));
    ASSERT_TRUE(eventually([] { return status().key == KaiwaUI::Text::key("watch.hearing.permission"); }));
    EXPECT_FALSE(status().active);
    end();
    shutdown();
}

TEST(WatchHearing, NoApplicationAndUnsupportedHaveTheirOwnPhrases)
{
    FakeHelper helper;
    for (const char *failure : {"hearing.no_application", "hearing.unsupported"})
    {
        Options o = helper.options();
        o.startSound = [failure](Kaiwa::Platform::Hearing::Sink, std::string &, std::string &failureKey)
        {
            failureKey = failure;
            return false;
        };
        beginWith(std::move(o));
        const std::string expected = std::string(failure) == "hearing.no_application"
                                         ? KaiwaUI::Text::key("watch.hearing.no_application")
                                         : KaiwaUI::Text::key("watch.hearing.unsupported");
        EXPECT_TRUE(eventually([&] { return status().key == expected; })) << failure;
        end();
        shutdown();
    }
}

TEST(WatchHearing, AMissingHelperOrModelIsSaidNotSilent)
{
    FakeHelper helper;
    Options noHelper = helper.options();
    noHelper.helper = (helper.dir / "no_such_helper").string();
    beginWith(std::move(noHelper));
    EXPECT_TRUE(eventually([] { return status().key == KaiwaUI::Text::key("watch.hearing.no_helper"); }));
    end();
    shutdown();

    Options noModel = helper.options();
    noModel.modelDir = (helper.dir / "no_such_model").string();
    beginWith(std::move(noModel));
    EXPECT_TRUE(eventually([] { return status().key == KaiwaUI::Text::key("watch.hearing.no_model"); }));
    EXPECT_EQ(status().detail, "no_such_model");
    end();
    shutdown();
}

TEST(WatchHearing, StartingAgainReplacesTheEarlierSession)
{
    FakeHelper helper;
    int started = 0;
    int stopped = 0;
    for (int i = 0; i < 3; ++i)
    {
        Options o = helper.options();
        o.startSound = [&](Kaiwa::Platform::Hearing::Sink, std::string &application, std::string &)
        {
            ++started;
            application = "Fake Player";
            return true;
        };
        o.stopSound = [&] { ++stopped; };
        beginWith(std::move(o));
    }
    // Sessions replaced before they ran never start their sound; the last one does.
    EXPECT_TRUE(eventually([&] { return started >= 1; }));
    end();
    shutdown();
    EXPECT_EQ(started, stopped); // each sound that was started was stopped, and none twice
    EXPECT_GE(started, 1);
}

#endif // !_WIN32

TEST(WatchHearing, WithNoModelChosenItSaysSoInsteadOfStarting)
{
    // The settings default is no model: Hear says what is missing and starts
    // no helper and no sound.
    begin({0, 0, 100, 100});
    EXPECT_EQ(status().key, KaiwaUI::Text::key("watch.hearing.no_model"));
    EXPECT_FALSE(status().active);
    end();
    shutdown();
}
