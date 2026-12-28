// WeaselSetup.cpp : main source file for WanxiangSetup.exe
//

#include "stdafx.h"

#include "resource.h"
#include "WeaselUtility.h"
#include <thread>
#include <sddl.h>
#include <vector>

#include "InstallOptionsDlg.h"
#include "UpgradePreflight.h"

#include <ShellScalingApi.h>
#include <exdisp.h>
#include <shldisp.h>
#include <shlobj.h>
#include <shlguid.h>
#include <servprov.h>
#include <atlcomcli.h>
#pragma comment(lib, "Shcore.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "uuid.lib")
CAppModule _Module;

static int Run(LPTSTR lpCmdLine);
static bool IsProcAdmin();
static int RestartAsAdmin(LPTSTR lpCmdLine);

int WINAPI _tWinMain(HINSTANCE hInstance,
                     HINSTANCE /*hPrevInstance*/,
                     LPTSTR lpstrCmdLine,
                     int /*nCmdShow*/) {
  HRESULT hRes = ::CoInitialize(NULL);
  ATLASSERT(SUCCEEDED(hRes));
  SetProcessDpiAwareness(PROCESS_PER_MONITOR_DPI_AWARE);

  AtlInitCommonControls(
      ICC_BAR_CLASSES);  // add flags to support other controls

  hRes = _Module.Init(NULL, hInstance);
  ATLASSERT(SUCCEEDED(hRes));

  LANGID langId = get_language_id();
  SetThreadUILanguage(langId);
  SetThreadLocale(langId);

  int nRet = Run(lpstrCmdLine);

  _Module.Term();
  ::CoUninitialize();

  return nRet;
}
int install(const std::wstring& profile, bool silent);
int uninstall(bool silent);
bool has_installed();

static std::wstring install_dir() {
  WCHAR exe_path[MAX_PATH] = {0};
  GetModuleFileNameW(GetModuleHandle(NULL), exe_path, _countof(exe_path));
  std::wstring dir(exe_path);
  size_t pos = dir.find_last_of(L"\\");
  dir.resize(pos);
  return dir;
}

// Launch in the existing desktop Explorer's identity, not the elevated
// installer account. Service startup and optional settings are independent.
static int LaunchForDesktopUser(const wchar_t* executable, const wchar_t* arguments,
                                int show) {
  const auto root = install_dir();
  const auto target = root + L"\\" + executable;
  if (GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES) return 1;
  CComPtr<IShellWindows> windows;
  HRESULT hr = windows.CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER);
  if (FAILED(hr)) return 1;
  CComVariant location(static_cast<long>(CSIDL_DESKTOP));
  CComVariant empty;
  long desktop_handle = 0;
  CComPtr<IDispatch> desktop;
  hr = windows->FindWindowSW(&location, &empty, SWC_DESKTOP, &desktop_handle,
                              SWFO_NEEDDISPATCH, &desktop);
  if (FAILED(hr) || !desktop) return 1;
  CComQIPtr<IServiceProvider> provider(desktop);
  if (!provider) return 1;
  CComPtr<IShellBrowser> browser;
  hr = provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser));
  if (FAILED(hr) || !browser) return 1;
  CComPtr<IShellView> view;
  hr = browser->QueryActiveShellView(&view);
  if (FAILED(hr) || !view) return 1;
  CComPtr<IDispatch> background;
  hr = view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARGS(&background));
  if (FAILED(hr) || !background) return 1;
  CComQIPtr<IShellFolderViewDual> folder(background);
  if (!folder) return 1;
  CComPtr<IDispatch> application;
  hr = folder->get_Application(&application);
  if (FAILED(hr) || !application) return 1;
  CComQIPtr<IShellDispatch2> shell(application);
  if (!shell) return 1;
  hr = shell->ShellExecute(CComBSTR(target.c_str()), CComVariant(arguments),
                           CComVariant(root.c_str()), CComVariant(L"open"),
                           CComVariant(static_cast<long>(show)));
  return SUCCEEDED(hr) ? 0 : 1;
}

static int LaunchSettingsForDesktopUser() {
  return LaunchForDesktopUser(L"WanxiangDeployer.exe", L"/install", SW_SHOWNORMAL);
}

static int LaunchServiceForDesktopUser() {
  return LaunchForDesktopUser(L"WanxiangServer.exe", L"/start", SW_HIDE);
}

