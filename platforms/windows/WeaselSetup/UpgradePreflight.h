#pragma once

// Executed from a temporary copy of the new setup binary. An old installation
// need not support a new shutdown protocol. Never force-terminate a process.
#include <windows.h>
#include <tlhelp32.h>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace wanxiang::installer {
namespace fs = std::filesystem;
constexpr int kBusy = 28;
constexpr int kPreflightFailed = 29;

class Handle {
 public:
  explicit Handle(HANDLE value = nullptr) : value_(value) {}
  ~Handle() { if (*this) CloseHandle(value_); }
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  Handle(Handle&& other) noexcept : value_(std::exchange(other.value_, nullptr)) {}
  Handle& operator=(Handle&& other) noexcept {
    if (this != &other) {
      if (*this) CloseHandle(value_);
      value_ = std::exchange(other.value_, nullptr);
    }
    return *this;
  }
  explicit operator bool() const {
    return value_ && value_ != INVALID_HANDLE_VALUE;
  }
  HANDLE get() const { return value_; }
 private:
  HANDLE value_;
};

struct Process {
  DWORD id;
  Handle handle;
};

inline bool SamePath(const fs::path& a, const fs::path& b) {
  std::error_code ec;
  return fs::equivalent(a, b, ec) && !ec;
}

inline bool CollectProcesses(const fs::path& root, const wchar_t* name,
                             std::vector<Process>& result) {
  result.clear();
  Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
  if (!snapshot) return false;
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof(entry);
  if (!Process32FirstW(snapshot.get(), &entry)) return false;
  do {
    if (entry.th32ProcessID == GetCurrentProcessId() ||
        _wcsicmp(entry.szExeFile, name) != 0)
      continue;
    Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE,
                               FALSE, entry.th32ProcessID));
    if (!process) continue;
    wchar_t image[32768]{};
    DWORD length = static_cast<DWORD>(_countof(image));
    if (!QueryFullProcessImageNameW(process.get(), 0, image, &length))
      continue;
    // File identity, rather than process name alone, prevents accidentally
    // closing another installation or a similarly named executable.
    if (SamePath(root / name, fs::path(image)))
      result.push_back({entry.th32ProcessID, std::move(process)});
  } while (Process32NextW(snapshot.get(), &entry));
  return GetLastError() == ERROR_NO_MORE_FILES;
}

inline BOOL CALLBACK RequestWindowClose(HWND window, LPARAM value) {
  const auto* process = reinterpret_cast<const Process*>(value);
  DWORD pid = 0;
  GetWindowThreadProcessId(window, &pid);
  if (pid != process->id ||
      WaitForSingleObject(process->handle.get(), 0) != WAIT_TIMEOUT)
    return TRUE;
  if (IsWindowVisible(window) && IsWindowEnabled(window) &&
      !GetWindow(window, GW_OWNER)) {
    // WM_CLOSE preserves the application's unsaved-change confirmation and
    // its protection against interruption of deployment or synchronization.
    AllowSetForegroundWindow(pid);
    if (IsIconic(window)) ShowWindowAsync(window, SW_RESTORE);
    SetForegroundWindow(window);
    PostMessageW(window, WM_CLOSE, 0, 0);
  }
  return TRUE;
}

inline DWORD Remaining(ULONGLONG deadline) {
  const auto now = GetTickCount64();
  return now < deadline ? static_cast<DWORD>(deadline - now) : 0;
}

inline bool WaitForProcesses(const std::vector<Process>& processes,
                             ULONGLONG deadline) {
  for (const auto& process : processes)
    if (WaitForSingleObject(process.handle.get(), Remaining(deadline)) != WAIT_OBJECT_0)
      return false;
  return true;
}

