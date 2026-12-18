#pragma once

#include <WanxiangThemeDocument.h>
#include <rime_api.h>
#include <rime_levers_api.h>
#include <memory>
#include <set>
#include <windows.h>
#include <objbase.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>

#pragma comment(lib, "ole32.lib")

namespace weasel::theme {
namespace fs = std::filesystem;

inline std::string ReadThemeFile(const fs::path& path) {
  std::error_code ec;
  const auto status = fs::symlink_status(path, ec);
  if (status.type() == fs::file_type::not_found &&
      (!ec || ec == std::errc::no_such_file_or_directory)) return {};
  if (ec || !fs::is_regular_file(status) || fs::file_size(path) > 16 * 1024 * 1024)
    throw std::runtime_error("Cannot read theme configuration");
  std::ifstream input(path, std::ios::binary);
  if (!input) throw std::runtime_error("Cannot open theme configuration");
  std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
  if (input.bad()) throw std::runtime_error("Cannot read theme configuration");
  return bytes;
}

inline bool WriteThemeBytes(const fs::path& path, const std::string& bytes) {
  GUID guid{};
  if (FAILED(CoCreateGuid(&guid))) return false;
  wchar_t suffix[40] = {};
  if (!StringFromGUID2(guid, suffix, _countof(suffix))) return false;
  auto pending = path;
  pending += suffix;
  HANDLE file = CreateFileW(pending.c_str(), GENERIC_WRITE, 0, nullptr,
                            CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const bool ok = bytes.size() <= 16 * 1024 * 1024 &&
      WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
      written == bytes.size() && FlushFileBuffers(file);
  CloseHandle(file);
  if (ok && MoveFileExW(pending.c_str(), path.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
  DeleteFileW(pending.c_str());
  return false;
}


inline bool SaveThemeFile(const fs::path& path, const YAML::Node& root) {
  return WriteThemeBytes(path, YAML::Dump(root) + "\n");
}

// The draft is only a description of the changed native patch entries.
// Levers owns writing and signing weasel.custom.yaml. In particular, a null
// RimeConfig* deletes a literal patch key (including keys containing slashes).
// Never fall back to writing the draft directly when the native API fails.
inline bool SaveNativeCustomization(RimeApi* api, const fs::path& custom,
                                    const YAML::Node& root) {
  if (!api || !api->find_module || custom.filename() != L"weasel.custom.yaml")
    return false;
  const auto old_root = Parse(ReadThemeFile(custom));
  const auto patch = Member(root, "patch");
  const auto old_patch = Member(old_root, "patch");
  std::set<std::string> keys;
  for (const auto& map : {old_patch, patch}) {
    if (!map.IsMap()) continue;
    for (const auto& entry : map) {
      if (!entry.first.IsScalar()) return false;
      keys.insert(entry.first.Scalar());
    }
  }
  std::vector<std::string> changed;
  for (const auto& key : keys)
    if (!SameConfig(Member(old_patch, key), Member(patch, key)))
      changed.push_back(key);
  if (changed.empty()) return true;

  auto* module = api->find_module("levers");
  auto* levers = module ? reinterpret_cast<RimeLeversApi*>(module->get_api()) : nullptr;
  if (!levers || !RIME_API_AVAILABLE(levers, customize_item) ||
      !RIME_API_AVAILABLE(api, config_load_string) || !api->config_close ||
      !levers->custom_settings_init || !levers->custom_settings_destroy ||
      !levers->load_settings || !levers->save_settings) return false;
  std::unique_ptr<RimeCustomSettings, decltype(levers->custom_settings_destroy)>
      settings(levers->custom_settings_init("weasel", "Wanxiang::Settings"),
               levers->custom_settings_destroy);
  if (!settings) return false;
  if (!levers->load_settings(settings.get())) {
    std::error_code ec;
    const auto status = fs::symlink_status(custom, ec);
    if (status.type() != fs::file_type::not_found ||
        (ec && ec != std::errc::no_such_file_or_directory)) return false;
  }
  for (const auto& key : changed) {
    const auto value = Member(patch, key);
    if (!value.IsDefined() || value.IsNull()) {
      if (!levers->customize_item(settings.get(), key.c_str(), nullptr)) return false;
    } else {
      RimeConfig item{};
      const auto yaml = YAML::Dump(value);
      const bool loaded = api->config_load_string(&item, yaml.c_str());
      const bool customized = loaded && levers->customize_item(settings.get(), key.c_str(), &item);
      if (item.ptr) api->config_close(&item);
      if (!customized) return false;
    }
  }
  if (!levers->save_settings(settings.get())) return false;
  // Native Save reports modification, not necessarily successful disk I/O.
  // Confirm all patch entries, including unrelated settings, survived.
  const auto saved = Member(Parse(ReadThemeFile(custom)), "patch");
  return SameConfig(patch, saved);
}

// Native config_file_update compares source timestamps at second resolution.
// A successful return can therefore mean "skipped" after a rapid second save.
// Validate the actual built file, not a possibly cached RimeConfig handle.
// On a stale successful deployment, move the source timestamp by two seconds
// and retry a bounded number of times; successive rapid writes can collide
// with a timestamp previously advanced by this very function.
template <typename Matches>
inline bool DeployVerified(RimeApi* api, const fs::path& custom,
                           const fs::path& compiled, Matches matches) {
  try {
    if (!api || !api->deploy_config_file) return false;
    const auto verified = [&] {
      std::error_code ec;
      if (!fs::is_regular_file(compiled, ec) || ec) return false;
      return matches(Parse(ReadThemeFile(compiled)));
    };
    if (!api->deploy_config_file("weasel.yaml", "config_version")) return false;
    if (verified()) return true;
    std::error_code ec;
    auto stamp = fs::last_write_time(custom, ec);
    if (ec) return false;
    for (int attempt = 0; attempt < 3; ++attempt) {
      stamp += std::chrono::seconds(2);
      fs::last_write_time(custom, stamp, ec);
      if (ec || !api->deploy_config_file("weasel.yaml", "config_version")) return false;
      if (verified()) return true;
    }
    return false;
  } catch (...) {
    return false;
  }
}

// Called under the existing maintenance lock. A rejected or stale deployment
// must not leave a failed draft in native custom.yaml. Restore the exact
// original bytes (including comments), verify the previous compiled settings,
// and do not leave a new custom file if the user had none.
template <typename Work, typename OnRollbackFailure>
inline bool WithCustomizationRollback(RimeApi* api, const fs::path& custom,
                                     const fs::path& compiled, Work work,
                                     OnRollbackFailure on_rollback_failure) {
  std::error_code ec;
  const bool existed = fs::exists(custom, ec);
  if (ec || !fs::is_regular_file(compiled, ec) || ec) return false;
  const auto old_bytes = ReadThemeFile(custom);
  const auto old_compiled = Parse(ReadThemeFile(compiled));
  // Reject a malformed original document before any mutation.
  (void)Parse(old_bytes);
  try {
    if (work()) return true;
  } catch (...) {}
  bool restored = false;
  try {
    const auto matches = [&](const YAML::Node& output) {
      return SameConfig(old_compiled, output, true);
    };
    ec.clear();
    const bool present = fs::exists(custom, ec);
    if (!ec && present == existed && ReadThemeFile(custom) == old_bytes &&
        matches(Parse(ReadThemeFile(compiled)))) return false;
    // A missing/empty original is compiled once with an empty patch to
    // explicitly remove the failed override, then restored to its exact state.
    const bool temporary = old_bytes.empty();
    if (WriteThemeBytes(custom, temporary ? "patch: {}\n" : old_bytes)) {
      const bool deployed = DeployVerified(api, custom, compiled, matches);
      bool source_restored = true;
      if (temporary && existed) source_restored = WriteThemeBytes(custom, old_bytes);
      else if (temporary) {
        ec.clear();
        fs::remove(custom, ec);
        source_restored = !ec && !fs::exists(custom, ec) && !ec;
      }
      restored = deployed && source_restored;
    }
  } catch (...) {}
  if (!restored) on_rollback_failure();
  return false;
}

inline bool SaveAndDeployFontOverride(RimeApi* api, const fs::path& custom,
                                      const fs::path& compiled, YAML::Node root,
                                      const YAML::Node& fonts) {
  StoreFontOverride(root, fonts);
  if (!SaveNativeCustomization(api, custom, root)) return false;
  return DeployVerified(api, custom, compiled, [&](const YAML::Node& output) {
    return FontOverrideMatches(output, fonts);
  });
}

}  // namespace weasel::theme
