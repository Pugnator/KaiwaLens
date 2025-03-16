/*! \file A JLPT word list parser class */
#pragma once
#include "corpus_base.hpp"
#include "base_dict_compiler.hpp"
#include <optional>

class JlptCompiler : public BaseDictCompiler
{
private:
  explicit JlptCompiler(const std::string &filename = std::string());

public:
  ~JlptCompiler();
  [[nodiscard]] UpdateResult compile(bool force) final;
  [[nodiscard]] bool drop() final;

  static std::unique_ptr<JlptCompiler> JlptCompilerPtr(const std::string &filename = std::string())
  {
    return std::unique_ptr<JlptCompiler>(new JlptCompiler(filename));
  }

  const std::string getSelfName() const {return "JLPT";};


private:
  [[nodiscard]] bool createTables() final;
  [[nodiscard]] bool parseDictionary(const std::string &filename = std::string()) final;
  void processJLPTlevel(uint32_t level);
  std::shared_ptr<Nihongo::CorpusBase> base_;
};