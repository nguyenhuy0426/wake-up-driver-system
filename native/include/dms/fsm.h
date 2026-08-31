#pragma once
#include <cstdint>
#include "dms/types.h"
#include "dms/thresholds.h"
namespace dms {
struct Signals {
  float perclos = 0.0f;
  float longest_closure_s = 0.0f;
  float mar = 0.0f;
  float pitch_deg = 0.0f;
  float yaw_deg = 0.0f;
  bool face_found = true;
  bool calibrated = false;
};
class DrowsinessFsm {
 public:
  explicit DrowsinessFsm(Thresholds t = {}) : t_(t) {}
  DriverState Step(const Signals& s, int64_t ts_us);
  DriverState state() const { return state_; }
 private:
  DriverState RawSeverity(const Signals& s, int64_t ts_us, int64_t prev_ts_us);
  Thresholds t_;
  DriverState state_ = DriverState::kCalibrating;
  int64_t prev_ts_us_ = -1;
  int64_t face_lost_since_us_ = -1;
  int64_t mar_high_since_us_ = -1;
  int64_t cooldown_since_us_ = -1;
};
}  // namespace dms
