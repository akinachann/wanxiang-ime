#pragma once
#include <windows.h>
#include <dwrite_2.h>
#include <algorithm>
#include <cwctype>
#include <cwchar>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace weasel::font_preview {
inline std::vector<std::wstring> Split(const std::wstring& text, wchar_t sep) {
  std::vector<std::wstring> parts;
  size_t start = 0;
  for (;;) {
    const auto end = text.find(sep, start);
    parts.push_back(text.substr(start, end == std::wstring::npos ? end : end - start));
    if (end == std::wstring::npos) return parts;
    start = end + 1;
  }
}
inline std::wstring Trim(const std::wstring& text) {
  const auto first = text.find_first_not_of(L" \t");
  if (first == std::wstring::npos) return {};
  return text.substr(first, text.find_last_not_of(L" \t") - first + 1);
}
inline bool Range(const std::wstring& s, UINT32 fallback, UINT32& value) {
  if (s.empty()) { value = fallback; return true; }
  if (s.size() > 6) return false;
  value = 0;
  for (wchar_t c : s) {
    if (c >= L'0' && c <= L'9') value = value * 16 + c - L'0';
    else if (c >= L'a' && c <= L'f') value = value * 16 + c - L'a' + 10;
    else if (c >= L'A' && c <= L'F') value = value * 16 + c - L'A' + 10;
    else return false;
  }
  return value <= 0x10ffff;
}
struct Attributes {
  DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL;
  DWRITE_FONT_STYLE style = DWRITE_FONT_STYLE_NORMAL;
  DWRITE_FONT_STRETCH stretch = DWRITE_FONT_STRETCH_NORMAL;
};
inline bool Attribute(std::wstring s, Attributes& a) {
  s = Trim(s);
  for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
  static const std::map<std::wstring, DWRITE_FONT_WEIGHT> weights{
    {L"thin", DWRITE_FONT_WEIGHT_THIN}, {L"extra_light", DWRITE_FONT_WEIGHT_EXTRA_LIGHT},
    {L"ultra_light", DWRITE_FONT_WEIGHT_EXTRA_LIGHT}, {L"light", DWRITE_FONT_WEIGHT_LIGHT},
    {L"semi_light", DWRITE_FONT_WEIGHT_SEMI_LIGHT}, {L"regular", DWRITE_FONT_WEIGHT_NORMAL},
    {L"medium", DWRITE_FONT_WEIGHT_MEDIUM}, {L"demi_bold", DWRITE_FONT_WEIGHT_DEMI_BOLD},
    {L"semi_bold", DWRITE_FONT_WEIGHT_SEMI_BOLD}, {L"bold", DWRITE_FONT_WEIGHT_BOLD},
    {L"extra_bold", DWRITE_FONT_WEIGHT_EXTRA_BOLD}, {L"ultra_bold", DWRITE_FONT_WEIGHT_EXTRA_BOLD},
    {L"black", DWRITE_FONT_WEIGHT_BLACK}, {L"heavy", DWRITE_FONT_WEIGHT_BLACK},
    {L"extra_black", DWRITE_FONT_WEIGHT_EXTRA_BLACK}, {L"ultra_black", DWRITE_FONT_WEIGHT_EXTRA_BLACK}};
  static const std::map<std::wstring, DWRITE_FONT_STRETCH> stretches{
    {L"ultra_condensed", DWRITE_FONT_STRETCH_ULTRA_CONDENSED},
    {L"extra_condensed", DWRITE_FONT_STRETCH_EXTRA_CONDENSED},
    {L"condensed", DWRITE_FONT_STRETCH_CONDENSED}, {L"semi_condensed", DWRITE_FONT_STRETCH_SEMI_CONDENSED},
    {L"normal_stretch", DWRITE_FONT_STRETCH_NORMAL}, {L"medium_stretch", DWRITE_FONT_STRETCH_NORMAL},
    {L"semi_expanded", DWRITE_FONT_STRETCH_SEMI_EXPANDED}, {L"expanded", DWRITE_FONT_STRETCH_EXPANDED},
    {L"extra_expanded", DWRITE_FONT_STRETCH_EXTRA_EXPANDED}, {L"ultra_expanded", DWRITE_FONT_STRETCH_ULTRA_EXPANDED}};
  if (s == L"italic") { a.style = DWRITE_FONT_STYLE_ITALIC; return true; }
  if (s == L"oblique") { a.style = DWRITE_FONT_STYLE_OBLIQUE; return true; }
  if (s == L"normal") { a.style = DWRITE_FONT_STYLE_NORMAL; return true; }
  if (s == L"undefined") { a.stretch = DWRITE_FONT_STRETCH_NORMAL; return true; }
  if (auto it = weights.find(s); it != weights.end()) { a.weight = it->second; return true; }
  if (auto it = stretches.find(s); it != stretches.end()) { a.stretch = it->second; return true; }
  return false;
}
inline std::wstring SetAttribute(const std::wstring& face, bool weight,
                                  const std::wstring& replacement) {
  const auto end = face.find(L',');
  const auto parts = Split(face.substr(0, end), L':');
  std::wstring next = parts.front();
  for (size_t i = 1; i < parts.size(); ++i) {
    auto token = Trim(parts[i]);
    for (auto& c : token) c = static_cast<wchar_t>(towlower(c));
    Attributes attrs;
    const bool known = Attribute(token, attrs);
    const bool is_style = token == L"italic" || token == L"oblique" || token == L"normal";
    const bool is_stretch = token.find(L"condensed") != std::wstring::npos ||
        token.find(L"expanded") != std::wstring::npos || token.find(L"stretch") != std::wstring::npos ||
        token == L"undefined";
    if (known && (weight ? !is_style && !is_stretch : is_style)) continue;
    next += L":" + parts[i];
  }
  if (!replacement.empty()) next += L":" + replacement;
  if (end != std::wstring::npos) next += face.substr(end);
  return next;
}
struct Mapping { std::wstring family; DWRITE_UNICODE_RANGE range; };
inline bool Parse(const std::wstring& face, Attributes& attrs, std::vector<Mapping>& mappings) {
  if (face.empty() || face.size() > 1024) return false;
  for (auto c : face) if (c < 32 || c == 127) return false;
  for (const auto& item : Split(face, L',')) {
    auto parts = Split(item, L':');
    for (auto& part : parts) part = Trim(part);
    if (parts[0].find_first_not_of(L" \t") == std::wstring::npos) return false;
    // The first item carries global attributes. Remaining tokens
    // specify Unicode fallback boundaries, including open-ended ranges.
    std::vector<std::wstring> ranges;
    for (size_t i = 1; i < parts.size(); ++i) {
      if (mappings.empty() && Attribute(parts[i], attrs)) continue;
      ranges.push_back(parts[i]);
    }
    if (ranges.size() > 2) return false;
    UINT32 first = 0, last = 0x10ffff;
    if ((!ranges.empty() && !Range(ranges[0], 0, first)) ||
        (ranges.size() == 2 && !Range(ranges[1], 0x10ffff, last)) || first > last)
      return false;
    mappings.push_back({parts[0], {first, last}});
  }
  return !mappings.empty();
}
inline bool Valid(const std::wstring& face) {
  Attributes a; std::vector<Mapping> m;
  return Parse(face, a, m);
}

