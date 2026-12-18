#include "stdafx.h"
#include <string>
#include <msctf.h>
#include <atlcomcli.h>
#include <vector>
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "uuid.lib")
#include <shlobj.h>
#pragma comment(lib, "shell32.lib")
#include <strsafe.h>
#include <StringAlgorithm.hpp>
#include <WeaselConstants.h>
#include <WeaselUtility.h>
#include "InstallOptionsDlg.h"

// {CB0B825B-73F3-5BA8-8BDD-16542F398D0D}
static const GUID c_clsidTextService = WANXIANG_CLSID_TEXT_SERVICE;

// {CDBC08D6-F015-5BD5-8D83-641E58F01D3D}
static const GUID c_guidProfile = WANXIANG_GUID_PROFILE;

#define WEASEL_WER_KEY                            \
  L"SOFTWARE\\Microsoft\\Windows\\Windows Error " \
  L"Reporting\\LocalDumps\\WanxiangServer.exe"

BOOL copy_file(const std::wstring& src, const std::wstring& dest) {
  const DWORD source = GetFileAttributesW(src.c_str());
  if (source == INVALID_FILE_ATTRIBUTES || (source & FILE_ATTRIBUTE_DIRECTORY)) return FALSE;
  BOOL ret = CopyFile(src.c_str(), dest.c_str(), FALSE);
  if (!ret) {
    for (int i = 0; i < 10; ++i) {
      std::wstring old = dest + L".old." + std::to_wstring(i);
      if (MoveFileEx(dest.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileEx(old.c_str(), NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
        break;
      }
    }
    ret = CopyFile(src.c_str(), dest.c_str(), FALSE);
  }
  return ret;
}

BOOL delete_file(const std::wstring& file) {
  BOOL ret = DeleteFile(file.c_str());
  if (!ret) {
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
      return TRUE;
    for (int i = 0; i < 10; ++i) {
      std::wstring old = file + L".old." + std::to_wstring(i);
      if (MoveFileEx(file.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileEx(old.c_str(), NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
        return TRUE;
      }
    }
  }
  return ret;
}

typedef BOOL(WINAPI* PISWOW64P2)(HANDLE, USHORT*, USHORT*);
BOOL is_arm64_machine() {
  PISWOW64P2 fnIsWow64Process2 = (PISWOW64P2)GetProcAddress(
      GetModuleHandle(_T("kernel32.dll")), "IsWow64Process2");

  if (fnIsWow64Process2 == NULL) {
    return FALSE;
  }

  USHORT processMachine;
  USHORT nativeMachine;

  if (!fnIsWow64Process2(GetCurrentProcess(), &processMachine,
                         &nativeMachine)) {
    return FALSE;
  }
  return nativeMachine == IMAGE_FILE_MACHINE_ARM64;
}

typedef HRESULT(WINAPI* PISWOWGMS)(USHORT, BOOL*);
typedef UINT(WINAPI* PGSW64DIR2)(LPWSTR, UINT, WORD);
INT get_wow_arm32_system_dir(LPWSTR lpBuffer, UINT uSize) {
  PISWOWGMS fnIsWow64GuestMachineSupported = (PISWOWGMS)GetProcAddress(
      GetModuleHandle(_T("kernel32.dll")), "IsWow64GuestMachineSupported");
  PGSW64DIR2 fnGetSystemWow64Directory2W = (PGSW64DIR2)GetProcAddress(
      GetModuleHandle(_T("kernelbase.dll")), "GetSystemWow64Directory2W");

  if (fnIsWow64GuestMachineSupported == NULL ||
      fnGetSystemWow64Directory2W == NULL) {
    return 0;
  }

  BOOL supported;
  if (fnIsWow64GuestMachineSupported(IMAGE_FILE_MACHINE_ARMNT, &supported) !=
      S_OK) {
    return 0;
  }

  if (!supported) {
    return 0;
  }

  return fnGetSystemWow64Directory2W(lpBuffer, uSize, IMAGE_FILE_MACHINE_ARMNT);
}

typedef int (*ime_register_func)(const std::wstring& ime_path,
                                 bool register_ime,
                                 bool is_wow64,
                                 bool is_wowarm,
                                 const std::wstring& profile,
                                 bool silent);

static LANGID profile_to_lang_id(const std::wstring& profile) {
  if (profile == L"hant")
    return MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL);
  if (profile == L"hongkong")
    return MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_HONGKONG);
  if (profile == L"macau")
    return MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_MACAU);
  if (profile == L"singapore")
    return MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SINGAPORE);
  return MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
}

