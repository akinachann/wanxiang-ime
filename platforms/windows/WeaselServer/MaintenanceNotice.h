#pragma once

#include <WanxiangMaintenance.h>
#include <WanxiangMenu.h>
#include <WanxiangSyncResult.h>
#include <optional>
#include <string>
#include <functional>
#pragma comment(lib, "advapi32.lib")

namespace weasel {

// One small, non-activating notification per server. The real maintenance
// owner posts transitions; the timer only animates an indeterminate bar
// and dismisses a terminal result. It never invents a progress percentage.
class MaintenanceNotice {
 public:
  ~MaintenanceNotice() { Destroy(); }
  MaintenanceNotice() = default;
  MaintenanceNotice(const MaintenanceNotice&) = delete;
  MaintenanceNotice& operator=(const MaintenanceNotice&) = delete;

  bool Create() {
    if (window_) return true;
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = WindowProc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kMaintenanceNoticeClass;
    if (!registered_) {
      if (!RegisterClassW(&wc)) return false;
      registered_ = true;
    }
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE |
                                 WS_EX_LAYERED | WS_EX_TRANSPARENT,
        kMaintenanceNoticeClass, L"Wanxiang maintenance", WS_POPUP,
        0, 0, 1, 1, nullptr, nullptr, wc.hInstance, this);
    if (window_) SetLayeredWindowAttributes(window_, 0, 255, LWA_ALPHA);
    return window_ != nullptr;
  }
  void Destroy() {
    if (window_) DestroyWindow(window_);
    window_ = nullptr;
    if (launch_) CloseHandle(launch_);
    launch_ = nullptr;
    if (registered_) UnregisterClassW(kMaintenanceNoticeClass, GetModuleHandleW(nullptr));
    registered_ = false;
    ReleaseVisuals();
    sync_result_.Destroy();
    active_ = awaiting_ = false;
    scheduled_sync_ = false;
    startup_needed_ = {};
    owner_ = 0;
  }

  bool Busy() const {
    return active_ || awaiting_ || MaintenanceOperationActive() ||
           (launch_ && !launch_terminal_ && WaitForSingleObject(launch_, 0) == WAIT_TIMEOUT);
  }

  // A WebDAV transfer can run between two short Rime maintenance sessions.
  // Reuse the display without taking ownership of ordinary maintenance.
  void SetScheduledSyncPhase(std::optional<MaintenancePhase> phase) {
    if (!phase) {
      if (scheduled_sync_ && phase_ == MaintenancePhase::Working && window_) {
        scheduled_sync_ = false;
        ShowWindow(window_, SW_HIDE);
        if (!startup_needed_ && !launch_) KillTimer(window_, kTimer);
      }
      return;
    }
    if (active_ || awaiting_ || sync_result_.Visible() ||
        (window_ && IsWindowVisible(window_) && !scheduled_sync_))
      return;
    Show(MaintenanceKind::Sync, *phase, true);
  }

  // Called only on the server's message thread. A pending launch is also
  // reserved, so fast double clicks do not spawn extra deployer processes.
  // Retry only admission races (another maintenance or the settings
  // window still opening). Once a real deployment begins, let its result
  // stand; a failing compiler must not trigger an endless rebuild loop.
  void ScheduleStartupDeployment(std::wstring executable, std::function<bool()> needed) {
    if (!Create()) return;
    startup_executable_ = std::move(executable);
    startup_needed_ = std::move(needed);
    startup_retry_ = GetTickCount64();
    SetTimer(window_, kTimer, 80, nullptr);
  }