static int CustomInstall(bool installing) {
  std::wstring profile = L"hans";
  bool silent = false;
  std::wstring user_dir;

  const WCHAR KEY[] = L"Software\\Wanxiang\\IME";
  HKEY hKey;
  LSTATUS ret = RegOpenKey(HKEY_CURRENT_USER, KEY, &hKey);
  if (ret == ERROR_SUCCESS) {
    WCHAR value[MAX_PATH];
    DWORD len = sizeof(value);
    DWORD type = 0;
    DWORD data = 0;
    ret =
        RegQueryValueEx(hKey, L"UserDataDir", NULL, &type, (LPBYTE)value, &len);
    if (ret == ERROR_SUCCESS && type == REG_SZ) {
      user_dir = value;
    }
    len = sizeof(value);
    ret = RegQueryValueEx(hKey, L"Profile", NULL, &type, (LPBYTE)value, &len);
    if (ret == ERROR_SUCCESS && type == REG_SZ && value[0] != L'\0') {
      profile = value;
      if (installing)
        silent = true;
    } else {
      len = sizeof(data);
      ret = RegQueryValueEx(hKey, L"Hant", NULL, &type, (LPBYTE)&data, &len);
      if (ret == ERROR_SUCCESS && type == REG_DWORD) {
        profile = (data != 0) ? L"hant" : L"hans";
        if (installing)
          silent = true;
      }
    }
    RegCloseKey(hKey);
  }
  bool _has_installed = !installing && has_installed();
  if (!silent) {
    InstallOptionsDialog dlg;
    dlg.installed = _has_installed;
    dlg.profile = profile;
    dlg.user_dir = user_dir;
    if (IDOK != dlg.DoModal()) {
      if (!installing)
        return 1;  // aborted by user
    } else {
      profile = dlg.profile;
      user_dir = dlg.user_dir;
      _has_installed = dlg.installed;
    }
  }
  if (!_has_installed)
    if (0 != install(profile, silent))
      return 1;

  if (user_dir.empty()) {
    user_dir = WanxiangDefaultUserDataPath().wstring();
  }
  ret = SetRegKeyValue(HKEY_CURRENT_USER, KEY, L"UserDataDir", user_dir.c_str(),
                       REG_SZ, false);
  if (FAILED(HRESULT_FROM_WIN32(ret))) {
    MSG_BY_IDS(IDS_STR_ERR_WRITE_USER_DIR, IDS_STR_INSTALL_FAILED,
               MB_ICONERROR | MB_OK);
    return 1;
  }
  ret = SetRegKeyValue(HKEY_CURRENT_USER, KEY, L"Profile", profile.c_str(),
                       REG_SZ, false);
  if (FAILED(HRESULT_FROM_WIN32(ret))) {
    MSG_BY_IDS(IDS_STR_ERR_WRITE_PROFILE, IDS_STR_INSTALL_FAILED,
               MB_ICONERROR | MB_OK);
    return 1;
  }

  ret = SetRegKeyValue(HKEY_CURRENT_USER, KEY, L"Hant",
                       (profile == L"hant" ? 1 : 0), REG_DWORD, false);
  if (FAILED(HRESULT_FROM_WIN32(ret))) {
    MSG_BY_IDS(IDS_STR_ERR_WRITE_HANT, IDS_STR_INSTALL_FAILED,
               MB_ICONERROR | MB_OK);
    return 1;
  }
  if (_has_installed) {
    std::wstring dir(install_dir());
    std::thread th([dir]() {
      ShellExecuteW(NULL, NULL, (dir + L"\\WanxiangServer.exe").c_str(), L"/q",
                    NULL, SW_SHOWNORMAL);
      Sleep(500);
      ShellExecuteW(NULL, NULL, (dir + L"\\WanxiangServer.exe").c_str(), L"",
                    NULL, SW_SHOWNORMAL);
      Sleep(500);
      ShellExecuteW(NULL, NULL, (dir + L"\\WanxiangDeployer.exe").c_str(),
                    L"/deploy", NULL, SW_HIDE);
    });
    th.detach();
    MSG_BY_IDS(IDS_STR_MODIFY_SUCCESS_INFO, IDS_STR_MODIFY_SUCCESS_CAP,
               MB_ICONINFORMATION | MB_OK);
  }

  return 0;
}

LPCTSTR GetParamByPrefix(LPCTSTR lpCmdLine, LPCTSTR prefix) {
  return (wcsncmp(lpCmdLine, prefix, wcslen(prefix)) == 0)
             ? (lpCmdLine + wcslen(prefix))
             : 0;
}

