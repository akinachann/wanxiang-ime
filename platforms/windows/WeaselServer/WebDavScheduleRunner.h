// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <WanxiangMaintenance.h>
#include <WanxiangWebDavBackground.h>
#include <commctrl.h>
#include <algorithm>
#include <filesystem>
#include <functional>
#include <optional>
#include <utility>

#pragma comment(lib, "comctl32.lib")

namespace weasel::webdav {

// Owned by the server window's message thread. Only the transient worker
// touches credentials, network state or snapshots.
class WebDavScheduleRunner {
 public:
  ~WebDavScheduleRunner() { Stop(); }

  bool Start(HWND window, std::filesystem::path executable,
             std::function<bool()> can_run,
             std::function<void(std::optional<MaintenancePhase>)> notice) {
    if (!SetWindowSubclass(window, WindowProc, kSubclass,
                           reinterpret_cast<DWORD_PTR>(this)))
      return false;
    window_ = window;
    executable_ = std::move(executable);
    can_run_ = std::move(can_run);
    notice_ = std::move(notice);
    Reload();
    return true;
  }

  void Stop() {
    if (window_) {
      KillTimer(window_, kTimer);
      RemoveWindowSubclass(window_, WindowProc, kSubclass);
      window_ = nullptr;
    }
    if (stop_event_) SetEvent(stop_event_.get());
    process_.reset();
    stop_event_.reset();
    Report(std::nullopt);
    notice_ = {};
  }

 private:
  static constexpr UINT_PTR kSubclass = 1;
  static constexpr UINT_PTR kTimer = 73;
  static constexpr UINT kRetryDelay = 60000;

  static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam,
                                     LPARAM lparam, UINT_PTR, DWORD_PTR data) {
    auto& runner = *reinterpret_cast<WebDavScheduleRunner*>(data);
    if (message == WM_TIMER && wparam == kTimer) {
      KillTimer(window, kTimer);
      runner.Tick();
      return 0;
    }
    if (const auto changed = ScheduleChangedMessage(); changed && message == changed) {
      if (runner.stop_event_) SetEvent(runner.stop_event_.get());
      runner.Report(std::nullopt);
      runner.Reload();
      return 0;
    }
    if (const auto started = ScheduledSyncStartedMessage(); started && message == started) {
      if (runner.process_ && GetProcessId(runner.process_.get()) == wparam &&
          WaitForSingleObject(runner.stop_event_.get(), 0) == WAIT_TIMEOUT)
        runner.Report(MaintenancePhase::Working);
      return 0;
    }
    if (message == WM_TIMECHANGE) runner.Reload();
    if (message == WM_POWERBROADCAST && wparam == PBT_APMRESUMEAUTOMATIC)
      runner.Arm();
    if (message == WM_NCDESTROY || (message == WM_ENDSESSION && wparam))
      runner.Stop();
    return DefSubclassProc(window, message, wparam, lparam);
  }

  void Reload() {
    const auto config = ReadScheduleConfiguration();
    schedule_ = config.schedule;
    const auto last = ReadScheduledSyncResult();
    const auto now = std::time(nullptr);
    const auto anchor = (std::max)(config.saved_at, last.finished_at);
    next_at_ = NextScheduledSync(schedule_, anchor > 0 && anchor < now ? anchor : now);
    Arm();
  }

  void Arm() {
    KillTimer(window_, kTimer);
    if (process_) {
      SetTimer(window_, kTimer, 2000, nullptr);
    } else if (next_at_) {
      const auto seconds = std::clamp<std::time_t>(next_at_ - std::time(nullptr), 1, 24 * 60 * 60);
      SetTimer(window_, kTimer, static_cast<UINT>(1000 * seconds), nullptr);
    }
  }

  bool Launch() {
    const auto pid = GetCurrentProcessId();
    const auto event_name = ScheduledSyncStopEvent(pid);
    SyncHandle event(CreateEventW(nullptr, TRUE, FALSE, event_name.c_str()),
                     &CloseHandle);
    if (!event || GetLastError() == ERROR_ALREADY_EXISTS) return false;

    auto command = L"\"" + executable_.wstring() + L"\" " + kScheduledSyncCommand +
                   L" " + std::to_wstring(pid);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};
    if (!CreateProcessW(executable_.c_str(), command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr,
                        nullptr, &startup, &info))
      return false;
    CloseHandle(info.hThread);
    process_.reset(info.hProcess);
    stop_event_ = std::move(event);
    return true;
  }

  void Tick() {
    const auto now = std::time(nullptr);
    if (process_) {
      if (WaitForSingleObject(process_.get(), 0) == WAIT_TIMEOUT) {
        Arm();
        return;
      }
      DWORD result = 1;
      GetExitCodeProcess(process_.get(), &result);
      const bool cancelled = WaitForSingleObject(stop_event_.get(), 0) == WAIT_OBJECT_0;
      process_.reset();
      stop_event_.reset();
      if (cancelled || result == kScheduledSyncDeferred) Report(std::nullopt);
      if (!cancelled && result == kScheduledSyncDeferred && next_at_) {
        SetTimer(window_, kTimer, kRetryDelay, nullptr);
        return;
      }
      if (!cancelled && result != kScheduledSyncDeferred) RecordResult(result, now);
    } else if (next_at_ && now >= next_at_) {
      if (!IdleForScheduledSync() || MaintenanceOperationActive() || !can_run_()) {
        SetTimer(window_, kTimer, kRetryDelay, nullptr);
        return;
      }
      if (!Launch()) RecordResult(1, now);
    }
    Arm();
  }

  void RecordResult(DWORD result, std::time_t now) {
    WriteScheduledSyncResult(result, now);
    next_at_ = NextScheduledSync(schedule_, now);
    Report(result == 0 ? MaintenancePhase::Success : MaintenancePhase::Failure);
  }

  void Report(std::optional<MaintenancePhase> phase) const {
    if (notice_) notice_(phase);
  }

  HWND window_ = nullptr;
  std::filesystem::path executable_;
  std::function<bool()> can_run_;
  std::function<void(std::optional<MaintenancePhase>)> notice_;
  Schedule schedule_;
  std::time_t next_at_ = 0;
  SyncHandle process_{nullptr, &CloseHandle};
  SyncHandle stop_event_{nullptr, &CloseHandle};
};

}  // namespace weasel::webdav
