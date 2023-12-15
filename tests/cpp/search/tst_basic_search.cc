#include "gtest/gtest.h"
#include "dict_search.hpp"

namespace
{
  class DictSearchTest : public ::testing::Test
  {
  protected:
    void SetUp() override
    {
      search = std::make_unique<Search::DictSearch>();
    }

    Search::DictSearch::Ptr search;
  }; 

}