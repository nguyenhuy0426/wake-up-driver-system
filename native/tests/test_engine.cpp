// native/tests/test_engine.cpp
#include <gtest/gtest.h>
#include "dms/fake_engine.h"

TEST(FakeEngine, ReturnsScriptedOutput) {
  dms::FakeEngine e({0.1f, 0.9f, 0.5f});
  ASSERT_TRUE(e.Load("ignored", 1));
  float out[3] = {0};
  float in[4] = {1, 2, 3, 4};
  ASSERT_TRUE(e.Invoke(in, 4, out, 3));
  EXPECT_FLOAT_EQ(out[1], 0.9f);
  EXPECT_EQ(e.invoke_count(), 1);
}

TEST(FakeEngine, RejectsOutputLengthMismatch) {
  dms::FakeEngine e({0.1f, 0.9f});
  ASSERT_TRUE(e.Load("ignored", 1));
  float out[5] = {0}, in[1] = {0};
  EXPECT_FALSE(e.Invoke(in, 1, out, 5));
}

TEST(FakeEngine, InvokeFailsBeforeLoad) {
  dms::FakeEngine e({0.5f});
  float out[1], in[1] = {0};
  EXPECT_FALSE(e.Invoke(in, 1, out, 1));
}
