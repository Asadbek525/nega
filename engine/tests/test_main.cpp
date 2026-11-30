#include <cstring>
#include <iostream>

#include "test_framework.hpp"

// Runs every registered TEST_CASE. An optional argument filters tests by
// substring, e.g. `nega_tests perft`.
int main(int argc, char** argv) {
  const char* filter = argc > 1 ? argv[1] : nullptr;
  int run = 0;
  for (const auto& tc : nega::test::registry()) {
    if (filter && std::strstr(tc.name.c_str(), filter) == nullptr) continue;
    const int before = nega::test::failure_count();
    tc.fn();
    ++run;
    std::cout << (nega::test::failure_count() == before ? "[ OK ] " : "[FAIL] ") << tc.name << '\n';
  }
  const int failures = nega::test::failure_count();
  std::cout << run << " test(s) run, " << failures << " check(s) failed\n";
  return failures == 0 ? 0 : 1;
}
