add_executable(nega_tests
  test_bitboard.cpp
  test_main.cpp
  test_movegen.cpp
  test_position.cpp
  test_types.cpp
  test_version.cpp
)
target_link_libraries(nega_tests PRIVATE nega_core)

add_test(NAME unit COMMAND nega_tests)
