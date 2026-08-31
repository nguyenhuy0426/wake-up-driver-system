// native/tests/test_interfaces.cpp
#include <gtest/gtest.h>
#include "dms/interfaces.h"
#include "dms/memory_sink.h"

TEST(MemoryCanSink, RecordsFramesInOrder) {
  dms::MemoryCanSink sink;
  ASSERT_TRUE(sink.Open());
  uint8_t a[8] = {1,2,3,4,5,6,7,8};
  uint8_t b[8] = {9,0,0,0,0,0,0,0};
  EXPECT_TRUE(sink.Send(0x18FFD010, a));
  EXPECT_TRUE(sink.Send(0x18FFD010, b));
  ASSERT_EQ(sink.sent().size(), 2u);
  EXPECT_EQ(sink.sent()[0].id, 0x18FFD010u);
  EXPECT_EQ(sink.sent()[1].payload[0], 9);
}

TEST(MemoryCanSink, SendFailsBeforeOpen) {
  dms::MemoryCanSink sink;
  uint8_t p[8] = {0};
  EXPECT_FALSE(sink.Send(0x100, p));
}
