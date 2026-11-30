#pragma once

#include <string_view>

namespace nega {

// Engine identity, reported over UCI ("id name ...") and in the README.
std::string_view engine_name();
std::string_view engine_version();

}  // namespace nega
