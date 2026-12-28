#pragma once
#include <windows.h>
#include <commctrl.h>
#include <algorithm>
#include <functional>
#include <utility>
#include <cstdlib>

namespace weasel::font_preview {

// The two native list boxes keep keyboard navigation and their own scrollbars.
// Capture only a press on a real row. Releasing outside cancels the operation.
class FontListDrag {
 public:
  using Action = std::function<void(HWND, int, int)>;
  void Attach(HWND available, HWND ordered, Action action) {
    available_ = available;
    ordered_ = ordered;
    action_ = std::move(action);
    for (auto list : {available, ordered})
      SetWindowSubclass(list, Proc, 1, reinterpret_cast<DWORD_PTR>(this));
  }
  int Gap() const { return gap_; }

 private:
  HWND available_ = nullptr, ordered_ = nullptr, source_ = nullptr;
  POINT down_{};
  int row_ = -1, gap_ = -1;
  bool dragging_ = false;
  ULONGLONG last_scroll_ = 0;
  Action action_;

  void Mark(int gap) {
    if (gap_ == gap) return;
    gap_ = gap;
    if (ordered_) InvalidateRect(ordered_, nullptr, FALSE);
  }
  void Cancel() {
    HWND source = source_;
    source_ = nullptr;
    dragging_ = false;
    Mark(-1);
    if (source && GetCapture() == source) ReleaseCapture();
  }
  int DropGap(POINT pt, bool scroll) {
    RECT box{};
    if (!GetClientRect(ordered_, &box) || !PtInRect(&box, pt)) return -1;
    const int height = static_cast<int>(SendMessageW(ordered_, LB_GETITEMHEIGHT, 0, 0));
    if (height <= 0) return -1;
    int top = static_cast<int>(SendMessageW(ordered_, LB_GETTOPINDEX, 0, 0));
    const int count = static_cast<int>(SendMessageW(ordered_, LB_GETCOUNT, 0, 0));
    if (scroll && GetTickCount64() - last_scroll_ >= 110) {
      int step = pt.y < height / 3 ? -1 : pt.y > box.bottom - height / 3 ? 1 : 0;
      if (step && top + step >= 0 && top + step < count) {
        last_scroll_ = GetTickCount64();
        SendMessageW(ordered_, LB_SETTOPINDEX, top + step, 0);
        top = static_cast<int>(SendMessageW(ordered_, LB_GETTOPINDEX, 0, 0));
      }
    }
    return (std::min)(count, top + (static_cast<int>(pt.y) + height / 2) / height);
  }
  static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l,
                               UINT_PTR id, DWORD_PTR data) {
    auto& self = *reinterpret_cast<FontListDrag*>(data);
    if (msg == WM_NCDESTROY) {
      self.Cancel();
      if (self.ordered_ == hwnd) self.ordered_ = nullptr;
      if (self.available_ == hwnd) self.available_ = nullptr;
      RemoveWindowSubclass(hwnd, Proc, id);
    } else if (msg == WM_KEYDOWN && w == VK_ESCAPE && self.source_) {
      self.Cancel();
      return 0;
    } else if (msg == WM_KEYDOWN && !self.source_ &&
               ((hwnd == self.available_ && w == VK_SPACE) ||
                (hwnd == self.ordered_ && w == VK_DELETE))) {
      const int row = static_cast<int>(SendMessageW(hwnd, LB_GETCURSEL, 0, 0));
      if (row >= 0 && !(l & (1L << 30))) self.action_(hwnd, row, -1);
      return 0;
    } else if (msg == WM_CHAR && w == VK_SPACE && hwnd == self.available_) {
      return 0;
    } else if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
      const auto hit = SendMessageW(hwnd, LB_ITEMFROMPOINT, 0, l);
      RECT item{};
      if (HIWORD(hit) || SendMessageW(hwnd, LB_GETITEMRECT, LOWORD(hit),
          reinterpret_cast<LPARAM>(&item)) == LB_ERR) return 0;
      POINT pt{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))};
      if (!PtInRect(&item, pt)) return 0;
      SetFocus(hwnd);
      SendMessageW(hwnd, LB_SETCURSEL, LOWORD(hit), 0);
      SetCapture(hwnd);
      if (GetCapture() == hwnd) {
        self.source_ = hwnd;
        self.row_ = LOWORD(hit);
        self.down_ = pt;
      }
      return 0;
    } else if (self.source_ == hwnd) {
      if (msg == WM_CANCELMODE || msg == WM_CAPTURECHANGED) {
        self.Cancel();
      } else if (msg == WM_MOUSEMOVE || msg == WM_LBUTTONUP) {
        POINT pt{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))};
        if (std::abs(pt.x - self.down_.x) >= GetSystemMetrics(SM_CXDRAG) ||
            std::abs(pt.y - self.down_.y) >= GetSystemMetrics(SM_CYDRAG))
          self.dragging_ = true;
        const bool drag = self.dragging_;
        MapWindowPoints(hwnd, self.ordered_, &pt, 1);
        const int gap = drag ? self.DropGap(pt, msg == WM_MOUSEMOVE) : -1;
        if (msg == WM_MOUSEMOVE) {
          self.Mark(gap);
          if (drag) SetCursor(LoadCursorW(nullptr, gap < 0 ? MAKEINTRESOURCEW(32648) : MAKEINTRESOURCEW(32649)));
        } else {
          self.Cancel();
          if (gap >= 0 || (!drag && hwnd == self.available_))
            self.action_(hwnd, self.row_, gap);
        }
        return 0;
      }
    }
    return DefSubclassProc(hwnd, msg, w, l);
  }
};
}  // namespace weasel::font_preview
