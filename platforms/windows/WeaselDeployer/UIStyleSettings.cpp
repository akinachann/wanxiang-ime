#include "stdafx.h"
#include <WeaselUtility.h>
#include <RimeWithWeasel.h>
#include <WeaselStyleColor.h>
#include "UIStyleSettings.h"
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <WanxiangThemePersistence.h>

UIStyleSettings::UIStyleSettings() {
  api_ = (RimeLeversApi*)rime_get_api()->find_module("levers")->get_api();
  settings_ = api_->custom_settings_init("weasel", "Weasel::UIStyleSettings");
  InitFontSettings();
}

UIStyleSettings::~UIStyleSettings() {
  if (api_ && settings_)
    api_->custom_settings_destroy(settings_);
}

void UIStyleSettings::InitFontSettings() {
  weasel::UIStyle style;
  if (LoadPreviewStyle(&style)) {
    font_face = style.font_face;
    label_font_face = style.label_font_face;
    comment_font_face = style.comment_font_face;
    font_point = style.font_point;
    label_font_point = style.label_font_point;
    comment_font_point = style.comment_font_point;
  }

  if (font_face.empty()) {
    RimeConfig config = {0};
    RimeApi* rime = rime_get_api();
    if (rime && rime->config_open("weasel", &config)) {
      const auto read_font = [&](const char* key, std::wstring* value) {
        char buffer[4096] = {0};
        if (rime->config_get_string(&config, key, buffer, _countof(buffer)))
          *value = u8tow(buffer);
      };
      read_font("style/font_face", &font_face);
      read_font("style/label_font_face", &label_font_face);
      read_font("style/comment_font_face", &comment_font_face);
      rime->config_get_int(&config, "style/font_point", &font_point);
      if (!rime->config_get_int(&config, "style/label_font_point",
                                &label_font_point))
        label_font_point = font_point;
      if (!rime->config_get_int(&config, "style/comment_font_point",
                                &comment_font_point))
        comment_font_point = font_point;
      rime->config_close(&config);
    }
  }
  if (font_face.empty())
    font_face = L"Microsoft YaHei";
  if (label_font_face.empty())
    label_font_face = font_face;
  if (comment_font_face.empty())
    comment_font_face = font_face;

  original_font_face_ = font_face;
  original_label_font_face_ = label_font_face;
  original_comment_font_face_ = comment_font_face;
  original_font_point_ = font_point;
  original_label_font_point_ = label_font_point;
  original_comment_font_point_ = comment_font_point;
}

namespace {
using weasel::theme::ReadThemeFile;
bool UserTheme(const YAML::Node& custom, const YAML::Node& bundled,
               const std::string& id, bool marked);
}

bool UIStyleSettings::GetPresetColorSchemes(
    std::vector<ColorSchemeInfo>* result) {
  if (!result)
    return false;
  result->clear();
  RimeConfig config = {0};
  if (!api_->settings_get_config(settings_, &config))
    return false;
  RimeApi* rime = rime_get_api();
  RimeConfigIterator preset = {0};
  if (!rime->config_begin_map(&preset, &config, "preset_color_schemes"))
    return false;
  YAML::Node custom, bundled;
  try {
    custom = weasel::theme::Parse(ReadThemeFile(WeaselUserDataPath() / L"weasel.custom.yaml"));
    bundled = weasel::theme::Parse(ReadThemeFile(WeaselSharedDataPath() / L"weasel.yaml"));
  } catch (...) {}
  while (rime->config_next(&preset)) {
    std::string name_key(preset.path);
    name_key += "/name";
    const char* name = rime->config_get_cstring(&config, name_key.c_str());
    std::string author_key(preset.path);
    author_key += "/author";
    const char* author = rime->config_get_cstring(&config, author_key.c_str());
    if (!name)
      continue;
    ColorSchemeInfo info;
    info.color_scheme_id = preset.key;
    info.name = name;
    Bool marked = False;
    rime->config_get_bool(&config, (std::string(preset.path) + "/wanxiang_custom").c_str(), &marked);
    if (custom.IsMap())
      info.custom = UserTheme(custom, bundled, info.color_scheme_id, !!marked);
    if (author)
      info.author = author;
    result->push_back(info);
  }
  rime->config_end(&preset);
  return true;
}

bool UIStyleSettings::GetColorSettings(const std::string& color_scheme_id,
                                       std::vector<ColorSettingInfo>* result) {
  if (!result)
    return false;
  result->clear();
  weasel::UIStyle style;
  if (color_scheme_id != preview_color_scheme_ || !LoadPreviewStyle(&style))
    return false;
  for (const char* key : weasel::GetColorKeys()) {
    const int* field = weasel::GetStyleColorField(style, key);
    if (field)
      result->push_back({key, weasel::theme::ColorHex(static_cast<unsigned int>(*field)), true});
  }
  return true;
}

