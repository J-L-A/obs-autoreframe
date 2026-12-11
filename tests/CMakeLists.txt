# Standalone build of the OBS-independent core, for unit tests and quick
# model checks. Configure with:
#   cmake -S tests -B build_tests && cmake --build build_tests && ctest --test-dir build_tests
cmake_minimum_required(VERSION 3.22)
project(autoreframe_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src/core")

add_library(
  autoreframe_core
  STATIC
  "${CORE_DIR}/types.cpp"
  "${CORE_DIR}/preprocess.cpp"
  "${CORE_DIR}/decoders.cpp"
  "${CORE_DIR}/tracker.cpp"
  "${CORE_DIR}/framer.cpp"
)
target_include_directories(autoreframe_core PUBLIC "${CORE_DIR}")
if(MSVC)
  target_compile_options(autoreframe_core PRIVATE /W4)
else()
  target_compile_options(autoreframe_core PRIVATE -Wall -Wextra -Wshadow)
endif()

enable_testing()

add_executable(test_core test_core.cpp)
target_link_libraries(test_core PRIVATE autoreframe_core)
add_test(NAME core COMMAND test_core)

option(AUTOREFRAME_TEST_ONNX "Build the model test tool (downloads ONNX Runtime)" ON)
if(AUTOREFRAME_TEST_ONNX)
  list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../cmake")
  include(onnxruntime)

  add_executable(detect_cli detect_cli.cpp "${CORE_DIR}/detector.cpp")
  target_link_libraries(detect_cli PRIVATE autoreframe_core)
  autoreframe_link_onnxruntime(detect_cli)
  if(APPLE)
    set_target_properties(detect_cli PROPERTIES BUILD_RPATH "${onnxruntime_SOURCE_DIR}/lib")
  elseif(UNIX)
    set_target_properties(detect_cli PROPERTIES BUILD_RPATH "${onnxruntime_SOURCE_DIR}/lib")
  elseif(WIN32)
    add_custom_command(
      TARGET detect_cli
      POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${ORT_RUNTIME_FILES} "$<TARGET_FILE_DIR:detect_cli>"
      VERBATIM
    )
  endif()
  target_compile_definitions(detect_cli PRIVATE AUTOREFRAME_MODELS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../data/models")
  # Smoke test: models load and run on a synthetic frame.
  add_test(NAME models_smoke COMMAND detect_cli --smoke)
endif()
