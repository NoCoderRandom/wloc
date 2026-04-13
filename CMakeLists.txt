cmake_minimum_required(VERSION 3.20)

project(wloc VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(wloc_lib
  src/cli.cpp
  src/config.cpp
  src/db.cpp
  src/path_utils.cpp
  src/scanner.cpp
  src/search.cpp
)

target_include_directories(wloc_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(wloc_lib PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(wloc_lib PRIVATE shell32)

add_executable(wloc apps/wloc_main.cpp)
target_link_libraries(wloc PRIVATE wloc_lib)

add_executable(wupdatedb apps/wupdatedb_main.cpp)
target_link_libraries(wupdatedb PRIVATE wloc_lib)

enable_testing()

add_executable(wloc_tests tests/test_main.cpp)
target_link_libraries(wloc_tests PRIVATE wloc_lib)

add_test(NAME wloc_tests COMMAND wloc_tests)
