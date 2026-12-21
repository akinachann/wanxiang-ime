#pragma once

// Shared presentation for Wanxiang's tray and TSF popup menus. Read the
// original HMENU commands/labels; own only the normal-mode popup surface.
#include <windows.h>
#include <commctrl.h>
#include <shellscalingapi.h>
#include <resource.h>
#include <WanxiangAppearance.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

namespace weasel {

struct MenuPoint {
  float x, y;
};
struct MenuStroke {
  MenuPoint a, b;
};

// Original 24-unit outline glyphs, shared by the tray and TSF. Each stroke
// has rounded caps; rasterization is independent of fonts or icon resources.
inline std::vector<MenuStroke> MenuIconStrokes(UINT command) {
  std::vector<MenuStroke> strokes;
  auto path = [&](std::initializer_list<MenuPoint> points) {
    if (points.size() < 2) return;
    auto p = points.begin();
    for (auto q = p + 1; q != points.end(); ++p, ++q)
      strokes.push_back({*p, *q});
  };
  auto circle = [&](float x, float y, float r, float start = 0.f,
                    float end = 6.2831853f) {
    constexpr int n = 24;
    MenuPoint a{x + r * std::cos(start), y + r * std::sin(start)};
    for (int i = 1; i <= n; ++i) {
      const float t = start + (end - start) * i / n;
      MenuPoint b{x + r * std::cos(t), y + r * std::sin(t)};
      strokes.push_back({a, b});
      a = b;
    }
  };
  auto folder = [&] {
    path({{3, 7}, {3, 20}, {21, 20}, {21, 8}, {12, 8}, {9, 5}, {3, 5}, {3, 7}});
  };
  switch (command) {
    case ID_WEASELTRAY_SETTINGS:  // settings: gear
      path({{10, 2}, {14, 2}, {15, 5}, {17, 6}, {20, 5}, {22, 9},
            {20, 11}, {20, 13}, {22, 15}, {20, 19}, {17, 18}, {15, 19},
            {14, 22}, {10, 22}, {9, 19}, {7, 18}, {4, 19}, {2, 15},
            {4, 13}, {4, 11}, {2, 9}, {4, 5}, {7, 6}, {9, 5}, {10, 2}});
      circle(12, 12, 3.2f);
      break;
    case ID_WEASELTRAY_DICT_MANAGEMENT:  // dictionary: open book
      path({{12, 6}, {8, 4}, {3, 4}, {3, 19}, {8, 19}, {12, 21},
            {16, 19}, {21, 19}, {21, 4}, {16, 4}, {12, 6}, {12, 21}});
      path({{6, 8}, {9, 9}}); path({{6, 12}, {9, 13}});
      path({{15, 9}, {18, 8}}); path({{15, 13}, {18, 12}});
      break;
    case ID_WEASELTRAY_SYNC:  // two arrows
      path({{3, 8}, {20, 8}, {16, 4}}); path({{20, 8}, {16, 12}});
      path({{21, 16}, {4, 16}, {8, 12}}); path({{4, 16}, {8, 20}});
      break;
    case ID_WEASELTRAY_USERCONFIG:
      folder(); circle(12, 12, 2.1f);
      path({{8, 18}, {8, 17}, {10, 15}, {14, 15}, {16, 17}, {16, 18}});
      break;
    case ID_WEASELTRAY_INSTALLDIR:
      folder(); path({{8, 12}, {16, 12}, {16, 17}, {8, 17}, {8, 12}});
      path({{12, 12}, {12, 14}});
      break;
    case ID_WEASELTRAY_LOGDIR:
      path({{6, 3}, {14, 3}, {19, 8}, {19, 21}, {6, 21}, {6, 3}});
      path({{14, 3}, {14, 8}, {19, 8}});
      for (float y : {12.f, 15.f, 18.f}) path({{9, y}, {16, y}});
      break;
    case ID_WEASELTRAY_WIKI:
      circle(12, 12, 9);
      path({{9, 9}, {9, 7.5f}, {10.5f, 6}, {13.5f, 6}, {15, 7.5f},
            {15, 9.5f}, {12, 12}, {12, 14}});
      path({{12, 17}, {12, 17.1f}});
      break;
    case ID_WEASELTRAY_FORUM:
      path({{3, 4}, {17, 4}, {17, 14}, {9, 14}, {4, 18}, {4, 14}, {3, 14}, {3, 4}});
      path({{20, 8}, {22, 8}, {22, 18}, {20, 18}, {20, 21}, {16, 18}, {11, 18}});
      path({{6, 8}, {14, 8}}); path({{6, 11}, {11, 11}});
      break;
    case ID_WEASELTRAY_CHECKUPDATE:  // download
      path({{12, 3}, {12, 15}, {7, 10}}); path({{12, 15}, {17, 10}});
      path({{4, 15}, {4, 21}, {20, 21}, {20, 15}});
      break;
    case ID_WEASELTRAY_DEPLOY:  // package and arrow
      path({{3, 7}, {12, 2}, {21, 7}, {21, 17}, {12, 22}, {3, 17}, {3, 7}});
      path({{3, 7}, {12, 12}, {21, 7}}); path({{12, 12}, {12, 22}});
      path({{7.5f, 4.5f}, {16.5f, 9.5f}, {16.5f, 13}});
      break;
    case ID_WEASELTRAY_RERUN_SERVICE:
      circle(12, 12, 8.5f, -0.1f, 5.15f);
      path({{15.6f, 2}, {15.6f, 5.2f}, {19.4f, 5.2f}});
      break;
    case ID_WEASELTRAY_QUIT:
      circle(12, 12.5f, 8.5f, -0.96f, 4.10f);
      path({{12, 2}, {12, 11}});
      break;
    case ID_WEASELTRAY_HOMEPAGE:
      circle(12, 12, 9);
      circle(12, 12, 4.5f);
      path({{3, 12}, {21, 12}});
      break;
    default:
      break;
  }
  return strokes;
}

inline float MenuStrokeDistance(MenuPoint p, const MenuStroke& s) {
  const float vx = s.b.x - s.a.x, vy = s.b.y - s.a.y;
  const float len = vx * vx + vy * vy;
  const float t = len > 0.f ? (std::clamp)(((p.x - s.a.x) * vx +
      (p.y - s.a.y) * vy) / len, 0.f, 1.f) : 0.f;
  const float x = p.x - s.a.x - t * vx;
  const float y = p.y - s.a.y - t * vy;
  return x * x + y * y;
}

// 32-bit top-down premultiplied BGRA, suitable for MIIM_BITMAP and AlphaBlend.
// Optional one-bit AND mask is used by the system-hosted ITfMenu path.
inline HBITMAP CreateMenuIcon(UINT command, int size, COLORREF color,
                              HBITMAP* mask = nullptr) {
  if (mask) *mask = nullptr;
  if (size < 8 || size > 128) return nullptr;
  const auto strokes = MenuIconStrokes(command);
  if (strokes.empty()) return nullptr;
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = size;
  info.bmiHeader.biHeight = -size;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!bitmap || !bits) {
    if (bitmap) DeleteObject(bitmap);
    return nullptr;
  }
  auto* pixels = static_cast<std::uint32_t*>(bits);
  const float scale = static_cast<float>(size) / 24.f;
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      const MenuPoint p{(x + .5f) / scale, (y + .5f) / scale};
      float distance = 1e9f;
      for (const auto& s : strokes)
        distance = (std::min)(distance, MenuStrokeDistance(p, s));
      const float coverage = (std::clamp)(.9f * scale + .5f -
                                         std::sqrt(distance) * scale, 0.f, 1.f);
      const auto a = static_cast<std::uint32_t>(coverage * 255.f + .5f);
      pixels[y * size + x] = (a << 24) |
          ((GetRValue(color) * a + 127) / 255 << 16) |
          ((GetGValue(color) * a + 127) / 255 << 8) |
          ((GetBValue(color) * a + 127) / 255);
    }
  }
  if (mask) {
    struct MonoInfo {
      BITMAPINFOHEADER header;
      RGBQUAD colors[2];
    } mono{};
    mono.header.biSize = sizeof(BITMAPINFOHEADER);
    mono.header.biWidth = size;
    mono.header.biHeight = -size;
    mono.header.biPlanes = 1;
    mono.header.biBitCount = 1;
    mono.header.biCompression = BI_RGB;
    mono.colors[1] = {255, 255, 255, 0};
    void* mask_bits = nullptr;
    *mask = CreateDIBSection(nullptr, reinterpret_cast<BITMAPINFO*>(&mono),
                            DIB_RGB_COLORS, &mask_bits, nullptr, 0);
    if (!*mask || !mask_bits) {
      if (*mask) DeleteObject(*mask);
      *mask = nullptr;
      DeleteObject(bitmap);
      return nullptr;
    }
    const int stride = ((size + 31) / 32) * 4;
    auto* rows = static_cast<BYTE*>(mask_bits);
    // Black mask pixels draw normally; white mask pixels preserve the
    // destination in the legacy AND/XOR icon path.
    for (int y = 0; y < size; ++y) {
      for (int b = 0; b < stride; ++b) rows[y * stride + b] = 0;
      for (int x = 0; x < size; ++x) {
        auto& pixel = pixels[y * size + x];
        if ((pixel >> 24) < 128) {
          rows[y * stride + x / 8] |= static_cast<BYTE>(0x80 >> (x % 8));
          pixel = 0;
        } else {
          pixel = 0xff000000u | (static_cast<std::uint32_t>(GetRValue(color)) << 16) |
                  (static_cast<std::uint32_t>(GetGValue(color)) << 8) | GetBValue(color);
        }
      }
    }
  }
  return bitmap;
}

