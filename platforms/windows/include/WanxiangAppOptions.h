#pragma once

#include <WanxiangThemeDocument.h>
#include <optional>
#include <set>

namespace weasel::app_options {

using Options = std::map<std::string, bool>;
using Rules = std::map<std::string, Options>;
using Changes = std::map<std::string, std::map<std::string, std::optional<bool>>>;

inline std::string Key(std::string name) {
  for (char& c : name)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
  return name;
}
inline bool ValidApp(const std::string& name) {
  const auto key = Key(name);
  return key.size() > 4 && key.size() <= 1024 &&
         key.compare(key.size() - 4, 4, ".exe") == 0 &&
         std::none_of(key.begin(), key.end(), [](unsigned char c) {
           return c < 0x20 || c == 0x7f || c == '/' || c == '\\' || c == ':' || c == '*';
         });
}
inline bool ValidOption(const std::string& name) {
  return !name.empty() && name.size() <= 128 && name.rfind("__", 0) != 0 &&
      std::all_of(name.begin(), name.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
      });
}
inline std::optional<bool> Boolean(const YAML::Node& node) {
  if (!node.IsScalar()) return std::nullopt;
  const auto value = Key(node.Scalar());
  if (value == "true") return true;
  if (value == "false") return false;
  return std::nullopt;
}
inline std::optional<bool> Get(const Rules& rules, const std::string& app,
                               const std::string& option) {
  const auto row = rules.find(app);
  if (row == rules.end()) return std::nullopt;
  const auto value = row->second.find(option);
  return value == row->second.end() ? std::nullopt : std::optional<bool>(value->second);
}
inline void Set(Rules& rules, const std::string& app, const std::string& option,
                 std::optional<bool> value) {
  if (!ValidApp(app) || !ValidOption(option)) return;
  const auto key = Key(app);
  if (value.has_value()) rules[key][option] = *value;
  else {
    const auto row = rules.find(key);
    if (row == rules.end()) return;
    row->second.erase(option);
    if (row->second.empty()) rules.erase(row);
  }
}

// The service merges app names case-insensitively, with boolean values only.
// The compiled Rime map is ordered by exact key, so mirror that ordering.
inline Rules ReadRules(const YAML::Node& compiled) {
  Rules result;
  const auto apps = theme::Member(compiled, "app_options");
  if (!apps.IsMap()) return result;
  std::map<std::string, YAML::Node> ordered;
  for (const auto& app : apps)
    if (app.first.IsScalar() && ValidApp(app.first.Scalar()) && app.second.IsMap())
      ordered.emplace(app.first.Scalar(), app.second);
  for (const auto& app : ordered)
    for (const auto& option : app.second) {
      if (!option.first.IsScalar()) continue;
      const auto value = Boolean(option.second);
      if (value.has_value())
        Set(result, app.first, option.first.Scalar(), value);
    }
  return result;
}

inline Changes Diff(const Rules& before, const Rules& after) {
  Changes changes;
  for (const auto& app : before)
    for (const auto& option : app.second)
      if (Get(after, app.first, option.first) != std::optional<bool>(option.second))
        changes[app.first][option.first] = Get(after, app.first, option.first);
  for (const auto& app : after)
    for (const auto& option : app.second)
      if (Get(before, app.first, option.first) != std::optional<bool>(option.second))
        changes[app.first][option.first] = option.second;
  return changes;
}

inline void MergeMap(YAML::Node target, const YAML::Node& source) {
  if (!source.IsMap()) return;
  for (const auto& item : source)
    if (item.first.IsScalar()) target[item.first.Scalar()] = YAML::Clone(item.second);
}

// Own only rules for edited EXE basenames. Start from the effective compiled
// application map and retain existing manual values from supported patch forms.
// A whole per-app map (including {}) can suppress a bundled default without a
// null patch that Rime's native custom serializer would remove.
inline void StoreChanges(YAML::Node root, const YAML::Node& compiled,
                         const Changes& changes) {
  if (changes.empty()) return;
  if (!root["patch"].IsMap()) root["patch"] = YAML::Node(YAML::NodeType::Map);
  auto patch = root["patch"];
  const auto apps = theme::Member(compiled, "app_options");
  const std::string prefix = "app_options/";
  for (const auto& edit : changes) {
    if (!ValidApp(edit.first)) throw std::runtime_error("Invalid application key");
    std::map<std::string, YAML::Node> aliases;
    const auto target = [&](const std::string& exact) -> YAML::Node {
      auto it = aliases.find(exact);
      if (it == aliases.end())
        it = aliases.emplace(exact, YAML::Node(YAML::NodeType::Map)).first;
      return it->second;
    };
    const auto is_app = [&](const std::string& name) {
      return ValidApp(name) && Key(name) == Key(edit.first);
    };
    if (apps.IsMap())
      for (const auto& item : apps)
        if (item.first.IsScalar() && is_app(item.first.Scalar()))
          MergeMap(target(item.first.Scalar()), item.second);
    // Preserve values even if the user edited the source custom file before
    // deploying. Other application's maps and unrelated patch keys stay put.
    for (const char* group : {"app_options", "app_options/+"}) {
      const auto source = theme::Member(patch, group);
      if (!source.IsMap()) continue;
      std::vector<std::string> remove;
      for (const auto& item : source) {
        if (!item.first.IsScalar() || !is_app(item.first.Scalar())) continue;
        const auto exact = item.first.Scalar();
        MergeMap(target(exact), item.second);
        remove.push_back(exact);
      }
      for (const auto& exact : remove) patch[group].remove(exact);
    }
    // Consolidate exact app maps first, then their leaf patches, matching Rime.
    std::map<std::string, YAML::Node> flat;
    for (const auto& item : patch)
      if (item.first.IsScalar()) {
        const auto path = item.first.Scalar();
        if (path.rfind(prefix, 0) == 0) flat.emplace(path, item.second);
      }
    for (const auto& item : flat) {
      const auto rest = item.first.substr(prefix.size());
      const auto slash = rest.find('/');
      const auto exact = rest.substr(0, slash);
      if (!is_app(exact)) continue;
      if (slash == std::string::npos) {
        MergeMap(target(exact), item.second);
        patch.remove(item.first);
      } else {
        const auto option = rest.substr(slash + 1);
        // Non-leaf patches (lists/maps/directives) are left untouched.
        if (option.empty() || option.find('/') != std::string::npos) continue;
        target(exact)[option] = YAML::Clone(item.second);
        patch.remove(item.first);
      }
    }
    if (aliases.empty()) target(Key(edit.first));
    for (auto& alias : aliases) {
      for (const auto& option : edit.second) {
        if (!ValidOption(option.first)) throw std::runtime_error("Invalid option");
        if (option.second.has_value()) alias.second[option.first] = *option.second;
        else alias.second.remove(option.first);
      }
      patch[prefix + alias.first] = YAML::Clone(alias.second);
    }
  }
}

inline bool Matches(const YAML::Node& compiled, const Changes& changes) {
  const auto actual = ReadRules(compiled);
  for (const auto& app : changes)
    for (const auto& option : app.second)
      if (Get(actual, Key(app.first), option.first) != option.second) return false;
  return true;
}

}  // namespace weasel::app_options
