cmake_minimum_required(VERSION 3.16)
project(ace_fpv_sim CXX C)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_EXTENSIONS OFF)

# TASK-02: SDL2 из локального SDK (open-source SDL2 2.32.10, MinGW-сборка).
option(FS_WITH_SDL2 "Link SDL2" ON)
set(FS_SDL2_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.sdk/SDL2-2.32.10/x86_64-w64-mingw32"
    CACHE PATH "SDL2 SDK root")
if(FS_WITH_SDL2 AND NOT EMSCRIPTEN)
  find_path(SDL2_INCLUDE_DIR SDL.h PATHS "${FS_SDL2_ROOT}/include/SDL2" NO_DEFAULT_PATH)
  find_library(SDL2_LIBRARY NAMES SDL2 PATHS "${FS_SDL2_ROOT}/lib" NO_DEFAULT_PATH)
  if(NOT SDL2_INCLUDE_DIR OR NOT SDL2_LIBRARY)
    message(FATAL_ERROR "SDL2 SDK not found. Run: see README.md (SDL2 devel bundle)")
  endif()
  add_compile_definitions(SDL_MAIN_HANDLED=1)
endif()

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

file(GLOB_RECURSE SRC CONFIGURE_DEPENDS src/*.cpp)

add_executable(ace ${SRC})
if(EMSCRIPTEN)
  # Emscripten поставляет SDL2 и WebGL через -sUSE_SDL=2.
  # Флаг нужен и при компиляции, иначе подставляется заглушка fakesdl/SDL.h.
  target_compile_options(ace PRIVATE "-sUSE_SDL=2")
  set_target_properties(ace PROPERTIES SUFFIX ".html")
  target_link_options(ace PRIVATE
    "-sUSE_SDL=2" "-sWASM=1" "-sALLOW_MEMORY_GROWTH=0"
    "-sINITIAL_MEMORY=64MB"
    "--shell-file=${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html")
else()
  if(FS_WITH_SDL2)
    target_include_directories(ace PRIVATE ${SDL2_INCLUDE_DIR})
    target_link_libraries(ace ${SDL2_LIBRARY} opengl32)
    add_custom_command(TARGET ace POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${FS_SDL2_ROOT}/bin/SDL2.dll" "$<TARGET_FILE_DIR:ace>")
  endif()
  if(WIN32)
    target_link_libraries(ace hid setupapi)   # A4-09: Win32 HID API
  endif()
  target_link_libraries(ace m)
endif()

if(NOT EMSCRIPTEN)
enable_testing()
set(TEST_SRC ${SRC})
list(FILTER TEST_SRC EXCLUDE REGEX "src/sim/main\\.cpp$")
file(GLOB TESTS tests/test_*.cpp)
foreach(t ${TESTS})
  get_filename_component(n ${t} NAME_WE)
  add_executable(${n} ${t} ${TEST_SRC})
  target_link_libraries(${n} m)
  if(FS_WITH_SDL2)
    target_include_directories(${n} PRIVATE ${SDL2_INCLUDE_DIR})
    target_link_libraries(${n} ${SDL2_LIBRARY} opengl32)
  endif()
  if(WIN32)
    target_link_libraries(${n} hid setupapi)   # A4-09: Win32 HID API
  endif()
  add_test(NAME ${n} COMMAND ${n})
endforeach()
endif()
