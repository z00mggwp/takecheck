# The parts that work without OBS: cmake -S tests -B build_tests && cmake --build build_tests && ctest --test-dir build_tests
cmake_minimum_required(VERSION 3.22)
project(takecheck_tests CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()

add_executable(judge_test judge_test.cpp ../src/judge.cpp)
add_test(NAME judge COMMAND judge_test)

find_package(Qt6 COMPONENTS Widgets)
if(Qt6_FOUND)
  add_executable(preview preview.cpp ../src/dock.cpp ../src/judge.cpp)
  target_link_libraries(preview PRIVATE Qt6::Widgets)
  add_test(NAME panel COMMAND preview "${CMAKE_CURRENT_SOURCE_DIR}/../data/locale" "${CMAKE_CURRENT_BINARY_DIR}/pictures")
  set_tests_properties(panel PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
endif()
