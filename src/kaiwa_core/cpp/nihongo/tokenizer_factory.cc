/**
 * @file tokenizer_factory.cc
 * @brief The tokenizer engine (#317; one engine since spec 034).
 */

#include "nihongo/tokenizer_factory.hh"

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
} // namespace

std::unique_ptr<ITokenizer> makeTokenizer(const ITokenizerDict &dict, Options opts,
                                          const Grammar::IUniDicSource *morphSource)
{
    return std::make_unique<MaxMatchAdapter>(dict, opts, morphSource);
}

} // namespace Tokenizer
