/**
 * @file tst_inprocess.cc
 * @brief Hear's recognizer in the application's process (spec 066): the real
 * model, on the ONNX Runtime the application carries (Microsoft's 1.28.2) with
 * sherpa-onnx's C library on top of it, hearing a recorded sentence the way
 * Hear feeds it - in pieces, as a stream - and not as a file.
 *
 * Opt-in: KAIWA_ASR_MODEL names a downloaded model folder.
 */

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "kaiwa_asr/model_config.hh"
#include "kaiwa_asr/recognizer.hh"

namespace
{
/// 16-bit mono samples of a PCM WAV, walking its chunks (some carry padding
/// chunks before the data).
std::vector<std::int16_t> readWav(const std::string &path, int &rate)
{
    std::ifstream in(path, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto le32 = [&](std::size_t at)
    {
        return static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[at])) |
               static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[at + 1])) << 8 |
               static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[at + 2])) << 16 |
               static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[at + 3])) << 24;
    };
    std::vector<std::int16_t> samples;
    rate = 0;
    for (std::size_t at = 12; at + 8 <= bytes.size();)
    {
        const std::string id = bytes.substr(at, 4);
        const std::size_t size = le32(at + 4);
        if (id == "fmt ")
        {
            rate = static_cast<int>(le32(at + 12));
        }
        else if (id == "data")
        {
            samples.resize(std::min(size, bytes.size() - at - 8) / 2);
            std::copy_n(bytes.data() + at + 8, samples.size() * 2, reinterpret_cast<char *>(samples.data()));
            break;
        }
        at += 8 + size + (size & 1U);
    }
    return samples;
}
} // namespace

TEST(AsrInProcess, TheRealModelHearsASentenceOnTheApplicationsOwnRuntime)
{
    const char *model = std::getenv("KAIWA_ASR_MODEL");
    if (model == nullptr)
    {
        GTEST_SKIP() << "KAIWA_ASR_MODEL names a downloaded model folder";
    }
    int rate = 0;
    const auto samples = readWav(std::string(KAIWA_ASR_TEST_DATA) + "/tatoeba-88248.wav", rate);
    ASSERT_EQ(rate, 16000);
    ASSERT_FALSE(samples.empty());

    const KaiwaAsr::ModelConfig config = KaiwaAsr::loadModelConfig(model);
    KaiwaAsr::verifyFiles(config);
    // KAIWA_ASR_PROVIDER=directml with the model's GPU form: the same on the GPU.
    const char *provider = std::getenv("KAIWA_ASR_PROVIDER");
    auto recognizer = KaiwaAsr::Recognizer::create(config, 1, 0.5, provider != nullptr ? provider : "cpu");
    ASSERT_NE(recognizer, nullptr);

    std::mutex mutex;
    std::string finals;
    int unfinished = 0;
    recognizer->setSink(
        [&](const KaiwaAsr::Line &line)
        {
            const std::lock_guard<std::mutex> lock(mutex);
            if (line.final)
            {
                finals += line.text;
            }
            else
            {
                ++unfinished;
            }
        });

    // As Hear feeds it: 100 ms at a time, then a second of silence for the
    // detector to close the sentence on, then the flush when Hear ends.
    std::vector<float> chunk(1600);
    for (std::size_t at = 0; at < samples.size(); at += 1600)
    {
        const std::size_t n = std::min<std::size_t>(1600, samples.size() - at);
        for (std::size_t i = 0; i < n; ++i)
        {
            chunk[i] = static_cast<float>(samples[at + i]) / 32768.0f;
        }
        recognizer->feed(chunk.data(), n);
    }
    const std::vector<float> silence(16000, 0.0f);
    recognizer->feed(silence.data(), silence.size());
    recognizer->flush();
    recognizer.reset(); // joins the thread the unfinished lines are decoded on

    const std::lock_guard<std::mutex> lock(mutex);
    EXPECT_NE(finals.find("\xE5\x85\x88\xE7\x94\x9F"), std::string::npos) << "heard: " << finals; // 先生
}
