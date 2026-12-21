// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "WebDavSync.h"
#include <WanxiangWebDavPlan.h>
#include <windows.h>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace weasel::webdav::detail {

struct Error {
  std::wstring message;
};

inline void CheckSyncCancellation(const StopRequested& stop_requested) {
  if (stop_requested && stop_requested()) throw Error{L"定时 WebDAV 同步已停止"};
}

std::wstring Trim(std::wstring_view value);
std::string Utf8(std::wstring_view value);
std::wstring Wide(std::string_view value);
std::int64_t UnixTime(FILETIME time);

struct Endpoint {
  std::wstring host;
  unsigned short port = 0;
  bool secure = false;
  std::string base;
  std::vector<std::string> collection;
};

Endpoint ParseEndpoint(const Settings& settings);

struct AddressFields {
  bool secure = true;
  std::wstring host, port, directory;

  std::wstring Origin() const;
  std::optional<std::wstring> RelativeDirectory() const;
};

std::optional<AddressFields> SplitAddress(std::wstring_view url);
std::optional<AddressFields> ResolveAddress(const AddressFields& fields);

struct Entry {
  std::vector<std::string> path;
  bool collection = false;
  RemoteVersion version;
};

class Client {
 public:
  explicit Client(const Settings& settings, StopRequested stop_requested = {});
  ~Client();

  std::string Target() const;
  void CheckConnection();
  void EnsureRoot();
  void EnsureDevice(std::string_view device);
  std::optional<std::vector<Entry>> List(std::string_view device = {});
  RemoteVersion Upload(std::string_view device,
                       std::string_view filename,
                       HANDLE input,
                       std::uint64_t length,
                       const RemoteVersion* observed);
  void Download(std::string_view device,
                std::string_view filename,
                HANDLE output,
                const RemoteVersion& observed);

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace weasel::webdav::detail
