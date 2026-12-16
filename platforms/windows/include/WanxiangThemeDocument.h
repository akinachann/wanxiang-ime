#pragma once

// The Windows frontend and its tests link the static yaml-cpp library.
#ifndef YAML_CPP_STATIC_DEFINE
#define YAML_CPP_STATIC_DEFINE
#endif
#include <yaml-cpp/yaml.h>
#include <algorithm>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace weasel::theme {

inline bool ValidId(const std::string& id) {
  return !id.empty() && id.size() <= 64 &&
      std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_' || c == '-';
      });
}

inline YAML::Node Member(const YAML::Node& node, const std::string& key) {
  // Missing const keys can yield yaml-cpp's invalid/zombie node. Never
  // query its type or propagate it to the caller.
  if (!node.IsMap()) return YAML::Node(YAML::NodeType::Undefined);
  const auto value = node[key];
  return value.IsDefined() ? value : YAML::Node(YAML::NodeType::Undefined);
}

inline YAML::Node Parse(const std::string& bytes) {
  if (bytes.empty()) return YAML::Node(YAML::NodeType::Map);
  const auto documents = YAML::LoadAll(bytes);
  if (documents.size() != 1 || !documents.front().IsMap())
    throw std::runtime_error("Invalid theme customization");
  const auto root = documents.front();
  const auto patch = Member(root, "patch");
  if (patch.IsDefined() && !patch.IsNull() && !patch.IsMap())
    throw std::runtime_error("Invalid customization patch");
  return root;
}

// Clipboard formats: RimeSeeMe's id: {...}, a bare color map, standard
// preset_color_schemes, or a single theme in weasel.custom.yaml's patch.
struct ImportedTheme {
  std::string id;
  YAML::Node theme{YAML::NodeType::Map};
  YAML::Node style{YAML::NodeType::Map};
};

inline bool ContainsColors(const YAML::Node& node) {
  if (!node.IsMap()) return false;
  for (const auto& item : node) {
    if (!item.first.IsScalar()) continue;
    const auto key = item.first.Scalar();
    if (key.size() > 6 && key.compare(key.size() - 6, 6, "_color") == 0)
      return true;
  }
  return false;
}

inline void CopyStyle(YAML::Node target, const YAML::Node& source) {
  if (!source.IsDefined()) return;
  if (!source.IsMap()) throw std::runtime_error("style must be a map");
  for (const auto& item : source) {
    if (!item.first.IsScalar()) continue;
    const auto key = item.first.Scalar();
    if (key == "layout" && item.second.IsMap()) {
      if (!Member(target, key).IsMap()) target[key] = YAML::Node(YAML::NodeType::Map);
      for (const auto& field : item.second)
        if (field.first.IsScalar()) target[key][field.first.Scalar()] = YAML::Clone(field.second);
    } else {
      target[key] = YAML::Clone(item.second);
    }
  }
}

inline void ReadStyle(YAML::Node result, const YAML::Node& source) {
  CopyStyle(result, Member(source, "style"));
  if (!source.IsMap()) return;
  for (const auto& item : source) {
    if (!item.first.IsScalar()) continue;
    const auto path = item.first.Scalar();
    if (path.rfind("style/layout/", 0) == 0 && path.size() > 13) {
      if (!Member(result, "layout").IsMap()) result["layout"] = YAML::Node(YAML::NodeType::Map);
      result["layout"][path.substr(13)] = YAML::Clone(item.second);
    } else if (path.rfind("style/", 0) == 0 && path.find('/', 6) == std::string::npos) {
      result[path.substr(6)] = YAML::Clone(item.second);
    }
  }
}

