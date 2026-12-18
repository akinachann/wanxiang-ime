#pragma once

#include <windows.h>
#include <tlhelp32.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <atlbase.h>
#include <winver.h>
#include <algorithm>
#include <filesystem>
#include <cwchar>
#include <map>
#include <set>
#include <string>
#include <vector>

#pragma comment(lib, "version.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace weasel::app_discovery {
namespace fs = std::filesystem;

inline std::wstring Fold(std::wstring value) {
  for (auto& c : value)
    if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + (L'a' - L'A'));
  return value;
}
inline bool IsExe(const std::wstring& exe) {
  const auto lower = Fold(exe);
  return lower.size() > 4 && lower.compare(lower.size() - 4, 4, L".exe") == 0;
}

struct Candidate {
  std::wstring exe;
  std::wstring name;
  std::vector<std::wstring> names;
  std::vector<std::wstring> paths;
  bool running = false;
  bool visible = false;
  bool installed = false;
};
using Catalog = std::map<std::wstring, Candidate>;

inline void AddUnique(std::vector<std::wstring>& list, const std::wstring& value) {
  if (value.empty() || list.size() >= 16) return;
  const auto lower = Fold(value);
  if (std::none_of(list.begin(), list.end(), [&](const auto& item) {
        return Fold(item) == lower;
      })) list.push_back(value);
}

inline void Add(Catalog& result, const std::wstring& exe, const std::wstring& name,
                const std::wstring& path, bool running, bool visible, bool installed) {
  if (!IsExe(exe)) return;
  const auto key = Fold(exe);
  auto& app = result[key];
  if (app.exe.empty()) app.exe = exe;
  if (app.name.empty() || Fold(app.name) == key)
    app.name = name.empty() ? exe : name;
  AddUnique(app.names, name);
  AddUnique(app.paths, path);
  app.running |= running;
  app.visible |= visible;
  app.installed |= installed;
}
inline void Merge(Catalog& target, const Catalog& source) {
  for (const auto& item : source) {
    const auto& app = item.second;
    Add(target, app.exe, app.name, L"", app.running, app.visible, app.installed);
    auto& result = target[item.first];
    for (const auto& name : app.names) AddUnique(result.names, name);
    for (const auto& path : app.paths) AddUnique(result.paths, path);
  }
}
inline bool Matches(const Candidate& app, const std::wstring& query) {
  if (query.empty()) return true;
  const auto needle = Fold(query);
  const auto contains = [&](const std::wstring& value) {
    return Fold(value).find(needle) != std::wstring::npos;
  };
  return contains(app.name) || contains(app.exe) ||
      std::any_of(app.names.begin(), app.names.end(), contains) ||
      std::any_of(app.paths.begin(), app.paths.end(), contains);
}

inline bool LocalPath(const fs::path& path) {
  const auto root = path.root_path().wstring();
  if (root.size() != 3 || root[1] != L':' || (root[2] != L'\\' && root[2] != L'/')) return false;
  const auto type = GetDriveTypeW(root.c_str());
  return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK;
}

// Read only executable metadata, never execute the target or capture window text.
inline std::wstring FileDescription(const fs::path& path) {
  if (!LocalPath(path)) return {};
  DWORD ignored = 0;
  const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
  if (!size || size > 4 * 1024 * 1024) return {};
  std::vector<BYTE> buffer(size);
  if (!GetFileVersionInfoW(path.c_str(), 0, size, buffer.data())) return {};
  struct Translation { WORD language, codepage; };
  Translation* translations = nullptr;
  UINT length = 0;
  if (!VerQueryValueW(buffer.data(), L"\\VarFileInfo\\Translation",
                      reinterpret_cast<void**>(&translations), &length) ||
      !translations) return {};
  const auto count = length / sizeof(Translation);
  for (const wchar_t* field : {L"FileDescription", L"ProductName"})
    for (UINT i = 0; i < count; ++i) {
      wchar_t key[128]{};
      swprintf_s(key, _countof(key), L"\\StringFileInfo\\%04x%04x\\%ls",
                 static_cast<unsigned>(translations[i].language),
                 static_cast<unsigned>(translations[i].codepage), field);
      wchar_t* value = nullptr;
      UINT chars = 0;
      if (VerQueryValueW(buffer.data(), key, reinterpret_cast<void**>(&value), &chars) &&
          value && chars > 1) return std::wstring(value, chars - 1);
    }
  return {};
}