static std::wstring profile_to_title(const std::wstring& profile) {
  WCHAR clsidTextService[64] = {0};
  WCHAR profileGuid[64] = {0};
  WCHAR langidText[5] = {0};

  if (StringFromGUID2(c_clsidTextService, clsidTextService,
                      _countof(clsidTextService)) <= 0 ||
      StringFromGUID2(c_guidProfile, profileGuid, _countof(profileGuid)) <= 0 ||
      FAILED(StringCchPrintfW(langidText, _countof(langidText), L"%04X",
                              profile_to_lang_id(profile)))) {
    return L"";
  }

  return std::wstring(langidText) + L":" + clsidTextService + profileGuid;
}

enum class user_language_profile_result {
  updated,
  language_not_found,
  failed,
};

static std::wstring module_directory() {
  WCHAR path[MAX_PATH] = {0};
  DWORD length = GetModuleFileNameW(NULL, path, _countof(path));
  if (length == 0 || length >= _countof(path))
    return L"";

  std::wstring result(path, length);
  const auto separator = result.find_last_of(L"\\/");
  return separator == std::wstring::npos ? L"" : result.substr(0, separator);
}

static user_language_profile_result update_user_language_profile(
    const std::wstring& profile,
    bool uninstall) {
  const std::wstring title = profile_to_title(profile);
  if (title.empty())
    return user_language_profile_result::failed;

  const std::wstring directory = module_directory();
  if (directory.empty())
    return user_language_profile_result::failed;

  WCHAR system_directory[MAX_PATH] = {0};
  const UINT system_directory_length =
      GetSystemDirectoryW(system_directory, _countof(system_directory));
  if (system_directory_length == 0 ||
      system_directory_length >= _countof(system_directory))
    return user_language_profile_result::failed;

  const std::wstring powershell = std::wstring(system_directory) +
                                  L"\\WindowsPowerShell\\v1.0\\powershell.exe";
  const std::wstring script = directory + L"\\WanxiangLanguageProfile.ps1";

  std::wstring command =
      L"\"" + powershell +
      L"\" -NoLogo -NoProfile -NonInteractive "
      L"-ExecutionPolicy Bypass -WindowStyle Hidden -File \"" +
      script + L"\" -Tip \"" + title + L"\"";
  if (uninstall) {
    command += L" -Uninstall";
  }

  STARTUPINFOW startup_info = {sizeof(startup_info)};
  PROCESS_INFORMATION process_info = {0};
  if (!CreateProcessW(powershell.c_str(), command.data(), NULL, NULL, FALSE,
                      CREATE_NO_WINDOW, NULL, directory.c_str(), &startup_info,
                      &process_info))
    return user_language_profile_result::failed;

  // The per-user language list is convenience state, not the machine
  // registration. Do not wait indefinitely on a damaged International module.
  DWORD exit_code = 1;
  if (WaitForSingleObject(process_info.hProcess, 30000) == WAIT_OBJECT_0)
    GetExitCodeProcess(process_info.hProcess, &exit_code);
  CloseHandle(process_info.hThread);
  CloseHandle(process_info.hProcess);

  if (exit_code == 0)
    return user_language_profile_result::updated;
  if (!uninstall && exit_code == 2)
    return user_language_profile_result::language_not_found;
  return user_language_profile_result::failed;
}

