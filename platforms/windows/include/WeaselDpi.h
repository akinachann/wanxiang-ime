#pragma once

#include <windows.h>

namespace weasel {

struct User32DpiApi {
  using SetThreadContext =
      DPI_AWARENESS_CONTEXT(WINAPI*)(DPI_AWARENESS_CONTEXT);
  using GetThreadContext = DPI_AWARENESS_CONTEXT(WINAPI*)();
  using GetWindowContext = DPI_AWARENESS_CONTEXT(WINAPI*)(HWND);
  using GetAwareness = DPI_AWARENESS(WINAPI*)(DPI_AWARENESS_CONTEXT);
  using CompareContexts = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT,
                                        DPI_AWARENESS_CONTEXT);
  using ToPhysicalPoint = BOOL(WINAPI*)(HWND, LPPOINT);

  SetThreadContext set_thread_context;
  GetThreadContext get_thread_context;
  GetWindowContext get_window_context;
  GetAwareness get_awareness;
  CompareContexts compare_contexts;
  ToPhysicalPoint to_physical_point;
};

inline const User32DpiApi& GetUser32DpiApi() {
  static const auto user32 = GetModuleHandleW(L"user32.dll");
  static const User32DpiApi api{
      reinterpret_cast<User32DpiApi::SetThreadContext>(
          GetProcAddress(user32, "SetThreadDpiAwarenessContext")),
      reinterpret_cast<User32DpiApi::GetThreadContext>(
          GetProcAddress(user32, "GetThreadDpiAwarenessContext")),
      reinterpret_cast<User32DpiApi::GetWindowContext>(
          GetProcAddress(user32, "GetWindowDpiAwarenessContext")),
      reinterpret_cast<User32DpiApi::GetAwareness>(
          GetProcAddress(user32, "GetAwarenessFromDpiAwarenessContext")),
      reinterpret_cast<User32DpiApi::CompareContexts>(
          GetProcAddress(user32, "AreDpiAwarenessContextsEqual")),
      reinterpret_cast<User32DpiApi::ToPhysicalPoint>(
          GetProcAddress(user32, "LogicalToPhysicalPointForPerMonitorDPI"))};
  return api;
}

class ThreadDpiAwarenessScope {
 public:
  explicit ThreadDpiAwarenessScope(
      DPI_AWARENESS_CONTEXT context =
          DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) {
    if (const auto set = GetUser32DpiApi().set_thread_context; set && context)
      previous_ = set(context);
  }

  ~ThreadDpiAwarenessScope() {
    if (previous_)
      GetUser32DpiApi().set_thread_context(previous_);
  }

  ThreadDpiAwarenessScope(const ThreadDpiAwarenessScope&) = delete;
  ThreadDpiAwarenessScope& operator=(const ThreadDpiAwarenessScope&) = delete;

  bool active() const { return previous_ != nullptr; }

 private:
  DPI_AWARENESS_CONTEXT previous_ = nullptr;
};

inline bool IsRectOnOneMonitor(const RECT& rect) {
  if (rect.right <= rect.left || rect.bottom <= rect.top)
    return false;
  const auto monitor =
      MonitorFromPoint({rect.left, rect.top}, MONITOR_DEFAULTTONULL);
  return monitor && MonitorFromPoint({rect.right - 1, rect.bottom - 1},
                                     MONITOR_DEFAULTTONULL) == monitor;
}

inline RECT ToPhysicalScreenRect(HWND window, const RECT& rect) {
  const auto& api = GetUser32DpiApi();
  if (!window)
    return rect;
  const auto current =
      api.get_thread_context ? api.get_thread_context() : nullptr;
  if (current && api.get_awareness &&
      api.get_awareness(current) == DPI_AWARENESS_PER_MONITOR_AWARE)
    return rect;

  // A legacy host wholly on one monitor can be scaled against the actual
  // window bounds. The offset matters on monitors left of the primary.
  RECT logical{};
  if (current && api.get_window_context && api.compare_contexts &&
      api.compare_contexts(current, api.get_window_context(window)) &&
      GetWindowRect(window, &logical) && IsRectOnOneMonitor(logical) &&
      rect.left >= logical.left && rect.top >= logical.top &&
      rect.right <= logical.right && rect.bottom <= logical.bottom) {
    ThreadDpiAwarenessScope physical_scope;
    RECT physical{};
    if (physical_scope.active() && GetWindowRect(window, &physical) &&
        IsRectOnOneMonitor(physical)) {
      const auto scale_x = [&](LONG x) {
        return physical.left + MulDiv(x - logical.left,
                                      physical.right - physical.left,
                                      logical.right - logical.left);
      };
      const auto scale_y = [&](LONG y) {
        return physical.top + MulDiv(y - logical.top,
                                     physical.bottom - physical.top,
                                     logical.bottom - logical.top);
      };
      return {scale_x(rect.left), scale_y(rect.top), scale_x(rect.right),
              scale_y(rect.bottom)};
    }
  }

  // For a spanning window use the platform conversion, not one scale factor
  // inferred from the bounds of the whole window.
  POINT start{rect.left, rect.top};
  POINT end{rect.right, rect.bottom};
  if (api.to_physical_point && api.to_physical_point(window, &start) &&
      api.to_physical_point(window, &end))
    return {start.x, start.y, end.x, end.y};
  return rect;
}

}  // namespace weasel