inline UINT MenuDpi(POINT point) {
  UINT x = 96, y = 96;
  HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
  if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &x, &y)))
    return 96;
  return (std::clamp)(x, 48u, 480u);
}

inline std::wstring ReadMenuLabel(HMENU menu, UINT position) {
  MENUITEMINFOW info{sizeof(info)};
  info.fMask = MIIM_STRING;
  if (!GetMenuItemInfoW(menu, position, TRUE, &info)) return {};
  std::wstring label(static_cast<size_t>(info.cch) + 1, L'\0');
  info.dwTypeData = label.data();
  info.cch = static_cast<UINT>(label.size());
  if (!GetMenuItemInfoW(menu, position, TRUE, &info)) return {};
  label.resize(info.cch);
  return label;
}

inline wchar_t MenuMnemonic(const std::wstring& label) {
  for (size_t i = 0; i + 1 < label.size(); ++i) {
    if (label[i] != L'&') continue;
    if (label[i + 1] == L'&') { ++i; continue; }
    return static_cast<wchar_t>(std::towlower(label[i + 1]));
  }
  return 0;
}

// The normal menu has a single outline, not an owner-drawn border inside
// Windows' nonclient menu frame. The region clips the real outer corners.
inline HRGN MenuOutlineRegion(int width, int height, int diameter) {
  if (width <= 0 || height <= 0) return nullptr;
  // GDI's rounded-region endpoint handling is not the same as a client
  // rectangle. Construct symmetric, half-open pixel spans explicitly.
  // This includes the last column/row and clips all four corners equally.
  const int radius = (std::min)({diameter / 2, width / 2, height / 2});
  if (radius <= 0) return CreateRectRgn(0, 0, width, height);
  HRGN shape = CreateRectRgn(0, radius, width, height - radius);
  HRGN strip = CreateRectRgn(0, 0, 0, 0);
  if (!shape || !strip) {
    if (shape) DeleteObject(shape);
    if (strip) DeleteObject(strip);
    return nullptr;
  }
  for (int row = 0; row < radius; ++row) {
    const double dy = radius - row - 0.5;
    const double extent = std::sqrt(radius * static_cast<double>(radius) - dy * dy);
    const int inset = (std::max)(0, static_cast<int>(std::ceil(radius - extent - 0.5)));
    if (!SetRectRgn(strip, inset, row, width - inset, row + 1) ||
        CombineRgn(shape, shape, strip, RGN_OR) == ERROR ||
        !SetRectRgn(strip, inset, height - row - 1, width - inset, height - row) ||
        CombineRgn(shape, shape, strip, RGN_OR) == ERROR) {
      DeleteObject(strip);
      DeleteObject(shape);
      return nullptr;
    }
  }
  DeleteObject(strip);
  return shape;
}

