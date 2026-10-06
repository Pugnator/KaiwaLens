/**
 * @file tst_model_updater.cc
 * @brief Tests for the runtime model bundle updater (issue #281).
 *
 * Fully offline: manifests and assets are served via file:// URLs from a
 * temporary directory, so download, verification, swap, rollback, and the
 * version stamp are all exercised without a network.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "update/model_updater.hh"

#include <picosha2.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace
{
using Update::ModelUpdateStatus;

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

std::string readFile(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string toFileUrl(const fs::path &path)
{
    std::string generic = path.generic_string();
    // file:///C:/... on Windows, file:///home/... elsewhere
    if (!generic.empty() && generic.front() != '/')
    {
        generic.insert(generic.begin(), '/');
    }
    return "file://" + generic;
}

class ModelUpdaterTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        root = fs::temp_directory_path() / "kaiwa_model_updater_test";
        fs::remove_all(root);
        source = root / "source";
        models = root / "models";
        fs::create_directories(source);
        fs::create_directories(models);
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    /// Write assets + manifest for a bundle of two files. Returns manifest URL.
    std::string makeBundle(const std::string &version, const std::string &detContent, const std::string &dictContent,
                           const std::string &detShaOverride = "")
    {
        writeFile(source / "det.onnx", detContent);
        writeFile(source / "dict.txt", dictContent);

        const std::string detSha = detShaOverride.empty() ? sha256Hex(detContent) : detShaOverride;
        const std::string manifest = "{\n"
                                     "  \"version\": \"" +
                                     version +
                                     "\",\n"
                                     "  \"files\": [\n"
                                     "    {\"name\": \"det.onnx\", \"url\": \"" +
                                     toFileUrl(source / "det.onnx") + "\", \"sha256\": \"" + detSha +
                                     "\"},\n"
                                     "    {\"name\": \"dict.txt\", \"url\": \"" +
                                     toFileUrl(source / "dict.txt") + "\", \"sha256\": \"" + sha256Hex(dictContent) +
                                     "\"}\n"
                                     "  ]\n"
                                     "}\n";
        writeFile(source / "models.json", manifest);
        return toFileUrl(source / "models.json");
    }

    fs::path root, source, models;
};

TEST_F(ModelUpdaterTest, ParsesValidManifest)
{
    const auto manifest =
        Update::parseModelManifest(R"({"version":"v1","files":[{"name":"a","url":"https://x/a","sha256":"ab"}]})");
    ASSERT_TRUE(manifest.has_value());
    EXPECT_EQ(manifest->version, "v1");
    ASSERT_EQ(manifest->files.size(), 1u);
    EXPECT_EQ(manifest->files[0].name, "a");
}

TEST_F(ModelUpdaterTest, RejectsMalformedManifests)
{
    EXPECT_FALSE(Update::parseModelManifest("not json"));
    EXPECT_FALSE(Update::parseModelManifest(R"({"files":[]})"));                                      // no version
    EXPECT_FALSE(Update::parseModelManifest(R"({"version":"v1","files":[]})"));                       // empty
    EXPECT_FALSE(Update::parseModelManifest(R"({"version":"v1","files":[{"name":"a","url":"u"}]})")); // missing sha
    // Path traversal in names must be rejected.
    EXPECT_FALSE(
        Update::parseModelManifest(R"({"version":"v1","files":[{"name":"../evil","url":"u","sha256":"ab"}]})"));
    EXPECT_FALSE(
        Update::parseModelManifest(R"({"version":"v1","files":[{"name":"sub\\evil","url":"u","sha256":"ab"}]})"));
}

TEST_F(ModelUpdaterTest, VerifiesSha256)
{
    const fs::path file = root / "check.bin";
    writeFile(file, "hello models");
    EXPECT_TRUE(Update::verifyFileSha256(file.string(), sha256Hex("hello models")));
    EXPECT_FALSE(Update::verifyFileSha256(file.string(), sha256Hex("tampered")));
    EXPECT_FALSE(Update::verifyFileSha256((root / "missing.bin").string(), "00"));
}

TEST_F(ModelUpdaterTest, UpdatesInstallsAndStamps)
{
    const auto manifestUrl = makeBundle("bundle-r1", "DET-V1", "DICT-V1");

    std::string message;
    const auto status = Update::updateModels(manifestUrl, models.string(), message);
    EXPECT_EQ(status, ModelUpdateStatus::Updated) << message;
    EXPECT_EQ(readFile(models / "det.onnx"), "DET-V1");
    EXPECT_EQ(readFile(models / "dict.txt"), "DICT-V1");
    EXPECT_EQ(Update::installedModelVersion(models.string()), "bundle-r1");
    EXPECT_FALSE(fs::exists(models / ".staging"));
}

TEST_F(ModelUpdaterTest, SecondRunIsUpToDate)
{
    const auto manifestUrl = makeBundle("bundle-r1", "DET-V1", "DICT-V1");
    std::string message;
    ASSERT_EQ(Update::updateModels(manifestUrl, models.string(), message), ModelUpdateStatus::Updated);
    EXPECT_EQ(Update::updateModels(manifestUrl, models.string(), message), ModelUpdateStatus::UpToDate);
}

TEST_F(ModelUpdaterTest, UpgradesReplaceOldGeneration)
{
    std::string message;
    ASSERT_EQ(Update::updateModels(makeBundle("bundle-r1", "DET-V1", "DICT-V1"), models.string(), message),
              ModelUpdateStatus::Updated);
    ASSERT_EQ(Update::updateModels(makeBundle("bundle-r2", "DET-V2", "DICT-V2"), models.string(), message),
              ModelUpdateStatus::Updated);
    EXPECT_EQ(readFile(models / "det.onnx"), "DET-V2");
    EXPECT_EQ(Update::installedModelVersion(models.string()), "bundle-r2");
    EXPECT_FALSE(fs::exists(models / "det.onnx.old"));
}

TEST_F(ModelUpdaterTest, ChecksumMismatchLeavesInstallUntouched)
{
    std::string message;
    ASSERT_EQ(Update::updateModels(makeBundle("bundle-r1", "DET-V1", "DICT-V1"), models.string(), message),
              ModelUpdateStatus::Updated);

    // r2 manifest lies about det's hash — the whole update must be rejected
    // and the r1 install must remain intact.
    const auto badUrl = makeBundle("bundle-r2", "DET-V2", "DICT-V2", sha256Hex("wrong"));
    EXPECT_EQ(Update::updateModels(badUrl, models.string(), message), ModelUpdateStatus::VerifyFailed);
    EXPECT_EQ(readFile(models / "det.onnx"), "DET-V1");
    EXPECT_EQ(Update::installedModelVersion(models.string()), "bundle-r1");
    EXPECT_FALSE(fs::exists(models / ".staging"));
}

TEST_F(ModelUpdaterTest, MissingManifestReportsUnavailable)
{
    std::string message;
    EXPECT_EQ(Update::updateModels(toFileUrl(source / "nope.json"), models.string(), message),
              ModelUpdateStatus::ManifestUnavailable);
}
} // anonymous namespace
