/**
 * @file tst_asr_model.cc
 * @brief The speech model Hear listens with (spec 066): its pins, whether it
 * is installed, and the download, all offline through file:// sources.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "update/asr_model.hh"

#include <picosha2.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
using Update::AsrModel::Result;

std::string sha256Hex(const std::string &content)
{
    std::vector<uint8_t> hash(picosha2::k_digest_size);
    picosha2::hash256(content.begin(), content.end(), hash.begin(), hash.end());
    return picosha2::bytes_to_hex_string(hash.begin(), hash.end());
}

void writeFile(const fs::path &path, const std::string &content)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << content;
}

std::string toFileUrl(const fs::path &path)
{
    std::string generic = path.generic_string();
    if (!generic.empty() && generic.front() != '/')
    {
        generic.insert(generic.begin(), '/');
    }
    return "file://" + generic;
}

class AsrModelTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        root_ = fs::temp_directory_path() / "kaiwa_asr_model_test";
        fs::remove_all(root_);
        fs::create_directories(root_ / "source");
        fs::create_directories(root_ / "models");
    }

    void TearDown() override
    {
        fs::remove_all(root_);
    }

    /// A model of two files in source/, pinned in source/model.json; @p wrongSum
    /// pins the second file with a checksum it does not have.
    std::string makePins(bool wrongSum = false)
    {
        const std::string first = "the first file";
        const std::string second = "the second, longer file";
        writeFile(root_ / "source" / "a.onnx", first);
        writeFile(root_ / "source" / "tokens.txt", second);
        const std::string json =
            "{\"name\":\"tiny\",\"sha256\":{\"a.onnx\":\"" + sha256Hex(first) + "\",\"tokens.txt\":\"" +
            (wrongSum ? sha256Hex("something else") : sha256Hex(second)) +
            "\"},\"download\":[{\"name\":\"a.onnx\",\"url\":\"" + toFileUrl(root_ / "source" / "a.onnx") +
            "\",\"size\":" + std::to_string(first.size()) + "},{\"name\":\"tokens.txt\",\"url\":\"" +
            toFileUrl(root_ / "source" / "tokens.txt") + "\",\"size\":" + std::to_string(second.size()) + "}]}";
        const fs::path pins = root_ / "source" / "model.json";
        writeFile(pins, json);
        return pins.string();
    }

    fs::path root_;
};

TEST_F(AsrModelTest, ThePinsNameEachFileItsSourceItsSizeAndItsChecksum)
{
    const auto pins = Update::AsrModel::readPinsFile(makePins());
    ASSERT_TRUE(pins.has_value());
    EXPECT_EQ(pins->name, "tiny");
    ASSERT_EQ(pins->files.size(), 2u);
    EXPECT_EQ(pins->files[0].name, "a.onnx");
    EXPECT_EQ(pins->files[0].sha256, sha256Hex("the first file"));
    EXPECT_EQ(pins->totalBytes(), 14 + 23);
}

TEST_F(AsrModelTest, PinsThatCouldWriteOutsideTheFolderOrLackASumAreRefused)
{
    EXPECT_FALSE(Update::AsrModel::readPins(
        "{\"name\":\"m\",\"sha256\":{\"../x\":\"00\"},\"download\":[{\"name\":\"../x\",\"url\":\"file:///x\"}]}"));
    EXPECT_FALSE(Update::AsrModel::readPins(
        "{\"name\":\"m\",\"sha256\":{},\"download\":[{\"name\":\"a\",\"url\":\"file:///a\"}]}"));
    EXPECT_FALSE(Update::AsrModel::readPins("{\"name\":\"m\",\"sha256\":{\"a\":\"00\"}}")); // no download list
    EXPECT_FALSE(Update::AsrModel::readPins("not json"));
}

TEST_F(AsrModelTest, ADownloadLeavesTheModelWholeAndInstalled)
{
    const std::string pins = makePins();
    const std::string modelsRoot = (root_ / "models").string();
    EXPECT_FALSE(Update::AsrModel::installed((root_ / "models" / "tiny").string()));

    std::atomic<bool> cancel{false};
    std::string detail;
    int64_t lastDone = -1;
    int64_t lastTotal = -1;
    const Result result = Update::AsrModel::download(
        pins, modelsRoot,
        [&](int64_t done, int64_t total)
        {
            lastDone = done;
            lastTotal = total;
        },
        cancel, detail);

    EXPECT_EQ(result, Result::Done) << detail;
    EXPECT_EQ(lastDone, lastTotal);
    EXPECT_EQ(lastTotal, 37);
    EXPECT_TRUE(Update::AsrModel::installed((root_ / "models" / "tiny").string()));
    EXPECT_TRUE(fs::exists(root_ / "models" / "tiny" / "model.json"));
    EXPECT_FALSE(fs::exists(root_ / "models" / ".staging-tiny")) << "the staging folder is gone";
}

TEST_F(AsrModelTest, AFileThatFailsItsChecksumIsRefusedAndNothingGoesLive)
{
    std::atomic<bool> cancel{false};
    std::string detail;
    const Result result =
        Update::AsrModel::download(makePins(/*wrongSum=*/true), (root_ / "models").string(), {}, cancel, detail);
    EXPECT_EQ(result, Result::Corrupt);
    EXPECT_FALSE(fs::exists(root_ / "models" / "tiny"));
    EXPECT_FALSE(fs::exists(root_ / "models" / ".staging-tiny"));
}

