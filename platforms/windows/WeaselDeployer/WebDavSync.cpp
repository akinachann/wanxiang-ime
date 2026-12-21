// SPDX-License-Identifier: GPL-3.0-only
#include "stdafx.h"
#include "WebDavSync.h"
#include "WebDavClient.h"

#include <WanxiangSyncIdentity.h>
#include <bcrypt.h>
#include <wincred.h>
#ifndef YAML_CPP_STATIC_DEFINE
#define YAML_CPP_STATIC_DEFINE
#endif
#include <yaml-cpp/yaml.h>
#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <utility>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "bcrypt.lib")

namespace weasel::webdav {
namespace fs = std::filesystem;
using namespace detail;

namespace {

constexpr wchar_t kCredential[] = L"WanxiangIME/WebDAV";
constexpr char kCredentialPrefix[] = "WANXIANG-WEBDAV-1\n";
constexpr size_t kMaxCacheSize = 16 * 1024 * 1024;

class File {
 public:
  explicit File(HANDLE value = INVALID_HANDLE_VALUE) : value_(value) {}
  ~File() { Close(); }

  File(const File&) = delete;
  File& operator=(const File&) = delete;
  File(File&& source) noexcept
      : value_(std::exchange(source.value_, INVALID_HANDLE_VALUE)) {}

  HANDLE get() const { return value_; }
  explicit operator bool() const { return value_ != INVALID_HANDLE_VALUE; }

  void Close() {
    if (*this)
      CloseHandle(std::exchange(value_, INVALID_HANDLE_VALUE));
  }