bool UIStyleSettings::SetColorSetting(const std::string& color_scheme_id,
                                      const std::string& key,
                                      const std::string& value) {
  preview_color_scheme_ = color_scheme_id;
  auto& overrides = preview_color_overrides_[color_scheme_id];
  if (value.empty()) {
    overrides.erase(key);
    if (overrides.empty())
      preview_color_overrides_.erase(color_scheme_id);
  } else {
    overrides[key] = value;
  }
  return true;
}

std::string UIStyleSettings::GetActiveColorScheme() {
  RimeConfig config = {0};
  api_->settings_get_config(settings_, &config);
  const char* value =
      rime_get_api()->config_get_cstring(&config, "style/color_scheme");
  return value ? std::string(value) : std::string();
}

std::string UIStyleSettings::GetDarkColorScheme() {
  RimeConfig config = {0};
  api_->settings_get_config(settings_, &config);
  const char* value =
      rime_get_api()->config_get_cstring(&config, "style/color_scheme_dark");
  return value ? std::string(value) : std::string();
}

namespace {
// Defined below; applies an edited value string onto a resolved UIStyle.
bool SetStyleFieldText(weasel::UIStyle& style,
                       const std::string& key,
                       const std::string& value);
}  // namespace

bool UIStyleSettings::SelectColorScheme(const std::string& color_scheme_id) {
  preview_color_scheme_ = color_scheme_id;
  return true;
}

bool UIStyleSettings::SetFontFace(const std::string& key,
                                  const std::string& font_face_value) {
  std::wstring* current = nullptr;
  const std::wstring* original = nullptr;
  if (key == "style/font_face") {
    current = &font_face;
    original = &original_font_face_;
  } else if (key == "style/label_font_face") {
    current = &label_font_face;
    original = &original_label_font_face_;
  } else if (key == "style/comment_font_face") {
    current = &comment_font_face;
    original = &original_comment_font_face_;
  } else {
    return false;
  }

  const std::wstring value = u8tow(font_face_value);
  *current = value;
  if (value == *original)
    preview_style_overrides_.erase(key);
  else
    preview_style_overrides_[key] = font_face_value;
  return true;
}

bool UIStyleSettings::SetFontPoint(const std::string& key,
                                   int font_point_value) {
  int* current = nullptr;
  int original = 0;
  if (key == "style/font_point") {
    current = &font_point;
    original = original_font_point_;
  } else if (key == "style/label_font_point") {
    current = &label_font_point;
    original = original_label_font_point_;
  } else if (key == "style/comment_font_point") {
    current = &comment_font_point;
    original = original_comment_font_point_;
  } else {
    return false;
  }

  *current = font_point_value;
  if (font_point_value == original)
    preview_style_overrides_.erase(key);
  else
    preview_style_overrides_[key] = std::to_string(font_point_value);
  return true;
}

bool UIStyleSettings::LoadPreviewStyle(weasel::UIStyle* style) const {
  if (!style)
    return false;
  if (imported_style_) {
    *style = *imported_style_;
  } else {
    RimeConfig config = {0};
    if (!api_->settings_get_config(settings_, &config)) return false;
    LoadWeaselUIStyle(&config, *style, true, preview_color_scheme_);
  }
  const auto apply_font_override = [&](const char* key, std::wstring* face,
                                       int* point) {
    const auto override_value = preview_style_overrides_.find(key);
    if (override_value == preview_style_overrides_.end())
      return;
    if (face)
      *face = u8tow(override_value->second);
    else if (point)
      *point = std::stoi(override_value->second);
  };
  apply_font_override("style/font_face", &style->font_face, nullptr);
  apply_font_override("style/label_font_face", &style->label_font_face,
                      nullptr);
  apply_font_override("style/comment_font_face", &style->comment_font_face,
                      nullptr);
  apply_font_override("style/font_point", nullptr, &style->font_point);
  apply_font_override("style/label_font_point", nullptr,
                      &style->label_font_point);
  apply_font_override("style/comment_font_point", nullptr,
                      &style->comment_font_point);
  const auto scheme = preview_color_overrides_.find(preview_color_scheme_);
  if (scheme != preview_color_overrides_.end()) {
    for (const auto& override_value : scheme->second) {
      unsigned int parsed = 0;
      if (weasel::ParseColorValue(override_value.second, weasel::COLOR_ABGR, &parsed)) {
        if (int* field =
                weasel::GetStyleColorField(*style, override_value.first))
          *field = static_cast<int>(parsed);
      }
    }
  }
  // Apply in-session style-key edits so the preview reflects unsaved changes.
  for (const auto& override_value : preview_style_overrides_) {
    if (override_value.first == "style/color_scheme_dark")
      continue;  // dark scheme does not affect the active preview
    SetStyleFieldText(*style, override_value.first, override_value.second);
  }
  return true;
}