int install_ime_file(std::wstring& srcPath,
                     const std::wstring& ext,
                     const std::wstring& profile,
                     bool silent,
                     ime_register_func func) {
  WCHAR path[MAX_PATH];
  GetModuleFileNameW(GetModuleHandle(NULL), path, _countof(path));

  std::wstring srcFileName = L"wanxiang";

  srcFileName += ext;
  WCHAR drive[_MAX_DRIVE];
  WCHAR dir[_MAX_DIR];
  _wsplitpath_s(path, drive, _countof(drive), dir, _countof(dir), NULL, 0, NULL,
                0);
  srcPath = std::wstring(drive) + dir + srcFileName;

  GetSystemDirectoryW(path, _countof(path));
  std::wstring destPath = std::wstring(path) + L"\\wanxiang" + ext;

  int retval = 0;
  // 复制 .dll/.ime 到系统目录
  if (!copy_file(srcPath, destPath)) {
    MSG_NOT_SILENT_ID_CAP(silent, destPath.c_str(), IDS_STR_INSTALL_FAILED,
                          MB_ICONERROR | MB_OK);
    return 1;
  }
  retval += func(destPath, true, false, false, profile, silent);
  if (is_wow64()) {
    PVOID OldValue = NULL;
    // PW64DW64FR fnWow64DisableWow64FsRedirection =
    // (PW64DW64FR)GetProcAddress(GetModuleHandle(_T("kernel32.dll")),
    // "Wow64DisableWow64FsRedirection"); PW64RW64FR
    // fnWow64RevertWow64FsRedirection =
    // (PW64RW64FR)GetProcAddress(GetModuleHandle(_T("kernel32.dll")),
    // "Wow64RevertWow64FsRedirection");
    if (Wow64DisableWow64FsRedirection(&OldValue) == FALSE) {
      MSG_NOT_SILENT_BY_IDS(silent, IDS_STR_ERRCANCELFSREDIRECT,
                            IDS_STR_INSTALL_FAILED, MB_ICONERROR | MB_OK);
      return 1;
    }

    if (is_arm64_machine()) {
      WCHAR sysarm32[MAX_PATH];
      if (get_wow_arm32_system_dir(sysarm32, _countof(sysarm32)) > 0) {
        // Install the ARM32 version if ARM32 WOW is supported （lower than
        // Windows 11 24H2).
        std::wstring srcPathARM32 = srcPath;
        ireplace_last(srcPathARM32, ext, L"ARM" + ext);

        std::wstring destPathARM32 = std::wstring(sysarm32) + L"\\wanxiang" + ext;
        if (!copy_file(srcPathARM32, destPathARM32)) {
          MSG_NOT_SILENT_ID_CAP(silent, destPathARM32.c_str(),
                                IDS_STR_INSTALL_FAILED, MB_ICONERROR | MB_OK);
          return 1;
        }
        retval += func(destPathARM32, true, true, true, profile, silent);
      }

      // Then install the ARM64 (and x64) version.
      // On ARM64 wanxiang.dll(ime) is an ARM64X redirection DLL (weaselARM64X).
      // When loaded, it will be redirected to wanxiangARM64.dll(ime) on ARM64
      // processes, and wanxiangx64.dll(ime) on x64 processes. So we need a total
      // of three files.

      std::wstring srcPathX64 = srcPath;
      std::wstring destPathX64 = destPath;
      ireplace_last(srcPathX64, ext, L"x64" + ext);
      ireplace_last(destPathX64, ext, L"x64" + ext);
      if (!copy_file(srcPathX64, destPathX64)) {
        MSG_NOT_SILENT_ID_CAP(silent, destPathX64.c_str(),
                              IDS_STR_INSTALL_FAILED, MB_ICONERROR | MB_OK);
        return 1;
      }

      std::wstring srcPathARM64 = srcPath;
      std::wstring destPathARM64 = destPath;
      ireplace_last(srcPathARM64, ext, L"ARM64" + ext);
      ireplace_last(destPathARM64, ext, L"ARM64" + ext);
      if (!copy_file(srcPathARM64, destPathARM64)) {
        MSG_NOT_SILENT_ID_CAP(silent, destPathARM64.c_str(),
                              IDS_STR_INSTALL_FAILED, MB_ICONERROR | MB_OK);
        return 1;
      }

      // Since weaselARM64X is just a redirector we don't have separate
      // profile variants.
      srcPath = std::wstring(drive) + dir + L"wanxiangARM64X" + ext;
    } else {
      ireplace_last(srcPath, ext, L"x64" + ext);
    }

    if (!copy_file(srcPath, destPath)) {
      MSG_NOT_SILENT_ID_CAP(silent, destPath.c_str(), IDS_STR_INSTALL_FAILED,
                            MB_ICONERROR | MB_OK);
      return 1;
    }
    retval += func(destPath, true, true, false, profile, silent);
    if (Wow64RevertWow64FsRedirection(OldValue) == FALSE) {
      MSG_NOT_SILENT_BY_IDS(silent, IDS_STR_ERRRECOVERFSREDIRECT,
                            IDS_STR_INSTALL_FAILED, MB_ICONERROR | MB_OK);
      return 1;
    }
  }
  return retval;
}

