#pragma once

#include <optional>
#include <string_view>

namespace weasel {

enum class InlineCandidateAnchor { Auto = 0, PreeditStart = 1, Caret = 2 };

constexpr std::optional<InlineCandidateAnchor> ParseInlineCandidateAnchor(
    std::string_view name) {
  if (name == "auto")
    return InlineCandidateAnchor::Auto;
  if (name == "preedit_start")
    return InlineCandidateAnchor::PreeditStart;
  if (name == "caret")
    return InlineCandidateAnchor::Caret;
  return std::nullopt;
}

constexpr const char* InlineCandidateAnchorName(InlineCandidateAnchor anchor) {
  switch (anchor) {
    case InlineCandidateAnchor::PreeditStart:
      return "preedit_start";
    case InlineCandidateAnchor::Caret:
      return "caret";
    default:
      return "auto";
  }
}

constexpr wchar_t InlineCandidateAnchorWireValue(InlineCandidateAnchor anchor) {
  return static_cast<wchar_t>(L'0' + static_cast<int>(anchor));
}

constexpr std::optional<InlineCandidateAnchor>
ParseInlineCandidateAnchorWireValue(std::wstring_view value) {
  if (value.size() != 1 ||
      value[0] < InlineCandidateAnchorWireValue(InlineCandidateAnchor::Auto) ||
      value[0] > InlineCandidateAnchorWireValue(InlineCandidateAnchor::Caret)) {
    return std::nullopt;
  }
  return static_cast<InlineCandidateAnchor>(value[0] - L'0');
}

}  // namespace weasel
