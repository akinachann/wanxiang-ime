#pragma once

#include <windows.h>

#include "../../../shared/brand/settings-palette.h"

namespace weasel {

// Shell/settings chrome only: candidate themes own their colors separately.
// A gray helper makes accidental green/blue tints impossible in this palette.
inline constexpr COLORREF ChromeGray(BYTE value) {
  return RGB(value, value, value);
}

struct SettingsPalette {
#define WANXIANG_COLOR(field, light, dark) COLORREF field = ChromeGray(light);
  WANXIANG_SETTINGS_PALETTE(WANXIANG_COLOR)
#undef WANXIANG_COLOR
};

inline constexpr SettingsPalette MonochromeSettingsPalette(bool dark) {
  SettingsPalette p;
  if (dark) {
#define WANXIANG_COLOR(field, light, dark) p.field = ChromeGray(dark);
    WANXIANG_SETTINGS_PALETTE(WANXIANG_COLOR)
#undef WANXIANG_COLOR
  }
  return p;
}

inline bool ChromeHighContrast() {
  HIGHCONTRASTW hc{sizeof(hc)};
  return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) &&
         (hc.dwFlags & HCF_HIGHCONTRASTON);
}

inline SettingsPalette NativeSettingsPalette(bool dark, bool high_contrast) {
  auto p = MonochromeSettingsPalette(dark);
  if (high_contrast) {
    // Accessibility takes precedence over the normal monochrome aesthetic.
    p.canvas = p.surface = p.sidebar = GetSysColor(COLOR_WINDOW);
    p.ink = p.heading = p.error = p.menu_icon = GetSysColor(COLOR_WINDOWTEXT);
    p.muted = GetSysColor(COLOR_GRAYTEXT);
    p.border = p.field_border = p.menu_border = p.separator = GetSysColor(COLOR_WINDOWTEXT);
    p.accent = p.header = p.selection = p.accent_hover = p.accent_pressed =
        GetSysColor(COLOR_HIGHLIGHT);
    p.on_accent = p.selected_text = GetSysColor(COLOR_HIGHLIGHTTEXT);
    p.hover = p.pressed = GetSysColor(COLOR_BTNFACE);
  }
  return p;
}

// Navigation uses its existing rounded border for visible keyboard focus,
// never an extra Win32 XOR/dotted rectangle. With hidden focus cues, keep the
// selection fill and left indicator without an additional outline.
inline constexpr COLORREF NavigationBorder(const SettingsPalette& p,
                                           COLORREF background,
                                           UINT item_state,
                                           UINT ui_state,
                                           bool selected,
                                           bool high_contrast) {
  const bool show_focus = (item_state & ODS_FOCUS) &&
                          !(item_state & (ODS_NOFOCUSRECT | ODS_DISABLED)) &&
                          !(ui_state & UISF_HIDEFOCUS);
  if (!show_focus) return background;
  if (high_contrast) return selected ? p.selected_text : p.ink;
  return p.muted;
}

struct MenuPalette {
  COLORREF background, text, muted, icon, border, selected, separator;
  bool high_contrast;
};

inline constexpr MenuPalette MonochromeMenuPalette(bool dark) {
  const auto p = MonochromeSettingsPalette(dark);
  return {p.surface, p.ink, p.muted, p.menu_icon, p.menu_border, p.selection,
          p.separator, false};
}

inline MenuPalette NativeMenuPalette(bool dark) {
  if (ChromeHighContrast()) {
    return {GetSysColor(COLOR_MENU), GetSysColor(COLOR_MENUTEXT),
            GetSysColor(COLOR_GRAYTEXT), GetSysColor(COLOR_MENUTEXT),
            GetSysColor(COLOR_WINDOWTEXT), GetSysColor(COLOR_HIGHLIGHT),
            GetSysColor(COLOR_WINDOWTEXT), true};
  }
  return MonochromeMenuPalette(dark);
}

}  // namespace weasel