namespace {

std::string LayoutTypeToString(weasel::UIStyle::LayoutType type) {
  switch (type) {
    case weasel::UIStyle::LAYOUT_HORIZONTAL:
      return "horizontal";
    case weasel::UIStyle::LAYOUT_VERTICAL_TEXT:
      return "vertical_text";
    case weasel::UIStyle::LAYOUT_VERTICAL_FULLSCREEN:
      return "vertical+fullscreen";
    case weasel::UIStyle::LAYOUT_HORIZONTAL_FULLSCREEN:
      return "horizontal+fullscreen";
    case weasel::UIStyle::LAYOUT_VERTICAL_TEXT_FULLSCREEN:
      return "vertical_text+fullscreen";
    case weasel::UIStyle::LAYOUT_VERTICAL:
    default:
      return "vertical";
  }
}

// Extract the effective value of a style key from a resolved UIStyle. This
// keeps the displayed value consistent with the live preview, including alias
// resolution (e.g. style/horizontal -> layout_type).
bool GetStyleFieldText(const weasel::UIStyle& style,
                       const std::string& key,
                       std::string* out) {
  if (key == "style/candidate_abbreviate_length")
    *out = std::to_string(style.candidate_abbreviate_length);
  else if (key == "style/inline_preedit")
    *out = style.inline_preedit ? "true" : "false";
  else if (key == "style/display_tray_icon")
    *out = style.display_tray_icon ? "true" : "false";
  else if (key == "style/ascii_tip_follow_cursor")
    *out = style.ascii_tip_follow_cursor ? "true" : "false";
  else if (key == "style/paging_on_scroll")
    *out = style.paging_on_scroll ? "true" : "false";
  else if (key == "style/click_to_capture")
    *out = style.click_to_capture ? "true" : "false";
  else if (key == "style/enhanced_position")
    *out = style.enhanced_position ? "true" : "false";
  else if (key == "style/vertical_auto_reverse")
    *out = style.vertical_auto_reverse ? "true" : "false";
  else if (key == "style/vertical_text_left_to_right")
    *out = style.vertical_text_left_to_right ? "true" : "false";
  else if (key == "style/vertical_text_with_wrap")
    *out = style.vertical_text_with_wrap ? "true" : "false";
  else if (key == "style/vertical_right_to_left")
    *out = style.vertical_right_to_left ? "true" : "false";
  else if (key == "style/label_format")
    *out = wtou8(style.label_text_format);
  else if (key == "style/mark_text")
    *out = wtou8(style.mark_text);
  else if (key == "style/preedit_type") {
    switch (style.preedit_type) {
      case weasel::UIStyle::PREVIEW:
        *out = "preview";
        break;
      case weasel::UIStyle::PREVIEW_ALL:
        *out = "preview_all";
        break;
      case weasel::UIStyle::COMPOSITION:
      default:
        *out = "composition";
        break;
    }
  } else if (key == "style/antialias_mode") {
    switch (style.antialias_mode) {
      case weasel::UIStyle::CLEARTYPE:
        *out = "cleartype";
        break;
      case weasel::UIStyle::GRAYSCALE:
        *out = "grayscale";
        break;
      case weasel::UIStyle::ALIASED:
        *out = "aliased";
        break;
      case weasel::UIStyle::FORCE_DWORD:
        *out = "force_dword";
        break;
      case weasel::UIStyle::DEFAULT:
      default:
        *out = "default";
        break;
    }
  } else if (key == "style/hover_type") {
    switch (style.hover_type) {
      case weasel::UIStyle::SEMI_HILITE:
        *out = "semi_hilite";
        break;
      case weasel::UIStyle::HILITE:
        *out = "hilite";
        break;
      case weasel::UIStyle::NONE:
      default:
        *out = "none";
        break;
    }
  } else if (key == "style/layout/type") {
    *out = LayoutTypeToString(style.layout_type);
  } else if (key == "style/layout/align_type") {
    switch (style.align_type) {
      case weasel::UIStyle::ALIGN_TOP:
        *out = "top";
        break;
      case weasel::UIStyle::ALIGN_CENTER:
        *out = "center";
        break;
      case weasel::UIStyle::ALIGN_BOTTOM:
      default:
        *out = "bottom";
        break;
    }
  } else if (key == "style/layout/border") {
    *out = std::to_string(style.border);
  } else if (key == "style/layout/margin_x") {
    *out = std::to_string(style.margin_x);
  } else if (key == "style/layout/margin_y") {
    *out = std::to_string(style.margin_y);
  } else if (key == "style/layout/spacing") {
    *out = std::to_string(style.spacing);
  } else if (key == "style/layout/candidate_spacing") {
    *out = std::to_string(style.candidate_spacing);
  } else if (key == "style/layout/hilite_spacing") {
    *out = std::to_string(style.hilite_spacing);
  } else if (key == "style/layout/hilite_padding_x") {
    *out = std::to_string(style.hilite_padding_x);
  } else if (key == "style/layout/hilite_padding_y") {
    *out = std::to_string(style.hilite_padding_y);
  } else if (key == "style/layout/hilited_corner_radius") {
    *out = std::to_string(style.round_corner);
  } else if (key == "style/layout/corner_radius") {
    *out = std::to_string(style.round_corner_ex);
  } else if (key == "style/layout/shadow_radius") {
    *out = std::to_string(style.shadow_radius);
  } else if (key == "style/layout/shadow_offset_x") {
    *out = std::to_string(style.shadow_offset_x);
  } else if (key == "style/layout/shadow_offset_y") {
    *out = std::to_string(style.shadow_offset_y);
  } else if (key == "style/layout/min_width") {
    *out = std::to_string(style.min_width);
  } else if (key == "style/layout/max_width") {
    *out = std::to_string(style.max_width);
  } else if (key == "style/layout/min_height") {
    *out = std::to_string(style.min_height);
  } else if (key == "style/layout/max_height") {
    *out = std::to_string(style.max_height);
  } else if (key == "style/layout/baseline") {
    *out = std::to_string(style.baseline);
  } else if (key == "style/layout/linespacing") {
    *out = std::to_string(style.linespacing);
  } else {
    return false;
  }
  return true;
}

// Inverse of GetStyleFieldText: apply an edited value string onto a resolved
// UIStyle so the live preview reflects unsaved style edits.
bool SetStyleFieldText(weasel::UIStyle& style,
                       const std::string& key,
                       const std::string& value) {
  const bool truthy = (value == "true");

  auto to_int = [&](int* target) {
    char* end = nullptr;
    const long parsed = strtol(value.c_str(), &end, 10);
    if (end == value.c_str() || *end != '\0')
      return false;
    *target = static_cast<int>(parsed);
    return true;
  };

  if (key == "style/candidate_abbreviate_length")
    return to_int(&style.candidate_abbreviate_length);
  else if (key == "style/inline_preedit")
    style.inline_preedit = truthy;
  else if (key == "style/display_tray_icon")
    style.display_tray_icon = truthy;
  else if (key == "style/ascii_tip_follow_cursor")
    style.ascii_tip_follow_cursor = truthy;
  else if (key == "style/paging_on_scroll")
    style.paging_on_scroll = truthy;
  else if (key == "style/click_to_capture")
    style.click_to_capture = truthy;
  else if (key == "style/enhanced_position")
    style.enhanced_position = truthy;
  else if (key == "style/vertical_auto_reverse")
    style.vertical_auto_reverse = truthy;
  else if (key == "style/vertical_text_left_to_right")
    style.vertical_text_left_to_right = truthy;
  else if (key == "style/vertical_text_with_wrap")
    style.vertical_text_with_wrap = truthy;
  else if (key == "style/vertical_right_to_left")
    style.vertical_right_to_left = truthy;
  else if (key == "style/label_format")
    style.label_text_format = u8tow(value);
  else if (key == "style/mark_text")
    style.mark_text = u8tow(value);
  else if (key == "style/preedit_type") {
    if (value == "preview")
      style.preedit_type = weasel::UIStyle::PREVIEW;
    else if (value == "preview_all")
      style.preedit_type = weasel::UIStyle::PREVIEW_ALL;
    else
      style.preedit_type = weasel::UIStyle::COMPOSITION;
  } else if (key == "style/antialias_mode") {
    if (value == "cleartype")
      style.antialias_mode = weasel::UIStyle::CLEARTYPE;
    else if (value == "grayscale")
      style.antialias_mode = weasel::UIStyle::GRAYSCALE;
    else if (value == "aliased")
      style.antialias_mode = weasel::UIStyle::ALIASED;
    else if (value == "force_dword")
      style.antialias_mode = weasel::UIStyle::FORCE_DWORD;
    else
      style.antialias_mode = weasel::UIStyle::DEFAULT;
  } else if (key == "style/hover_type") {
    if (value == "semi_hilite")
      style.hover_type = weasel::UIStyle::SEMI_HILITE;
    else if (value == "hilite")
      style.hover_type = weasel::UIStyle::HILITE;
    else
      style.hover_type = weasel::UIStyle::NONE;
  } else if (key == "style/layout/type") {
    if (value == "horizontal")
      style.layout_type = weasel::UIStyle::LAYOUT_HORIZONTAL;
    else if (value == "vertical_text")
      style.layout_type = weasel::UIStyle::LAYOUT_VERTICAL_TEXT;
    else if (value == "vertical+fullscreen")
      style.layout_type = weasel::UIStyle::LAYOUT_VERTICAL_FULLSCREEN;
    else if (value == "horizontal+fullscreen")
      style.layout_type = weasel::UIStyle::LAYOUT_HORIZONTAL_FULLSCREEN;
    else if (value == "vertical_text+fullscreen")
      style.layout_type = weasel::UIStyle::LAYOUT_VERTICAL_TEXT_FULLSCREEN;
    else
      style.layout_type = weasel::UIStyle::LAYOUT_VERTICAL;
  } else if (key == "style/layout/align_type") {
    if (value == "top")
      style.align_type = weasel::UIStyle::ALIGN_TOP;
    else if (value == "center")
      style.align_type = weasel::UIStyle::ALIGN_CENTER;
    else
      style.align_type = weasel::UIStyle::ALIGN_BOTTOM;
  } else if (key == "style/layout/border")
    return to_int(&style.border);
  else if (key == "style/layout/margin_x")
    return to_int(&style.margin_x);
  else if (key == "style/layout/margin_y")
    return to_int(&style.margin_y);
  else if (key == "style/layout/spacing")
    return to_int(&style.spacing);
  else if (key == "style/layout/candidate_spacing")
    return to_int(&style.candidate_spacing);
  else if (key == "style/layout/hilite_spacing")
    return to_int(&style.hilite_spacing);
  else if (key == "style/layout/hilite_padding_x")
    return to_int(&style.hilite_padding_x);
  else if (key == "style/layout/hilite_padding_y")
    return to_int(&style.hilite_padding_y);
  else if (key == "style/layout/hilited_corner_radius")
    return to_int(&style.round_corner);
  else if (key == "style/layout/corner_radius")
    return to_int(&style.round_corner_ex);
  else if (key == "style/layout/shadow_radius")
    return to_int(&style.shadow_radius);
  else if (key == "style/layout/shadow_offset_x")
    return to_int(&style.shadow_offset_x);
  else if (key == "style/layout/shadow_offset_y")
    return to_int(&style.shadow_offset_y);
  else if (key == "style/layout/min_width")
    return to_int(&style.min_width);
  else if (key == "style/layout/max_width")
    return to_int(&style.max_width);
  else if (key == "style/layout/min_height")
    return to_int(&style.min_height);
  else if (key == "style/layout/max_height")
    return to_int(&style.max_height);
  else if (key == "style/layout/baseline")
    return to_int(&style.baseline);
  else if (key == "style/layout/linespacing")
    return to_int(&style.linespacing);
  else
    return false;
  return true;
}

}  // namespace

