cmake_minimum_required(VERSION 3.20)

project(nega
  VERSION 0.4.0
  DESCRIPTION "Nega - a chess engine that explains its evaluation"
  LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Default to an optimised build: perft and search are useless in Debug.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG")

option(NEGA_WERROR "Treat compiler warnings as errors" OFF)

# Warning set shared by every target in the project.
add_library(nega_warnings INTERFACE)
target_compile_options(nega_warnings INTERFACE -Wall -Wextra -Wpedantic)
if(NEGA_WERROR)
  target_compile_options(nega_warnings INTERFACE -Werror)
endif()

# AddressSanitizer + UndefinedBehaviorSanitizer, used by a CI job to catch
# out-of-bounds table lookups and undefined shifts that tests alone may miss.
option(NEGA_SANITIZE "Build with ASan and UBSan" OFF)
if(NEGA_SANITIZE)
  target_compile_options(nega_warnings INTERFACE
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  target_link_options(nega_warnings INTERFACE -fsanitize=address,undefined)
endif()

# ThreadSanitizer: the UCI front end runs the search on its own thread.
option(NEGA_TSAN "Build with ThreadSanitizer" OFF)
if(NEGA_TSAN)
  target_compile_options(nega_warnings INTERFACE -fsanitize=thread -fno-omit-frame-pointer)
  target_link_options(nega_warnings INTERFACE -fsanitize=thread)
endif()

# ---------------------------------------------------------------------------
# Engine core library: everything except main(). Tests and the UCI binary
# both link against it. No third-party dependencies.
# ---------------------------------------------------------------------------
add_library(nega_core STATIC
  src/bitboard.cpp
  src/eval.cpp
  src/explain.cpp
  src/movegen.cpp
  src/movepick.cpp
  src/notation.cpp
  src/perft.cpp
  src/position.cpp
  src/search.cpp
  src/see.cpp
  src/timeman.cpp
  src/tt.cpp
  src/types.cpp
  src/websession.cpp
  src/zobrist.cpp
  src/version.cpp
)
target_include_directories(nega_core PUBLIC src)
target_link_libraries(nega_core PUBLIC nega_warnings)

if(EMSCRIPTEN)
  # -------------------------------------------------------------------------
  # WebAssembly build for the web app: emcmake cmake -S engine -B build-wasm
  # Produces nega.js (an ES module factory) + nega.wasm. No threads and no
  # UCI loop: the browser runs the engine inside a Web Worker and calls the
  # functions in wasm_api.cpp directly.
  # -------------------------------------------------------------------------
  add_executable(nega_wasm src/wasm_api.cpp)
  target_link_libraries(nega_wasm PRIVATE nega_core)
  set_target_properties(nega_wasm PROPERTIES OUTPUT_NAME nega SUFFIX ".js")
  target_link_options(nega_wasm PRIVATE
    -sMODULARIZE=1
    -sEXPORT_ES6=1
    -sEXPORT_NAME=createNega
    -sENVIRONMENT=worker,node
    -sEXPORTED_RUNTIME_METHODS=cwrap
    -sALLOW_MEMORY_GROWTH=1
    # Search recursion: one negamax frame holds two 512-byte move arrays,
    # up to 128 plies deep. The 64 KB default stack is far too small.
    -sSTACK_SIZE=4MB)
else()
  # The UCI front end runs the search on its own thread.
  find_package(Threads REQUIRED)
  target_sources(nega_core PRIVATE src/uci.cpp)
  target_link_libraries(nega_core PUBLIC Threads::Threads)

  # Engine executable.
  add_executable(nega src/main.cpp)
  target_link_libraries(nega PRIVATE nega_core)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING AND NOT EMSCRIPTEN)
  add_subdirectory(tests)
endif()