// Only unrestricted families participate in the picker. Keep range-specific
// mappings at their original positions, including rules between normal fonts.
struct FontOrder {
  std::vector<std::wstring> families;
  std::vector<std::pair<size_t, std::wstring>> ranges;
  std::wstring attributes;

  static std::optional<FontOrder> Read(const std::wstring& face) {
    Attributes attrs;
    std::vector<Mapping> mappings;
    if (!Parse(face, attrs, mappings)) return std::nullopt;
    FontOrder result;
    const auto items = Split(face, L',');
    for (size_t i = 0; i < mappings.size(); ++i) {
      const auto& mapping = mappings[i];
      std::wstring item = mapping.family;
      auto parts = Split(items[i], L':');
      for (size_t j = 1; j < parts.size(); ++j) {
        auto token = Trim(parts[j]);
        if (i == 0 && Attribute(token, attrs))
          result.attributes += L":" + token;
        else
          item += L":" + token;
      }
      if (mapping.range.first == 0 && mapping.range.last == 0x10ffff) {
        if (result.Index(mapping.family) < 0) result.families.push_back(mapping.family);
      } else {
        result.ranges.emplace_back(result.families.size(), std::move(item));
      }
    }
    return result;
  }

  std::wstring Expression() const {
    std::wstring face;
    auto add = [&](const std::wstring& item) {
      if (face.empty()) face = item + attributes;
      else face += L"," + item;
    };
    auto rule = ranges.begin();
    for (size_t i = 0; i <= families.size(); ++i) {
      while (rule != ranges.end() && rule->first == i) {
        add(rule->second);
        ++rule;
      }
      if (i < families.size()) add(families[i]);
    }
    return face;
  }

  int Index(const std::wstring& name) const {
    for (size_t i = 0; i < families.size(); ++i)
      if (_wcsicmp(families[i].c_str(), name.c_str()) == 0) return static_cast<int>(i);
    return -1;
  }

  // Position is an insertion gap in the original list. A drop of a checked
  // family moves it rather than creating a second copy.
  int Place(std::wstring name, int gap) {
    if (name.empty() || name.find_first_of(L",:") != std::wstring::npos ||
        gap < 0 || static_cast<size_t>(gap) > families.size()) return -1;
    const int old = Index(name);
    if (old >= 0) {
      if (old < gap) --gap;
      if (old == gap) return old;
      families.erase(families.begin() + old);
    } else {
      for (auto& rule : ranges)
        if (rule.first > static_cast<size_t>(gap)) ++rule.first;
    }
    families.insert(families.begin() + gap, name);
    return gap;
  }

  bool Remove(int index) {
    if (index < 0 || static_cast<size_t>(index) >= families.size() || families.size() == 1)
      return false;
    families.erase(families.begin() + index);
    for (auto& rule : ranges)
      if (rule.first > static_cast<size_t>(index)) --rule.first;
    return true;
  }
};

// An intentional per-symbol customization can look like the old picker bug.
// Only offer an explicit repair for an otherwise unchanged bundled chain.
inline std::wstring LegacyChoice(const std::wstring& saved, const std::wstring& base) {
  const auto colon = saved.find(L':');
  const auto original = base.find(L':');
  if (colon == std::wstring::npos || original == std::wstring::npos ||
      saved == base || saved.find(L',') < colon ||
      (base.find(L"Segoe UI Emoji:23:23,") != 0 &&
       base.find(L"Cambria Math:2200:22ff,") != 0) ||
      saved.compare(colon, std::wstring::npos, base, original) != 0)
    return {};
  return Trim(saved.substr(0, colon));
}
}  // namespace weasel::font_preview