 private:
  HANDLE value_;
};

BY_HANDLE_FILE_INFORMATION Inspect(HANDLE file) {
  BY_HANDLE_FILE_INFORMATION info{};
  if (!GetFileInformationByHandle(file, &info))
    throw Error{L"无法检查本地同步文件"};
  return info;
}

File OpenDirectory(const fs::path& path, bool create = false) {
  if (create && !CreateDirectoryW(path.c_str(), nullptr) &&
      GetLastError() != ERROR_ALREADY_EXISTS)
    throw Error{L"无法创建同步目录：" + path.wstring()};
  File handle(CreateFileW(
      path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
      nullptr, OPEN_EXISTING,
      FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
  if (!handle)
    throw Error{L"无法打开同步目录：" + path.wstring()};
  const auto flags = Inspect(handle.get()).dwFileAttributes;
  if (!(flags & FILE_ATTRIBUTE_DIRECTORY) ||
      (flags & FILE_ATTRIBUTE_REPARSE_POINT))
    throw Error{L"同步目录需要是普通目录：" + path.wstring()};
  return handle;
}

File OpenSnapshot(const fs::path& path, bool allow_missing = false) {
  File file(CreateFileW(
      path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
      FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
  if (!file) {
    const auto error = GetLastError();
    if (allow_missing && weasel::MissingSyncPath(error))
      return file;
    throw Error{L"无法读取词库快照：" + path.wstring()};
  }
  const auto info = Inspect(file.get());
  if ((info.dwFileAttributes &
       (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) ||
      info.nNumberOfLinks != 1)
    throw Error{L"词库快照需要是普通文件：" + path.wstring()};
  return file;
}

std::uint64_t Combine(DWORD high, DWORD low) {
  return (static_cast<std::uint64_t>(high) << 32) | low;
}

struct FileStamp {
  explicit FileStamp(HANDLE file) {
    const auto info = Inspect(file);
    volume = info.dwVolumeSerialNumber;
    id = Combine(info.nFileIndexHigh, info.nFileIndexLow);
    size = Combine(info.nFileSizeHigh, info.nFileSizeLow);
    time = Combine(info.ftLastWriteTime.dwHighDateTime,
                   info.ftLastWriteTime.dwLowDateTime);
    modified = UnixTime(info.ftLastWriteTime);
  }

  bool operator==(const FileStamp& other) const {
    return std::tie(volume, id, size, time) ==
           std::tie(other.volume, other.id, other.size, other.time);
  }

  DWORD volume = 0;
  std::uint64_t id = 0, size = 0, time = 0;
  std::int64_t modified = 0;
};

class Digest {
 public:
  Digest() {
    if (BCryptOpenAlgorithmProvider(&algorithm_, BCRYPT_SHA256_ALGORITHM,
                                    nullptr, 0) != 0)
      throw Error{L"无法初始化同步校验"};
    if (BCryptCreateHash(algorithm_, &hash_, nullptr, 0, nullptr, 0, 0) != 0) {
      BCryptCloseAlgorithmProvider(algorithm_, 0);
      throw Error{L"无法初始化文件摘要"};
    }
  }
  ~Digest() {
    BCryptDestroyHash(hash_);
    BCryptCloseAlgorithmProvider(algorithm_, 0);
  }
  Digest(const Digest&) = delete;
  Digest& operator=(const Digest&) = delete;

  void Add(void* data, ULONG bytes) {
    if (BCryptHashData(hash_, static_cast<PUCHAR>(data), bytes, 0) != 0)
      throw Error{L"无法校验词库快照"};
  }
  std::string Finish() {
    std::array<BYTE, 32> raw{};
    if (BCryptFinishHash(hash_, raw.data(), static_cast<ULONG>(raw.size()),
                         0) != 0)
      throw Error{L"无法生成同步摘要"};
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(2 * raw.size());
    for (BYTE c : raw) {
      result.push_back(hex[c >> 4]);
      result.push_back(hex[c & 0xf]);
    }
    return result;
  }

 private:
  BCRYPT_ALG_HANDLE algorithm_ = nullptr;
  BCRYPT_HASH_HANDLE hash_ = nullptr;
};

void Rewind(HANDLE file) {
  LARGE_INTEGER zero{};
  if (!SetFilePointerEx(file, zero, nullptr, FILE_BEGIN))
    throw Error{L"无法定位词库快照"};
}

std::string FileDigest(HANDLE file, const StopRequested& stop_requested) {
  Rewind(file);
  Digest digest;
  std::array<BYTE, 64 * 1024> buffer;
  for (;;) {
    CheckSyncCancellation(stop_requested);
    DWORD bytes = 0;
    if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()),
                  &bytes, nullptr))
      throw Error{L"无法校验词库快照"};
    if (!bytes)
      break;
    digest.Add(buffer.data(), bytes);
  }
  return digest.Finish();
}

class TemporaryFile {
 public:
  explicit TemporaryFile(const fs::path& directory) {
    static std::atomic<unsigned long> serial{0};
    const auto prefix = L".wanxiang-webdav-" +
                        std::to_wstring(GetCurrentProcessId()) + L"-" +
                        std::to_wstring(GetTickCount64()) + L"-";
    for (int attempt = 0; attempt < 16; ++attempt) {
      auto candidate =
          directory / (prefix + std::to_wstring(++serial) + L".tmp");
      const auto handle =
          CreateFileW(candidate.c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                      nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
      if (handle != INVALID_HANDLE_VALUE) {
        path = std::move(candidate);
        handle_ = handle;
        return;
      }
      if (GetLastError() != ERROR_FILE_EXISTS)
        break;
    }
    throw Error{L"无法创建同步临时文件"};
  }

  ~TemporaryFile() {
    if (handle_ != INVALID_HANDLE_VALUE)
      CloseHandle(handle_);
    if (!path.empty())
      DeleteFileW(path.c_str());
  }
  TemporaryFile(const TemporaryFile&) = delete;
  TemporaryFile& operator=(const TemporaryFile&) = delete;

  HANDLE handle() const { return handle_; }
  void Finish() {
    const auto flushed = FlushFileBuffers(handle_);
    const auto closed =
        CloseHandle(std::exchange(handle_, INVALID_HANDLE_VALUE));
    if (!flushed || !closed)
      throw Error{L"同步临时文件写入失败"};
  }

  void Publish(const fs::path& destination, bool replace) {
    const DWORD flags =
        MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
    if (!MoveFileExW(path.c_str(), destination.c_str(), flags))
      throw Error{L"无法原子写入本地文件：" + destination.filename().wstring()};
    path.clear();
  }

  fs::path path;

 private:
  HANDLE handle_ = INVALID_HANDLE_VALUE;
};

struct Name {
  std::wstring device, filename;
  bool operator<(const Name& other) const {
    return std::tie(device, filename) < std::tie(other.device, other.filename);
  }
  std::wstring Path() const { return device + L"/" + filename; }
};

struct LocalFile {
  FileStamp stamp;
  LocalVersion version;
};

using Records = std::map<std::wstring, SyncRecord>;

struct OrdinalInsensitive {
  bool operator()(const std::wstring& a, const std::wstring& b) const {
    return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()),
                                b.c_str(), static_cast<int>(b.size()),
                                TRUE) == CSTR_LESS_THAN;
  }
};

class Names {
 public:
  void Device(const std::wstring& name) { Track(devices_, name); }
  void Snapshot(const Name& name) { Track(files_, name.Path()); }

 private:
  using Index = std::set<std::wstring, OrdinalInsensitive>;
  static void Track(Index& names, const std::wstring& name) {
    const auto [existing, inserted] = names.insert(name);
    if (!inserted && *existing != name)
      throw Error{L"同步目录有 Windows 无法区分大小写的名称：" + *existing +
                  L" 和 " + name};
  }

  Index devices_, files_;
};

std::map<Name, LocalFile> ListLocal(const fs::path& root, Names& names,
                                  const StopRequested& stop_requested) {
  std::map<Name, LocalFile> files;
  for (const auto& device : fs::directory_iterator(root)) {
    CheckSyncCancellation(stop_requested);
    const auto name = device.path().filename().wstring();
    if (!weasel::ValidSyncId(name))
      continue;
    const auto attrs = GetFileAttributesW(device.path().c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES)
      throw Error{L"无法读取本地同步目录：" + name};
    if (!(attrs & FILE_ATTRIBUTE_DIRECTORY))
      continue;
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT)
      throw Error{L"本地设备目录包含重解析点：" + name};
    auto guard = OpenDirectory(device.path());
    names.Device(name);
    for (const auto& entry : fs::directory_iterator(device.path())) {
      const auto filename = entry.path().filename().wstring();
      if (!SnapshotName(filename) || !weasel::ValidSyncId(filename))
        continue;
      Name key{name, filename};
      names.Snapshot(key);
      auto input = OpenSnapshot(entry.path());
      const FileStamp stamp(input.get());
      files.emplace(
          std::move(key),
          LocalFile{stamp, {FileDigest(input.get(), stop_requested), stamp.modified}});
    }
  }
  return files;
}

std::map<Name, RemoteVersion> ListRemote(Client& client,
                                         Names& names,
                                         std::set<std::wstring>& devices) {
  auto listing = client.List();
  if (!listing) {
    client.EnsureRoot();
    listing = client.List();
    if (!listing)
      throw Error{L"找不到 WebDAV 远端同步目录"};
  }
  std::map<Name, RemoteVersion> files;
  for (const auto& entry : *listing) {
    if (entry.path.empty() && !entry.collection)
      throw Error{L"WebDAV 同步地址指向文件，请填写目录"};
    if (!entry.collection || entry.path.size() != 1)
      continue;
    const auto device = Wide(entry.path.front());
    if (!weasel::ValidSyncId(device))
      continue;
    names.Device(device);
    if (!devices.insert(device).second)
      continue;
    auto contents = client.List(entry.path.front());
    if (!contents) {
      devices.erase(device);
      continue;
    }
    for (const auto& item : *contents) {
      if (item.collection || item.path.size() != 2 ||
          item.path.front() != entry.path.front())
        continue;
      const auto file = Wide(item.path.back());
      if (!SnapshotName(file) || !weasel::ValidSyncId(file))
        continue;
      Name name{device, file};
      names.Snapshot(name);
      if (!files.emplace(std::move(name), item.version).second)
        throw Error{L"远端目录重复返回词库快照：" + file};
    }
  }
  return files;
}

Records LoadRecords(const fs::path& path) {
  auto input = OpenSnapshot(path, true);
  if (!input)
    return {};
  const FileStamp stamp(input.get());
  if (stamp.size > kMaxCacheSize)
    throw Error{L"WebDAV 同步状态文件过大"};
  std::string data(static_cast<size_t>(stamp.size), '\0');
  DWORD read = 0;
  if (!ReadFile(input.get(), data.data(), static_cast<DWORD>(data.size()),
                &read, nullptr) ||
      read != data.size())
    throw Error{L"无法读取 WebDAV 同步状态"};
  try {
    const auto yaml = YAML::Load(data);
    if (!yaml.IsMap() || yaml["version"].as<int>() != 1 ||
        !yaml["files"].IsMap())
      throw Error{L"WebDAV 同步状态格式无效"};
    Records records;
    for (const auto& item : yaml["files"]) {
      const auto file = Wide(item.first.as<std::string>());
      const auto node = item.second;
      SyncRecord record;
      record.local_digest = node["digest"].as<std::string>();
      record.remote.etag = Wide(node["etag"].as<std::string>());
      record.remote.size = node["size"].as<std::int64_t>();
      record.remote.modified = node["modified"].as<std::int64_t>();
      records.emplace(file, std::move(record));
    }
    return records;
  } catch (const YAML::Exception&) {
    throw Error{L"WebDAV 同步状态格式无效"};
  }
}

void SaveRecords(const fs::path& directory,
                 const fs::path& destination,
                 const Records& records) {
  YAML::Emitter yaml;
  yaml << YAML::BeginMap << YAML::Key << "version" << YAML::Value << 1
       << YAML::Key << "files" << YAML::Value << YAML::BeginMap;
  for (const auto& [name, record] : records) {
    yaml << YAML::Key << Utf8(name) << YAML::Value << YAML::BeginMap
         << YAML::Key << "digest" << YAML::Value << record.local_digest
         << YAML::Key << "etag" << YAML::Value << Utf8(record.remote.etag)
         << YAML::Key << "size" << YAML::Value << record.remote.size
         << YAML::Key << "modified" << YAML::Value << record.remote.modified
         << YAML::EndMap;
  }
  yaml << YAML::EndMap << YAML::EndMap;
  if (!yaml.good() || yaml.size() > kMaxCacheSize)
    throw Error{L"WebDAV 同步状态无法写入"};
  TemporaryFile temp(directory);
  DWORD written = 0;
  if (!WriteFile(temp.handle(), yaml.c_str(), static_cast<DWORD>(yaml.size()),
                 &written, nullptr) ||
      written != yaml.size())
    throw Error{L"无法写入 WebDAV 同步状态"};
  temp.Finish();
  temp.Publish(destination, true);
}

fs::path CachePath(const fs::path& state_dir,
                   const fs::path& root,
                   const Client& client,
                   const Settings& settings) {
  auto data = client.Target() + "\n" + Utf8(Trim(settings.username)) + "\n" +
              Utf8(root.wstring());
  Digest digest;
  digest.Add(data.data(), static_cast<ULONG>(data.size()));
  return state_dir / Wide(digest.Finish() + ".yaml");
}

void SetModified(HANDLE file, std::int64_t modified) {
  if (!modified)
    return;
  const auto value =
      static_cast<std::uint64_t>(modified) * 10000000 + 116444736000000000ULL;
  const FILETIME time{static_cast<DWORD>(value),
                      static_cast<DWORD>(value >> 32)};
  if (!SetFileTime(file, nullptr, nullptr, &time))
    throw Error{L"无法设置本地词库快照时间"};
}

// Reject an HTML response or an incomplete EVO header before replacing a
// snapshot. The Rime import still validates all rows and database metadata.
void CheckSnapshotHeader(HANDLE file) {
  Rewind(file);
  std::array<char, 64 * 1024> header;
  DWORD read = 0;
  if (!ReadFile(file, header.data(), static_cast<DWORD>(header.size()), &read,
                nullptr) ||
      !SnapshotHeader(std::string_view(header.data(), read)))
    throw Error{L"远端文件不是完整的 EVO 用户词库快照"};
}

struct Pending {
  Name name;
  std::optional<FileStamp> previous;
  FileStamp staged;
  std::unique_ptr<TemporaryFile> file;
  SyncRecord record;
};

void StoreFailure(Outcome& outcome, const Name& name, const Error& failure) {
  outcome.failures.push_back(name.Path() + L"：" + failure.message);
}

void StoreFailure(Outcome& outcome, const Name& name) {
  outcome.failures.push_back(name.Path() + L"：无法处理本地词库快照");
}

void Publish(const fs::path& root,
             const std::vector<Pending>& downloads,
             Records& records,
             Outcome& outcome) {
  for (const auto& pending : downloads) {
    try {
      const auto dir = root / pending.name.device;
      auto guard = OpenDirectory(dir);
      const auto destination = dir / pending.name.filename;
      auto target = OpenSnapshot(destination, true);
      if (static_cast<bool>(target) != pending.previous.has_value() ||
          (target && !(FileStamp(target.get()) == *pending.previous)))
        throw Error{L"本地快照刚刚发生变化，请重新同步"};
      auto stage = OpenSnapshot(pending.file->path);
      if (!(FileStamp(stage.get()) == pending.staged))
        throw Error{L"同步临时文件已变化，请重新同步"};
      stage.Close();
      target.Close();
      pending.file->Publish(destination, pending.previous.has_value());
      records[pending.name.Path()] = pending.record;
      ++outcome.downloaded;
    } catch (const Error& failure) {
      StoreFailure(outcome, pending.name, failure);
    } catch (const std::exception&) {
      StoreFailure(outcome, pending.name);
    }
  }
}

}  // namespace

std::optional<Settings> LoadSettings(std::wstring& error) {
  error.clear();
  PCREDENTIALW credential = nullptr;
  if (!CredReadW(kCredential, CRED_TYPE_GENERIC, 0, &credential)) {
    if (GetLastError() != ERROR_NOT_FOUND)
      error = L"无法从 Windows 凭据管理器读取 WebDAV 设置";
    return std::nullopt;
  }
  struct Cleanup {
    PCREDENTIALW credential;
    ~Cleanup() {
      if (credential->CredentialBlobSize)
        SecureZeroMemory(credential->CredentialBlob,
                         credential->CredentialBlobSize);
      CredFree(credential);
    }
  } cleanup{credential};
  try {
    if (!credential->CredentialBlob || !credential->CredentialBlobSize)
      throw Error{L"Windows 中的 WebDAV 设置无效，请重新保存"};
    std::string_view value(
        reinterpret_cast<const char*>(credential->CredentialBlob),
        credential->CredentialBlobSize);
    constexpr std::string_view prefix(kCredentialPrefix);
    if (value.substr(0, prefix.size()) != prefix)
      throw Error{L"Windows 中的 WebDAV 设置无效，请重新保存"};
    value.remove_prefix(prefix.size());
    const auto first = value.find('\n');
    const auto second =
        first == std::string_view::npos ? first : value.find('\n', first + 1);
    if (second == std::string_view::npos)
      throw Error{L"Windows 中的 WebDAV 设置无效，请重新保存"};
    return Settings{Wide(value.substr(0, first)),
                    Wide(value.substr(first + 1, second - first - 1)),
                    credential->UserName ? credential->UserName : L"",
                    Wide(value.substr(second + 1))};
  } catch (const Error& failure) {
    error = failure.message;
    return std::nullopt;
  }
}

bool SaveSettings(const Settings& settings, std::wstring& error) {
  error.clear();
  try {
    auto server = Trim(settings.server);
    if (server.empty()) {
      if (!CredDeleteW(kCredential, CRED_TYPE_GENERIC, 0) &&
          GetLastError() != ERROR_NOT_FOUND)
        throw Error{L"无法清除 Windows 中的 WebDAV 设置"};
      return true;
    }
    ParseEndpoint(settings);
    if (settings.collection.find_first_of(L"\r\n") != std::wstring::npos ||
        settings.collection.find(L'\0') != std::wstring::npos ||
        settings.password.find(L'\0') != std::wstring::npos)
      throw Error{L"WebDAV 设置包含无效字符"};
    auto username = Trim(settings.username);
    auto data = kCredentialPrefix + Utf8(server) + "\n" +
                Utf8(Trim(settings.collection)) + "\n" +
                Utf8(settings.password);
    struct Wipe {
      std::string& data;
      ~Wipe() { SecureZeroMemory(data.data(), data.size()); }
    } wipe{data};
    if (data.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE ||
        username.size() > CRED_MAX_USERNAME_LENGTH)
      throw Error{L"WebDAV 设置超出 Windows 凭据管理器长度限制"};
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<wchar_t*>(kCredential);
    credential.UserName = username.empty() ? nullptr : username.data();
    credential.CredentialBlob = reinterpret_cast<BYTE*>(data.data());
    credential.CredentialBlobSize = static_cast<DWORD>(data.size());
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    if (!CredWriteW(&credential, 0))
      throw Error{L"无法将 WebDAV 设置保存到 Windows 凭据管理器"};
    return true;
  } catch (const Error& failure) {
    error = failure.message;
    return false;
  }
}

bool TestConnection(const Settings& settings, std::wstring& error) {
  error.clear();
  try {
    Client client(settings);
    client.CheckConnection();
    return true;
  } catch (const Error& failure) {
    error = failure.message;
  } catch (const std::exception&) {
    error = L"无法完成 WebDAV 连接测试";
  }
  return false;
}

bool SyncSnapshots(const Settings& settings,
                   const fs::path& sync_root,
                   const fs::path& state_dir,
                   const std::wstring& current_device,
                   const ApplyDownloads& apply,
                   Outcome& outcome,
                   const StopRequested& stop_requested) {
  try {
    CheckSyncCancellation(stop_requested);
    if (!sync_root.is_absolute() || !weasel::ValidSyncId(current_device))
      throw Error{L"无法确认本机同步目录或设备 ID"};
    auto local_dir = OpenDirectory(sync_root, true);
    auto cache_dir = OpenDirectory(state_dir, true);
    Client client(settings, stop_requested);
    const auto cache = CachePath(state_dir, sync_root, client, settings);
    auto records = LoadRecords(cache);
    Names names;
    names.Device(current_device);
    const auto local = ListLocal(sync_root, names, stop_requested);
    std::set<std::wstring> devices;
    const auto remote = ListRemote(client, names, devices);

    std::set<Name> all;
    for (const auto& [name, file] : local)
      all.insert(name);
    for (const auto& [name, file] : remote)
      all.insert(name);
    std::vector<Pending> downloads;
    for (const auto& name : all) {
      CheckSyncCancellation(stop_requested);
      const auto current = local.find(name);
      const auto other = remote.find(name);
      const auto synced = records.find(name.Path());
      const auto existing = current == local.end() ? nullptr : &current->second;
      const auto observed = other == remote.end() ? nullptr : &other->second;
      const auto decision =
          ChooseTransfer(existing ? &existing->version : nullptr, observed,
                         synced == records.end() ? nullptr : &synced->second);
      if (decision.transfer == Transfer::None)
        continue;
      if (decision.conflict)
        ++outcome.conflicts;
      try {
        const auto device = Utf8(name.device);
        const auto filename = Utf8(name.filename);
        const auto dir = sync_root / name.device;
        auto guard =
            OpenDirectory(dir, decision.transfer == Transfer::Download);
        if (decision.transfer == Transfer::Upload) {
          auto file = OpenSnapshot(dir / name.filename);
          if (!(FileStamp(file.get()) == existing->stamp))
            throw Error{L"本地词库刚刚发生变化，请重新同步"};
          if (!devices.count(name.device)) {
            client.EnsureDevice(device);
            devices.insert(name.device);
          }
          const auto version = client.Upload(device, filename, file.get(),
                                             existing->stamp.size, observed);
          records[name.Path()] = {existing->version.digest, version};
          ++outcome.uploaded;
        } else {
          auto stage = std::make_unique<TemporaryFile>(dir);
          client.Download(device, filename, stage->handle(), *observed);
          CheckSnapshotHeader(stage->handle());
          const auto digest = FileDigest(stage->handle(), stop_requested);
          if (name.device == current_device) {
            if (!existing || digest != existing->version.digest)
              throw Error{
                  L"远端已有同一同步 ID 的不同快照，请为各设备设置不同的同步 "
                  L"ID"};
            records[name.Path()] = {digest, *observed};
            continue;
          }
          SetModified(stage->handle(), observed->modified);
          stage->Finish();
          auto finalized = OpenSnapshot(stage->path);
          const FileStamp staged(finalized.get());
          downloads.push_back({name,
                               existing
                                   ? std::optional<FileStamp>(existing->stamp)
                                   : std::nullopt,
                               staged,
                               std::move(stage),
                               {digest, *observed}});
        }
      } catch (const Error& failure) {
        StoreFailure(outcome, name, failure);
      } catch (const std::exception&) {
        StoreFailure(outcome, name);
      }
    }

    CheckSyncCancellation(stop_requested);
    const bool applied = downloads.empty() || apply([&] {
                           Publish(sync_root, downloads, records, outcome);
                         });
    std::set<std::wstring> present;
    for (const auto& name : all)
      present.insert(name.Path());
    for (auto it = records.begin(); it != records.end();) {
      if (present.count(it->first))
        ++it;
      else
        it = records.erase(it);
    }
    SaveRecords(state_dir, cache, records);
    return applied && outcome.failures.empty();
  } catch (const Error& failure) {
    outcome.error = failure.message;
  } catch (const std::exception&) {
    outcome.error = L"无法读写本地词库或 WebDAV 同步状态";
  }
  return false;
}

}  // namespace weasel::webdav