inline ImportedTheme Import(const std::string& bytes) {
  if (bytes.empty() || bytes.size() > 256 * 1024) throw std::runtime_error("Clipboard size invalid");
  const auto root = Parse(bytes);
  const auto patch = Member(root, "patch");
  const auto source = patch.IsMap() ? patch : root;
  ImportedTheme result;
  std::map<std::string, YAML::Node> candidates;
  auto add = [&](const std::string& id, const YAML::Node& value) {
    if (!ValidId(id) || !ContainsColors(value))
      throw std::runtime_error("Invalid theme ID or colors");
    if (!candidates.emplace(id, value).second)
      throw std::runtime_error("Duplicate theme ID");
  };
  for (const char* key : {"preset_color_schemes", "preset_color_schemes/+"}) {
    const auto group = Member(source, key);
    if (!group.IsDefined()) continue;
    if (!group.IsMap()) throw std::runtime_error("Invalid preset_color_schemes");
    for (const auto& item : group) {
      if (!item.first.IsScalar()) throw std::runtime_error("Invalid theme ID");
      add(item.first.Scalar(), item.second);
    }
  }
  const std::string prefix = "preset_color_schemes/";
  for (const auto& item : source) {
    if (!item.first.IsScalar()) continue;
    const auto path = item.first.Scalar();
    if (path.rfind(prefix, 0) == 0 && path != prefix + "+" &&
        path.find('/', prefix.size()) == std::string::npos)
      add(path.substr(prefix.size()), item.second);
  }
  if (candidates.empty() && ContainsColors(source)) {
    result.theme = YAML::Clone(source);
    const auto id = Member(source, "id");
    if (id.IsDefined()) {
      if (!id.IsScalar() || !ValidId(id.Scalar())) throw std::runtime_error("Invalid theme ID");
      result.id = id.Scalar();
    }
  } else {
    if (candidates.empty()) {
      for (const auto& item : source) {
        if (!item.first.IsScalar()) continue;
        const auto id = item.first.Scalar();
        if (id != "style" && ContainsColors(item.second)) add(id, item.second);
      }
    }
    if (candidates.size() != 1) throw std::runtime_error("Paste exactly one theme");
    result.id = candidates.begin()->first;
    result.theme = YAML::Clone(candidates.begin()->second);
  }
  ReadStyle(result.style, source);
  ReadStyle(result.style, result.theme);
  return result;
}

inline std::string ColorHex(unsigned int argb) {
  static constexpr char digits[] = "0123456789ABCDEF";
  std::string result = "0x00000000";
  for (int i = 0; i < 8; ++i)
    result[static_cast<size_t>(9 - i)] = digits[(argb >> (i * 4)) & 15];
  return result;
}

inline std::string Path(const std::string& id) {
  if (!ValidId(id)) throw std::runtime_error("Invalid theme id");
  return "preset_color_schemes/" + id;
}

inline void RemoveOwnPatch(YAML::Node root, const std::string& id) {
  const auto key = Path(id);
  auto patch = root["patch"];
  if (!patch.IsMap()) return;
  std::vector<std::string> remove;
  for (const auto& entry : patch) {
    if (!entry.first.IsScalar()) continue;
    const auto path = entry.first.Scalar();
    if (path == key || path.rfind(key + "/", 0) == 0) remove.push_back(path);
  }
  for (const auto& path : remove) patch.remove(path);
  for (const char* group : {"preset_color_schemes", "preset_color_schemes/+"}) {
    if (Member(patch, group).IsMap()) patch[group].remove(id);
  }
}

inline bool OwnsTheme(const YAML::Node& root, const std::string& id) {
  if (!ValidId(id)) return false;
  const auto patch = Member(root, "patch");
  if (!patch.IsMap()) return false;
  const auto key = Path(id);
  const auto item = Member(patch, key);
  if (item.IsMap() || Member(patch, key + "/name").IsScalar()) return true;
  for (const char* group : {"preset_color_schemes", "preset_color_schemes/+"}) {
    const auto map = Member(patch, group);
    if (Member(map, id).IsMap()) return true;
  }
  return false;
}

inline void Store(YAML::Node root, const std::string& id, const YAML::Node& theme) {
  if (!theme.IsMap()) throw std::runtime_error("Invalid theme data");
  RemoveOwnPatch(root, id);
  if (!root["patch"].IsMap()) root["patch"] = YAML::Node(YAML::NodeType::Map);
  root["patch"][Path(id)] = YAML::Clone(theme);
}

inline std::string Code(const std::string& id, const YAML::Node& theme) {
  YAML::Node custom(YAML::NodeType::Map);
  Store(custom, id, theme);
  return YAML::Dump(custom) + "\n";
}

}  // namespace weasel::theme
