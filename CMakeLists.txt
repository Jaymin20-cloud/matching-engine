cmake_minimum_required(VERSION 3.25)
project(matching_engine VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS version" FORCE)
  execute_process(COMMAND xcrun --show-sdk-path OUTPUT_VARIABLE CMAKE_OSX_SYSROOT
                  OUTPUT_STRIP_TRAILING_WHITESPACE)
  set(CMAKE_OSX_SYSROOT "${CMAKE_OSX_SYSROOT}" CACHE PATH "macOS SDK" FORCE)
  add_compile_options(
    "$<$<COMPILE_LANGUAGE:CXX>:-I${CMAKE_OSX_SYSROOT}/usr/include/c++/v1>")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

FetchContent_Declare(
  Catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG v3.5.2
)
FetchContent_MakeAvailable(Catch2)

FetchContent_Declare(
  benchmark
  GIT_REPOSITORY https://github.com/google/benchmark.git
  GIT_TAG v1.8.3
)
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(HAVE_STD_REGEX ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(benchmark)

FetchContent_Declare(
  spdlog
  GIT_REPOSITORY https://github.com/gabime/spdlog.git
  GIT_TAG v1.13.0
)
FetchContent_MakeAvailable(spdlog)

add_library(matching_engine_lib STATIC
  src/order_book.cpp
  src/matching_engine.cpp
  src/feed_handler.cpp
)

target_include_directories(matching_engine_lib PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(matching_engine_lib PUBLIC spdlog::spdlog)

if(NOT APPLE)
  target_link_libraries(matching_engine_lib PUBLIC atomic)
endif()

target_compile_options(matching_engine_lib PRIVATE
  -Wall -Wextra -Wpedantic -Werror
)

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  target_compile_options(matching_engine_lib PRIVATE -fsanitize=address,undefined)
  target_link_options(matching_engine_lib PRIVATE -fsanitize=address,undefined)
elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
  target_compile_options(matching_engine_lib PRIVATE -O3 -march=native)
endif()

if(ME_ENABLE_TSAN)
  target_compile_options(matching_engine_lib PRIVATE -fsanitize=thread)
  target_link_options(matching_engine_lib PRIVATE -fsanitize=thread)
endif()

add_subdirectory(tests)
add_subdirectory(benchmarks)

add_executable(order_generator tools/order_generator.cpp)
target_link_libraries(order_generator PRIVATE matching_engine_lib)
target_compile_options(order_generator PRIVATE -Wall -Wextra -Wpedantic -Werror)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  target_compile_options(order_generator PRIVATE -fsanitize=address,undefined)
  target_link_options(order_generator PRIVATE -fsanitize=address,undefined)
elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
  target_compile_options(order_generator PRIVATE -O3 -march=native)
endif()

add_executable(latency_probe tools/latency_probe.cpp)
target_link_libraries(latency_probe PRIVATE matching_engine_lib)
target_compile_options(latency_probe PRIVATE -Wall -Wextra -Wpedantic -Werror)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  target_compile_options(latency_probe PRIVATE -O3 -march=native)
endif()