bool UIStyleSettings::GetStyleValue(const weasel::StyleKeyInfo& info,
                                    std::string* value) {
  if (!value)
    return false;
  value->clear();

  // In-session edits are not yet visible through the base config; prefer the
  // recorded override so the list and preview stay consistent.
  auto it = preview_style_overrides_.find(info.key);
  if (it != preview_style_overrides_.end()) {
    *value = it->second;
    return true;
  }

  if (info.type == weasel::StyleValueType::Theme) {
    if (std::string(info.key) == "style/color_scheme_dark")
      *value = GetDarkColorScheme();
    else
      *value = preview_color_scheme_.empty() ? GetActiveColorScheme()
                                             : preview_color_scheme_;
    return true;
  }
  weasel::UIStyle style;
  if (!LoadPreviewStyle(&style))
    return false;
  return GetStyleFieldText(style, info.key, value);
}

bool UIStyleSettings::SetStyleValue(const weasel::StyleKeyInfo& info,
                                    const std::string& value) {
  if (info.type == weasel::StyleValueType::Theme) {
    if (std::string(info.key) == "style/color_scheme_dark") {
      preview_style_overrides_[info.key] = value;
      return true;
    }
    return SelectColorScheme(value);
  }

  switch (info.type) {
    case weasel::StyleValueType::Boolean: {
      if (value != "true" && value != "false")
        return false;
      break;
    }
    case weasel::StyleValueType::Int: {
      if (value.empty())
        return false;
      char* end = nullptr;
      const long parsed = strtol(value.c_str(), &end, 10);
      if (end == value.c_str() || *end != '\0')
        return false;
      break;
    }
    case weasel::StyleValueType::Enum:
    case weasel::StyleValueType::Str: {
      break;
    }
    default:
      return false;
  }

  preview_style_overrides_[info.key] = value;
  return true;
}

