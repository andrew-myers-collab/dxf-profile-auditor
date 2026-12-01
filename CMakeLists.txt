cmake_minimum_required(VERSION 3.16)
project(dxfaudit VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  add_compile_options(/W4)
else()
  add_compile_options(-Wall -Wextra)
endif()

add_library(dxfcore STATIC
  src/parse.cpp
  src/geometry.cpp
  src/audit.cpp
  src/report.cpp
  src/samples.cpp
  src/cli.cpp)
target_include_directories(dxfcore PUBLIC src)

add_executable(dxfaudit src/main.cpp)
target_link_libraries(dxfaudit PRIVATE dxfcore)

# One test executable; each TEST(name) in tests.cpp is registered as one CTest test.
enable_testing()
add_executable(dxfaudit_tests tests/tests.cpp)
target_link_libraries(dxfaudit_tests PRIVATE dxfcore)
set(test_source ${CMAKE_CURRENT_SOURCE_DIR}/tests/tests.cpp)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${test_source})
file(STRINGS ${test_source} test_lines REGEX "^TEST\\([a-z0-9_]+\\)")
foreach(line IN LISTS test_lines)
  string(REGEX REPLACE "^TEST\\(([a-z0-9_]+)\\).*" "\\1" test_name "${line}")
  add_test(NAME ${test_name} COMMAND dxfaudit_tests ${test_name})
endforeach()
