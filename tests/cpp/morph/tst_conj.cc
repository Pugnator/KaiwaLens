#include "gtest/gtest.h"
#include "kaiwalens.hpp"

namespace
{
    TEST(Conjugation, Ichidan)
    {
        auto inflector = Grammar::IchidanInflector::Ptr(new Grammar::IchidanInflector());
        ASSERT_NE(inflector, nullptr);
        inflector->plainForm("食べる");
        EXPECT_EQ(inflector->String(), "食べる");
        EXPECT_EQ(inflector->negative().String(), "食べない");
        inflector->restart();
        EXPECT_EQ(inflector->pastNegative().String(), "食べなかった");
        inflector->restart();
        EXPECT_EQ(inflector->conjunctive().String(), "食べて");
        inflector->restart();
        EXPECT_EQ(inflector->politeForm().String(), "食べます");
        inflector->restart();
        EXPECT_EQ(inflector->presentNegativeContinous().String(), "食べていない");
    }
}