inline BOOL CALLBACK VisibleWindow(HWND hwnd, LPARAM data) {
  if (IsWindowVisible(hwnd) && !(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid) reinterpret_cast<std::set<DWORD>*>(data)->insert(pid);
  }
  return TRUE;
}
struct Handle {
  HANDLE value = nullptr;
  ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  explicit Handle(HANDLE handle) : value(handle) {}
};
inline void Running(Catalog& result) {
  DWORD session = 0;
  if (!ProcessIdToSessionId(GetCurrentProcessId(), &session)) return;
  std::set<DWORD> visible;
  EnumWindows(VisibleWindow, reinterpret_cast<LPARAM>(&visible));
  const Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
  if (snapshot.value == INVALID_HANDLE_VALUE) return;
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof(entry);
  if (Process32FirstW(snapshot.value, &entry)) do {
    DWORD process_session = 0;
    if (!entry.th32ProcessID || entry.th32ProcessID == GetCurrentProcessId() ||
        !ProcessIdToSessionId(entry.th32ProcessID, &process_session) ||
        process_session != session) continue;
    std::wstring exe = entry.szExeFile;
    std::wstring path;
    const Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                     entry.th32ProcessID));
    if (process.value) {
      std::vector<wchar_t> buffer(32768);
      DWORD length = static_cast<DWORD>(buffer.size());
      if (QueryFullProcessImageNameW(process.value, 0, buffer.data(), &length)) {
        path.assign(buffer.data(), length);
        exe = fs::path(path).filename().wstring();
      }
    }
    const auto key = Fold(exe);
    std::wstring name;
    if (!result.count(key) && !path.empty()) name = FileDescription(fs::path(path));
    Add(result, exe, name, path, true, visible.count(entry.th32ProcessID) != 0, false);
  } while (Process32NextW(snapshot.value, &entry));
}

inline void StartMenu(Catalog& result, REFKNOWNFOLDERID folder) {
  PWSTR raw = nullptr;
  if (FAILED(SHGetKnownFolderPath(folder, KF_FLAG_DONT_VERIFY, nullptr, &raw)) || !raw) return;
  const fs::path root(raw);
  CoTaskMemFree(raw);
  if (!LocalPath(root)) return;
  std::error_code ec;
  fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
  const fs::recursive_directory_iterator end;
  size_t visited = 0;
  while (!ec && it != end && ++visited <= 6000) {
    const auto shortcut = it->path();
    std::error_code type_error;
    if (it->is_regular_file(type_error) && !type_error && Fold(shortcut.extension().wstring()) == L".lnk") {
      ATL::CComPtr<IShellLinkW> link;
      ATL::CComPtr<IPersistFile> persist;
      if (SUCCEEDED(link.CoCreateInstance(CLSID_ShellLink)) &&
          SUCCEEDED(link.QueryInterface(&persist)) &&
          SUCCEEDED(persist->Load(shortcut.c_str(), STGM_READ))) {
        std::vector<wchar_t> raw_path(32768);
        if (SUCCEEDED(link->GetPath(raw_path.data(), static_cast<int>(raw_path.size()),
                                   nullptr, SLGP_RAWPATH)) && raw_path[0]) {
          std::vector<wchar_t> expanded(32768);
          const DWORD length = ExpandEnvironmentStringsW(raw_path.data(), expanded.data(),
                                                         static_cast<DWORD>(expanded.size()));
          if (length && length <= expanded.size()) {
            fs::path target(expanded.data());
            if (LocalPath(target) && IsExe(target.filename().wstring())) {
              std::error_code exists;
              if (fs::is_regular_file(target, exists) && !exists)
                Add(result, target.filename().wstring(), shortcut.stem().wstring(),
                    target.wstring(), false, false, true);
            }
          }
        }
      }
    }
    it.increment(ec);
  }
}

inline Catalog Scan() {
  Catalog result;
  Running(result);
  const auto com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (SUCCEEDED(com)) {
    struct ComGuard { ~ComGuard() { CoUninitialize(); } } guard;
    StartMenu(result, FOLDERID_Programs);
    StartMenu(result, FOLDERID_CommonPrograms);
  }
  return result;
}

}  // namespace weasel::app_discovery
