#include "hint_session.h"

#include <chrono>

#include "gtest/gtest.h"

using std::chrono_literals::operator""ms;

TEST(HintSession, AcceptsReports) {
  HintSession session(8ms);
  if (!session.active()) GTEST_SKIP() << "This device has no hint sessions";
  EXPECT_TRUE(session.report(4ms));
  EXPECT_TRUE(session.report(12ms));
}