inline bool StopServer(const fs::path& root, ULONGLONG deadline) {
  const auto executable = root / L"WanxiangServer.exe";
  std::wstring command = L"\"" + executable.wstring() + L"\" /q";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION info{};
  if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr,
                      FALSE, 0, nullptr, root.c_str(), &startup, &info))
    return false;
  Handle process(info.hProcess), thread(info.hThread);
  if (WaitForSingleObject(process.get(), Remaining(deadline)) != WAIT_OBJECT_0)
    return false;
  DWORD exit_code = 1;
  return GetExitCodeProcess(process.get(), &exit_code) && exit_code == 0;
}

inline bool CanReplaceFile(const fs::path& path) {
  const DWORD attrs = GetFileAttributesW(path.c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES) {
    const DWORD error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
  }
  if (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
    return false;
  // Probe without modifying the file; a loaded executable or DLL, an
  // incompatible file lock, or insufficient access all fail here.
  Handle file(CreateFileW(path.c_str(), GENERIC_WRITE,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
  return static_cast<bool>(file);
}

inline bool CanRemoveSchemeTree(const fs::path& path,
                                bool directory_required = true) {
  const DWORD attrs = GetFileAttributesW(path.c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES) {
    const DWORD error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
  }
  // Never descend into links that could point outside the installed payload.
  if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) ||
      (directory_required && !(attrs & FILE_ATTRIBUTE_DIRECTORY)))
    return false;

  // Probe DELETE sharing on the entire tree before changing installed files.
  // A directory-only probe cannot detect a locked Lua/dictionary descendant.
  // This is not a guarantee against later locks; the installer still checks
  // that recursive deletion really removed the directory before extraction.
  Handle entry(CreateFileW(
      path.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
      nullptr, OPEN_EXISTING,
      FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
  if (!entry) return false;
  if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) return true;
  std::error_code ec;
  fs::directory_iterator it(path, ec), end;
  if (ec) return false;
  for (; it != end; it.increment(ec)) {
    if (ec || !CanRemoveSchemeTree(it->path(), false)) return false;
  }
  return !ec;
}

inline int PrepareUpdate(const fs::path& root) {
  std::vector<Process> settings, server, setup;
  if (!CollectProcesses(root, L"WanxiangDeployer.exe", settings) ||
      !CollectProcesses(root, L"WanxiangSetup.exe", setup))
    return kPreflightFailed;
  // Respect the existing WM_CLOSE handler: active maintenance and modal
  // confirmations remain under the user's control.
  const auto deadline = GetTickCount64() + 15000;
  for (const auto& process : settings)
    EnumWindows(RequestWindowClose, reinterpret_cast<LPARAM>(&process));
  if (!WaitForProcesses(settings, deadline) || !WaitForProcesses(setup, deadline))
    return kBusy;

  if (!CollectProcesses(root, L"WanxiangServer.exe", server))
    return kPreflightFailed;
  if (!server.empty() &&
      (!StopServer(root, GetTickCount64() + 10000) ||
       !WaitForProcesses(server, GetTickCount64() + 10000)))
    return kBusy;

  // If a component restarted during shutdown, refuse the upgrade instead of
  // overwriting an image that has just been loaded again.
  if (!CollectProcesses(root, L"WanxiangDeployer.exe", settings) ||
      !CollectProcesses(root, L"WanxiangServer.exe", server) ||
      !CollectProcesses(root, L"WanxiangSetup.exe", setup))
    return kPreflightFailed;
  if (!settings.empty() || !server.empty() || !setup.empty()) return kBusy;

  // Verify the program binaries that will be overwritten, even if a process
  // could not be opened during enumeration. Do this before any extraction.
  for (const auto* name : {L"WanxiangDeployer.exe", L"WanxiangServer.exe",
                           L"WanxiangSetup.exe", L"rime.dll", L"wanxiang.dll",
                           L"wanxiangx64.dll"})
    if (!CanReplaceFile(root / name)) return kBusy;
  for (const auto* name : {L"data", L"data.next", L"data.previous"})
    if (!CanRemoveSchemeTree(root / name)) return kBusy;
  return 0;
}

}  // namespace wanxiang::installer
