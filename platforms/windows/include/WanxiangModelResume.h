#pragma once

#include <cstdint>
#include <string_view>

namespace weasel::model_resume {

inline constexpr std::uint64_t kMaxBytes = 2ULL * 1024 * 1024 * 1024;
inline constexpr std::uint64_t kMinBytes = 88;

// Only a strong ETag can establish that two requests contain the same bytes.
inline bool StrongETag(std::wstring_view value) {
  if (value.size() < 2 || value.size() > 1024 ||
      value.front() != L'"' || value.back() != L'"') return false;
  for (auto c : value.substr(1, value.size() - 2))
    if (c < 0x21 || c > 0x7e || c == L'"') return false;
  return true;
}

inline bool Number(std::wstring_view text, std::uint64_t& value) {
  if (text.empty() || text.size() > 10) return false;
  value = 0;
  for (auto c : text) {
    if (c < L'0' || c > L'9') return false;
    value = value * 10 + (c - L'0');
    if (value > kMaxBytes) return false;
  }
  return true;
}

// A resumed response must contain exactly the remaining bytes of the same
// representation, never an overlapping or shorter range.
inline bool ValidTail(std::wstring_view range, std::uint64_t offset,
                      std::uint64_t total, std::uint64_t length) {
  if (!offset || offset >= total || total < kMinBytes || total > kMaxBytes ||
      range.substr(0, 6) != L"bytes ") return false;
  range.remove_prefix(6);
  const auto dash = range.find(L'-'), slash = range.find(L'/');
  if (dash == range.npos || slash == range.npos || dash >= slash) return false;
  std::uint64_t first = 0, last = 0, actual = 0;
  return Number(range.substr(0, dash), first) &&
         Number(range.substr(dash + 1, slash - dash - 1), last) &&
         Number(range.substr(slash + 1), actual) &&
         first == offset && actual == total && last == total - 1 &&
         length == total - offset;
}

}  // namespace weasel::model_resume
