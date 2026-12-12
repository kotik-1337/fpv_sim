cmake_minimum_required(VERSION 3.16)
project(ace_fpv_sim CXX C)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_EXTENSIONS OFF)

# TASK-00/01: SDL2 подключается в TASK-02, пока его нет — опция выключена.
option(FS_WITH_SDL2 "Link SDL2 (enables in TASK-02)" OFF)

add_compile_options(
  -Os -flto -ffunction-sections -fdata-sections
  -fno-exceptions -fno-rtti -fno-threadsafe-statics
  -fno-unwind-tables -fno-asynchronous-unwind-tables
  -ffp-contract=off
  -Wall -Wextra -Werror
)
add_link_options(-flto -Wl,--gc-sections)

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_compile_definitions(FS_DEBUG=1)
endif()

include_directories(include)

file(GLOB_RECURSE SRC src/*.cpp)

add_executable(ace ${SRC})
if(FS_WITH_SDL2)
  find_package(SDL2 REQUIRED)
  include_directories(${SDL2_INCLUDE_DIRS})
  target_link_libraries(ace ${SDL2_LIBRARIES})
endif()
target_link_libraries(ace m)

enable_testing()
set(TEST_SRC ${SRC})
list(FILTER TEST_SRC EXCLUDE REGEX "src/sim/main\\.cpp$")
file(GLOB TESTS tests/test_*.cpp)
foreach(t ${TESTS})
  get_filename_component(n ${t} NAME_WE)
  add_executable(${n} ${t} ${TEST_SRC})
  target_link_libraries(${n} m)
  if(FS_WITH_SDL2)
    target_link_libraries(${n} ${SDL2_LIBRARIES})
  endif()
  add_test(NAME ${n} COMMAND ${n})
endforeach()
