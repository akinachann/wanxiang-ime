// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>
#include <ctime>
#include <initializer_list>
#include <optional>
#include <string_view>

namespace weasel::webdav {

enum class ScheduleMode : std::uint32_t { Off, Interval, Daily };

struct Schedule {
  ScheduleMode mode = ScheduleMode::Off;
  std::uint32_t minutes = 0;

  bool operator==(const Schedule& other) const {
    return mode == other.mode && minutes == other.minutes;
  }
};

inline bool ValidSchedule(Schedule schedule) {
  switch (schedule.mode) {
    case ScheduleMode::Off:
      return schedule.minutes == 0;
    case ScheduleMode::Interval:
      return schedule.minutes >= 15 && schedule.minutes <= 1440;
    case ScheduleMode::Daily:
      return schedule.minutes < 1440;
  }
  return false;
}

inline std::optional<std::uint32_t> ParseDailyTime(std::wstring_view text) {
  if (text.size() != 5 || text[2] != L':') return std::nullopt;
  for (const auto index : {0, 1, 3, 4})
    if (text[index] < L'0' || text[index] > L'9') return std::nullopt;
  const unsigned hours = (text[0] - L'0') * 10 + (text[1] - L'0');
  const unsigned minutes = (text[3] - L'0') * 10 + (text[4] - L'0');
  if (hours >= 24 || minutes >= 60) return std::nullopt;
  return hours * 60 + minutes;
}

inline bool LocalSyncTime(std::time_t stamp, std::tm& local) {
#ifdef _WIN32
  return localtime_s(&local, &stamp) == 0;
#else
  return localtime_r(&stamp, &local) != nullptr;
#endif
}

inline std::time_t NextScheduledSync(Schedule schedule, std::time_t after) {
  if (!ValidSchedule(schedule) || schedule.mode == ScheduleMode::Off) return 0;
  if (schedule.mode == ScheduleMode::Interval) return after + schedule.minutes * 60;

  std::tm local{};
  if (!LocalSyncTime(after, local)) return after + 24 * 60 * 60;
  const auto local_minutes = static_cast<unsigned>(local.tm_hour * 60 + local.tm_min);
  if (local_minutes >= schedule.minutes) ++local.tm_mday;
  local.tm_hour = schedule.minutes / 60;
  local.tm_min = schedule.minutes % 60;
  local.tm_sec = 0;
  local.tm_isdst = -1;
  // mktime may normalize a nonexistent local time at the spring DST change.
  auto occurrence = local;
  const auto next = std::mktime(&occurrence);
  if (next > after) return next;
  ++local.tm_mday;
  const auto tomorrow = std::mktime(&local);
  return tomorrow > after ? tomorrow : after + 24 * 60 * 60;
}

}  // namespace weasel::webdav
