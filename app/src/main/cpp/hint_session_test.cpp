#include "hint_session.h"

#include <chrono>

#include "gtest/gtest.h"

using std::chrono_literals::operator""ms;

TEST(HintSession, ReportsOnlyWhenActive) {
  HintSession session(8ms);
  if (!session.active()) {
    // Older Android versions and some devices have no hint service.
    session.set_target(10ms);
    EXPECT_FALSE(session.active());
    EXPECT_FALSE(session.report(4ms));
    EXPECT_FALSE(session.report(12ms));
    return;
  }
  EXPECT_TRUE(session.report(4ms));
  EXPECT_TRUE(session.report(12ms));
}
