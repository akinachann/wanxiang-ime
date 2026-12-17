#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace weasel {

constexpr int kEditorContextWindow = 32;  // UTF-16 code units per side.
constexpr wchar_t kUnknownEditorTextLength = 0xffff;

enum class EditorSelection : uint16_t { Unknown, Caret, Range };

struct EditorContext {
  uint64_t id = 0;
  std::optional<std::wstring> before;
  std::optional<std::wstring> after;
  EditorSelection selection = EditorSelection::Unknown;
};

// Optional body of PROCESS_KEY_EVENT. Lengths make empty and unknown fragments
// distinct and allow every UTF-16 code unit in the text.
inline std::wstring EncodeEditorContext(const EditorContext& context) {
  const auto describe = [](const std::optional<std::wstring>& text) {
    return text && text->size() <= kEditorContextWindow
               ? static_cast<wchar_t>(text->size())
               : kUnknownEditorTextLength;
  };
  const wchar_t before = describe(context.before);
  const wchar_t after = describe(context.after);
  std::wstring body{1, static_cast<wchar_t>(context.selection), before, after};
  for (unsigned shift = 0; shift < 64; shift += 16)
    body.push_back(static_cast<wchar_t>((context.id >> shift) & 0xffff));
  if (before != kUnknownEditorTextLength)
    body.append(*context.before);
  if (after != kUnknownEditorTextLength)
    body.append(*context.after);
  return body;
}

inline std::optional<EditorContext> DecodeEditorContext(
    std::wstring_view body) {
  constexpr std::size_t header_size = 8;
  if (body.size() < header_size || body[0] != 1 ||
      static_cast<uint32_t>(body[1]) >
          static_cast<uint16_t>(EditorSelection::Range)) {
    return std::nullopt;
  }
  const std::size_t before = body[2] == kUnknownEditorTextLength
                                 ? 0
                                 : static_cast<std::size_t>(body[2]);
  const std::size_t after = body[3] == kUnknownEditorTextLength
                                ? 0
                                : static_cast<std::size_t>(body[3]);
  if (before > kEditorContextWindow || after > kEditorContextWindow ||
      body.size() != header_size + before + after) {
    return std::nullopt;
  }
  EditorContext context;
  context.selection = static_cast<EditorSelection>(body[1]);
  for (unsigned index = 0; index < 4; ++index)
    context.id |= uint64_t(static_cast<uint16_t>(body[4 + index]))
                  << (16 * index);
  if (body[2] != kUnknownEditorTextLength)
    context.before.emplace(body.substr(header_size, before));
  if (body[3] != kUnknownEditorTextLength)
    context.after.emplace(body.substr(header_size + before, after));
  return context;
}

}  // namespace weasel
