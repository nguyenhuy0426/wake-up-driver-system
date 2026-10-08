// SessionCloseSignal: handshake chờ onClosed() của camera. Thiếu handshake này
// là use-after-free phía camera provider (tombstone Scudo "invalid chunk state").
#include <gtest/gtest.h>

#include <chrono>
#include <thread>

#include "dms/session_close_signal.h"

using std::chrono::milliseconds;

TEST(SessionCloseSignal, WaitReturnsTrueWhenAlreadySet) {
  dms::SessionCloseSignal sig;
  sig.Set();
  EXPECT_TRUE(sig.WaitForClose(milliseconds(10)));
}

TEST(SessionCloseSignal, WaitTimesOutWhenNeverSet) {
  dms::SessionCloseSignal sig;
  EXPECT_FALSE(sig.WaitForClose(milliseconds(20))) << "hết hạn phải báo false, không treo";
}

TEST(SessionCloseSignal, ResetClearsAPreviousClose) {
  dms::SessionCloseSignal sig;
  sig.Set();
  sig.Reset();
  EXPECT_FALSE(sig.WaitForClose(milliseconds(10)));
}

TEST(SessionCloseSignal, WakesAWaiterFromAnotherThread) {
  dms::SessionCloseSignal sig;
  std::thread cb([&sig] {
    std::this_thread::sleep_for(milliseconds(20));
    sig.Set();
  });
  EXPECT_TRUE(sig.WaitForClose(std::chrono::seconds(5)));
  cb.join();
}