bool UIStyleSettings::UnsetStyleValue(const std::string& key) {
  preview_style_overrides_.erase(key);
  // Keep persisted settings untouched until the dialog is confirmed.
  return true;
}

namespace {
namespace fs = std::filesystem;
using weasel::theme::Parse;

using weasel::theme::SaveNativeCustomization;
using weasel::theme::DeployVerified;

bool UserTheme(const YAML::Node& custom, const YAML::Node& bundled,
               const std::string& id, bool marked) {
  if (!weasel::theme::OwnsTheme(custom, id)) return false;
  // User-authored custom presets are deletable too, but never shipped presets.
  const auto presets = weasel::theme::Member(bundled, "preset_color_schemes");
  if (weasel::theme::Member(presets, id).IsDefined()) return false;
  return marked || presets.IsMap();
}
}  // namespace

bool UIStyleSettings::ImportTheme(const std::string& code, bool rgb, ColorSchemeInfo* info,
                                    std::string* error) {
  if (!info || !error) return false;
  try {
    using weasel::theme::Member;
    const auto imported = weasel::theme::Import(code);
    ColorSchemeInfo metadata;
    metadata.color_scheme_id = imported.id;
    auto metadata_value = [&](const char* key) {
      const auto value = Member(imported.theme, key);
      if (!value.IsDefined()) return std::string();
      if (!value.IsScalar() || value.Scalar().size() > 1024)
        throw std::runtime_error(std::string("Invalid ") + key);
      return value.Scalar();
    };
    metadata.name = metadata_value("name");
    metadata.author = metadata_value("author");

    auto format = metadata_value("color_format");
    weasel::ColorFormat color_format = rgb ? weasel::COLOR_ARGB : weasel::COLOR_ABGR;
    if (format == "argb" || format == "rgb") color_format = weasel::COLOR_ARGB;
    else if (format == "rgba") color_format = weasel::COLOR_RGBA;
    else if (format == "abgr" || format == "bgr") color_format = weasel::COLOR_ABGR;
    else if (!format.empty())
      throw std::runtime_error("Invalid color_format");
    YAML::Node config(YAML::NodeType::Map);
    config["preset_color_schemes"]["clipboard"]["color_format"] = "abgr";
    auto scheme = config["preset_color_schemes"]["clipboard"];
    size_t colors = 0;
    for (const auto* key : weasel::GetColorKeys()) {
      const auto value = Member(imported.theme, key);
      if (!value.IsDefined()) continue;
      unsigned int color = 0;
      if (!value.IsScalar() || !weasel::ParseColorValue(value.Scalar(), color_format, &color))
        throw std::runtime_error(std::string("Invalid ") + key);
      scheme[key] = weasel::theme::ColorHex(color);
      ++colors;
    }
    if (!colors) throw std::runtime_error("No supported color fields");

    // Only the native editor's recognized style keys and legacy layout aliases
    // can reach the native parser. Never apply arbitrary clipboard config.
    config["style"] = YAML::Node(YAML::NodeType::Map);
    auto local = config["style"];
    local["layout"] = YAML::Node(YAML::NodeType::Map);
    auto layout = local["layout"];
    const auto incoming_layout = Member(imported.style, "layout");
    if (incoming_layout.IsDefined() && !incoming_layout.IsMap())
      throw std::runtime_error("Invalid layout");
    auto validate = [](const YAML::Node& value, const std::string& key,
                       weasel::StyleValueType type, const weasel::StyleKeyInfo* definition,
                       int minimum, int maximum) -> std::string {
      if (!value.IsScalar() || value.Scalar().size() > 1024)
        throw std::runtime_error("Invalid " + key);
      auto text = value.Scalar();
      if (type == weasel::StyleValueType::Boolean)
        return value.as<bool>() ? "true" : "false";
      if (type == weasel::StyleValueType::Int) {
        size_t end = 0;
        const long number = std::stol(text, &end);
        if (end != text.size() || number < minimum || number > maximum)
          throw std::runtime_error("Invalid " + key);
        return std::to_string(number);
      }
      if (type == weasel::StyleValueType::Enum && definition) {
        bool known = false;
        for (size_t i = 0; i < definition->choice_count; ++i)
          if (text == definition->choices[i].value) known = true;
        if (!known) throw std::runtime_error("Invalid " + key);
      }
      return text;
    };
    using Type = weasel::StyleValueType;
    for (const auto& field : weasel::GetStyleKeys()) {
      if (field.type == Type::Theme) continue;
      std::string key = std::string(field.key).substr(6);
      const bool is_layout = key.rfind("layout/", 0) == 0;
      if (is_layout) key = key.substr(7);
      const auto value = Member(is_layout ? incoming_layout : imported.style, key);
      if (!value.IsDefined()) continue;
      auto target = is_layout ? layout : local;
      target[key] = validate(value, key, field.type, &field, -2048, 4096);
    }
    for (const char* key : {"font_face", "label_font_face", "comment_font_face"}) {
      const auto value = Member(imported.style, key);
      if (value.IsDefined()) local[key] = validate(value, key, Type::Str, nullptr, 0, 0);
    }
    for (const char* key : {"font_point", "label_font_point", "comment_font_point"}) {
      const auto value = Member(imported.style, key);
      if (value.IsDefined()) local[key] = validate(value, key, Type::Int, nullptr,
                                                 std::string(key) == "font_point" ? 1 : 0, 200);
    }
    for (const char* key : {"horizontal", "fullscreen", "vertical_text"}) {
      const auto value = Member(imported.style, key);
      if (value.IsDefined()) local[key] = validate(value, key, Type::Boolean, nullptr, 0, 0);
    }
    const auto orientation = Member(imported.style, "text_orientation");
    if (orientation.IsDefined()) {
      const auto value = validate(orientation, "text_orientation", Type::Str, nullptr, 0, 0);
      if (!value.empty() && value != "horizontal" && value != "vertical")
        throw std::runtime_error("Invalid text_orientation");
      local["text_orientation"] = value;
    }
    for (const char* key : {"border_width", "hilite_padding", "round_corner"}) {
      const auto value = Member(incoming_layout, key);
      if (value.IsDefined()) layout[key] = validate(value, key, Type::Int, nullptr, 0, 4096);
    }

    // Resolve only after full validation; this uses exactly the same aliases,
    // color fallbacks and geometry normalization as the actual input service.
    auto* rime = rime_get_api();
    RimeConfig base = {};
    if (!api_->settings_get_config(settings_, &base))
      throw std::runtime_error("Cannot read current theme");
    weasel::UIStyle resolved;
    LoadWeaselUIStyle(&base, resolved, true, preview_color_scheme_);
    struct ConfigGuard {
      RimeApi* api;
      RimeConfig config = {};
      ~ConfigGuard() { if (config.ptr) api->config_close(&config); }
    } scratch{rime};
    if (!RIME_API_AVAILABLE(rime, config_load_string) ||
        !rime->config_load_string(&scratch.config, YAML::Dump(config).c_str()))
      throw std::runtime_error("Cannot resolve theme");
    LoadWeaselUIStyle(&scratch.config, resolved, false, "clipboard");

    // Commit the complete draft as a single operation. Failure above leaves
    // the previous draft, font settings and preview untouched.
    std::map<std::string, std::string> personal_defaults;
    const auto remember = [&](const std::string& path, const YAML::Node& value) {
      if (value.IsScalar()) personal_defaults[path] = value.Scalar();
    };
    for (const auto& entry : local) {
      const auto key = entry.first.Scalar();
      if (key == "layout") {
        for (const auto& field : entry.second) {
          const auto path = "style/layout/" + field.first.Scalar();
          if (weasel::behavior::IsThemeBehavior(path)) remember(path, field.second);
        }
      } else {
        const auto path = "style/" + key;
        if (weasel::behavior::IsThemeBehavior(path) ||
            key == "horizontal" || key == "fullscreen" || key == "vertical_text" ||
            key == "text_orientation" || key == "font_face" || key == "font_point" ||
            key == "label_font_face" || key == "label_font_point" ||
            key == "comment_font_face" || key == "comment_font_point")
          remember(path, entry.second);
      }
    }
    imported_personal_defaults_ = std::move(personal_defaults);
    imported_style_ = std::move(resolved);
    preview_color_overrides_.clear();
    preview_style_overrides_.clear();
    InitFontSettings();
    *info = std::move(metadata);
    return true;
  } catch (const std::exception& e) {
    *error = e.what();
    return false;
  } catch (...) {
    *error = "Invalid theme code";
    return false;
  }
}

