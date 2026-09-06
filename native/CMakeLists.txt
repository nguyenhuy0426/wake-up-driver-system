cmake_minimum_required(VERSION 3.22)
project(dmsd CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(FetchContent)
FetchContent_Declare(googletest
  GIT_REPOSITORY https://github.com/google/googletest.git GIT_TAG v1.15.2)
FetchContent_MakeAvailable(googletest)
enable_testing()
file(GLOB_RECURSE DMS_TEST_SRC ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_*.cpp)
file(GLOB_RECURSE DMS_LIB_SRC ${CMAKE_CURRENT_SOURCE_DIR}/src/*/*.cpp)
# DMS_WITH_TFLITE: build TfliteEngine + bench tool. Cần libtensorflowlite
# (và <android/log.h>) — chỉ khả dụng khi build trong AOSP hoặc với prebuilt
# TFLite. Mặc định OFF để host build không vỡ (host không có TFLite).
option(DMS_WITH_TFLITE "Build TfliteEngine + bench tool (cần libtensorflowlite, dùng khi build trong AOSP hoặc với prebuilt TFLite)" OFF)
if(NOT DMS_WITH_TFLITE)
  # Loại engine.cpp khỏi thư viện: nó include TFLite + android/log.h,
  # không build được trên host. Guard compile #if defined(DMS_WITH_TFLITE)
  # trong chính file này khớp với option.
  list(REMOVE_ITEM DMS_LIB_SRC ${CMAKE_CURRENT_SOURCE_DIR}/src/infer/engine.cpp)
endif()
add_library(dms_core STATIC ${DMS_LIB_SRC})
target_include_directories(dms_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(DMS_WITH_TFLITE)
  target_compile_definitions(dms_core PUBLIC DMS_WITH_TFLITE=1)
endif()
add_executable(dms_tests ${DMS_TEST_SRC})
target_link_libraries(dms_tests PRIVATE dms_core GTest::gtest_main)
# Ngưỡng triển khai nằm trong metrics.json cạnh model, KHÔNG hard-code
# trong C++. Test đọc đúng file được ship để phát hiện trôi giá trị.
target_compile_definitions(dms_tests PRIVATE
  DMS_METRICS_JSON="${CMAKE_CURRENT_SOURCE_DIR}/models/metrics.json")

# dmsd trên host: chỉ để main.cpp được biên dịch và không mục ruỗng.
# Trên AOSP, Android.bp mới là thứ dựng /system/bin/dmsd.
add_executable(dmsd src/main.cpp)
target_link_libraries(dmsd PRIVATE dms_core)
if(DMS_WITH_TFLITE)
  # Chỉ build trong AOSP / prebuilt TFLite: bench FP32 vs INT8 (H2).
  add_executable(bench_engine tools/bench_engine.cpp)
  target_link_libraries(bench_engine PRIVATE dms_core tensorflowlite)
endif()
include(GoogleTest)
gtest_discover_tests(dms_tests)