// The interactive desktop can belong to a different account than the
// elevated installer. Only write the selected path, never touch its contents
// as administrator. The desktop user's service opens the directory.
static int SetDesktopUserDirectory(const wchar_t* path) {
  if (!path || !*path || wcslen(path) >= 240 || !fs::path(path).is_absolute())
    return 1;
  DWORD pid = 0;
  if (!GetWindowThreadProcessId(GetShellWindow(), &pid) || !pid) return 1;
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!process) return 1;
  HANDLE token = nullptr;
  const BOOL opened = OpenProcessToken(process, TOKEN_QUERY, &token);
  CloseHandle(process);
  if (!opened) return 1;
  DWORD length = 0;
  GetTokenInformation(token, TokenUser, nullptr, 0, &length);
  std::vector<BYTE> buffer(length);
  const BOOL read = length && GetTokenInformation(token, TokenUser,
      buffer.data(), length, &length);
  CloseHandle(token);
  if (!read) return 1;
  LPWSTR sid = nullptr;
  if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid,
                             &sid)) return 1;
  const std::wstring key = std::wstring(sid) + L"\\Software\\Wanxiang\\IME";
  LocalFree(sid);
  return RegSetKeyValueW(HKEY_USERS, key.c_str(), L"UserDataDir", REG_SZ, path,
      static_cast<DWORD>((wcslen(path) + 1) * sizeof(wchar_t))) == ERROR_SUCCESS ? 0 : 1;
}

static int Run(LPTSTR lpCmdLine) {
  if (auto path = GetParamByPrefix(lpCmdLine, L"/desktop-userdir:"))
    return SetDesktopUserDirectory(path);
  constexpr bool silent = true;
  if (!wcscmp(L"/launch-settings", lpCmdLine) ||
      !wcscmp(L"/launch-settings-model", lpCmdLine) ||
      !wcscmp(L"/launch-model", lpCmdLine) ||
      !wcscmp(L"/launch-service", lpCmdLine)) {
    try {
      if (!wcscmp(L"/launch-settings-model", lpCmdLine))
        return LaunchForDesktopUser(L"WanxiangDeployer.exe", L"/install-model", SW_SHOWNORMAL);
      if (!wcscmp(L"/launch-model", lpCmdLine))
        return LaunchForDesktopUser(L"WanxiangDeployer.exe", L"/download-model", SW_SHOWNORMAL);
      return !wcscmp(L"/launch-service", lpCmdLine)
          ? LaunchServiceForDesktopUser() : LaunchSettingsForDesktopUser();
    } catch (...) {
      return 1;
    }
  }
  // The installer extracts this new helper to its private temp directory.
  // Only the already registered installation is eligible for this command.
  if (auto path = GetParamByPrefix(lpCmdLine, L"/prepare-update:")) {
    if (!IsProcAdmin()) return wanxiang::installer::kPreflightFailed;
    try {
      std::wstring root(path);
      if (root.size() >= 2 && root.front() == L'"' && root.back() == L'"')
        root = root.substr(1, root.size() - 2);
      std::wstring registered;
      if (RegGetStringValue(HKEY_LOCAL_MACHINE, L"Software\\Wanxiang\\IME",
                            L"InstallDir", registered, KEY_WOW64_32KEY) != ERROR_SUCCESS ||
          root.empty() || registered.empty() ||
          !wanxiang::installer::SamePath(fs::path(root), fs::path(registered)))
        return wanxiang::installer::kPreflightFailed;
      return wanxiang::installer::PrepareUpdate(fs::path(root));
    } catch (...) {
      return wanxiang::installer::kPreflightFailed;
    }
  }
  // parameter /? or /help to show commandline args
  if (!wcscmp(L"/?", lpCmdLine) || !wcscmp(L"/help", lpCmdLine)) {
    WCHAR msg[1024] = {0};
    if (LoadString(GetModuleHandle(NULL), IDS_STR_HELP, msg,
                   sizeof(msg) / sizeof(TCHAR))) {
      MessageBox(NULL, msg, L"WanxiangSetup", MB_ICONINFORMATION | MB_OK);
    } else {
      MessageBox(
          NULL,
          L"Usage: WanxiangSetup.exe [options]\n"
          L"/? or /help    - Show this help message\n"
          L"/u             - Uninstall Wanxiang Pinyin\n"
          L"/i             - Install Wanxiang Pinyin\n"
          L"/s             - Install Wanxiang Pinyin (Simplified Chinese)\n"
          L"/t             - Install Wanxiang Pinyin (Traditional Chinese)\n"
          L"/hk            - Install Wanxiang Pinyin (Traditional Chinese, Hong Kong)\n"
          L"/mc            - Install Wanxiang Pinyin (Traditional Chinese, Macao)\n"
          L"/sg            - Install Wanxiang Pinyin (Simplified Chinese, Singapore)\n"
          L"/ls            - Set Wanxiang language to Simplified Chinese\n"
          L"/lt            - Set Wanxiang language to Traditional Chinese\n"
          L"/le            - Set Wanxiang language to English\n"
          L"/eu            - Enable automatic update check\n"
          L"/du            - Disable automatic update check\n"
          L"/toggleime     - Toggle IME on open/close(ctrl+space)\n"
          L"/toggleascii   - Toggle ASCII on open/close(ctrl+space)\n"
          L"/testing       - Set update channel to testing\n"
          L"/release       - Set update channel to release\n"
          L"/userdir:<dir> - Set user directory\n",
          L"WanxiangSetup", MB_ICONINFORMATION | MB_OK);
    }
    return 0;
  }
  bool uninstalling = !wcscmp(L"/u", lpCmdLine);
  if (uninstalling) {
    if (IsProcAdmin())
      return uninstall(silent);
    else
      return RestartAsAdmin(lpCmdLine);
  }

  if (auto res = GetParamByPrefix(lpCmdLine, L"/userdir:")) {
    return SetRegKeyValue(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME",
                          L"UserDataDir", res, REG_SZ);
  }

  if (!wcscmp(L"/ls", lpCmdLine)) {
    return SetRegKeyValue(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME",
                          L"Language", L"chs", REG_SZ);
  } else if (!wcscmp(L"/lt", lpCmdLine)) {
    return SetRegKeyValue(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME",
                          L"Language", L"cht", REG_SZ);
  } else if (!wcscmp(L"/le", lpCmdLine)) {
    return SetRegKeyValue(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME",
                          L"Language", L"eng", REG_SZ);
  }

  if (!wcscmp(L"/eu", lpCmdLine)) {
    return SetRegKeyValue(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME\\Updates",
                          L"CheckForUpdates", L"1", REG_SZ);
  }
  if (!wcscmp(L"/du", lpCmdLine)) {
    return SetRegKeyValue(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME\\Updates",
                          L"CheckForUpdates", L"0", REG_SZ);
  }

  if (!wcscmp(L"/toggleime", lpCmdLine)) {
    return SetRegKeyValue(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME",
                          L"ToggleImeOnOpenClose", L"yes", REG_SZ);
  }
  if (!wcscmp(L"/toggleascii", lpCmdLine)) {
    return SetRegKeyValue(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME",
                          L"ToggleImeOnOpenClose", L"no", REG_SZ);
  }
  if (!wcscmp(L"/testing", lpCmdLine)) {
    return SetRegKeyValue(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME",
                          L"UpdateChannel", L"testing", REG_SZ);
  }
  if (!wcscmp(L"/release", lpCmdLine)) {
    return SetRegKeyValue(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME",
                          L"UpdateChannel", L"release", REG_SZ);
  }

  if (!IsProcAdmin()) {
    return RestartAsAdmin(lpCmdLine);
  }

  bool hans = !wcscmp(L"/s", lpCmdLine);
  if (hans)
    return install(L"hans", silent);
  bool hant = !wcscmp(L"/t", lpCmdLine);
  if (hant)
    return install(L"hant", silent);
  bool hongkong = !wcscmp(L"/hk", lpCmdLine);
  if (hongkong)
    return install(L"hongkong", silent);
  bool macau = !wcscmp(L"/mc", lpCmdLine);
  if (macau)
    return install(L"macau", silent);
  bool singapore = !wcscmp(L"/sg", lpCmdLine);
  if (singapore)
    return install(L"singapore", silent);
  bool installing = !wcscmp(L"/i", lpCmdLine);
  return CustomInstall(installing);
}