inline void PaintMenuFrame(HDC dc, int width, int height, int diameter,
                           int line, COLORREF background, COLORREF border) {
  if (width <= 2 * line || height <= 2 * line) return;
  HRGN outer = MenuOutlineRegion(width, height, diameter);
  HRGN inner = MenuOutlineRegion(width - 2 * line, height - 2 * line,
                                 (std::max)(0, diameter - 2 * line));
  if (inner) OffsetRgn(inner, line, line);
  HBRUSH edge = CreateSolidBrush(border), fill = CreateSolidBrush(background);
  if (outer && edge) FillRgn(dc, outer, edge);
  if (inner && fill) FillRgn(dc, inner, fill);
  if (fill) DeleteObject(fill);
  if (edge) DeleteObject(edge);
  if (inner) DeleteObject(inner);
  if (outer) DeleteObject(outer);
}

namespace menu_detail {

class PopupPointerPress {
 public:
  enum class Button { Left, Right };
  enum class Action { Ignore, Dismiss, Activate };

  void Press(Button button, bool outside, bool enabled) {
    button_ = button;
    outside_ = outside;
    enabled_ = enabled;
  }

  Action Release(Button button, bool outside) {
    // The notification area opens the menu on button-up. A release
    // inherited from before the popup took capture cannot dismiss it.
    if (button_ != button) return Action::Ignore;
    button_.reset();
    if (outside_ || outside) return Action::Dismiss;
    return enabled_ ? Action::Activate : Action::Ignore;
  }

