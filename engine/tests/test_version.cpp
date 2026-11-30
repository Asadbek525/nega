#include "test_framework.hpp"
#include "version.hpp"

TEST_CASE(engine_name_is_nega) {
  CHECK(nega::engine_name() == "Nega");
}
