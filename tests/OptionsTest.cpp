#include <gtest/gtest.h>

#include "app/Options.h"

TEST(Options, SeedMustBeAnUnsignedInteger) {
    EXPECT_EQ(options::parseSeed("2026"), 2026u);
    EXPECT_EQ(options::parseSeed("0"), 0u);
    for (const char* bad : {"abc", "", "-1", "1.5", "4294967296"}) {
        EXPECT_FALSE(options::parseSeed(bad)) << bad;
    }
}

TEST(Options, RangeMustBeAnOperatorScale) {
    for (int nm : options::kRangeScalesNm) {
        EXPECT_EQ(options::parseRangeNm(QString::number(nm)), nm);
    }
    for (const char* bad : {"0", "-5", "33", "abc", ""}) {
        EXPECT_FALSE(options::parseRangeNm(bad)) << bad;
    }
}

TEST(Options, WarmupMustBeFiniteAndNotNegative) {
    EXPECT_EQ(options::parseWarmup("0"), 0.0);
    EXPECT_EQ(options::parseWarmup("90.5"), 90.5);
    for (const char* bad : {"-1", "inf", "nan", "abc"}) {  // inf would never finish
        EXPECT_FALSE(options::parseWarmup(bad)) << bad;
    }
}