  bool Launch(const std::wstring& executable, MaintenanceKind kind,
              bool startup = false) {
    if (Busy()) return false;
    if (!ValidMaintenanceKind(kind)) return false;
    const bool can_notify = Create();
    std::wstring command = L"\"" + executable + L"\" " +
        (startup ? L"/startup-deploy" :
         kind == MaintenanceKind::Deploy ? L"/deploy-menu" : L"/sync-menu");
    STARTUPINFOW startup_info{sizeof(startup_info)};
    PROCESS_INFORMATION info{};
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &startup_info, &info)) {
      Show(kind, MaintenancePhase::Failure);
      return false;
    }
    CloseHandle(info.hThread);
    if (launch_) CloseHandle(launch_);
    launch_ = info.hProcess;
    launch_startup_ = startup;
    launch_terminal_ = false;
    awaiting_ = can_notify;
    launch_finished_ = 0;
    if (can_notify) Show(kind, MaintenancePhase::Preparing);
    return true;
  }

  void Accept(MaintenanceKind kind, MaintenancePhase phase, DWORD owner) {
    if (!ValidMaintenanceKind(kind) || !owner) return;
    if (phase == MaintenancePhase::Rejected) {
      // A refused duplicate must not replace the running task's notice.
      if (active_ || MaintenanceOperationActive()) return;
      awaiting_ = false;
      Show(kind, phase);
      return;
    }
    if (phase == MaintenancePhase::Preparing) {
      if (active_ && (owner_ != owner || kind_ != kind)) return;
      // Any actual deployment (manual or automatic) owns this attempt.
      if (kind == MaintenanceKind::Deploy) startup_needed_ = {};
      owner_ = owner;
      active_ = true;
      awaiting_ = false;
      missing_since_ = 0;
    } else if (!active_ || kind != kind_ || owner != owner_) {
      // Never let a stale completion dismiss another operation.
      return;
    }
    if (TerminalMaintenancePhase(phase)) {
      active_ = awaiting_ = false;
      launch_terminal_ = true;
      owner_ = 0;
    }
    // A sent result may arrive before the queued maintenance transitions.
    // Never hide the independent result on a Preparing edge.
    if (kind == MaintenanceKind::Sync && phase == MaintenancePhase::Success &&
        sync_result_.Visible()) {
      phase_ = phase;
      shown_ = GetTickCount64();
      ShowWindow(window_, SW_HIDE);
      return;
    }
    Show(kind, phase);
  }

 private:
  static constexpr UINT_PTR kTimer = 1;
  HWND window_ = nullptr;
  HANDLE launch_ = nullptr;
  bool registered_ = false, active_ = false, awaiting_ = false, launch_terminal_ = false;
  bool launch_startup_ = false;
  bool scheduled_sync_ = false;
  std::wstring startup_executable_;
  std::function<bool()> startup_needed_;
  ULONGLONG startup_retry_ = 0;
  SyncResultNotice sync_result_;
  DWORD owner_ = 0;
  MaintenanceKind kind_ = MaintenanceKind::None;
  MaintenancePhase phase_ = MaintenancePhase::Preparing;
  ULONGLONG shown_ = 0, missing_since_ = 0, launch_finished_ = 0;
  UINT dpi_ = 96;
  int width_ = 0, height_ = 0;
  HMONITOR monitor_ = nullptr;
  MenuPalette palette_{};
  COLORREF accent_ = ChromeGray(55);
  HBITMAP icon_ = nullptr;
  HFONT title_font_ = nullptr, detail_font_ = nullptr;

  int Px(int value) const { return (std::max)(1, MulDiv(value, dpi_, 96)); }
  bool ShowingProgress() const {
    return active_ || awaiting_ || (scheduled_sync_ && phase_ == MaintenancePhase::Working);
  }

  const wchar_t* Title() const {
    if (scheduled_sync_) {
      if (phase_ == MaintenancePhase::Success) return L"定时同步完成";
      if (phase_ == MaintenancePhase::Failure) return L"定时同步失败";
      return L"定时同步中";
    }
    if (phase_ == MaintenancePhase::Rejected)
      return L"暂不能执行";
    if (kind_ == MaintenanceKind::Sync) {
      if (phase_ == MaintenancePhase::Success) return L"同步完成";
      if (phase_ == MaintenancePhase::Failure) return L"同步失败";
      return L"正在同步用户词典";
    }
    if (phase_ == MaintenancePhase::Partial) return L"部分方案部署成功";
    if (phase_ == MaintenancePhase::Success) return L"部署完成";
    if (phase_ == MaintenancePhase::Failure) return L"部署失败";
    return L"正在部署万象拼音";
  }
  const wchar_t* Detail() const {
    if (scheduled_sync_)
      return phase_ == MaintenancePhase::Failure ? L"可在 WebDAV 设置中重试" : L"WebDAV 用户词库";
    switch (phase_) {
      case MaintenancePhase::Preparing: return L"准备数据与维护环境…";
      case MaintenancePhase::Working:
        return kind_ == MaintenanceKind::Sync ? L"正在同步用户词典…" : L"正在编译方案资源…";
      case MaintenancePhase::Frontend: return L"正在更新前端配置…";
      case MaintenancePhase::Resuming: return L"正在恢复输入服务…";
      case MaintenancePhase::Success: return L"输入服务已恢复";
      case MaintenancePhase::Partial: return L"仅启用成功方案，请修复后重新部署";
      case MaintenancePhase::Failure: return L"请查看日志后重试";
      case MaintenancePhase::Rejected: return L"请先完成部署、保存设置或等待当前操作结束";
    }
    return L"";
  }

  void Show(MaintenanceKind kind, MaintenancePhase phase, bool scheduled_sync = false) {
    if (!window_ && !Create()) return;
    const bool was_visible = IsWindowVisible(window_) != FALSE;
    kind_ = kind;
    phase_ = phase;
    scheduled_sync_ = scheduled_sync;
    shown_ = GetTickCount64();
    if (!was_visible || phase == MaintenancePhase::Preparing || !monitor_) {
      POINT point{};
      GetCursorPos(&point);
      monitor_ = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
      dpi_ = MenuDpi(point);
    }
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(monitor_, &info)) {
      SystemParametersInfoW(SPI_GETWORKAREA, 0, &info.rcWork, 0);
    }
    width_ = Px(kMaintenanceNoticeWidthDip);
    height_ = Px(kMaintenanceNoticeHeightDip);
    PrepareVisuals();
    HRGN shape = MenuOutlineRegion(width_, height_, Px(12));
    if (shape && !SetWindowRgn(window_, shape, FALSE)) DeleteObject(shape);
    SetWindowPos(window_, HWND_TOPMOST,
        info.rcWork.right - width_ - Px(12),
        info.rcWork.bottom - height_ - Px(12), width_, height_,
        SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SetTimer(window_, kTimer, 80, nullptr);
    InvalidateRect(window_, nullptr, FALSE);
  }

  void Tick() {
    const auto now = GetTickCount64();
    if (launch_ && WaitForSingleObject(launch_, 0) == WAIT_OBJECT_0) {
      DWORD result = 1;
      GetExitCodeProcess(launch_, &result);
      CloseHandle(launch_);
      launch_ = nullptr;
      if (awaiting_) {
        if (launch_startup_ && result == kStartupDeploymentDeferred && startup_needed_) {
          awaiting_ = false;
          launch_terminal_ = true;
          ShowWindow(window_, SW_HIDE);
          startup_retry_ = now + 1500;
        } else if (result != 0) {
          if (launch_startup_) startup_needed_ = {};
          awaiting_ = false;
          if (!active_) Show(kind_, MaintenanceOperationActive() ?
              MaintenancePhase::Rejected : MaintenancePhase::Failure);
        } else {
          // An existing settings owner can accept a request and keep working
          // after the short-lived launching process exits.
          launch_finished_ = now;
        }
      }
    }
    if (awaiting_ && launch_finished_ && now - launch_finished_ > 2000 &&
        !MaintenanceOperationActive()) {
      awaiting_ = false;
      if (launch_startup_) startup_needed_ = {};
      Show(kind_, MaintenancePhase::Failure);
    }
    if (active_) {
      if (MaintenanceOperationActive()) missing_since_ = 0;
      else if (!missing_since_) missing_since_ = now;
      else if (now - missing_since_ > 1500) {
        // The worker died without posting a final result; never leave a
        // permanently busy notification or report that as success.
        active_ = false;
        owner_ = 0;
        Show(kind_, MaintenancePhase::Failure);
      }
    }
    if (startup_needed_) {
      if (!startup_needed_()) {
        startup_needed_ = {};
        if (launch_startup_ && awaiting_ && !active_) {
          awaiting_ = false;
          ShowWindow(window_, SW_HIDE);
        }
      } else if (now >= startup_retry_ && !Busy()) {
        startup_retry_ = now + 1500;
        if (!Launch(startup_executable_, MaintenanceKind::Deploy, true))
          startup_needed_ = {};
        return;
      }
    }
    if (!active_ && !awaiting_ && TerminalMaintenancePhase(phase_) &&
        now - shown_ >= (phase_ == MaintenancePhase::Success ? 2800 : 5000)) {
      ShowWindow(window_, SW_HIDE);
      if (!startup_needed_) KillTimer(window_, kTimer);
    } else if (ShowingProgress()) {
      InvalidateRect(window_, nullptr, FALSE);
    } else if (!startup_needed_ && !launch_ && !IsWindowVisible(window_)) {
      KillTimer(window_, kTimer);
    }
  }

  static void Fill(HDC dc, RECT rect, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    if (brush) { FillRect(dc, &rect, brush); DeleteObject(brush); }
  }
  void ReleaseVisuals() {
    if (icon_) DeleteObject(icon_);
    if (title_font_) DeleteObject(title_font_);
    if (detail_font_) DeleteObject(detail_font_);
    icon_ = nullptr;
    title_font_ = detail_font_ = nullptr;
  }

  void PrepareVisuals() {
    ReleaseVisuals();
    palette_ = NativeMenuPalette(IsSystemDark());
    // The explicit success/failure title distinguishes terminal phases.
    accent_ = palette_.icon;
    icon_ = CreateMenuIcon(kind_ == MaintenanceKind::Sync ? ID_WEASELTRAY_SYNC :
                           ID_WEASELTRAY_DEPLOY, Px(22), accent_);
    title_font_ = CreateFontW(-Px(14), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH, L"Microsoft YaHei UI");
    detail_font_ = CreateFontW(-Px(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH, L"Microsoft YaHei UI");
  }

  void Paint(HDC dc) {
    // Cache fonts and icons for the current stage; only the bar animates.
    HDC buffer = CreateCompatibleDC(dc);
    HBITMAP bitmap = buffer ? CreateCompatibleBitmap(dc, width_, height_) : nullptr;
    HGDIOBJ previous = bitmap ? SelectObject(buffer, bitmap) : nullptr;
    HDC target = bitmap && previous ? buffer : dc;
    const auto& palette = palette_;
    const auto accent = accent_;
    PaintMenuFrame(target, width_, height_, Px(12), Px(1), palette.background, palette.border);
    const int icon_size = Px(22);
    if (icon_) {
      HDC source = CreateCompatibleDC(target);
      if (source) {
        auto old = SelectObject(source, icon_);
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        AlphaBlend(target, Px(12), Px(13), icon_size, icon_size,
                   source, 0, 0, icon_size, icon_size, blend);
        SelectObject(source, old);
        DeleteDC(source);
      }
    }
    auto old_font = SelectObject(target, title_font_ ? title_font_ : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(target, TRANSPARENT);
    SetTextColor(target, palette.text);
    RECT a{Px(43), Px(8), width_ - Px(10), Px(30)};
    DrawTextW(target, Title(), -1, &a, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (detail_font_) SelectObject(target, detail_font_);
    SetTextColor(target, palette.muted);
    RECT b{Px(43), Px(30), width_ - Px(10), Px(49)};
    DrawTextW(target, Detail(), -1, &b, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(target, old_font);
    const int left = Px(12), right = width_ - Px(12);
    const int top = height_ - Px(8), bottom = top + Px(3);
    if (ShowingProgress()) {
      Fill(target, {left, top, right, bottom}, palette.separator);
      const int length = (std::max)(Px(12), (right - left) / 4);
      const int travel = (std::max)(1, right - left - length);
      const auto tick = static_cast<int>((GetTickCount64() / 8) % (2 * travel));
      const int x = left + (tick <= travel ? tick : 2 * travel - tick);
      Fill(target, {x, top, x + length, bottom}, accent);
    } else if (phase_ == MaintenancePhase::Success) {
      Fill(target, {left, top, right, bottom}, accent);
    }
    if (target == buffer) {
      BitBlt(dc, 0, 0, width_, height_, buffer, 0, 0, SRCCOPY);
      SelectObject(buffer, previous);
    }
    if (bitmap) DeleteObject(bitmap);
    if (buffer) DeleteDC(buffer);
  }

  static bool IsSystemDark() {
    DWORD light = 1, size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return !light;
  }
  static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM w, LPARAM l) {
    auto* self = reinterpret_cast<MaintenanceNotice*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
      self = static_cast<MaintenanceNotice*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
      SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self) return DefWindowProcW(window, message, w, l);
    switch (message) {
      case WM_COPYDATA: {
        const auto* data = reinterpret_cast<const COPYDATASTRUCT*>(l);
        auto path = DecodeSyncCompletion(data);
        if (!path || !self->sync_result_.Show(*path)) return FALSE;
        if (self->kind_ == MaintenanceKind::Sync) {
          self->scheduled_sync_ = false;
          ShowWindow(window, SW_HIDE);
        }
        return TRUE;
      }
      case kMaintenanceNoticeMessage: {
        MaintenanceKind kind;
        MaintenancePhase phase;
        if (DecodeMaintenanceNotice(w, kind, phase))
          self->Accept(kind, phase, static_cast<DWORD>(l));
        return 0;
      }
      case WM_SETTINGCHANGE:
      case WM_THEMECHANGED:
      case WM_SYSCOLORCHANGE:
        if (IsWindowVisible(window)) {
          self->PrepareVisuals();
          InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
      case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
      case WM_NCHITTEST: return HTTRANSPARENT;
      case WM_ERASEBKGND: return 1;
      case WM_TIMER:
        if (w == kTimer) self->Tick();
        return 0;
      case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window, &ps);
        if (self->width_ && self->height_) self->Paint(dc);
        EndPaint(window, &ps);
        return 0;
      }
      case WM_NCDESTROY:
        self->window_ = nullptr;
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        break;
    }
    return DefWindowProcW(window, message, w, l);
  }
};
}  // namespace weasel
