#pragma once
#include <WanxiangBehavior.h>
#include <WanxiangThemeDocument.h>
#include <set>

namespace weasel::general {
enum class Notifications { All, Off, Selected };
struct Settings {
  Notifications notifications = Notifications::All;
  std::set<std::string> options;
  int duration = 1200;
  bool global_ascii = false;
  // False retains the native per-scheme notification override semantics.
  bool force_notifications = false;
  behavior::Values overrides;

  bool operator==(const Settings& rhs) const {
    return notifications == rhs.notifications &&
           (notifications != Notifications::Selected || options == rhs.options) &&
           duration == rhs.duration && global_ascii == rhs.global_ascii &&
           force_notifications == rhs.force_notifications && overrides == rhs.overrides;
  }
  bool operator!=(const Settings& rhs) const { return !(*this == rhs); }
};
inline bool ValidOption(const std::string& key) {
  return !key.empty() && key.size() <= 256 &&
      std::none_of(key.begin(), key.end(), [](unsigned char c) {
        return c < 0x20 || c == 0x7f || c == '/';
      });
}
inline bool BoolValue(const YAML::Node& node, bool fallback) {
  if (!node.IsScalar()) return fallback;
  try { return node.as<bool>(); } catch (...) { return fallback; }
}
inline Settings Read(const YAML::Node& root) {
  using theme::Member;
  Settings out;
  auto show = Member(root, "show_notifications");
  if (show.IsScalar()) out.notifications = BoolValue(show, true) ?
      Notifications::All : Notifications::Off;
  else if (show.IsSequence()) {
    for (const auto& item : show)
      if (item.IsScalar() && ValidOption(item.Scalar())) out.options.insert(item.Scalar());
    if (out.options.erase("always")) {
      out.notifications = Notifications::All;
      out.options.clear();
    } else if (!out.options.empty()) out.notifications = Notifications::Selected;
    // An empty native list follows the original default (all).
  }
  const auto ms = Member(root, "show_notifications_time");
  int number = 0;
  if (ms.IsScalar() && behavior::ParseNumber(ms.Scalar(), 60000, number))
    out.duration = number;
  out.global_ascii = BoolValue(Member(root, "global_ascii"), false);
  out.force_notifications = BoolValue(Member(root, "wanxiang_notifications_global"), false);
  const auto fields = Member(root, behavior::kPath);
  if (fields.IsMap())
    for (const auto& item : fields)
      if (item.first.IsScalar() && item.second.IsScalar() &&
          behavior::Valid(item.first.Scalar(), item.second.Scalar()))
        out.overrides[item.first.Scalar()] = item.second.Scalar();
  return out;
}
inline bool Valid(const Settings& value) {
  if (value.duration < 0 || value.duration > 60000) return false;
  if (value.notifications == Notifications::Selected &&
      (value.options.empty() || value.options.count("always"))) return false;
  for (const auto& option : value.options) if (!ValidOption(option)) return false;
  for (const auto& item : value.overrides)
    if (!behavior::Valid(item.first, item.second)) return false;
  return true;
}
inline bool NotificationChanged(const Settings& before, const Settings& after) {
  return before.notifications != after.notifications ||
      (after.notifications == Notifications::Selected && before.options != after.options);
}
inline void Store(YAML::Node root, const YAML::Node& compiled,
                  const Settings& before, const Settings& after) {
  if (!Valid(after)) throw std::runtime_error("Invalid general settings");
  if (before == after) return;
  if (!root["patch"].IsMap()) root["patch"] = YAML::Node(YAML::NodeType::Map);
  auto patch = root["patch"];
  if (NotificationChanged(before, after)) {
    // Delete element patches for this edited option only; their old indexes
    // would otherwise be replayed over a newly selected list.
    std::vector<std::string> remove;
    for (const auto& item : patch)
      if (item.first.IsScalar() && item.first.Scalar().rfind("show_notifications/", 0) == 0)
        remove.push_back(item.first.Scalar());
    for (const auto& key : remove) patch.remove(key);
    if (after.notifications == Notifications::Selected) {
      YAML::Node list(YAML::NodeType::Sequence);
      for (const auto& option : after.options) list.push_back(option);
      patch["show_notifications"] = list;
    } else patch["show_notifications"] = after.notifications == Notifications::All;
  }
  if (before.duration != after.duration) patch["show_notifications_time"] = after.duration;
  if (before.global_ascii != after.global_ascii) patch["global_ascii"] = after.global_ascii;
  if (before.force_notifications != after.force_notifications)
    patch["wanxiang_notifications_global"] = after.force_notifications;
  if (before.overrides != after.overrides) {
    // Preserve any unknown fields in the dedicated map, and untouched manual
    // patches. Own only the recognized behavior keys.
    YAML::Node map(YAML::NodeType::Map);
    const auto merge = [&](const YAML::Node& source) {
      if (source.IsMap())
        for (const auto& item : source)
          if (item.first.IsScalar()) map[item.first.Scalar()] = YAML::Clone(item.second);
    };
    const std::string path = behavior::kPath;
    merge(theme::Member(compiled, path));
    merge(theme::Member(patch, path));
    merge(theme::Member(patch, path + "/+"));
    std::vector<std::string> remove;
    for (const auto& item : patch)
      if (item.first.IsScalar()) {
        const auto key = item.first.Scalar();
        if (key.rfind(path + "/", 0) == 0 && key != path + "/+" &&
            key.find('/', path.size() + 1) == std::string::npos) {
          map[key.substr(path.size() + 1)] = YAML::Clone(item.second);
          remove.push_back(key);
        }
      }
    for (const auto& key : remove) patch.remove(key);
    patch.remove(path + "/+");
    // Apply the diff, not the entire cached UI state, to avoid erasing
    // a separate manual edit of an unrelated behavior field.
    for (const auto& item : before.overrides)
      if (!after.overrides.count(item.first)) map.remove(item.first);
    for (const auto& item : after.overrides) {
      const auto old = before.overrides.find(item.first);
      if (old == before.overrides.end() || old->second != item.second)
        map[item.first] = item.second;
    }
    if (map.size()) patch[path] = map;
    else patch.remove(path);
  }
}
inline bool Matches(const YAML::Node& compiled, const Settings& before,
                    const Settings& after) {
  const auto actual = Read(compiled);
  if (NotificationChanged(before, after) &&
      (actual.notifications != after.notifications ||
       (after.notifications == Notifications::Selected && actual.options != after.options)))
    return false;
  if (before.duration != after.duration && actual.duration != after.duration) return false;
  if (before.global_ascii != after.global_ascii && actual.global_ascii != after.global_ascii) return false;
  if (before.force_notifications != after.force_notifications &&
      actual.force_notifications != after.force_notifications) return false;
  for (const auto& item : before.overrides)
    if (!after.overrides.count(item.first) && actual.overrides.count(item.first)) return false;
  for (const auto& item : after.overrides) {
    const auto old = before.overrides.find(item.first);
    if (old != before.overrides.end() && old->second == item.second) continue;
    const auto found = actual.overrides.find(item.first);
    if (found == actual.overrides.end() || found->second != item.second) return false;
  }
  return true;
}
}  // namespace weasel::general