 private:
  std::optional<Button> button_;
  bool outside_ = false;
  bool enabled_ = false;
};

}  // namespace menu_detail

class PopupMenuPresentation {
 public:
  PopupMenuPresentation(HMENU menu, HWND owner, POINT point, bool dark)
      : menu_(menu), owner_(owner), dpi_(MenuDpi(point)),
        palette_(NativeMenuPalette(dark)) {}
  ~PopupMenuPresentation() {
    ClosePopup();
    RestoreBitmaps();
    for (auto& item : items_)
      if (item.icon) DeleteObject(item.icon);
    if (font_) DeleteObject(font_);
    if (bold_) DeleteObject(bold_);
  }
  PopupMenuPresentation(const PopupMenuPresentation&) = delete;
  PopupMenuPresentation& operator=(const PopupMenuPresentation&) = delete;

  UINT Track(POINT point, UINT flags) {
    if (!Prepare()) return NativeTrack(point, flags);
    if (!palette_.high_contrast && owner_ && IsWindow(owner_) && !GetCapture() &&
        GetWindowThreadProcessId(owner_, nullptr) == GetCurrentThreadId()) {
      if (auto command = TrackPopup(point, flags)) return *command;
      ClosePopup();
    }
    // Accessibility/high-contrast, unsupported menus or failed activation:
    // use the unchanged system menu, with its native keyboard behavior.
    if (!InstallBitmaps()) RestoreBitmaps();
    return NativeTrack(point, flags);
  }

 private:
  static constexpr UINT kCheckPopupOwnership = WM_APP + 1;

  struct Item {
    MENUITEMINFOW original{sizeof(MENUITEMINFOW)};
    std::wstring text;
    HBITMAP icon = nullptr;
    int height = 0;
    bool separator = false;
    bool changed = false;
  };

  int Px(int n) const { return (std::max)(1, MulDiv(n, dpi_, 96)); }
  bool Enabled(int index) const {
    return index >= 0 && static_cast<size_t>(index) < items_.size() &&
           !items_[index].separator &&
           !(items_[index].original.fState & (MFS_DISABLED | MFS_GRAYED));
  }
  UINT NativeTrack(POINT point, UINT flags) const {
    if (!owner_ || !IsWindow(owner_)) return 0;
    return TrackPopupMenuEx(menu_, flags | TPM_RETURNCMD | TPM_RIGHTBUTTON |
                            TPM_NONOTIFY, point.x, point.y, owner_, nullptr);
  }
  HFONT Font(bool is_default = false) const {
    if (is_default && bold_) return bold_;
    return font_ ? font_ : reinterpret_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
  }

