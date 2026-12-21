// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace weasel::webdav {

struct Settings {
  std::wstring server;
  std::wstring collection = L"home/rime-sync";
  std::wstring username;
  std::wstring password;
};

struct Outcome {
  size_t uploaded = 0;
  size_t downloaded = 0;
  size_t conflicts = 0;
  std::vector<std::wstring> failures;
  std::wstring error;
};

std::optional<Settings> LoadSettings(std::wstring& error);
bool SaveSettings(const Settings& settings, std::wstring& error);
bool TestConnection(const Settings& settings, std::wstring& error);

// The caller runs the synchronous publication callback while the Rime
// maintenance gate is held, then asks Rime to merge the new snapshots.
using ApplyDownloads =
    std::function<bool(const std::function<void()>& publish)>;
using StopRequested = std::function<bool()>;

bool SyncSnapshots(const Settings& settings,
                   const std::filesystem::path& sync_root,
                   const std::filesystem::path& state_dir,
                   const std::wstring& current_device,
                   const ApplyDownloads& apply,
                   Outcome& outcome,
                   const StopRequested& stop_requested = {});

}  // namespace weasel::webdav
