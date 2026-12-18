#pragma once

#include <string>
#include <vector>
#include <map>
#include <optional>
#include <rime_levers_api.h>
#include <WeaselIPCData.h>
#include <WeaselStyleKeys.h>

struct ColorSchemeInfo {
  std::string color_scheme_id;
  std::string name;
  std::string author;
  bool custom = false;
};

struct ColorSettingInfo {
  std::string key;
  std::string value;
  bool defined;
};

class UIStyleSettings {
 public:
  UIStyleSettings();
  ~UIStyleSettings();
  UIStyleSettings(const UIStyleSettings&) = delete;
  UIStyleSettings& operator=(const UIStyleSettings&) = delete;
  void InitFontSettings();
  bool SetFontFace(const std::string& key, const std::string& font_face);
  bool SetFontPoint(const std::string& key, int font_point);

  bool GetPresetColorSchemes(std::vector<ColorSchemeInfo>* result);
  std::string GetActiveColorScheme();
  bool SelectColorScheme(const std::string& color_scheme_id);
  bool LoadPreviewStyle(weasel::UIStyle* style) const;
  bool GetColorSettings(const std::string& color_scheme_id,
                        std::vector<ColorSettingInfo>* result);
  bool SetColorSetting(const std::string& color_scheme_id,
                       const std::string& key,
                       const std::string& value);
  bool GetStyleValue(const weasel::StyleKeyInfo& info, std::string* value);
  bool SetStyleValue(const weasel::StyleKeyInfo& info,
                     const std::string& value);
  bool UnsetStyleValue(const std::string& key);
  std::string GetDarkColorScheme();
  // Resolve clipboard code into an isolated, editable preview; no disk writes.
  bool ImportTheme(const std::string& code, bool rgb, ColorSchemeInfo* info, std::string* error);
  // Produce the complete independent theme, without modifying the active config.
  std::string ThemeCode(const std::string& id, const std::string& name,
                        const std::string& author, bool custom) const;
  static bool WriteTheme(const std::string& id, const std::string& code,
                         bool create);
  static bool DeleteTheme(const std::string& id, const std::string& fallback);
  // nullptr restores the theme's own fonts without altering any theme.
  // Save, deploy and verify the six font fields in the actual compiled file.
  static bool WriteFontOverride(const weasel::UIStyle* fonts);
  // Empty string means this light/dark selection was not changed.
  static bool DeploySelectedThemes(const std::string& light, const std::string& dark);

  RimeCustomSettings* settings() { return settings_; }
  std::wstring font_face;
  std::wstring label_font_face;
  std::wstring comment_font_face;
  int font_point = 12;
  int label_font_point = 12;
  int comment_font_point = 12;

 private:
  std::wstring original_font_face_;
  std::wstring original_label_font_face_;
  std::wstring original_comment_font_face_;
  int original_font_point_ = 12;
  int original_label_font_point_ = 12;
  int original_comment_font_point_ = 12;
  RimeLeversApi* api_;
  RimeCustomSettings* settings_;
  std::string preview_color_scheme_;
  std::optional<weasel::UIStyle> imported_style_;
  std::map<std::string, std::string> imported_personal_defaults_;
  std::map<std::string, std::map<std::string, std::string>>
      preview_color_overrides_;
  // In-memory overrides for style/... keys edited this session. They drive
  // readback and live preview until the dialog commits them.
  std::map<std::string, std::string> preview_style_overrides_;
};