TEST_F(AsrModelTest, ACancelledDownloadLeavesNothingBehind)
{
    std::atomic<bool> cancel{true};
    std::string detail;
    const Result result = Update::AsrModel::download(makePins(), (root_ / "models").string(), {}, cancel, detail);
    EXPECT_EQ(result, Result::Cancelled);
    EXPECT_FALSE(fs::exists(root_ / "models" / "tiny"));
    EXPECT_FALSE(fs::exists(root_ / "models" / ".staging-tiny"));
}

TEST_F(AsrModelTest, ADiskTooSmallForTheModelIsRefusedBeforeAnythingIsFetched)
{
    const std::string pins = makePins();
    std::string json;
    {
        std::ifstream in(pins, std::ios::binary);
        json.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    const std::string small = "\"size\":14";
    ASSERT_NE(json.find(small), std::string::npos);
    json.replace(json.find(small), small.size(), "\"size\":900000000000000"); // 900 TB
    writeFile(pins, json);

    std::atomic<bool> cancel{false};
    std::string detail;
    EXPECT_EQ(Update::AsrModel::download(pins, (root_ / "models").string(), {}, cancel, detail), Result::NoSpace);
    EXPECT_NE(detail.find("not enough free space"), std::string::npos) << detail;
    EXPECT_FALSE(fs::exists(root_ / "models" / ".staging-tiny"));
    EXPECT_FALSE(fs::exists(root_ / "models" / "tiny"));
}

TEST_F(AsrModelTest, AModelMissingAFileIsNotInstalled)
{
    std::atomic<bool> cancel{false};
    std::string detail;
    ASSERT_EQ(Update::AsrModel::download(makePins(), (root_ / "models").string(), {}, cancel, detail), Result::Done);
    fs::remove(root_ / "models" / "tiny" / "tokens.txt");
    EXPECT_FALSE(Update::AsrModel::installed((root_ / "models" / "tiny").string()));
}
} // namespace

// Opt-in, over the network: the real model, from the sources its model.json
// names, to the checksums it pins. KAIWA_ASR_PINS is that model.json and
// KAIWA_ASR_DEST a folder to fetch into.
TEST(AsrModelNetwork, DISABLED_TheRealModelDownloadsAndPassesItsChecks)
{
    const char *pins = std::getenv("KAIWA_ASR_PINS");
    const char *dest = std::getenv("KAIWA_ASR_DEST");
    ASSERT_TRUE(pins != nullptr && dest != nullptr) << "set KAIWA_ASR_PINS and KAIWA_ASR_DEST";
    std::atomic<bool> cancel{false};
    std::string detail;
    int64_t lastDone = 0;
    const Update::AsrModel::Result result =
        Update::AsrModel::download(pins, dest, [&](int64_t done, int64_t) { lastDone = done; }, cancel, detail);
    EXPECT_EQ(result, Update::AsrModel::Result::Done) << detail;
    EXPECT_GT(lastDone, 100 * 1000 * 1000);
    const auto read = Update::AsrModel::readPinsFile(pins);
    ASSERT_TRUE(read.has_value());
    EXPECT_TRUE(Update::AsrModel::installed((fs::path(dest) / read->name).string()));
}