  bool Prepare() {
    const int count = GetMenuItemCount(menu_);
    if (count <= 0 || count > 128) return false;
    items_.resize(static_cast<size_t>(count));
    const int icon_size = (std::min)(128, Px(18));
    for (UINT i = 0; i < items_.size(); ++i) {
      auto& item = items_[i];
      item.original.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_BITMAP | MIIM_SUBMENU;
      if (!GetMenuItemInfoW(menu_, i, TRUE, &item.original) ||
          item.original.hSubMenu ||
          (item.original.fType & (MFT_OWNERDRAW | MFT_BITMAP | MFT_RADIOCHECK)) ||
          (item.original.fState & MFS_CHECKED))
        return false;
      item.separator = (item.original.fType & MFT_SEPARATOR) != 0;
      if (item.separator) continue;
      item.text = ReadMenuLabel(menu_, i);
      if (item.text.empty()) return false;
      const bool disabled = !Enabled(static_cast<int>(i));
      item.icon = CreateMenuIcon(item.original.wID, icon_size,
                                 disabled ? palette_.muted : palette_.icon);
    }
    NONCLIENTMETRICSW metrics{sizeof(metrics)};
    using SpiForDpi = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT, UINT);
    auto spi = reinterpret_cast<SpiForDpi>(GetProcAddress(
        GetModuleHandleW(L"user32.dll"), "SystemParametersInfoForDpi"));
    bool got_font = spi && spi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi_);
    if (!got_font && SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)) {
      HDC screen = GetDC(nullptr);
      const int system_dpi = screen ? GetDeviceCaps(screen, LOGPIXELSY) : 96;
      if (screen) ReleaseDC(nullptr, screen);
      if (system_dpi > 0)
        metrics.lfMenuFont.lfHeight = MulDiv(metrics.lfMenuFont.lfHeight, dpi_, system_dpi);
      got_font = true;
    }
    if (got_font) {
      font_ = CreateFontIndirectW(&metrics.lfMenuFont);
      metrics.lfMenuFont.lfWeight = FW_SEMIBOLD;
      bold_ = CreateFontIndirectW(&metrics.lfMenuFont);
    }
    return true;
  }

  bool InstallBitmaps() {
    for (UINT i = 0; i < items_.size(); ++i) {
      auto& item = items_[i];
      if (!item.icon) continue;
      MENUITEMINFOW info{sizeof(info)};
      info.fMask = MIIM_BITMAP;
      info.hbmpItem = item.icon;
      if (!SetMenuItemInfoW(menu_, i, TRUE, &info)) return false;
      item.changed = true;
    }
    return true;
  }
  void RestoreBitmaps() {
    if (!IsMenu(menu_)) return;
    for (UINT i = 0; i < items_.size(); ++i) {
      auto& item = items_[i];
      if (!item.changed) continue;
      MENUITEMINFOW info = item.original;
      info.fMask = MIIM_BITMAP;
      SetMenuItemInfoW(menu_, i, TRUE, &info);
      item.changed = false;
    }
  }

  static void Fill(HDC dc, RECT r, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    if (brush) { FillRect(dc, &r, brush); DeleteObject(brush); }
  }

  bool Measure(POINT point, RECT& work) {
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfoW(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), &monitor))
      return false;
    work = monitor.rcWork;
    HDC dc = GetDC(owner_);
    if (!dc) return false;
    content_width_ = Px(144);
    content_height_ = 0;
    for (auto& item : items_) {
      if (item.separator) {
        item.height = Px(7);
      } else {
        RECT text{};
        auto old = SelectObject(dc, Font((item.original.fState & MFS_DEFAULT) != 0));
        DrawTextW(dc, item.text.c_str(), static_cast<int>(item.text.size()), &text,
                  DT_CALCRECT | DT_SINGLELINE);
        SelectObject(dc, old);
        content_width_ = (std::max)(content_width_, static_cast<int>(text.right) + Px(44));
        item.height = (std::max)(Px(30), static_cast<int>(text.bottom) + Px(10));
      }
      content_height_ += item.height;
    }
    ReleaseDC(owner_, dc);
    // 1 DIP outline and 2 DIP breathing space; no system frame/gutter.
    line_ = Px(1);
    inset_ = line_ + Px(2);
    diameter_ = Px(8);
    width_ = content_width_ + 2 * inset_;
    height_ = content_height_ + 2 * inset_;
    return width_ <= work.right - work.left && height_ <= work.bottom - work.top;
  }

  bool CreatePopup(POINT point, UINT flags) {
    RECT work{};
    if (!Measure(point, work)) return false;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                             GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             reinterpret_cast<LPCWSTR>(&PopupProc), &module_))
      return false;
    class_name_ = L"WanxiangMenu_" + std::to_wstring(reinterpret_cast<ULONG_PTR>(this));
    WNDCLASSW wc{};
    wc.hInstance = module_;
    wc.lpfnWndProc = PopupProc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = class_name_.c_str();
    if (!RegisterClassW(&wc)) return false;
    registered_ = true;
    LONG x = point.x, y = point.y;
    if (flags & TPM_RIGHTALIGN) x -= width_;
    else if (flags & TPM_CENTERALIGN) x -= width_ / 2;
    if (flags & TPM_BOTTOMALIGN) y -= height_;
    else if (flags & TPM_VCENTERALIGN) y -= height_ / 2;
    else if (y + height_ > work.bottom && point.y - height_ >= work.top)
      y = point.y - height_;
    x = (std::clamp)(x, work.left, work.right - width_);
    y = (std::clamp)(y, work.top, work.bottom - height_);
    previous_foreground_ = GetForegroundWindow();
    previous_focus_ = GetFocus();
    popup_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
        class_name_.c_str(), L"Wanxiang context menu", WS_POPUP | WS_CLIPCHILDREN,
        x, y, width_, height_, owner_, nullptr, module_, this);
    if (!popup_) return false;
    HRGN shape = MenuOutlineRegion(width_, height_, diameter_);
    if (!shape) return false;
    if (!SetWindowRgn(popup_, shape, FALSE)) {
      DeleteObject(shape);
      return false;
    }
    // Native listbox exposes real strings, focus and selection to Windows
    // accessibility. The frame and item painting are entirely ours.
    list_ = CreateWindowExW(0, L"LISTBOX", L"Wanxiang menu",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | LBS_NOTIFY | LBS_OWNERDRAWVARIABLE |
        LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
        inset_, inset_, content_width_, content_height_, popup_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(1)), module_, nullptr);
    if (!list_) return false;
    SendMessageW(list_, WM_SETFONT, reinterpret_cast<WPARAM>(Font()), FALSE);
    for (size_t i = 0; i < items_.size(); ++i) {
      const auto& item = items_[i];
      const LRESULT index = SendMessageW(list_, LB_ADDSTRING, 0,
          reinterpret_cast<LPARAM>(item.separator ? L"" : item.text.c_str()));
      if (index != static_cast<LRESULT>(i) ||
          SendMessageW(list_, LB_SETITEMHEIGHT, i, item.height) == LB_ERR)
        return false;
    }
    RECT list_client{}, first{}, last{};
    if (!GetClientRect(list_, &list_client) ||
        SendMessageW(list_, LB_GETITEMRECT, 0, reinterpret_cast<LPARAM>(&first)) == LB_ERR ||
        SendMessageW(list_, LB_GETITEMRECT, items_.size() - 1,
                     reinterpret_cast<LPARAM>(&last)) == LB_ERR ||
        first.top != 0 || last.bottom > list_client.bottom ||
        list_client.right != content_width_)
      return false;
    return true;
  }

  std::optional<UINT> TrackPopup(POINT point, UINT flags) {
    if (!CreatePopup(point, flags)) return std::nullopt;
    ShowWindow(popup_, SW_SHOWNORMAL);
    SetForegroundWindow(popup_);
    if (!popup_ || !list_ || GetForegroundWindow() != popup_) return std::nullopt;
    SetFocus(list_);
    if (!popup_ || !list_ || GetFocus() != list_) return std::nullopt;
    SetCapture(popup_);
    if (!popup_ || GetCapture() != popup_ || GetForegroundWindow() != popup_)
      return std::nullopt;
    tracking_ = true;
    UpdateWindow(popup_);
    // Like TrackPopupMenu, run a scoped message loop. Do not swallow
    // WM_QUIT or dispatch a command until the popup has been destroyed.
    MSG message{};
    while (!done_ && popup_ && IsWindow(owner_)) {
      const BOOL status = GetMessageW(&message, nullptr, 0, 0);
      if (status <= 0) {
        if (status == 0) PostQuitMessage(static_cast<int>(message.wParam));
        break;
      }
      if ((message.hwnd == popup_ || message.hwnd == list_) &&
          (done_ || HandleInput(message.message, message.wParam, message.pt)))
        continue;
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
    const UINT command = command_;
    ClosePopup();
    return command;
  }

  void ClosePopup() {
    const HWND popup = popup_;
    const bool restore_foreground = popup && GetForegroundWindow() == popup;
    tracking_ = false;
    if (popup && GetCapture() == popup) ReleaseCapture();
    if (popup && IsWindow(popup)) DestroyWindow(popup);
    popup_ = list_ = nullptr;
    if (restore_foreground && previous_foreground_ && IsWindow(previous_foreground_)) {
      SetForegroundWindow(previous_foreground_);
      if (previous_focus_ && IsWindow(previous_focus_) &&
          GetWindowThreadProcessId(previous_focus_, nullptr) == GetCurrentThreadId() &&
          GetAncestor(previous_focus_, GA_ROOT) == GetForegroundWindow())
        SetFocus(previous_focus_);
    }
    if (registered_) UnregisterClassW(class_name_.c_str(), module_);
    registered_ = false;
  }

  void Select(int index) {
    if (!Enabled(index)) index = -1;
    if (!list_ || index == selected_) return;
    selected_ = index;
    SendMessageW(list_, LB_SETCURSEL, static_cast<WPARAM>(index), 0);
    if (index < 0) InvalidateRect(list_, nullptr, FALSE);
  }
  void Step(int direction, bool from_edge = false) {
    const int count = static_cast<int>(items_.size());
    if (!count) return;
    int index = selected_;
    if (from_edge || index < 0)
      index = direction > 0 ? -1 : count;
    for (int i = 0; i < count; ++i) {
      index = (index + direction + count) % count;
      if (Enabled(index)) { Select(index); return; }
    }
  }
  int Hit(POINT point) const {
    if (!list_) return -1;
    RECT rect{};
    if (!ScreenToClient(list_, &point) ||
        !GetClientRect(list_, &rect) || !PtInRect(&rect, point)) return -1;
    const auto result = SendMessageW(list_, LB_ITEMFROMPOINT, 0,
                                    MAKELPARAM(point.x, point.y));
    if (HIWORD(result)) return -1;
    const int index = LOWORD(result);
    RECT row{};
    if (SendMessageW(list_, LB_GETITEMRECT, index, reinterpret_cast<LPARAM>(&row)) == LB_ERR ||
        !PtInRect(&row, point)) return -1;
    return index;
  }
  void Choose(int index) {
    if (!Enabled(index)) return;
    command_ = items_[index].original.wID;
    done_ = true;
  }

  bool HandleInput(UINT message, WPARAM w, POINT point) {
    using Button = menu_detail::PopupPointerPress::Button;
    using Action = menu_detail::PopupPointerPress::Action;
    switch (message) {
      case WM_MOUSEMOVE: Select(Hit(point)); return true;
      case WM_LBUTTONDOWN:
      case WM_RBUTTONDOWN: {
        const int index = Hit(point);
        pointer_.Press(message == WM_LBUTTONDOWN ? Button::Left : Button::Right,
                       index < 0, Enabled(index));
        Select(index);
        return true;
      }
      case WM_LBUTTONUP:
      case WM_RBUTTONUP: {
        const int index = Hit(point);
        const auto action = pointer_.Release(
            message == WM_LBUTTONUP ? Button::Left : Button::Right, index < 0);
        if (action == Action::Dismiss) done_ = true;
        if (action == Action::Activate) Choose(index);
        return true;
      }
      case WM_MBUTTONDOWN:
      case WM_XBUTTONDOWN: done_ = true; return true;
      case WM_MOUSEWHEEL: Step(GET_WHEEL_DELTA_WPARAM(w) < 0 ? 1 : -1); return true;
      case WM_CONTEXTMENU: return true;
      case WM_KEYDOWN:
      case WM_SYSKEYDOWN:
        switch (w) {
          case VK_ESCAPE: case VK_TAB: done_ = true; return true;
          case VK_UP: Step(-1); return true;
          case VK_DOWN: Step(1); return true;
          case VK_HOME: Step(1, true); return true;
          case VK_END: Step(-1, true); return true;
          case VK_RETURN: case VK_SPACE: Choose(selected_); return true;
          case VK_LEFT: case VK_RIGHT: return true;
        }
        // Translate other keys to WM_CHAR/WM_SYSCHAR for mnemonics.
        return false;
      case WM_CHAR:
      case WM_SYSCHAR: {
        const auto key = static_cast<wchar_t>(std::towlower(static_cast<wchar_t>(w)));
        for (int i = 0; key && i < static_cast<int>(items_.size()); ++i)
          if (Enabled(i) && MenuMnemonic(items_[i].text) == key) { Choose(i); break; }
        return true;
      }
    }
    return false;
  }

  void Draw(const DRAWITEMSTRUCT& draw) const {
    if (draw.itemID >= items_.size()) return;
    const auto& item = items_[draw.itemID];
    HDC dc = draw.hDC;
    RECT r = draw.rcItem;
    const int saved = SaveDC(dc);
    if (!saved) return;
    IntersectClipRect(dc, r.left, r.top, r.right, r.bottom);
    Fill(dc, r, palette_.background);
    if (item.separator) {
      const LONG y = (r.top + r.bottom) / 2;
      Fill(dc, {r.left + Px(32), y, r.right - Px(8), y + 1}, palette_.separator);
    } else {
      const bool disabled = !Enabled(static_cast<int>(draw.itemID));
      if ((draw.itemState & ODS_SELECTED) && !disabled) {
        RECT highlight{r.left + Px(1), r.top + Px(1), r.right - Px(1), r.bottom - Px(1)};
        HBRUSH brush = CreateSolidBrush(palette_.selected);
        if (brush) {
          auto old_brush = SelectObject(dc, brush);
          auto old_pen = SelectObject(dc, GetStockObject(NULL_PEN));
          RoundRect(dc, highlight.left, highlight.top, highlight.right, highlight.bottom,
                    Px(8), Px(8));
          SelectObject(dc, old_pen);
          SelectObject(dc, old_brush);
          DeleteObject(brush);
        }
      }
      const int size = (std::min)(128, Px(18));
      if (item.icon) {
        HDC source = CreateCompatibleDC(dc);
        if (source) {
          auto old = SelectObject(source, item.icon);
          BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
          AlphaBlend(dc, r.left + Px(8), (r.top + r.bottom - size) / 2, size, size,
                     source, 0, 0, size, size, blend);
          SelectObject(source, old);
          DeleteDC(source);
        }
      }
      RECT text{r.left + Px(32), r.top, r.right - Px(8), r.bottom};
      SelectObject(dc, Font((item.original.fState & MFS_DEFAULT) != 0));
      SetTextColor(dc, disabled ? palette_.muted : palette_.text);
      SetBkMode(dc, TRANSPARENT);
      DrawTextW(dc, item.text.c_str(), static_cast<int>(item.text.size()), &text,
                DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    }
    // No per-row outline: only PaintMenuFrame owns the gray perimeter.
    RestoreDC(dc, saved);
  }

  static LRESULT CALLBACK PopupProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    auto* self = reinterpret_cast<PopupMenuPresentation*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
      self = static_cast<PopupMenuPresentation*>(
          reinterpret_cast<const CREATESTRUCTW*>(l)->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self) return DefWindowProcW(hwnd, message, w, l);
    switch (message) {
      case WM_ERASEBKGND: return TRUE;
      case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(hwnd, &paint);
        PaintMenuFrame(dc, self->width_, self->height_, self->diameter_, self->line_,
                       self->palette_.background, self->palette_.border);
        EndPaint(hwnd, &paint);
        return 0;
      }
      case WM_MEASUREITEM: {
        auto* measure = reinterpret_cast<MEASUREITEMSTRUCT*>(l);
        if (measure && measure->CtlType == ODT_LISTBOX) {
          measure->itemHeight = measure->itemID < self->items_.size() ?
              self->items_[measure->itemID].height : self->Px(30);
          return TRUE;
        }
        break;
      }
      case WM_DRAWITEM: {
        auto* draw = reinterpret_cast<DRAWITEMSTRUCT*>(l);
        if (draw && draw->CtlType == ODT_LISTBOX) {
          self->Draw(*draw);
          return TRUE;
        }
        break;
      }
      case WM_COMMAND:
        if (reinterpret_cast<HWND>(l) == self->list_) {
          const int index = static_cast<int>(SendMessageW(self->list_, LB_GETCURSEL, 0, 0));
          if (HIWORD(w) == LBN_SELCHANGE) {
            self->selected_ = index;
            if (index >= 0 && !self->Enabled(index)) self->Select(-1);
          } else if (HIWORD(w) == LBN_DBLCLK) {
            self->Choose(index);
          }
          return 0;
        }
        break;
      case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE && self->tracking_)
          PostMessageW(hwnd, kCheckPopupOwnership, 0, 0);
        break;
      case WM_CAPTURECHANGED:
        if (self->tracking_ && reinterpret_cast<HWND>(l) != hwnd)
          PostMessageW(hwnd, kCheckPopupOwnership, 0, 0);
        return 0;
      case kCheckPopupOwnership:
        // Check after Windows finishes transferring focus or capture.
        if (self->tracking_ &&
            (GetForegroundWindow() != hwnd || GetCapture() != hwnd))
          self->done_ = true;
        return 0;
      case WM_CANCELMODE:
        if (!self->tracking_) return 0;
        [[fallthrough]];
      case WM_CLOSE:
        self->done_ = true;
        PostMessageW(hwnd, WM_NULL, 0, 0);  // Wake a waiting GetMessage.
        return 0;
      case WM_NCDESTROY:
        self->popup_ = self->list_ = nullptr;
        self->done_ = true;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        break;
    }
    return DefWindowProcW(hwnd, message, w, l);
  }

  HMENU menu_;
  HWND owner_;
  UINT dpi_;
  MenuPalette palette_;
  HFONT font_ = nullptr, bold_ = nullptr;
  std::vector<Item> items_;
  HINSTANCE module_ = nullptr;
  std::wstring class_name_;
  HWND popup_ = nullptr, list_ = nullptr;
  HWND previous_foreground_ = nullptr, previous_focus_ = nullptr;
  int width_ = 0, height_ = 0, content_width_ = 0, content_height_ = 0;
  int line_ = 1, inset_ = 3, diameter_ = 8, selected_ = -1;
  UINT command_ = 0;
  menu_detail::PopupPointerPress pointer_;
  bool registered_ = false, tracking_ = false, done_ = false;
};

inline UINT TrackWanxiangPopupMenu(HMENU menu, HWND owner, POINT point,
                                   bool dark, UINT flags = 0) {
  if (!menu || !owner) return 0;
  // Ignore reentrant notifications while this thread is tracking a menu.
  static thread_local bool tracking = false;
  if (tracking) return 0;
  struct TrackingScope {
    bool& flag;
    explicit TrackingScope(bool& flag) : flag(flag) { flag = true; }
    ~TrackingScope() { flag = false; }
  } scope(tracking);
  try {
    PopupMenuPresentation presentation(menu, owner, point, dark);
    return presentation.Track(point, flags);
  } catch (...) {
    // Allocation or drawing setup failure must never remove the input menu.
    return TrackPopupMenuEx(menu, flags | TPM_RETURNCMD | TPM_RIGHTBUTTON |
                           TPM_NONOTIFY, point.x, point.y, owner, nullptr);
  }
}

}  // namespace weasel
