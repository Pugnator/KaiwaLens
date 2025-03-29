#include "gtest/gtest.h"
#include "kaiwalens.hpp"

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