// Unlike regsvr32 /u, this recovery does not need either architecture's
// installed DLL (or its dependencies) to load. Use the product's immutable
// TSF identity and remove only its exact machine/current-user registry keys.
static bool remove_owned_registration(HKEY hive, const wchar_t* parent,
                                      const std::wstring& id, REGSAM view) {
  const std::wstring path = std::wstring(parent) + L"\\" + id;
  const auto absent = [](LSTATUS result) {
    return result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND;
  };
  HKEY key = nullptr;
  LSTATUS result = RegOpenKeyExW(hive, path.c_str(), 0, KEY_READ | KEY_WRITE | DELETE | view, &key);
  if (absent(result)) return true;
  if (result != ERROR_SUCCESS) return false;
  result = RegDeleteTreeW(key, nullptr);
  RegCloseKey(key);
  if (result != ERROR_SUCCESS && !absent(result)) return false;
  result = RegDeleteKeyExW(hive, path.c_str(), view, 0);
  if (result != ERROR_SUCCESS && !absent(result)) return false;
  HKEY remaining = nullptr;
  result = RegOpenKeyExW(hive, path.c_str(), 0, KEY_READ | view, &remaining);
  if (remaining) RegCloseKey(remaining);
  return absent(result);
}

static bool unregister_owned_text_service() {
  // Best-effort deregister via the OS first: remove all registered language
  // variants and categories, independently of the current user's profile.
  CComPtr<ITfInputProcessorProfileMgr> profile_mgr;
  if (SUCCEEDED(profile_mgr.CoCreateInstance(CLSID_TF_InputProcessorProfiles))) {
    for (const auto* profile : {L"hans", L"hant", L"hongkong", L"macau", L"singapore"})
      profile_mgr->UnregisterProfile(c_clsidTextService, profile_to_lang_id(profile), c_guidProfile, 0);
  }
  CComPtr<ITfInputProcessorProfiles> profiles;
  if (SUCCEEDED(profiles.CoCreateInstance(CLSID_TF_InputProcessorProfiles))) {
    for (const auto* profile : {L"hans", L"hant", L"hongkong", L"macau", L"singapore"}) {
      const auto lang = profile_to_lang_id(profile);
      profiles->EnableLanguageProfile(c_clsidTextService, lang, c_guidProfile, FALSE);
      profiles->RemoveLanguageProfile(c_clsidTextService, lang, c_guidProfile);
    }
    profiles->Unregister(c_clsidTextService);
  }
  CComPtr<ITfCategoryMgr> categories;
  if (SUCCEEDED(categories.CoCreateInstance(CLSID_TF_CategoryMgr))) {
    CComPtr<IEnumGUID> enumerator;
    if (SUCCEEDED(categories->EnumCategoriesInItem(c_clsidTextService, &enumerator)) && enumerator) {
      std::vector<GUID> ids;
      GUID id{};
      ULONG fetched = 0;
      while (enumerator->Next(1, &id, &fetched) == S_OK && fetched == 1)
        ids.push_back(id);
      for (const auto& category : ids)
        categories->UnregisterCategory(c_clsidTextService, category, c_clsidTextService);
    }
  }
  WCHAR id[64]{};
  if (!StringFromGUID2(c_clsidTextService, id, _countof(id))) return false;
  bool ok = true;
  const auto remove_view = [&](REGSAM view) {
    for (const auto hive : {HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER}) {
      // Both COM and CTF are identity-scoped. Never delete the parent keys
      // or another IME's registrations, even during a damaged-install retry.
      if (!remove_owned_registration(hive, L"Software\\Classes\\CLSID", id, view))
        ok = false;
      if (!remove_owned_registration(hive, L"Software\\Microsoft\\CTF\\TIP", id, view))
        ok = false;
    }
  };
  remove_view(KEY_WOW64_32KEY);
  if (is_wow64()) remove_view(KEY_WOW64_64KEY);
  return ok;
}

