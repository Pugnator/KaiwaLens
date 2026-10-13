#include "model_config.hh"

#include <algorithm>
#include <fstream>
#include <vector>

#include "picosha2.h"

namespace KaiwaAsr
{
namespace
{
struct KindInfo
{
    const char *name;
    Kind kind;
    std::vector<std::string> roles;   ///< files the kind needs
    std::vector<std::string> options; ///< options the kind knows
    bool needsVad;
};

const std::vector<KindInfo> &kinds()
{
    static const std::vector<KindInfo> table = {
        {"offline-transducer", Kind::OfflineTransducer, {"encoder", "decoder", "joiner", "tokens", "vad"}, {}, true},
        {"offline-sense-voice", Kind::OfflineSenseVoice, {"model", "tokens", "vad"}, {"language", "use_itn"}, true},
        {"offline-nemo-ctc", Kind::OfflineNemoCtc, {"model", "tokens", "vad"}, {}, true},
        {"online-transducer", Kind::OnlineTransducer, {"encoder", "decoder", "joiner", "tokens"}, {"language"}, false},
    };
    return table;
}

const KindInfo &infoFor(Kind kind)
{
    for (const auto &info : kinds())
    {
        if (info.kind == kind)
        {
            return info;
        }
    }
    throw ModelError("model.config", "unknown kind");
}

std::string sha256OfFile(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    picosha2::hash256_one_by_one hasher;
    std::vector<char> block(std::size_t{1} << 20);
    while (in)
    {
        in.read(block.data(), static_cast<std::streamsize>(block.size()));
        hasher.process(block.begin(), block.begin() + in.gcount());
    }
    hasher.finish();
    return picosha2::get_hash_hex_string(hasher);
}
} // namespace

std::string ModelConfig::kindName() const
{
    return infoFor(kind).name;
}

std::string ModelConfig::path(const std::string &role) const
{
    return folder + "/" + files.at(role);
}

ModelConfig loadModelConfig(const std::string &folder)
{
    std::ifstream in(folder + "/model.json");
    if (!in)
    {
        throw ModelError("model.missing", folder + "/model.json is missing");
    }
    nlohmann::json json;
    try
    {
        json = nlohmann::json::parse(in);
    }
    catch (const nlohmann::json::exception &e)
    {
        throw ModelError("model.config", std::string("model.json is not valid JSON: ") + e.what());
    }

    ModelConfig config;
    config.folder = folder;
    config.name = json.value("name", std::string());

    const std::string kindText = json.value("kind", std::string());
    const KindInfo *info = nullptr;
    for (const auto &candidate : kinds())
    {
        if (kindText == candidate.name)
        {
            info = &candidate;
        }
    }
    if (info == nullptr)
    {
        throw ModelError("model.config", "unknown kind '" + kindText + "'");
    }
    config.kind = info->kind;

    if (json.contains("files") && json["files"].is_object())
    {
        for (const auto &[role, file] : json["files"].items())
        {
            config.files[role] = file.get<std::string>();
        }
    }
    for (const auto &role : info->roles)
    {
        if (config.files.count(role) == 0)
        {
            throw ModelError("model.config", "kind " + kindText + " needs files." + role);
        }
    }
    for (const auto &[role, file] : config.files)
    {
        if (std::find(info->roles.begin(), info->roles.end(), role) == info->roles.end())
        {
            throw ModelError("model.config", "kind " + kindText + " has no file role '" + role + "'");
        }
    }

    if (json.contains("options"))
    {
        config.options = json["options"];
        for (const auto &[key, value] : config.options.items())
        {
            if (std::find(info->options.begin(), info->options.end(), key) == info->options.end())
            {
                throw ModelError("model.config", "kind " + kindText + " has no option '" + key + "'");
            }
        }
    }

    if (info->needsVad)
    {
        const auto vad = json.value("vad", nlohmann::json::object());
        config.vad.threshold = vad.value("threshold", config.vad.threshold);
        config.vad.minSilence = vad.value("min_silence_s", config.vad.minSilence);
        config.vad.maxSpeech = vad.value("max_speech_s", config.vad.maxSpeech);
    }
    else if (json.contains("vad"))
    {
        throw ModelError("model.config", "a streaming kind takes no vad");
    }

    if (json.contains("sha256") && json["sha256"].is_object())
    {
        for (const auto &[file, digest] : json["sha256"].items())
        {
            config.sha256[file] = digest.get<std::string>();
        }
    }
    return config;
}

void verifyFiles(const ModelConfig &config)
{
    for (const auto &[role, file] : config.files)
    {
        std::ifstream probe(config.folder + "/" + file, std::ios::binary);
        if (!probe)
        {
            throw ModelError("model.missing", config.folder + "/" + file + " is missing");
        }
        const auto expected = config.sha256.find(file);
        if (expected == config.sha256.end())
        {
            throw ModelError("model.config", "no sha256 for " + file);
        }
        if (sha256OfFile(config.folder + "/" + file) != expected->second)
        {
            throw ModelError("model.checksum", file + " does not match its checksum");
        }
    }
}
} // namespace KaiwaAsr
