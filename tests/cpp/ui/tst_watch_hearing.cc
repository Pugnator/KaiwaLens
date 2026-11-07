/**
 * @file tst_watch_hearing.cc
 * @brief Hearing for Hear (specs 065 and 066): the worker that sends one
 * program's sound to the recognizer and brings its lines back, against a fake
 * recognizer (what KaiwaAsr::Recognizer says, with nothing recognised) and a
 * fake sound. Nothing here touches the real sound or a real model.
 */

#include "watch_hearing.hh"
#include "ui_text.hh"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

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

/// What the fake recognizer was asked, and what holds it.
struct Record
{
    std::atomic<std::size_t> samples{0};
    std::atomic<std::size_t> skipped{0};
    std::atomic<int> flushed{0};
    std::atomic<int> created{0};
    std::atomic<bool> hold{false}; ///< feed() waits while this is set
};

/// A recognizer that recognises nothing. On the first sound it says an
/// unfinished line and then a final one; when it is flushed it says one more:
/// what the real one does as a sentence is spoken and when the stream ends.
class FakeRecognizer final : public KaiwaAsr::Recognizer
{
  public:
    explicit FakeRecognizer(std::shared_ptr<Record> record) : record_(std::move(record))
    {
    }

    void feed(const float *, std::size_t count) override
    {
        while (record_->hold)
        {
            std::this_thread::sleep_for(5ms);
        }
        record_->samples += count;
        if (!said_)
        {
            said_ = true;
            emit({0.1, 1.0, "部分", false, 1.0});
            emit({0.1, 1.0, "今日はいい天気ですね", true, 1.0});
        }
    }

    void flush() override
    {
        ++record_->flushed;
        emit({2.0, 3.0, "最後の行", true, 3.0});
    }

    void skip(std::size_t count) override
    {
        record_->skipped += count;
    }

  private:
    std::shared_ptr<Record> record_;
    bool said_ = false;
};

/// A model folder, which is the one thing the worker checks before it loads,
/// and a recognizer to load.
struct FakeEngine
{
    fs::path dir = fs::temp_directory_path() / ("kaiwa_hearing_test_" + std::to_string(std::rand()));
    fs::path model = dir / "model";
    std::shared_ptr<Record> record = std::make_shared<Record>();

    FakeEngine()
    {
        fs::create_directories(model);
        std::ofstream(model / "model.json") << "{}";
    }
    ~FakeEngine()
    {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    Options options() const
    {
        Options o;
        o.modelDir = model.string();
        o.makeRecognizer = [record = record](const Options &, std::string &) -> std::unique_ptr<KaiwaAsr::Recognizer>
        {
            ++record->created;
            return std::make_unique<FakeRecognizer>(record);
        };
        return o;
    }
};

/// A sound that starts at once and gives the worker some audio.
std::function<bool(Kaiwa::Platform::Hearing::Sink, std::string &, std::string &)> soundWithAudio()
{
    return [](Kaiwa::Platform::Hearing::Sink sink, std::string &application, std::string &)
    {
        application = "Fake Player";
        sink(std::vector<std::int16_t>(1600, 1000), 16000);
        return true;
    };
}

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

TEST(WatchHearing, APreparedModelWaitsForTheAreaAndThenHearsAtOnce)
{
    FakeEngine engine;
    std::atomic<int> started{0};
    Options sound = engine.options();
    sound.startSound = [&](Kaiwa::Platform::Hearing::Sink, std::string &application, std::string &)
    {
        ++started;
        application = "Fake Player";
        return true;
    };
    sound.stopSound = [] {};

    prepareWith(engine.options()); // the model loads; no area chosen yet
    EXPECT_TRUE(eventually([&] { return engine.record->created.load() == 1; }));
    std::this_thread::sleep_for(300ms);
    EXPECT_EQ(started.load(), 0) << "no sound before the area is chosen";
    EXPECT_FALSE(status().active);

    ASSERT_TRUE(armWith(sound)) << "the prepared session takes the sound over";
    EXPECT_TRUE(eventually([&] { return started.load() == 1; }));
    EXPECT_TRUE(eventually([] { return status().active; }));
    EXPECT_EQ(status().detail, "Fake Player");
    EXPECT_TRUE(eventually([] { return status().key == KaiwaUI::Text::key("watch.hearing.ready"); }));
    EXPECT_EQ(engine.record->created.load(), 1) << "the model that was loading is the one that listens";
    end();
    shutdown();
}

TEST(WatchHearing, APreparedModelThatIsAbandonedNeverStartsTheSound)
{
    FakeEngine engine;
    std::atomic<int> started{0};
    std::atomic<int> stopped{0};
    prepareWith(engine.options());
    EXPECT_TRUE(eventually([&] { return engine.record->created.load() == 1; }));
    end(); // the choice of the area was abandoned
    shutdown();

    Options sound = engine.options();
    sound.startSound = [&](Kaiwa::Platform::Hearing::Sink, std::string &, std::string &)
    {
        ++started;
        return true;
    };
    sound.stopSound = [&] { ++stopped; };
    EXPECT_FALSE(armWith(sound)) << "nothing is prepared any more";
    EXPECT_EQ(started.load(), 0);
    EXPECT_EQ(stopped.load(), 0);
}

TEST(WatchHearing, APreparedModelIsNotTakenOverWhenTheSettingsChanged)
{
    FakeEngine engine;
    prepareWith(engine.options());
    Options changed = engine.options();
    changed.threads = 3; // the model was loaded for another count
    changed.startSound = [](Kaiwa::Platform::Hearing::Sink, std::string &, std::string &) { return true; };
    EXPECT_FALSE(armWith(changed));
    end();
    shutdown();
}

TEST(WatchHearing, AnUnfinishedLineComesBeforeTheFinalOneAndIsMarked)
{
    FakeEngine engine;
    Options o = engine.options();
    o.startSound = soundWithAudio();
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
    EXPECT_DOUBLE_EQ(heard[0].t0, 0.1);
    EXPECT_DOUBLE_EQ(heard[0].t1, 1.0);
    EXPECT_DOUBLE_EQ(heard[0].at, 1.0);
    EXPECT_NE(heard[0].emittedAt, std::chrono::steady_clock::time_point{});
    EXPECT_LE(heard[0].emittedAt, heard[0].deliveredAt);
    EXPECT_EQ(heard[1].text, "今日はいい天気ですね");
    EXPECT_TRUE(heard[1].final);
    EXPECT_TRUE(eventually([] { return status().active; }));
    EXPECT_EQ(status().key, KaiwaUI::Text::key("watch.hearing.ready"));
    EXPECT_EQ(status().detail, "Fake Player");

    end();
    shutdown();
    EXPECT_EQ(stopped, 1);
    EXPECT_FALSE(status().active);
}

TEST(WatchHearing, TheLastLineIsStillDeliveredWhenHearEnds)
{
    FakeEngine engine;
    Options o = engine.options();
    o.startSound = soundWithAudio();
    beginWith(std::move(o));
    std::vector<std::string> heard;
    ASSERT_TRUE(eventually(
        [&]
        {
            heard = collect(heard);
            return !heard.empty();
        }));
    end();
    shutdown(); // the session finishes: the recognizer is flushed, and it speaks once more
    heard = collect(heard);
    ASSERT_EQ(heard.size(), 2u);
    EXPECT_EQ(heard.back(), "最後の行");
    EXPECT_EQ(engine.record->flushed.load(), 1);
}

TEST(WatchHearing, SoundGoesToTheRecognizerAtItsRateOnly)
{
    FakeEngine engine;
    Options o = engine.options();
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
        sink(samples, 16000); // 100 ms each
    }
    sink(samples, 44100); // a rate the recognizer is not for is not sent
    EXPECT_TRUE(eventually([&] { return engine.record->samples.load() == 20u * 1600u; }));
    std::this_thread::sleep_for(200ms);
    EXPECT_EQ(engine.record->samples.load(), 20u * 1600u);
    end();
    shutdown();
}

