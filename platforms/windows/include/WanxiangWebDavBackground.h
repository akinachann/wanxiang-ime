// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <WanxiangWebDavSchedule.h>
#include <windows.h>
#include <memory>
#include <string>

#pragma comment(lib, "advapi32.lib")

namespace weasel::webdav {

inline constexpr wchar_t kScheduleRegistry[] = L"Software\\Wanxiang\\IME\\WebDAV";
inline constexpr wchar_t kScheduledSyncCommand[] = L"/scheduled-webdav";
inline constexpr int kScheduledSyncDeferred = 2;

struct ScheduleConfiguration {
  Schedule schedule;
  std::int64_t saved_at = 0;
};

struct ScheduledSyncResult {
  std::int64_t finished_at = 0;
  DWORD exit_code = 0;
  DWORD reserved = 0;
};

static_assert(sizeof(ScheduleConfiguration) == 16);
static_assert(sizeof(ScheduledSyncResult) == 16);

inline ScheduleConfiguration ReadScheduleConfiguration() {
  ScheduleConfiguration config{};
  DWORD bytes = sizeof(config);
  if (RegGetValueW(HKEY_CURRENT_USER, kScheduleRegistry, L"Schedule",
                   RRF_RT_REG_BINARY, nullptr, &config, &bytes) != ERROR_SUCCESS ||
      bytes != sizeof(config) || !ValidSchedule(config.schedule))
    return {};
  return config;
}

inline bool WriteScheduleConfiguration(Schedule schedule) {
  const ScheduleConfiguration config{schedule, std::time(nullptr)};
  return ValidSchedule(schedule) &&
         RegSetKeyValueW(HKEY_CURRENT_USER, kScheduleRegistry, L"Schedule",
                         REG_BINARY, &config, sizeof(config)) == ERROR_SUCCESS;
}

inline ScheduledSyncResult ReadScheduledSyncResult() {
  ScheduledSyncResult result{};
  DWORD bytes = sizeof(result);
  if (RegGetValueW(HKEY_CURRENT_USER, kScheduleRegistry, L"LastResult",
                   RRF_RT_REG_BINARY, nullptr, &result, &bytes) != ERROR_SUCCESS ||
      bytes != sizeof(result))
    return {};
  return result;
}

inline void WriteScheduledSyncResult(DWORD exit_code, std::time_t finished_at) {
  const ScheduledSyncResult result{finished_at, exit_code};
  RegSetKeyValueW(HKEY_CURRENT_USER, kScheduleRegistry, L"LastResult",
                  REG_BINARY, &result, sizeof(result));
}

inline UINT ScheduleChangedMessage() {
  static const UINT message = RegisterWindowMessageW(L"WanxiangIME.WebDAV.Schedule.1");
  return message;
}

inline UINT ScheduledSyncStartedMessage() {
  static const UINT message = RegisterWindowMessageW(L"WanxiangIME.WebDAV.Started.1");
  return message;
}

inline bool IdleForScheduledSync() {
  LASTINPUTINFO input{sizeof(input), 0};
  return GetLastInputInfo(&input) && GetTickCount() - input.dwTime >= 30000;
}

using SyncHandle = std::unique_ptr<void, decltype(&CloseHandle)>;

inline std::wstring ScheduledSyncStopEvent(DWORD server_pid) {
  return L"Local\\WanxiangIME.WebDAV.Stop." + std::to_wstring(server_pid);
}

}  // namespace weasel::webdav
