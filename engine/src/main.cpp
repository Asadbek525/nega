#include <iostream>

#include "version.hpp"

int main() {
  std::cout << nega::engine_name() << ' ' << nega::engine_version() << '\n';
  return 0;
}
