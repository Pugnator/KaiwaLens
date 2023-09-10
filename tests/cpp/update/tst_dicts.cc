#include "gtest/gtest.h"
#include <string>
#include "dict_mgmt.hpp"

#include "jm_dict_compiler.hpp"
#include "tatoeba_dict_compiler.hpp"
#include "jlpt_dict_compiler.hpp"
#include "kanji_dict_compiler.hpp"
#include "kanji_vg_dict_compiler.hpp"

#include <filesystem>

namespace
{
  std::string dbFilename("test.db");
  TEST(Corpus, JMDICT)
  {
    std::remove(dbFilename.c_str());
    EXPECT_FALSE(std::filesystem::exists(dbFilename));
    auto dict = JmdictCompiler::JmdictCompilerPtr();
    EXPECT_TRUE(dict->compile());
    EXPECT_TRUE(std::filesystem::exists(dbFilename));
    std::remove(dbFilename.c_str());
  }
  TEST(Corpus, KANJIDICT)
  {
    std::remove(dbFilename.c_str());
    EXPECT_FALSE(std::filesystem::exists(dbFilename));
    auto dict = KanjiDictCompiler::KanjiDictCompilerPtr();
    EXPECT_TRUE(dict->compile());
    auto dict2 = KanjiVgDictCompiler::KanjiVgDictCompilerPtr();
    EXPECT_TRUE(dict2->compile());
    EXPECT_TRUE(std::filesystem::exists(dbFilename));
    std::remove(dbFilename.c_str());
  }
  TEST(Corpus, EXAMPLES)
  {
    std::remove(dbFilename.c_str());
    EXPECT_FALSE(std::filesystem::exists(dbFilename));
    auto dict = TatoebaCompiler::TatoebaCompilerPtr();
    EXPECT_TRUE(dict->compile());
    EXPECT_TRUE(std::filesystem::exists(dbFilename));
    std::remove(dbFilename.c_str());
  }
  TEST(Corpus, JLPT)
  {
    std::remove(dbFilename.c_str());
    EXPECT_FALSE(std::filesystem::exists(dbFilename));
    auto dict = JlptCompiler::JlptCompilerPtr();
    EXPECT_TRUE(dict->compile());
    EXPECT_TRUE(std::filesystem::exists(dbFilename));
    std::remove(dbFilename.c_str());
  }
} // namespace