std::string UIStyleSettings::ThemeCode(const std::string& id,
                                        const std::string& name,
                                        const std::string& author,
                                        bool custom) const {
  weasel::UIStyle style;
  if (!weasel::theme::ValidId(id) || name.empty() || !LoadPreviewStyle(&style))
    return {};
  YAML::Node theme(YAML::NodeType::Map);
  theme["name"] = name;
  theme["author"] = author;
  theme["color_format"] = "abgr";
  if (custom) theme["wanxiang_custom"] = true;
  for (const auto* key : weasel::GetColorKeys()) {
    const auto* field = weasel::GetStyleColorField(style, key);
    if (field) theme[key] = weasel::theme::ColorHex(static_cast<unsigned int>(*field));
  }
  YAML::Node local(YAML::NodeType::Map);
  // New colors must not capture inherited personal settings. Preserve only
  // explicitly authored legacy defaults from imported or existing themes.
  const auto store_field = [&](const std::string& path, const std::string& value) {
    const auto key = path.substr(6);
    if (key.rfind("layout/", 0) == 0) local["layout"][key.substr(7)] = value;
    else local[key] = value;
  };
  if (imported_style_) {
    for (const auto& item : imported_personal_defaults_) store_field(item.first, item.second);
  } else {
    RimeConfig config{};
    if (api_->settings_get_config(settings_, &config)) {
      const auto prefix = "preset_color_schemes/" + preview_color_scheme_ + "/";
      const auto preserve = [&](const std::string& path) {
        const auto* value = rime_get_api()->config_get_cstring(&config, (prefix + path).c_str());
        if (value) store_field(path, value);
      };
      for (const auto& info : weasel::GetStyleKeys())
        if (weasel::behavior::IsThemeBehavior(info.key)) preserve(info.key);
      for (const auto* key : {"font_face", "label_font_face", "comment_font_face", "font_point",
          "label_font_point", "comment_font_point", "horizontal", "fullscreen",
          "vertical_text", "text_orientation"}) preserve(std::string("style/") + key);
    }
  }
  for (const auto& info : weasel::GetAppearanceStyleKeys()) {
    if (info.type == weasel::StyleValueType::Theme) continue;
    std::string value;
    if (GetStyleFieldText(style, info.key, &value)) store_field(info.key, value);
  }
  theme["style"] = local;
  return weasel::theme::Code(id, theme);
}