static bool remove_owned_system_dlls() {
  WCHAR path[MAX_PATH]{};
  const UINT length = GetSystemDirectoryW(path, _countof(path));
  if (!length || length >= _countof(path)) return false;
  const std::wstring dll = std::wstring(path) + L"\\wanxiang.dll";
  bool ok = !!delete_file(dll);
  if (is_wow64()) {
    PVOID old = nullptr;
    if (!Wow64DisableWow64FsRedirection(&old)) return false;
    // The native System32 image is separate from the redirected x86 one.
    if (!delete_file(dll)) ok = false;
    if (is_arm64_machine()) {
      WCHAR arm32[MAX_PATH]{};
      if (get_wow_arm32_system_dir(arm32, _countof(arm32)) > 0 &&
          !delete_file(std::wstring(arm32) + L"\\wanxiang.dll")) ok = false;
      for (const auto* name : {L"\\wanxiangx64.dll", L"\\wanxiangARM64.dll"})
        if (!delete_file(std::wstring(path) + name)) ok = false;
    }
    if (!Wow64RevertWow64FsRedirection(old)) ok = false;
  }
  return ok;
}

// 注册IME输入法
// `register_ime` (IMM/.ime) support removed — TSF-only build

void enable_profile(BOOL fEnable, const std::wstring& profile) {
  HRESULT hr;
  ITfInputProcessorProfiles* pProfiles = NULL;

  hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, NULL,
                        CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfiles,
                        (LPVOID*)&pProfiles);

  if (SUCCEEDED(hr)) {
    LANGID lang_id = profile_to_lang_id(profile);
    if (fEnable) {
      pProfiles->EnableLanguageProfile(c_clsidTextService, lang_id,
                                       c_guidProfile, fEnable);
      pProfiles->EnableLanguageProfileByDefault(c_clsidTextService, lang_id,
                                                c_guidProfile, fEnable);
    } else {
      pProfiles->RemoveLanguageProfile(c_clsidTextService, lang_id,
                                       c_guidProfile);
    }

    pProfiles->Release();
  }
}

