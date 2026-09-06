// native/tests/test_pacing.cpp
#include <gtest/gtest.h>
#include "dms/pacing.h"

TEST(DropLatePacer, SleepsTheRemainderOfThePeriodWhenOnTime) {
  dms::DropLatePacer p(30);          // chu kỳ 33333 us
  p.BeginTick(0);
  EXPECT_EQ(p.NextSleepUs(10'000), 23'333);
  EXPECT_EQ(p.dropped(), 0u);
}

TEST(DropLatePacer, DoesNotSleepWhenTheTickOverranItsPeriod) {
  dms::DropLatePacer p(30);
  p.BeginTick(0);
  EXPECT_EQ(p.NextSleepUs(40'000), 0);
}

TEST(DropLatePacer, DropsLateSlotsInsteadOfAccumulatingBacklog) {
  // Đây là điểm chết của pacing "ngủ bù": một tick chậm 3 chu kỳ khiến vòng
  // lặp nợ 3 khung và cố đuổi kịp mãi mãi. Drop-late bỏ hẳn các khe đã lỡ.
  dms::DropLatePacer p(30);
  p.BeginTick(0);
  EXPECT_EQ(p.NextSleepUs(120'000), 0);   // trễ 3,6 chu kỳ
  EXPECT_EQ(p.dropped(), 3u);
  // Hạn kế tiếp neo lại từ HIỆN TẠI, không phải từ hạn cũ đã lỡ.
  p.BeginTick(120'000);
  EXPECT_EQ(p.NextSleepUs(130'000), 23'333);
  EXPECT_EQ(p.dropped(), 3u);
}

TEST(DropLatePacer, KeepsCadenceAcrossManyOnTimeTicks) {
  dms::DropLatePacer p(30);
  int64_t now = 0;
  for (int i = 0; i < 100; ++i) {
    p.BeginTick(now);
    now += 1'000;                      // tick tốn 1 ms
    const int64_t sleep = p.NextSleepUs(now);
    EXPECT_EQ(sleep, 32'333);
    now += sleep;
  }
  EXPECT_EQ(p.dropped(), 0u);
}

TEST(DropLatePacer, RejectsNonPositiveFpsInsteadOfDividingByZero) {
  dms::DropLatePacer p(0);
  p.BeginTick(0);
  EXPECT_EQ(p.NextSleepUs(0), 0);
}
