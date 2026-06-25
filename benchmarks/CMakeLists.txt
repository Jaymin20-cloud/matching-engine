cmake_minimum_required(VERSION 3.25)

add_executable(matching_engine_benchmarks bench_engine.cpp)

target_link_libraries(matching_engine_benchmarks PRIVATE
  matching_engine_lib
  benchmark::benchmark
)

target_compile_options(matching_engine_benchmarks PRIVATE -Wall -Wextra -Wpedantic -Werror)

if(CMAKE_BUILD_TYPE STREQUAL "Release")
  target_compile_options(matching_engine_benchmarks PRIVATE -O3 -march=native)
endif()
