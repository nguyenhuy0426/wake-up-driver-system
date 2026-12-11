// native/tests/test_model_thresholds.cpp
#include <gtest/gtest.h>
#include <string>
#include "dms/model_thresholds.h"

TEST(ModelThresholds, ParsesBothHeadsFromMetricsJson) {
  const std::string j = R"({
    "eye_state": { "fp32_test": {"threshold": 0.242}, "int8_threshold_from_val": 0.2526875 },
    "yawn": { "fp32_test": {"threshold": 0.354}, "int8_threshold_from_val": 0.1359669 }
  })";
  const dms::ModelThresholds t = dms::ParseModelThresholds(j);
  ASSERT_TRUE(t.valid);
  EXPECT_NEAR(t.eye_state, 0.2526875f, 1e-6);
  EXPECT_NEAR(t.yawn, 0.1359669f, 1e-6);
}

TEST(ModelThresholds, ReadsOnlyTheKeyInsideItsOwnHeadSection) {
  // Một khoá cùng tên ở section khác (hoặc trong `datasets`) không được
  // lấn sang: chọn nhầm ngưỡng của head kia làm lệch phân loại âm thầm.
  const std::string j = R"({
    "datasets": { "decoy": { "int8_threshold_from_val": 0.99 } },
    "eye_state": { "int8_threshold_from_val": 0.25 },
    "yawn": { "int8_threshold_from_val": 0.14 }
  })";
  const dms::ModelThresholds t = dms::ParseModelThresholds(j);
  ASSERT_TRUE(t.valid);
  EXPECT_NEAR(t.eye_state, 0.25f, 1e-6);
  EXPECT_NEAR(t.yawn, 0.14f, 1e-6);
}

TEST(ModelThresholds, MissingKeyIsInvalidAndNeverFallsBackToHalf) {
  // Đây là lý do file này tồn tại. Ngưỡng triển khai là 0,2527 và 0,1360;
  // rơi về 0,5 mặc định sẽ bỏ sót phần lớn mắt nhắm mà không báo lỗi gì.
  const std::string j = R"({ "eye_state": { "int8_threshold_from_val": 0.25 } })";
  const dms::ModelThresholds t = dms::ParseModelThresholds(j);
  EXPECT_FALSE(t.valid);
  EXPECT_NE(t.yawn, 0.5f);
}

TEST(ModelThresholds, KeyMissingInsideOneSectionDoesNotBorrowTheNextSection) {
  // The search used to start at "eye_state" and run to the end of the file,
  // so a missing eye_state key silently picked up yawn's 0.14.
  const std::string j = R"({
    "eye_state": { "fp32_test": {"threshold": 0.242} },
    "yawn": { "int8_threshold_from_val": 0.14 }
  })";
  EXPECT_FALSE(dms::ParseModelThresholds(j).valid);
}

TEST(ModelThresholds, NonObjectHeadDoesNotBorrowTheNextObject) {
  const std::string j = R"({
    "eye_state": 0.3,
    "yawn": { "int8_threshold_from_val": 0.14 }
  })";
  EXPECT_FALSE(dms::ParseModelThresholds(j).valid);
}

TEST(ModelThresholds, BracesInsideStringsDoNotEndTheSection) {
  const std::string j = R"({
    "eye_state": { "note": "range {0,1} }", "int8_threshold_from_val": 0.25 },
    "yawn": { "int8_threshold_from_val": 0.14 }
  })";
  const dms::ModelThresholds t = dms::ParseModelThresholds(j);
  ASSERT_TRUE(t.valid);
  EXPECT_NEAR(t.eye_state, 0.25f, 1e-6);
}

TEST(ModelThresholds, RejectsThresholdOutsideTheProbabilityRange) {
  const std::string j = R"({
    "eye_state": { "int8_threshold_from_val": 1.7 },
    "yawn": { "int8_threshold_from_val": 0.14 }
  })";
  EXPECT_FALSE(dms::ParseModelThresholds(j).valid);
}

TEST(ModelThresholds, RejectsNonNumericValue) {
  const std::string j = R"({
    "eye_state": { "int8_threshold_from_val": null },
    "yawn": { "int8_threshold_from_val": 0.14 }
  })";
  EXPECT_FALSE(dms::ParseModelThresholds(j).valid);
}

TEST(ModelThresholds, LoadsTheRealMetricsFileShippedWithTheModels) {
  const dms::ModelThresholds t = dms::LoadModelThresholds(DMS_METRICS_JSON);
  ASSERT_TRUE(t.valid) << "không đọc được " << DMS_METRICS_JSON;
  EXPECT_NEAR(t.eye_state, 0.2527f, 1e-3);
  EXPECT_NEAR(t.yawn, 0.1360f, 1e-3);
}

TEST(ModelThresholds, MissingFileIsInvalidNotSilentlyDefaulted) {
  EXPECT_FALSE(dms::LoadModelThresholds("/nonexistent/metrics.json").valid);
}
