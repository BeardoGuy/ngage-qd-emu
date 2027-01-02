cmake_minimum_required(VERSION 3.16)
project(N-GAGE-QD-emu VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# SDL3 is always fetched from the official repository, pinned to a release,
# and linked statically, so a build needs nothing preinstalled.
set(NGEMU_SDL_TAG "release-3.4.22" CACHE STRING "SDL3 git tag to fetch")

include(FetchContent)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3
  GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
  GIT_TAG        ${NGEMU_SDL_TAG}
  GIT_SHALLOW    TRUE
  GIT_PROGRESS   TRUE)
FetchContent_MakeAvailable(SDL3)

# Memory cards from AaruFormat images (a real card's blocks with its CID,
# CSD and OCR), read with libaaruformat (LGPL 2.1), fetched the same way,
# pinned to a release and linked statically. NGEMU_AARUFORMAT=OFF builds
# without it; such images are then refused.
option(NGEMU_AARUFORMAT "Read memory card images in AaruFormat (libaaruformat)" ON)
set(NGEMU_AARUFORMAT_TAG "v1.0.0-beta.4.3" CACHE STRING "libaaruformat git tag to fetch")
if(NGEMU_AARUFORMAT)
  set(AARU_BUILD_PACKAGE ON CACHE BOOL "" FORCE) # no tests, tool or documentation
  # FLAC's hand-written assembly (for audio discs) needs NASM; not needed.
  set(WITH_ASM OFF CACHE BOOL "" FORCE)
  set(BUILD_SHARED_LIBS OFF)
  FetchContent_Declare(aaruformat
    GIT_REPOSITORY https://github.com/aaru-dps/libaaruformat.git
    GIT_TAG        ${NGEMU_AARUFORMAT_TAG}
    GIT_SUBMODULES 3rdparty/flac 3rdparty/uthash 3rdparty/xxHash 3rdparty/BLAKE3 3rdparty/zstd
    GIT_SHALLOW    TRUE
    GIT_PROGRESS   TRUE
    # Two fixes for building it with cl and clang-cl (see the script).
    PATCH_COMMAND  ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/aaruformat-windows.cmake)
  FetchContent_MakeAvailable(aaruformat)
  # Its headers are someone else's: no warnings from them in ours.
  set_target_properties(aaruformat PROPERTIES SYSTEM ON)
endif()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  # Branch trees suit the interpreter's skewed instruction mix better than
  # computed jump tables (measurably faster on the hot decode paths).
  set(NGEMU_WARN -Wall -Wextra -pedantic -Wno-unused-parameter)
elseif(MSVC)
  set(NGEMU_WARN /W4 /wd4100)
endif()

# Whole-program optimisation where the toolchain has it: the interpreter's
# small helpers sit in several files and need inlining across them.
include(CheckIPOSupported)
check_ipo_supported(RESULT NGEMU_IPO OUTPUT NGEMU_IPO_MSG LANGUAGES C)
if(NGEMU_IPO)
  set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
  set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO ON)
endif()

# Emulation core: plain C99, no SDL, no platform headers.
add_library(ngcore STATIC
  src/core/adsp.c
  src/core/c55x.c
  src/core/c5509.c
  src/core/bus.c
  src/core/cp15.c
  src/core/model.c
  src/core/arm920t.c
  src/core/arm_block.c
  src/core/arm_jit_make.c
  src/core/arm_jit_mem.c
  src/core/arm_jit_x64.c
  src/core/arm_jit_a64.c
  src/core/arm_exec.c
  src/core/thumb_exec.c
  src/core/romimage.c
  src/core/asic.c
  src/core/flash.c
  src/core/simcard.c
  src/core/imei.c
  src/core/mmccid.c
  src/core/mmc.c
  src/core/tone.c
  src/core/cell.c
  src/core/nokiafw.c
  src/core/machine.c
  src/core/md5.c
  src/core/log.c)
