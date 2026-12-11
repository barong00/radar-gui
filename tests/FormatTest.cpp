#include <gtest/gtest.h>

#include "app/Format.h"

TEST(Format, BearingIsZeroPaddedAndNeverShows360) {
    EXPECT_EQ(format::bearing(0.0), "000.0");
    EXPECT_EQ(format::bearing(7.25), "007.3");
    EXPECT_EQ(format::bearing(359.94), "359.9");
    EXPECT_EQ(format::bearing(359.96), "000.0");
    EXPECT_EQ(format::bearing(360.0), "000.0");
}
