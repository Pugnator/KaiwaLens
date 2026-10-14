/**
 * @file model_config.hh
 * @brief A model folder's model.json and its checks (spec 065,
 * contracts/kaiwa-asr.md, data-model.md "Model configuration").
 */

#pragma once

#include <map>
#include <stdexcept>
#include <string>

#include <nlohmann/json.hpp>

namespace KaiwaAsr
{
enum class Kind
{
    OfflineTransducer,
    OfflineSenseVoice,
    OfflineNemoCtc,
    OnlineTransducer,
};

/// Voice activity detection for the offline kinds. The numbers are
/// hypotheses until the first bench report.
struct VadParams
{
    float threshold = 0.5f;
    float minSilence = 0.25f;
    float maxSpeech = 15.0f;
};

struct ModelConfig
{
    std::string name;
    Kind kind = Kind::OfflineTransducer;
    std::string folder;
    std::map<std::string, std::string> files;  ///< role -> file name inside the folder
    std::map<std::string, std::string> sha256; ///< file name -> hex digest
    nlohmann::json options = nlohmann::json::object();
    VadParams vad;

    [[nodiscard]] bool streaming() const
    {
        return kind == Kind::OnlineTransducer;
    }
    [[nodiscard]] std::string kindName() const;
    /// The full path of the file playing @p role.
    [[nodiscard]] std::string path(const std::string &role) const;
};

/// A refusal with the contract's error code (model.missing, model.config,
/// model.checksum).
class ModelError : public std::runtime_error
{
  public:
    ModelError(std::string code, const std::string &message) : std::runtime_error(message), code_(std::move(code))
    {
    }
    [[nodiscard]] const std::string &code() const
    {
        return code_;
    }

  private:
    std::string code_;
};

/// Reads and validates <folder>/model.json: known kind, the files its kind
/// needs, only the options its kind knows, a vad file for the offline kinds
/// and none for the streaming kind.
ModelConfig loadModelConfig(const std::string &folder);

/// Every listed file exists and matches its SHA-256.
void verifyFiles(const ModelConfig &config);
} // namespace KaiwaAsr
