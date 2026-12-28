#pragma once
#include <map>
#include <optional>
#include <string>
#include <WeaselInlineCandidateAnchor.h>

namespace weasel::behavior {
// Global mode is a server-lifetime value, not a borrowed RimeStatus or a
// snapshot from whichever client happens to be first in the session map.
class GlobalAsciiState {
 public:
  void Reset(bool enabled) { enabled_ = enabled; value_.reset(); }
  std::optional<bool> Inherit(bool app_has_ascii) const {
    return enabled_ && !app_has_ascii ? value_ : std::nullopt;
  }
  bool Observe(bool app_has_ascii, bool value) {
    if (!enabled_ || app_has_ascii || value_ == value) return false;
    value_ = value;
    return true;
  }
 private:
  bool enabled_ = false;
  std::optional<bool> value_;
};

using Values = std::map<std::string, std::string>;
inline constexpr const char* kPath = "wanxiang_behavior_override";
inline constexpr const char* kBooleanKeys[] = {
    "inline_preedit", "ascii_tip_follow_cursor", "paging_on_scroll",
    "enhanced_position", "display_tray_icon", "click_to_capture",
    "vertical_auto_reverse", "vertical_text_left_to_right",
    "vertical_text_with_wrap", "vertical_right_to_left"};
inline constexpr const char* kOtherKeys[] = {
    "preedit_type",   "inline_candidate_anchor",
    "hover_type",     "candidate_abbreviate_length",
    "layout_type",    "layout_align_type",
    "antialias_mode", "label_format"};

inline bool IsBoolean(const std::string& key) {
  for (auto name : kBooleanKeys) if (key == name) return true;
  return false;
}
inline bool IsKey(const std::string& key) {
  if (IsBoolean(key)) return true;
  for (auto name : kOtherKeys) if (key == name) return true;
  return false;
}
inline bool IsThemeBehavior(const std::string& path) {
  return path == "style/layout/type" || path == "style/layout/align_type" ||
      (path.rfind("style/", 0) == 0 && IsKey(path.substr(6)));
}
inline bool ParseNumber(const std::string& value, int maximum, int& output) {
  if (value.empty() || value.size() > 6) return false;
  int number = 0;
  for (char c : value) {
    if (c < '0' || c > '9') return false;
    number = number * 10 + c - '0';
    if (number > maximum) return false;
  }
  output = number;
  return true;
}
// User-editable label formats cannot be arbitrary printf directives.
inline bool ValidLabelFormat(const std::string& value) {
  if (value.size() > 64) return false;
  unsigned substitutions = 0;
  for (size_t i = 0; i < value.size(); ++i) {
    const auto c = static_cast<unsigned char>(value[i]);
    if (c < 32 || c == 127) return false;
    if (c != '%') continue;
    if (++i == value.size()) return false;
    if (value[i] == '%') continue;
    if (value[i] != 's' || ++substitutions > 1) return false;
  }
  return true;
}
inline bool Valid(const std::string& key, const std::string& value) {
  if (IsBoolean(key)) return value == "true" || value == "false";
  if (key == "preedit_type")
    return value == "composition" || value == "preview" || value == "preview_all";
  if (key == "inline_candidate_anchor")
    return ParseInlineCandidateAnchor(value).has_value();
  if (key == "hover_type")
    return value == "none" || value == "semi_hilite" || value == "hilite";
  if (key == "layout_type")
    return value == "vertical" || value == "horizontal" || value == "vertical_text" ||
           value == "vertical+fullscreen" || value == "horizontal+fullscreen" ||
           value == "vertical_text+fullscreen";
  if (key == "layout_align_type")
    return value == "top" || value == "center" || value == "bottom";
  if (key == "antialias_mode")
    return value == "default" || value == "cleartype" || value == "grayscale" || value == "aliased";
  if (key == "label_format") return ValidLabelFormat(value);
  int number = 0;
  return key == "candidate_abbreviate_length" && ParseNumber(value, 4096, number);
}

template<class Style, class Decode>
inline void Apply(const Values& values, Style& style, Decode decode) {
  const auto boolean = [&](const char* key, bool& target) {
    const auto it = values.find(key);
    if (it != values.end() && Valid(it->first, it->second))
      target = it->second == "true";
  };
  boolean("inline_preedit", style.inline_preedit);
  boolean("ascii_tip_follow_cursor", style.ascii_tip_follow_cursor);
  boolean("paging_on_scroll", style.paging_on_scroll);
  boolean("enhanced_position", style.enhanced_position);
  boolean("display_tray_icon", style.display_tray_icon);
  boolean("click_to_capture", style.click_to_capture);
  boolean("vertical_auto_reverse", style.vertical_auto_reverse);
  boolean("vertical_text_left_to_right", style.vertical_text_left_to_right);
  boolean("vertical_text_with_wrap", style.vertical_text_with_wrap);
  boolean("vertical_right_to_left", style.vertical_right_to_left);
  const auto layout = values.find("layout_type");
  if (layout != values.end() && Valid(layout->first, layout->second)) {
    const auto& value = layout->second;
    style.layout_type = value == "horizontal" ? Style::LAYOUT_HORIZONTAL :
        value == "vertical_text" ? Style::LAYOUT_VERTICAL_TEXT :
        value == "vertical+fullscreen" ? Style::LAYOUT_VERTICAL_FULLSCREEN :
        value == "horizontal+fullscreen" ? Style::LAYOUT_HORIZONTAL_FULLSCREEN :
        value == "vertical_text+fullscreen" ? Style::LAYOUT_VERTICAL_TEXT_FULLSCREEN :
        Style::LAYOUT_VERTICAL;
  }
  const auto align = values.find("layout_align_type");
  if (align != values.end() && Valid(align->first, align->second))
    style.align_type = align->second == "top" ? Style::ALIGN_TOP :
        align->second == "center" ? Style::ALIGN_CENTER : Style::ALIGN_BOTTOM;
  const auto antialias = values.find("antialias_mode");
  if (antialias != values.end() && Valid(antialias->first, antialias->second))
    style.antialias_mode = antialias->second == "cleartype" ? Style::CLEARTYPE :
        antialias->second == "grayscale" ? Style::GRAYSCALE :
        antialias->second == "aliased" ? Style::ALIASED : Style::DEFAULT;
  const auto label = values.find("label_format");
  if (label != values.end() && Valid(label->first, label->second))
    style.label_text_format = decode(label->second);
  const auto preedit = values.find("preedit_type");
  if (preedit != values.end() && Valid(preedit->first, preedit->second))
    style.preedit_type = preedit->second == "preview" ? Style::PREVIEW :
                         preedit->second == "preview_all" ? Style::PREVIEW_ALL :
                         Style::COMPOSITION;
  const auto anchor = values.find("inline_candidate_anchor");
  if (anchor != values.end()) {
    if (const auto parsed = ParseInlineCandidateAnchor(anchor->second))
      style.inline_candidate_anchor = *parsed;
  }
  const auto hover = values.find("hover_type");
  if (hover != values.end() && Valid(hover->first, hover->second))
    style.hover_type = hover->second == "hilite" ? Style::HILITE :
                       hover->second == "semi_hilite" ? Style::SEMI_HILITE : Style::NONE;
  const auto length = values.find("candidate_abbreviate_length");
  if (length != values.end())
    ParseNumber(length->second, 4096, style.candidate_abbreviate_length);
}

// Extract the effective (already resolved) style for settings controls.
template<class Style, class Encode>
inline std::string Get(const Style& style, const std::string& key, Encode encode) {
  const auto flag = [](bool value) { return value ? "true" : "false"; };
  if (key == "inline_preedit") return flag(style.inline_preedit);
  if (key == "ascii_tip_follow_cursor") return flag(style.ascii_tip_follow_cursor);
  if (key == "paging_on_scroll") return flag(style.paging_on_scroll);
  if (key == "enhanced_position") return flag(style.enhanced_position);
  if (key == "display_tray_icon") return flag(style.display_tray_icon);
  if (key == "click_to_capture") return flag(style.click_to_capture);
  if (key == "vertical_auto_reverse") return flag(style.vertical_auto_reverse);
  if (key == "vertical_text_left_to_right") return flag(style.vertical_text_left_to_right);
  if (key == "vertical_text_with_wrap") return flag(style.vertical_text_with_wrap);
  if (key == "vertical_right_to_left") return flag(style.vertical_right_to_left);
  if (key == "candidate_abbreviate_length") return std::to_string(style.candidate_abbreviate_length);
  if (key == "label_format") return encode(style.label_text_format);
  if (key == "preedit_type") return style.preedit_type == Style::PREVIEW ? "preview" :
      style.preedit_type == Style::PREVIEW_ALL ? "preview_all" : "composition";
  if (key == "inline_candidate_anchor")
    return InlineCandidateAnchorName(style.inline_candidate_anchor);
  if (key == "hover_type") return style.hover_type == Style::HILITE ? "hilite" :
      style.hover_type == Style::SEMI_HILITE ? "semi_hilite" : "none";
  if (key == "layout_align_type") return style.align_type == Style::ALIGN_TOP ? "top" :
      style.align_type == Style::ALIGN_CENTER ? "center" : "bottom";
  if (key == "antialias_mode") return style.antialias_mode == Style::CLEARTYPE ? "cleartype" :
      style.antialias_mode == Style::GRAYSCALE ? "grayscale" :
      style.antialias_mode == Style::ALIASED ? "aliased" : "default";
  if (key == "layout_type") {
    switch (style.layout_type) {
      case Style::LAYOUT_HORIZONTAL: return "horizontal";
      case Style::LAYOUT_VERTICAL_TEXT: return "vertical_text";
      case Style::LAYOUT_VERTICAL_FULLSCREEN: return "vertical+fullscreen";
      case Style::LAYOUT_HORIZONTAL_FULLSCREEN: return "horizontal+fullscreen";
      case Style::LAYOUT_VERTICAL_TEXT_FULLSCREEN: return "vertical_text+fullscreen";
      default: return "vertical";
    }
  }
  return {};
}

template<class Style>
inline bool FullscreenDisablesInline(const Style& style) {
  return style.layout_type == Style::LAYOUT_HORIZONTAL_FULLSCREEN ||
         style.layout_type == Style::LAYOUT_VERTICAL_FULLSCREEN;
}
template<class Style>
inline void NormalizeInline(Style& style) {
  if (FullscreenDisablesInline(style)) style.inline_preedit = false;
  if (!style.inline_preedit) {
    const int padding = style.layout_type == Style::LAYOUT_VERTICAL_TEXT ?
        style.hilite_padding_y : style.hilite_padding_x;
    if (style.hilite_spacing < padding) style.hilite_spacing = padding;
  }
}
template<class Style>
inline void NormalizeLayout(Style& style) {
  if (FullscreenDisablesInline(style)) style.max_width = 0;
  if (style.layout_type == Style::LAYOUT_VERTICAL_TEXT_FULLSCREEN) style.max_height = 0;
  const bool text_vertical = style.layout_type == Style::LAYOUT_VERTICAL_TEXT;
  const bool list_vertical = style.layout_type == Style::LAYOUT_VERTICAL ||
      style.layout_type == Style::LAYOUT_VERTICAL_FULLSCREEN;
  const int spacing = 2 * (text_vertical ? style.hilite_padding_x : style.hilite_padding_y);
  if (style.spacing < spacing) style.spacing = spacing;
  int candidate = 2 * ((list_vertical && !text_vertical) ? style.hilite_padding_y :
      style.hilite_padding_x);
  if (text_vertical && style.vertical_text_with_wrap && candidate < 2 * style.hilite_padding_y)
    candidate = 2 * style.hilite_padding_y;
  if (style.candidate_spacing < candidate) style.candidate_spacing = candidate;
  NormalizeInline(style);
}
template<class Style>
inline void ApplyAppInline(Style& style, std::optional<bool> app) {
  if (app.has_value()) style.inline_preedit = *app;
  NormalizeInline(style);
}
}  // namespace weasel::behavior

