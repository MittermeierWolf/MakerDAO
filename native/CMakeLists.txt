cmake_minimum_required(VERSION 3.24)

project(dao_port_native VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(DAO_BUILD_TESTS "Build the native test executables" ON)

function(dao_enable_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive-)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
  endif()
endfunction()

add_library(dao_core STATIC
  src/content/container.cpp
)
target_include_directories(dao_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
dao_enable_warnings(dao_core)

add_executable(dao-container-scan tools/dao-container-scan.cpp)
target_link_libraries(dao-container-scan PRIVATE dao_core)
dao_enable_warnings(dao-container-scan)

if(DAO_BUILD_TESTS)
  enable_testing()
  add_executable(dao-container-tests tests/container_tests.cpp)
  target_link_libraries(dao-container-tests PRIVATE dao_core)
  dao_enable_warnings(dao-container-tests)
  add_test(NAME container COMMAND dao-container-tests)
endif()
