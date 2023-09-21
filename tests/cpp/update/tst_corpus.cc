#include "gtest/gtest.h"
#include <string>
#include "dict_mgmt.hpp"
#include "corpus_base.hpp"
#include <filesystem>

namespace
{
  using namespace DictManagement;
  TEST(Corpus, CreateCorpus)
  {
    std::remove(DictManagement::MAIN_DATABASE_FILENAME.c_str());
    EXPECT_FALSE(std::filesystem::exists(DictManagement::MAIN_DATABASE_FILENAME));
    Nihongo::CorpusBaseFactory::create().reset();
    EXPECT_TRUE(std::filesystem::exists(DictManagement::MAIN_DATABASE_FILENAME));
  }
} // namespace