TEST(WatchHearing, SoundThePlayerOutrunsTheRecognizerIsDroppedOldestFirstAndSaid)
{
    FakeEngine engine;
    engine.record->hold = true; // the recognizer is busy with the first chunk
    Options o = engine.options();
    Kaiwa::Platform::Hearing::Sink sink;
    o.startSound = [&](Kaiwa::Platform::Hearing::Sink s, std::string &application, std::string &)
    {
        sink = std::move(s);
        application = "Fake Player";
        return true;
    };
    beginWith(std::move(o));
    ASSERT_TRUE(eventually([&] { return static_cast<bool>(sink); }));
    sink(std::vector<std::int16_t>(1600, 1000), 16000);
    std::this_thread::sleep_for(300ms); // it is taken, and the recognizer holds it
    for (int i = 0; i < 8; ++i)
    {
        sink(std::vector<std::int16_t>(16000, 1000), 16000); // a second each: eight seconds
    }
    engine.record->hold = false;

    // More than the five seconds the queue keeps went, oldest first, and the
    // recognizer was told so its clock stays honest.
    EXPECT_TRUE(eventually([&] { return engine.record->skipped.load() >= 3u * 16000u; }));
    EXPECT_TRUE(eventually([] { return status().droppedSeconds >= 3.0; }));
    end();
    shutdown();
}

TEST(WatchHearing, ARefusedSoundSaysWhyInTheLearnersPhrase)
{
    FakeEngine engine;
    Options o = engine.options();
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
    FakeEngine engine;
    for (const char *failure : {"hearing.no_application", "hearing.unsupported"})
    {
        Options o = engine.options();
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

TEST(WatchHearing, AMissingModelOrOneThatWillNotLoadIsSaidNotSilent)
{
    FakeEngine engine;
    Options noModel = engine.options();
    noModel.modelDir = (engine.dir / "no_such_model").string();
    beginWith(std::move(noModel));
    EXPECT_TRUE(eventually([] { return status().key == KaiwaUI::Text::key("watch.hearing.no_model"); }));
    EXPECT_EQ(status().detail, "no_such_model");
    end();
    shutdown();

    Options broken = engine.options();
    broken.makeRecognizer = [](const Options &, std::string &error) -> std::unique_ptr<KaiwaAsr::Recognizer>
    {
        error = "the library refused the model";
        return nullptr;
    };
    broken.startSound = soundWithAudio();
    beginWith(std::move(broken));
    EXPECT_TRUE(eventually([] { return status().key == KaiwaUI::Text::key("watch.hearing.failed"); }));
    EXPECT_EQ(status().detail, "the library refused the model");
    EXPECT_FALSE(status().active);
    end();
    shutdown();
}

TEST(WatchHearing, StartingAgainReplacesTheEarlierSession)
{
    FakeEngine engine;
    int started = 0;
    int stopped = 0;
    for (int i = 0; i < 3; ++i)
    {
        Options o = engine.options();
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

TEST(WatchHearing, WithNoModelChosenItSaysSoInsteadOfStarting)
{
    // The speech model is not there: Hear says what is missing and starts
    // nothing.
    begin({0, 0, 100, 100});
    EXPECT_EQ(status().key, KaiwaUI::Text::key("watch.hearing.no_model"));
    EXPECT_FALSE(status().active);
    end();
    shutdown();
}
