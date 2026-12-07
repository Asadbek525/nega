#pragma once

// Minimal helpers for writing JSON by hand. The engine only ever *produces*
// small, flat JSON documents (explain breakdowns, web API replies), so a
// JSON library would be overkill and would break the no-dependency rule.

#include <string>
#include <string_view>
#include <vector>

namespace nega::json {

// A quoted JSON string. Engine strings are plain ASCII (FENs, moves,
// labels), so escaping quotes and backslashes is all that is needed.
inline std::string str(std::string_view s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + '"';
}

// A JSON array of strings.
inline std::string str_array(const std::vector<std::string>& items) {
  std::string out = "[";
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (i) out += ',';
    out += str(items[i]);
  }
  return out + ']';
}

}  // namespace nega::json
