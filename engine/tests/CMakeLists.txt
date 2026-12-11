add_executable(nega_tests
  test_bitboard.cpp
  test_draw.cpp
  test_eval.cpp
  test_explain.cpp
  test_main.cpp
  test_movegen.cpp
  test_movepick.cpp
  test_notation.cpp
  test_position.cpp
  test_search.cpp
  test_see.cpp
  test_timeman.cpp
  test_tt.cpp
  test_types.cpp
  test_uci.cpp
  test_version.cpp
  test_websession.cpp
)
target_link_libraries(nega_tests PRIVATE nega_core)

add_test(NAME unit COMMAND nega_tests)

# Perft suite: separate binary so CI can report it as its own step.
add_executable(nega_perft_suite perft_suite.cpp)
target_link_libraries(nega_perft_suite PRIVATE nega_core)

add_test(NAME perft COMMAND nega_perft_suite)

# Mate-in-N suite: the search must find forced mates at the exact distance.
add_executable(nega_mate_suite mate_suite.cpp)
target_link_libraries(nega_mate_suite PRIVATE nega_core)

add_test(NAME mate COMMAND nega_mate_suite)

# Self-play harness (not a ctest test: it takes minutes; CI runs a short match).
add_executable(nega_selfplay selfplay.cpp)
target_link_libraries(nega_selfplay PRIVATE nega_core)
