cmake_minimum_required(VERSION 3.25)

add_executable(matching_engine_tests
  test_order_book.cpp
  test_matching.cpp
  test_spsc_queue.cpp
)

target_link_libraries(matching_engine_tests PRIVATE
  matching_engine_lib
  Catch2::Catch2WithMain
)

target_compile_options(matching_engine_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  target_compile_options(matching_engine_tests PRIVATE -fsanitize=address,undefined)
  target_link_options(matching_engine_tests PRIVATE -fsanitize=address,undefined)
endif()

include(CTest)
include(Catch)
catch_discover_tests(matching_engine_tests)

add_test(NAME matching_engine_all COMMAND matching_engine_tests)