namespace weasel::font_settings {
using Values = behavior::Values;
inline constexpr const char* kPath = "wanxiang_font_override";
inline constexpr const char* kFaceKeys[] = {"font_face", "label_font_face", "comment_font_face"};
inline constexpr const char* kPointKeys[] = {"font_point", "label_font_point", "comment_font_point"};
inline bool Valid(const std::string& key, const std::string& value) {
  for (size_t role = 0; role < 3; ++role) {
    if (key == kFaceKeys[role]) {
      if (value.size() > 1024 || (role == 0 && value.empty())) return false;
      for (unsigned char c : value) if (c < 32 || c == 127) return false;
      return true;
    }
    if (key == kPointKeys[role]) {
      int point = 0;
      return behavior::ParseNumber(value, 200, point) && (role != 0 || point > 0);
    }
  }
  return false;
}
template<class Style, class Decode>
inline void Apply(const Values& values, Style& style, Decode decode) {
  std::wstring* faces[] = {&style.font_face, &style.label_font_face, &style.comment_font_face};
  int* points[] = {&style.font_point, &style.label_font_point, &style.comment_font_point};
  for (size_t role = 0; role < 3; ++role) {
    const auto face = values.find(kFaceKeys[role]);
    if (face != values.end() && Valid(face->first, face->second)) {
      *faces[role] = decode(face->second);
      if (role != 0 && faces[role]->empty()) *faces[role] = style.font_face;
    }
    const auto point = values.find(kPointKeys[role]);
    if (point != values.end() && Valid(point->first, point->second))
      behavior::ParseNumber(point->second, 200, *points[role]);
  }
}
}  // namespace weasel::font_settings