target_include_directories(ngcore PUBLIC src/core)
target_compile_options(ngcore PRIVATE ${NGEMU_WARN})

# The bezel artwork is assets/frame.png; refresh the embedded C header from it
# on every build (tools/bin2h.py leaves the header untouched when unchanged).
find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_custom_target(frame_png_header
  COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/bin2h.py
          ${CMAKE_CURRENT_SOURCE_DIR}/assets/frame.png
          ${CMAKE_CURRENT_SOURCE_DIR}/src/frontend/frame_png.h frame_png
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/frame.png
          ${CMAKE_CURRENT_SOURCE_DIR}/tools/bin2h.py
  COMMENT "Embedding assets/frame.png in src/frontend/frame_png.h"
  VERBATIM)

# Command-line frontend with the SDL3 backend.
add_executable(N-GAGE-QD-emu
  src/frontend/main.c
  src/frontend/sdl_host.c
  src/frontend/input.c
  src/frontend/card.c
  src/frontend/cardslot.c
  src/frontend/fatimg.c
  src/frontend/zipread.c
  src/frontend/aaruimg.c
  src/frontend/ecp.c
  src/frontend/filter.c
  src/frontend/keymap.c
  src/frontend/datadir.c)
if(NGEMU_AARUFORMAT)
  # aaruformat first: its headers have a md5.h that our core's md5.h would shadow.
  target_link_libraries(N-GAGE-QD-emu PRIVATE aaruformat ngcore SDL3::SDL3-static)
  target_compile_definitions(N-GAGE-QD-emu PRIVATE NGEMU_AARUFORMAT)
else()
  target_link_libraries(N-GAGE-QD-emu PRIVATE ngcore SDL3::SDL3-static)
endif()
target_compile_options(N-GAGE-QD-emu PRIVATE ${NGEMU_WARN})
add_dependencies(N-GAGE-QD-emu frame_png_header)

# Small GUI launcher for the emulator (separate from the existing exe).
if(WIN32)
  add_executable(launcher WIN32 src/launcher/launcher.c src/launcher/keymapper.c
                 src/frontend/keymap.c src/frontend/datadir.c)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" AND NOT CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    # Zig's cc driver does not always honor -mwindows; set the PE subsystem explicitly.
    target_link_options(launcher PRIVATE "-Wl,--subsystem,windows")
  endif()
else()
  add_executable(launcher src/launcher/launcher.c src/launcher/keymapper.c
                 src/frontend/keymap.c src/frontend/datadir.c)
endif()
target_include_directories(launcher PRIVATE src/frontend src/core)
target_link_libraries(launcher PRIVATE SDL3::SDL3-static)
target_compile_options(launcher PRIVATE ${NGEMU_WARN})

# CPU and MMU conformance tests (no SDL).
enable_testing()
add_executable(ngcore-tests tests/test_main.c tests/test_cpu.c tests/test_mmu.c tests/test_imei.c tests/test_mmccid.c tests/test_mmc.c tests/test_nokiafw.c tests/test_flash.c tests/test_simcard.c tests/test_c55x.c tests/test_c5509.c tests/test_tone.c tests/test_cell.c tests/test_model.c tests/test_jit.c)
target_link_libraries(ngcore-tests PRIVATE ngcore)
target_compile_options(ngcore-tests PRIVATE ${NGEMU_WARN})
add_test(NAME ngcore-tests COMMAND ngcore-tests)

# Input mapping tests (keyboard/gamepad to N-Gage keys; needs SDL, no window).
add_executable(ngfront-tests tests/test_input.c src/frontend/input.c src/frontend/keymap.c)
target_include_directories(ngfront-tests PRIVATE src/frontend)
target_link_libraries(ngfront-tests PRIVATE ngcore SDL3::SDL3-static)
target_compile_options(ngfront-tests PRIVATE ${NGEMU_WARN})
add_test(NAME ngfront-tests COMMAND ngfront-tests)
