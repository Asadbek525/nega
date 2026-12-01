#pragma once

// A deliberately tiny unit-test harness, so the project has zero third-party
// dependencies. Usage:
//
//   TEST_CASE(fen_roundtrip) {
//     CHECK(a == b);
//     CHECK_EQ(perft(pos, 3), 8902u);
//   }
//
// Every TEST_CASE registers itself before main() runs; test_main.cpp runs
// them all and returns a non-zero exit code if any check failed.

#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace nega::test {

struct TestCase {
  std::string name;
  std::function<void()> fn;
};

inline std::vector<TestCase>& registry() {
  static std::vector<TestCase> tests;
  return tests;
}

inline int& failure_count() {
  static int failures = 0;
  return failures;
}

struct Registrar {
  Registrar(std::string name, std::function<void()> fn) {
    registry().push_back({std::move(name), std::move(fn)});
  }
};

inline void report_failure(const char* file, int line, const std::string& msg) {
  ++failure_count();
  std::cerr << file << ':' << line << ": FAILED: " << msg << '\n';
}

}  // namespace nega::test

#define NEGA_TEST_CONCAT_INNER(a, b) a##b
#define NEGA_TEST_CONCAT(a, b) NEGA_TEST_CONCAT_INNER(a, b)

#define TEST_CASE(name)                                                                 \
  static void name();                                                                   \
  static const ::nega::test::Registrar NEGA_TEST_CONCAT(registrar_, name){#name, name}; \
  static void name()

#define CHECK(expr)                                                       \
  do {                                                                    \
    if (!(expr)) ::nega::test::report_failure(__FILE__, __LINE__, #expr); \
  } while (0)

#define CHECK_EQ(actual, expected)                                                               \
  do {                                                                                           \
    /* Copies, not references: `actual` may refer into a temporary. */                           \
    const auto nega_actual_ = (actual);                                                          \
    const auto nega_expected_ = (expected);                                                      \
    if (!(nega_actual_ == nega_expected_)) {                                                     \
      std::cerr << "  actual:   " << nega_actual_ << "\n  expected: " << nega_expected_ << '\n'; \
      ::nega::test::report_failure(__FILE__, __LINE__, #actual " == " #expected);                \
    }                                                                                            \
  } while (0)
