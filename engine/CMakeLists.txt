cmake_minimum_required(VERSION 3.20)

project(nega
  VERSION 0.3.0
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
  src/timeman.cpp
  src/tt.cpp
  src/types.cpp
  src/websession.cpp
  src/uci.cpp
  src/zobrist.cpp
  src/version.cpp
)
target_include_directories(nega_core PUBLIC src)
# The UCI front end runs the search on its own thread.
find_package(Threads REQUIRED)
target_link_libraries(nega_core PUBLIC nega_warnings Threads::Threads)

# Engine executable.
add_executable(nega src/main.cpp)
target_link_libraries(nega PRIVATE nega_core)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