bool UIStyleSettings::WriteTheme(const std::string& id, const std::string& code,
                                  bool create) {
  try {
    const auto path = WeaselUserDataPath() / L"weasel.custom.yaml";
    const auto root = Parse(ReadThemeFile(path));
    const auto generated = Parse(code);
    const auto value = generated["patch"][weasel::theme::Path(id)];
    if (!value.IsMap()) return false;
    if (create) {
      auto* rime = rime_get_api();
      RimeConfig config = {};
      if (!rime->config_open("weasel", &config)) return false;
      RimeConfigIterator map = {};
      const bool exists = rime->config_begin_map(&map, &config, weasel::theme::Path(id).c_str());
      if (exists) rime->config_end(&map);
      rime->config_close(&config);
      if (exists || weasel::theme::OwnsTheme(root, id)) return false;
    }
    weasel::theme::Store(root, id, value);
    return SaveNativeCustomization(rime_get_api(), path, root);
  } catch (...) { return false; }
}

bool UIStyleSettings::WriteFontOverride(const weasel::UIStyle* fonts) {
  try {
    const auto path = WeaselUserDataPath() / L"weasel.custom.yaml";
    auto root = Parse(ReadThemeFile(path));
    YAML::Node values;
    if (fonts) {
      const auto face = wtou8(fonts->font_face);
      const auto label = wtou8(fonts->label_font_face);
      const auto comment = wtou8(fonts->comment_font_face);
      if (face.empty() || face.size() > 1024 || label.size() > 1024 || comment.size() > 1024 ||
          fonts->font_point < 1 || fonts->font_point > 200 ||
          fonts->label_font_point < 0 || fonts->label_font_point > 200 ||
          fonts->comment_font_point < 0 || fonts->comment_font_point > 200)
        return false;
      values["font_face"] = face;
      values["label_font_face"] = label;
      values["comment_font_face"] = comment;
      values["font_point"] = fonts->font_point;
      values["label_font_point"] = fonts->label_font_point;
      values["comment_font_point"] = fonts->comment_font_point;
    }
    return weasel::theme::SaveAndDeployFontOverride(
        rime_get_api(), path, WeaselUserDataPath() / L"build" / L"weasel.yaml",
        root, values);
  } catch (...) { return false; }
}