// 注册TSF输入法
int register_text_service(const std::wstring& tsf_path,
                          bool register_ime,
                          bool is_wow64,
                          bool is_wowarm32,
                          const std::wstring& profile,
                          bool silent) {
  if (!register_ime)
    enable_profile(FALSE, profile);

  std::wstring params = L" \"" + tsf_path + L"\"";
  if (!register_ime) {
    params = L" /u " + params;  // unregister
  }
  // if (silent)  // always silent
  { params = L" /s " + params; }

  if (!SetEnvironmentVariable(L"WANXIANG_TEXTSERVICE_PROFILE", profile.c_str()))
    return 1;

  // Do not rely on PATH or ShellExecute's process architecture selection.
  // install_ime_file scopes WOW64 redirection for the native DLL.
  WCHAR system_dir[MAX_PATH]{};
  UINT length = is_wowarm32
      ? get_wow_arm32_system_dir(system_dir, _countof(system_dir))
      : (!is_wow64 && ::is_wow64()
          ? GetSystemWow64DirectoryW(system_dir, _countof(system_dir))
          : GetSystemDirectoryW(system_dir, _countof(system_dir)));
  if (!length || length >= _countof(system_dir)) return 1;
  const std::wstring app = std::wstring(system_dir) + L"\\regsvr32.exe";
  std::wstring command = L"\"" + app + L"\"" + params;
  STARTUPINFOW startup{sizeof(startup)};
  PROCESS_INFORMATION process{};
  DWORD exit_code = 1;
  if (CreateProcessW(app.c_str(), command.data(), nullptr, nullptr, FALSE,
                     CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
    if (WaitForSingleObject(process.hProcess, 60000) == WAIT_OBJECT_0)
      GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
  }
  if (exit_code != 0) {
    WCHAR msg[100];
    CString str;
    str.LoadStringW(IDS_STR_ERRREGTSF);
    StringCchPrintfW(msg, _countof(msg), str, params.c_str());
    MSG_NOT_SILENT_ID_CAP(silent, msg, IDS_STR_INORUN_FAILED,
                          MB_ICONERROR | MB_OK);
    return 1;
  }

  if (register_ime)
    enable_profile(TRUE, profile);

  return 0;
}

int install(const std::wstring& profile, bool silent) {
  // The current installer contains x86/x64 binaries, not native ARM64 TSF.
  if (is_arm64_machine()) return 1;
  std::wstring ime_src_path;
  int retval = 0;

  retval += install_ime_file(ime_src_path, L".dll", profile, silent,
                             &register_text_service);

  if (retval) return 1;

  // 写注册表
  WCHAR drive[_MAX_DRIVE];
  WCHAR dir[_MAX_DIR];
  _wsplitpath_s(ime_src_path.c_str(), drive, _countof(drive), dir,
                _countof(dir), NULL, 0, NULL, 0);
  std::wstring rootDir = std::wstring(drive) + dir;
  rootDir.pop_back();
  auto ret = SetRegKeyValue(HKEY_LOCAL_MACHINE, WEASEL_REG_KEY, L"WanxiangRoot",
                            rootDir.c_str(), REG_SZ);
  if (FAILED(HRESULT_FROM_WIN32(ret))) {
    MSG_NOT_SILENT_BY_IDS(silent, IDS_STR_ERRWRITEWEASELROOT,
                          IDS_STR_INSTALL_FAILED, MB_ICONERROR | MB_OK);
    return 1;
  }

  const std::wstring executable = L"WanxiangServer.exe";
  ret = SetRegKeyValue(HKEY_LOCAL_MACHINE, WEASEL_REG_KEY, L"ServerExecutable",
                       executable.c_str(), REG_SZ);
  if (FAILED(HRESULT_FROM_WIN32(ret))) {
    MSG_NOT_SILENT_BY_IDS(silent, IDS_STR_ERRREGIMEWRITESVREXE,
                          IDS_STR_INSTALL_FAILED, MB_ICONERROR | MB_OK);
    return 1;
  }

  // persist the installing profile so that uninstall removes the right one
  const WCHAR PROFILE_KEY[] = L"Software\\Wanxiang\\IME";
  ret = SetRegKeyValue(HKEY_CURRENT_USER, PROFILE_KEY, L"Profile",
                       profile.c_str(), REG_SZ);
  if (FAILED(HRESULT_FROM_WIN32(ret))) {
    MSG_NOT_SILENT_BY_IDS(silent, IDS_STR_ERR_WRITE_PROFILE,
                          IDS_STR_INSTALL_FAILED, MB_ICONERROR | MB_OK);
    return 1;
  }
  ret = SetRegKeyValue(HKEY_CURRENT_USER, PROFILE_KEY, L"Hant",
                       (profile == L"hant" ? 1 : 0), REG_DWORD);
  if (FAILED(HRESULT_FROM_WIN32(ret))) {
    MSG_NOT_SILENT_BY_IDS(silent, IDS_STR_ERR_WRITE_HANT,
                          IDS_STR_INSTALL_FAILED, MB_ICONERROR | MB_OK);
    return 1;
  }

  if (retval == 0) {
    const auto language_result = update_user_language_profile(profile, false);
    if (language_result == user_language_profile_result::language_not_found) {
      MSG_NOT_SILENT_BY_IDS(silent, IDS_STR_LANGUAGE_NOT_FOUND,
                            IDS_STR_INSTALL_SUCCESS_CAP,
                            MB_ICONWARNING | MB_OK);
    } else if (language_result == user_language_profile_result::failed) {
      MSG_NOT_SILENT_BY_IDS(silent, IDS_STR_LANGUAGE_PROFILE_FAILED,
                            IDS_STR_INSTALL_SUCCESS_CAP,
                            MB_ICONWARNING | MB_OK);
    }
  }

  // https://learn.microsoft.com/zh-cn/windows/win32/wer/collecting-user-mode-dumps
  const std::wstring dmpPathW = WeaselLogPath().wstring();
  // DumpFolder
  SetRegKeyValue(HKEY_LOCAL_MACHINE, WEASEL_WER_KEY, L"DumpFolder",
                 dmpPathW.c_str(), REG_SZ, true);
  // dump type 0
  SetRegKeyValue(HKEY_LOCAL_MACHINE, WEASEL_WER_KEY, L"DumpType", 0, REG_DWORD,
                 true);
  // CustomDumpFlags, MiniDumpNormal
  SetRegKeyValue(HKEY_LOCAL_MACHINE, WEASEL_WER_KEY, L"CustomDumpFlags", 0,
                 REG_DWORD, true);
  // maximium dump count 10
  SetRegKeyValue(HKEY_LOCAL_MACHINE, WEASEL_WER_KEY, L"DumpCount", 10,
                 REG_DWORD, true);

  if (retval)
    return 1;

  // TSF registration updates icon resources, but Explorer may retain the
  // old shell image cache. No deployment or input-profile switch here.
  SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
  MSG_NOT_SILENT_BY_IDS(silent, IDS_STR_INSTALL_SUCCESS_INFO,
                        IDS_STR_INSTALL_SUCCESS_CAP,
                        MB_ICONINFORMATION | MB_OK);
  return 0;
}

int uninstall(bool silent) {
  // 注销输入法

  const WCHAR KEY[] = L"Software\\Wanxiang\\IME";
  HKEY hKey;
  std::wstring profile = L"hans";
  LSTATUS ret = RegOpenKey(HKEY_CURRENT_USER, KEY, &hKey);
  if (ret == ERROR_SUCCESS) {
    DWORD type = 0;
    DWORD data = 0;
    WCHAR value[MAX_PATH] = {0};
    DWORD len = sizeof(value);
    ret = RegQueryValueEx(hKey, L"Profile", NULL, &type, (LPBYTE)value, &len);
    if (ret == ERROR_SUCCESS && type == REG_SZ && value[0] != L'\0') {
      profile = value;
    } else {
      len = sizeof(data);
      ret = RegQueryValueEx(hKey, L"Hant", NULL, &type, (LPBYTE)&data, &len);
      if (ret == ERROR_SUCCESS && type == REG_DWORD) {
        profile = (data != 0) ? L"hant" : L"hans";
      }
    }

    RegCloseKey(hKey);
  }

  // Optional per-user language preferences must not trap the user in an
  // uninstall/reinstall loop. Notify NSIS of a warning, but do not block
  // verified removal of the real machine input-method registration.
  const bool language_clean = update_user_language_profile(profile, true) ==
      user_language_profile_result::updated;
  if (!unregister_owned_text_service()) return 31;
  if (!remove_owned_system_dlls()) return 32;

  // delete WER register,
  // "HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\Windows Error
  // Reporting\\LocalDumps\\WanxiangServer.exe" no WOW64 redirect

  auto flag_wow64 = is_wow64() ? KEY_WOW64_64KEY : 0;
  RegDeleteKeyEx(HKEY_LOCAL_MACHINE, WEASEL_WER_KEY, flag_wow64, 0);
  MSG_NOT_SILENT_BY_IDS(silent, IDS_STR_UNINSTALL_SUCCESS_INFO,
                        IDS_STR_UNINSTALL_SUCCESS_CAP,
                        MB_ICONINFORMATION | MB_OK);
  return language_clean ? 0 : 34;
}

bool has_installed() {
  WCHAR path[MAX_PATH];
  GetSystemDirectory(path, _countof(path));
  std::wstring sysPath(path);
  DWORD attr = GetFileAttributesW((sysPath + L"\\wanxiang.dll").c_str());
  return (attr != INVALID_FILE_ATTRIBUTES &&
          !(attr & FILE_ATTRIBUTE_DIRECTORY));
}
