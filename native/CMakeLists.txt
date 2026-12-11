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
# PIC so the host evaluation library (a shared object) can link dms_core.
set_target_properties(dms_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(DMS_WITH_TFLITE)
  target_compile_definitions(dms_core PUBLIC DMS_WITH_TFLITE=1)
  # DMS-05: khi ON, engine.cpp NẰM TRONG dms_core, nên dms_core mới là thứ
  # cần libtensorflowlite. Trước đây chỉ bench_engine khai thư viện này, nên
  # dmsd và dms_tests biên dịch xong rồi chết ở khâu link — đúng hai đích mà
  # nhánh ON cần được kiểm chứng. PUBLIC để mọi target dùng dms_core kế thừa.
  target_link_libraries(dms_core PUBLIC tensorflowlite)
endif()
# DMS-05: chốt biên dịch — xem tests/compile/engine_ctor_compile.cpp. Là
# OBJECT library nên chỉ biên dịch, không link: nó KHÔNG cần
# libtensorflowlite và vì thế chạy trên mọi build host, kể cả khi
# DMS_WITH_TFLITE=OFF — đúng chỗ mà lỗi cũ lọt qua CI.
add_library(dms_engine_ctor_check OBJECT
  ${CMAKE_CURRENT_SOURCE_DIR}/tests/compile/engine_ctor_compile.cpp)
target_link_libraries(dms_engine_ctor_check PRIVATE dms_core)
# Same idea for the on-device benchmark: compile-only on every host build so
# it cannot rot while DMS_WITH_TFLITE=OFF (engine.h only forward-declares
# the TFLite types, so no TFLite headers are needed to compile it).
add_library(dms_bench_compile_check OBJECT
  ${CMAKE_CURRENT_SOURCE_DIR}/tools/bench_engine.cpp)
target_link_libraries(dms_bench_compile_check PRIVATE dms_core)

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
  target_link_libraries(bench_engine PRIVATE dms_core)   # tensorflowlite kế thừa từ dms_core
endif()
# Host evaluation library: the real Pipeline behind a C ABI, with inference
# delegated to LiteRT in Python (tools/eval/). No extra dependencies.
option(DMS_BUILD_EVAL "Build libdms_eval.so for host model evaluation (tools/eval)" ON)
if(DMS_BUILD_EVAL)
  add_library(dms_eval SHARED tools/eval/dms_eval_capi.cpp)
  target_link_libraries(dms_eval PRIVATE dms_core)
endif()
include(GoogleTest)
gtest_discover_tests(dms_tests)
