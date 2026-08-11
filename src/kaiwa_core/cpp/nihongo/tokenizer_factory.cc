/**
 * @file tokenizer_factory.cc
 * @brief Runtime tokenizer selection (#317).
 */

#include "nihongo/tokenizer_factory.hpp"

#include "logger/log.hpp"
#include "settings/manager.hpp"

#ifdef KAIWA_HAS_MECAB
#include "nihongo/mecab_tokenizer.hpp"
#endif

#include <filesystem>

namespace Tokenizer
{
namespace
{
class MaxMatchAdapter final : public ITokenizer
{
  public:
    MaxMatchAdapter(const ITokenizerDict &dict, Options opts, const Grammar::IUniDicSource *morphSource)
        : inner_(dict, opts, morphSource)
    {
    }

    std::vector<Token> tokenize(std::string_view utf8) const override
    {
        return inner_.tokenize(utf8);
    }

    std::vector<std::string> words(std::string_view utf8) const override
    {
        return inner_.words(utf8);
    }

    const char *engine() const override
    {
        return "maxmatch";
    }

  private:
    MaxMatchTokenizer inner_;
};

#ifdef KAIWA_HAS_MECAB
class MeCabAdapter final : public ITokenizer
{
  public:
    MeCabAdapter(MeCabTokenizer::Options options, const ITokenizerDict *dict) : inner_(std::move(options), dict)
    {
    }

    bool ok() const
    {
        return inner_.ok();
    }

    const std::string &error() const
    {
        return inner_.error();
    }

    std::vector<Token> tokenize(std::string_view utf8) const override
    {
        return inner_.tokenize(utf8);
    }

    std::vector<std::string> words(std::string_view utf8) const override
    {
        return inner_.words(utf8);
    }

    const char *engine() const override
    {
        return "mecab";
    }

  private:
    MeCabTokenizer inner_;
};
#endif
} // namespace

std::string mecabDictionaryDir()
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = fs::path(Settings::getMainDatabasePath()).parent_path() / "unidic-mecab";
    // sys.dic is the one file a dicdir cannot be without; checking it rather
    // than the directory keeps a half-retained (and then cleaned) directory
    // from selecting an engine that cannot start.
    if (fs::exists(dir / "sys.dic", ec) && fs::exists(dir / "matrix.bin", ec))
    {
        return dir.string();
    }
    return {};
}

std::unique_ptr<ITokenizer> makeTokenizer(const ITokenizerDict &dict, Options opts,
                                          const Grammar::IUniDicSource *morphSource)
{
    const std::string engine = Settings::SettingsManager::get().getString("tokenizer.engine", "auto");

    if (engine != "maxmatch")
    {
#ifdef KAIWA_HAS_MECAB
        if (const std::string dicdir = mecabDictionaryDir(); !dicdir.empty())
        {
            MeCabTokenizer::Options options;
            options.dicdir = dicdir;
            auto mecab = std::make_unique<MeCabAdapter>(std::move(options), &dict);
            if (mecab->ok())
            {
                return mecab;
            }
            // A present-but-unloadable dictionary is worth a log line — the
            // user flipped nothing, yet the engine changed under them.
            LOG_INFO("Tokenizer: MeCab dictionary at {} failed to load ({}); falling back to max-match\n", dicdir,
                     mecab->error());
        }
        else if (engine == "mecab")
        {
            LOG_INFO("Tokenizer: tokenizer.engine=mecab but no dictionary at <dict_dir>/unidic-mecab; "
                     "falling back to max-match\n");
        }
#else
        if (engine == "mecab")
        {
            LOG_INFO("Tokenizer: tokenizer.engine=mecab but this build has no MeCab engine; "
                     "falling back to max-match\n");
        }
#endif
    }

    return std::make_unique<MaxMatchAdapter>(dict, opts, morphSource);
}

} // namespace Tokenizer