// https://learn.microsoft.com/zh-cn/windows/win32/api/securitybaseapi/nf-securitybaseapi-checktokenmembership
bool IsProcAdmin() {
  BOOL b = FALSE;
  SID_IDENTIFIER_AUTHORITY NtAuthority = SECURITY_NT_AUTHORITY;
  PSID AdministratorsGroup;
  b = AllocateAndInitializeSid(&NtAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID,
                               DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                               &AdministratorsGroup);

  if (b) {
    if (!CheckTokenMembership(NULL, AdministratorsGroup, &b)) {
      b = FALSE;
    }
    FreeSid(AdministratorsGroup);
  }

  return (b);
}

int RestartAsAdmin(LPTSTR lpCmdLine) {
  SHELLEXECUTEINFO execInfo{0};
  TCHAR path[MAX_PATH];
  GetModuleFileName(GetModuleHandle(NULL), path, _countof(path));
  execInfo.lpFile = path;
  execInfo.lpParameters = lpCmdLine;
  execInfo.lpVerb = _T("runas");
  execInfo.cbSize = sizeof(execInfo);
  execInfo.nShow = SW_SHOWNORMAL;
  execInfo.fMask = SEE_MASK_NOASYNC | SEE_MASK_NOCLOSEPROCESS;
  execInfo.hwnd = NULL;
  execInfo.hProcess = NULL;
  if (::ShellExecuteEx(&execInfo) && execInfo.hProcess != NULL) {
    ::WaitForSingleObject(execInfo.hProcess, INFINITE);
    DWORD dwExitCode = 0;
    ::GetExitCodeProcess(execInfo.hProcess, &dwExitCode);
    ::CloseHandle(execInfo.hProcess);
    return dwExitCode;
  }
  return -1;
}