bool UIStyleSettings::DeploySelectedThemes(const std::string& light,
                                           const std::string& dark) {
  const auto user = WeaselUserDataPath();
  return DeployVerified(rime_get_api(), user / L"weasel.custom.yaml",
                        user / L"build" / L"weasel.yaml",
                        [&](const YAML::Node& compiled) {
    const auto style = weasel::theme::Member(compiled, "style");
    const auto matches = [&](const char* key, const std::string& value) {
      const auto field = weasel::theme::Member(style, key);
      return value.empty() || (field.IsScalar() && field.Scalar() == value);
    };
    return matches("color_scheme", light) && matches("color_scheme_dark", dark);
  });
}

bool UIStyleSettings::DeleteTheme(const std::string& id,
                                   const std::string& fallback) {
  if (!weasel::theme::ValidId(id) || !weasel::theme::ValidId(fallback) || id == fallback)
    return false;
  try {
    const auto path = WeaselUserDataPath() / L"weasel.custom.yaml";
    auto root = Parse(ReadThemeFile(path));
    const auto bundled = Parse(ReadThemeFile(WeaselSharedDataPath() / L"weasel.yaml"));
    // If this item was active, replace both light/dark references independently.
    auto* rime = rime_get_api();
    RimeConfig config = {};
    if (!rime->config_open("weasel", &config)) return false;
    Bool marked = False;
    rime->config_get_bool(&config, (weasel::theme::Path(id) + "/wanxiang_custom").c_str(), &marked);
    RimeConfigIterator iterator = {};
    const bool fallback_exists = rime->config_begin_map(&iterator, &config, weasel::theme::Path(fallback).c_str());
    if (fallback_exists) rime->config_end(&iterator);
    if (!fallback_exists || !UserTheme(root, bundled, id, !!marked)) {
      rime->config_close(&config);
      return false;
    }
    weasel::theme::RemoveOwnPatch(root, id);
    for (const char* key : {"style/color_scheme", "style/color_scheme_dark"}) {
      const char* current = rime->config_get_cstring(&config, key);
      if (current && id == current) root["patch"][key] = fallback;
    }
    rime->config_close(&config);
    return SaveNativeCustomization(rime_get_api(), path, root);
  } catch (...) { return false; }
}
