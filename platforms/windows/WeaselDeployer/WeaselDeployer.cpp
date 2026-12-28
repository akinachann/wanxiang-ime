// WeaselDeployer.cpp : Defines the entry point for the application.
//
#include "stdafx.h"
#include <WeaselUtility.h>
#include <WanxiangMaintenance.h>
#include <WanxiangSyncResult.h>
#include <WanxiangServiceControl.h>
#include <WanxiangWebDavBackground.h>
#include <fstream>
#include <vector>
#include "WeaselDeployer.h"
#include "Configurator.h"
#include <WanxiangDeployment.h>
#include "ResourceImports.h"
#include "SettingsCenter.h"
#include <ShellScalingApi.h>
#include <shellapi.h>
#include <cstdio>
#include <cwchar>
#include <io.h>
#include <fcntl.h>
#include <iostream>
#pragma comment(lib, "shell32.lib")

CAppModule _Module;

static int Run(int argc, wchar_t* argv[], std::optional<fs::path>& sync_result);

static bool IsOption(const std::wstring& value, const wchar_t* option) {
  return _wcsicmp(value.c_str(), option) == 0;
}

static int ShowHelp() {
  WCHAR msg[2048] = {0};
  if (LoadString(GetModuleHandle(NULL), IDS_STR_HELP, msg,
                 sizeof(msg) / sizeof(TCHAR))) {
    std::wstring help(msg);
    help.append(
        L"\n\n/dict list - List user dictionaries\n"
        L"/dict backup <dict> - Backup a user dictionary\n"
        L"/dict restore <sync-dir>\\...\\<dict>.userdb.tsv - Restore a user dictionary snapshot\n"
        L"/dict export <dict> <dict>.userdb.tsv - Export a user dictionary\n"
        L"/dict import <dict> <dict>.userdb.tsv - Import a user dictionary\n"
        L"/resource <action> <schema> <kind> <symbol> <file> - Manage build resources\n"
        L"/deploy-menu - Redeploy without opening settings\n"
        L"/sync-menu - Synchronize without opening settings");
    MessageBox(NULL, help.c_str(), L"Wanxiang Deployer",
               MB_ICONINFORMATION | MB_OK);
  } else {
    MessageBox(NULL,
               L"Usage: WanxiangDeployer.exe [options]\n"
               L"/? or /help\t\t- Show this help message\n"
               L"/deploy\t\t- Update Workspace\n"
               L"/dict\t\t- Manage dictionary\n"
               L"/dict list\t\t- List user dictionaries\n"
               L"/dict backup <dict>\t- Backup a user dictionary\n"
               L"/dict restore <sync-dir>\\...\\<dict>.userdb.tsv\t- Restore a user dictionary snapshot\n"
               L"/dict export <dict> <dict>.userdb.tsv\t- Export a user dictionary\n"
               L"/dict import <dict> <dict>.userdb.tsv\t- Import a user dictionary\n"
               L"/sync\t\t- Sync user data\n"
               L"/install\t\t- Install Wanxiang Pinyin (Initial deployment)",
               L"Wanxiang Deployer", MB_ICONINFORMATION | MB_OK);
  }
  return 0;
}

static bool IsDictionaryCli(int argc, wchar_t* argv[]) {
  return argc > 2 && (IsOption(argv[1], L"/dict") || IsOption(argv[1], L"/resource"));
}

// The tray uses a notification-style request. /deploy remains a synchronous
// scripting entry point; keep the old /deploy-ui spelling as a background
// alias for TSF/server binaries that are still resident during an upgrade.
static weasel::MaintenanceKind MenuMaintenanceKind(int argc, wchar_t* argv[]) {
  using weasel::MaintenanceKind;
  if (argc != 2) return MaintenanceKind::None;
  if (IsOption(argv[1], L"/deploy-menu") || IsOption(argv[1], L"/deploy-ui") ||
      IsOption(argv[1], L"/startup-deploy"))
    return MaintenanceKind::Deploy;
  if (IsOption(argv[1], L"/sync-menu"))
    return MaintenanceKind::Sync;
  return MaintenanceKind::None;
}

static bool RequestExistingMaintenance(weasel::MaintenanceKind kind, bool startup) {
  if (weasel::MaintenanceOperationActive()) return false;
  HWND window = FindWindowW(kWanxiangSettingsWindowClass, nullptr);
  if (startup) {
    // The installer may have launched the optional GUI immediately before
    // the service. Wait briefly for that owner to create its window.
    for (int i = 0; i < 20 && !window && !weasel::MaintenanceOperationActive(); ++i) {
      Sleep(50);
      window = FindWindowW(kWanxiangSettingsWindowClass, nullptr);
    }
  }
  DWORD_PTR accepted = 0;
  // Only this short-lived launcher waits for acceptance. Never raise the
  // settings window, wait for the engine, or enqueue a second task.
  return window && SendMessageTimeoutW(window, kRequestBackgroundMaintenance,
      static_cast<WPARAM>(kind), startup ? 1 : 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000,
      &accepted) && accepted == 1;
}

static int RejectMenuMaintenance(weasel::MaintenanceKind kind) {
  RecordMaintenanceEvent("Maintenance request rejected: kind=" +
      std::to_string(static_cast<unsigned>(kind)) + "; settings or maintenance task is busy.");
  if (!weasel::MaintenanceOperationActive() &&
      !weasel::PostMaintenanceNotice(kind, weasel::MaintenancePhase::Rejected))
    MessageBoxW(nullptr, L"暂不能执行维护，请先保存设置或完成其他任务。",
                L"万象拼音", MB_OK | MB_ICONINFORMATION);
  return 1;
}

// Parse the same action for a fresh window and for a running settings owner.
static std::optional<WPARAM> SettingsAction(int argc, wchar_t* argv[]) {
  if (argc == 1) return 0;
  if (argc != 2) return std::nullopt;
  if (IsOption(argv[1], L"/dict")) return 1;
  if (IsOption(argv[1], L"/install")) return 3;
  if (IsOption(argv[1], L"/download-model")) return kDownloadModel;
  if (IsOption(argv[1], L"/install-model")) return kInstallWithModel;
  return std::nullopt;
}

static bool ActivateExistingSettings(WPARAM action) {
  HWND window = nullptr;
  for (int attempt = 0; attempt < 20 && !window; ++attempt) {
    window = FindWindowW(kWanxiangSettingsWindowClass, nullptr);
    if (!window) Sleep(50);
  }
  if (!window) {
    MessageBoxW(nullptr, L"万象拼音正在执行其他维护操作，请完成后重试。",
                L"万象拼音", MB_OK | MB_ICONINFORMATION);
    return false;
  }
  DWORD process = 0;
  GetWindowThreadProcessId(window, &process);
  if (process) AllowSetForegroundWindow(process);
  return PostMessageW(window, kActivateWanxiangSettings, action, 0) != FALSE;
}

// A GUI-subsystem executable never allocates a console when Explorer or
// the tray starts it. Explicit dictionary/resource CLI invocations may
// attach to an existing parent console, or use inherited redirected output.
static void BindCliStream(FILE* stream, DWORD standard_handle) {
  HANDLE handle = GetStdHandle(standard_handle);
  if (!handle || handle == INVALID_HANDLE_VALUE) return;
  HANDLE duplicate = nullptr;
  if (!DuplicateHandle(GetCurrentProcess(), handle, GetCurrentProcess(),
                       &duplicate, 0, FALSE, DUPLICATE_SAME_ACCESS))
    return;
  FILE* reopened = nullptr;
  if (freopen_s(&reopened, "NUL", "w", stream) != 0) {
    CloseHandle(duplicate);
    return;
  }
  const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(duplicate), _O_TEXT | _O_WRONLY);
  if (fd < 0) {
    CloseHandle(duplicate);
    return;
  }
  if (fd != _fileno(stream)) {
    _dup2(fd, _fileno(stream));
    _close(fd);
  }
}

static void AttachCliOutput() {
  // Preserve explicit pipe/file redirection across AttachConsole, which
  // can replace the process's standard handles.
  HANDLE redirected[2]{};
  const DWORD ids[] = {STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
  for (size_t i = 0; i < 2; ++i) {
    HANDLE h = GetStdHandle(ids[i]);
    if (h && h != INVALID_HANDLE_VALUE &&
        (GetFileType(h) == FILE_TYPE_PIPE || GetFileType(h) == FILE_TYPE_DISK))
      DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(),
                      &redirected[i], 0, FALSE, DUPLICATE_SAME_ACCESS);
  }
  AttachConsole(ATTACH_PARENT_PROCESS);  // Never AllocConsole.
  for (size_t i = 0; i < 2; ++i)
    if (redirected[i]) SetStdHandle(ids[i], redirected[i]);
  BindCliStream(stdout, STD_OUTPUT_HANDLE);
  BindCliStream(stderr, STD_ERROR_HANDLE);
  std::wcout.clear();
  std::wcerr.clear();
  std::cerr.clear();
}

static int RunScheduledWebDav(const wchar_t* server_pid) {
  using namespace weasel::webdav;
  wchar_t* end = nullptr;
  const auto pid = static_cast<DWORD>(std::wcstoul(server_pid, &end, 10));
  const HWND server = FindWindowW(WEASEL_IPC_WINDOW, nullptr);
  DWORD server_owner = 0;
  if (server) GetWindowThreadProcessId(server, &server_owner);
  if (!pid || end == server_pid || *end || pid != server_owner)
    return kScheduledSyncDeferred;

  const SyncHandle owner(OpenProcess(SYNCHRONIZE, FALSE, pid), &CloseHandle);
  const SyncHandle stop(OpenEventW(SYNCHRONIZE, FALSE, ScheduledSyncStopEvent(pid).c_str()),
                        &CloseHandle);
  if (!owner || !stop) return kScheduledSyncDeferred;
  const auto stopped = [&] {
    return WaitForSingleObject(owner.get(), 0) != WAIT_TIMEOUT ||
           WaitForSingleObject(stop.get(), 0) != WAIT_TIMEOUT;
  };
  if (stopped() || ReadScheduleConfiguration().schedule.mode == ScheduleMode::Off)
    return kScheduledSyncDeferred;

  std::wstring error;
  auto settings = LoadSettings(error);
  if (!settings) return 1;
  if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
  struct ComGuard {
    ~ComGuard() { CoUninitialize(); }
  } com;
  LoadWeaselLogLevelFromRegistry();
  Configurator configurator;
  configurator.Initialize();
  Outcome outcome;
  const auto notify_started = [server] {
    if (const auto message = ScheduledSyncStartedMessage())
      PostMessageW(server, message, GetCurrentProcessId(), 0);
  };
  return configurator.SyncWebDav(*settings, outcome, true, stopped, notify_started);
}

static int RunApplication(int argc, wchar_t* argv[]) {
  if (argc == 3 && IsOption(argv[1], weasel::webdav::kScheduledSyncCommand))
    return RunScheduledWebDav(argv[2]);
  const auto menu_kind = MenuMaintenanceKind(argc, argv);
  const bool startup = argc == 2 && IsOption(argv[1], L"/startup-deploy");
  if (weasel::ValidMaintenanceKind(menu_kind) && weasel::MaintenanceOperationActive())
    return startup ? weasel::kStartupDeploymentDeferred : RejectMenuMaintenance(menu_kind);
  if (IsDictionaryCli(argc, argv)) {
    AttachCliOutput();
    if (IsOption(argv[1], L"/dict")) {
      // UTF-8 for redirected names and paths, including non-ASCII user IDs.
      if (_fileno(stdout) >= 0) _setmode(_fileno(stdout), _O_U8TEXT);
      if (argc == 3 && IsOption(argv[2], L"list"))
        return Configurator::ListDictionaries();
    }
  }

  HINSTANCE hInstance = GetModuleHandle(NULL);
  LoadWeaselLogLevelFromRegistry();
  // Use per-monitor v2 on Windows 10+, with the existing 8.1 fallback.
  using SetDpiContext = BOOL (WINAPI*)(HANDLE);
  const auto set_dpi_context = reinterpret_cast<SetDpiContext>(
      GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"));
  if (!set_dpi_context || !set_dpi_context(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4))))
    SetProcessDpiAwareness(PROCESS_PER_MONITOR_DPI_AWARE);
  LANGID langId = get_language_id();
  SetThreadUILanguage(langId);
  SetThreadLocale(langId);

  HRESULT hRes = ::CoInitialize(NULL);
  // If you are running on NT 4.0 or higher you can use the following call
  // instead to make the EXE free threaded. This means that calls come in on a
  // random RPC thread.
  // HRESULT hRes = ::CoInitializeEx(NULL, COINIT_MULTITHREADED);
  ATLASSERT(SUCCEEDED(hRes));

  // this resolves ATL window thunking problem when Microsoft Layer for Unicode
  // (MSLU) is used
  ::DefWindowProc(NULL, 0, 0, 0L);

  AtlInitCommonControls(
      ICC_BAR_CLASSES);  // add flags to support other controls

  hRes = _Module.Init(NULL, hInstance);
  ATLASSERT(SUCCEEDED(hRes));

  CreateDirectory(WeaselUserDataPath().c_str(), NULL);

  int ret = 0;
  std::optional<fs::path> sync_result;
  HANDLE hMutex = CreateMutex(NULL, TRUE, L"WanxiangDeployerExclusiveMutex");
  bool existing = hMutex && GetLastError() == ERROR_ALREADY_EXISTS;
  const auto action = SettingsAction(argc, argv);
  const bool interactive = action.has_value();
  // A headless startup deployment may acquire the owner before the optional
  // GUI. Wait in the launching process (never the input service/TSF thread)
  // until maintenance completes or an existing settings window can be raised.
  const auto deadline = GetTickCount64() + 300000;
  while (existing && interactive && !FindWindowW(kWanxiangSettingsWindowClass, nullptr) &&
         GetTickCount64() < deadline) {
    CloseHandle(hMutex);
    Sleep(100);
    hMutex = CreateMutex(NULL, TRUE, L"WanxiangDeployerExclusiveMutex");
    existing = hMutex && GetLastError() == ERROR_ALREADY_EXISTS;
  }
  if (!hMutex) {
    ret = 1;
  } else if (existing) {
    if (weasel::ValidMaintenanceKind(menu_kind))
      ret = RequestExistingMaintenance(menu_kind, startup) ? 0 :
          startup ? weasel::kStartupDeploymentDeferred : RejectMenuMaintenance(menu_kind);
    else
      ret = action && ActivateExistingSettings(*action) ? 0 : 1;
  } else {
    ret = Run(argc, argv, sync_result);
  }

  if (hMutex) {
    CloseHandle(hMutex);
  }
  // Do not reuse the Rime instance initialized against the previous path.
  // Release the exclusive owner before launching the background deployer.
  if (interactive && ret == kUserDirectoryChanged) {
    const auto root = WeaselSharedDataPath().parent_path().wstring();
    if (weasel::LaunchInstalledCommand(root, L"WanxiangDeployer.exe", L"/deploy-menu")) {
      ret = 0;
    } else {
      weasel::LaunchInstalledCommand(root, L"WanxiangServer.exe", L"/start");
      MessageBoxW(nullptr, L"已切换用户目录，未能启动部署，请手动重新部署。",
                  L"万象拼音", MB_OK | MB_ICONWARNING);
      ret = 1;
    }
  }
  // An offline result must not keep the exclusive settings/deployer owner
  // alive. All engine work and locks have finished before waiting for a click.
  if (ret == 0 && sync_result) {
    weasel::SyncResultNotice notice;
    if (notice.Show(*sync_result)) notice.WaitUntilDismissed();
  }
  _Module.Term();
  ::CoUninitialize();

  return ret;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  int argc = 0;
  wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  if (!argv) return 1;
  int result = 1;
  try {
    result = RunApplication(argc, argv);
  } catch (...) {
    result = 1;
  }
  LocalFree(argv);
  return result;
}

static int Run(int argc, wchar_t* argv[], std::optional<fs::path>& sync_result) {
  std::vector<std::wstring> args;
  for (int i = 1; i < argc; ++i) {
    args.emplace_back(argv[i]);
  }

  if (args.size() == 1 &&
      (IsOption(args.front(), L"/?") || IsOption(args.front(), L"/help"))) {
    return ShowHelp();
  }

  Configurator configurator;
  configurator.Initialize();

  const auto action = SettingsAction(argc, argv);
  if (action && !FindWindowW(WEASEL_IPC_WINDOW, nullptr) &&
      !weasel::MaintenanceOperationActive()) {
    if (!weasel::LaunchInstalledCommand(WeaselSharedDataPath().parent_path().wstring(),
                                        L"WanxiangServer.exe", L"/start"))
      RecordMaintenanceEvent("Could not start input service from settings.");
  }
  if (action == kDownloadModel || action == kInstallWithModel)
    return RunSettingsCenter(configurator, action == kInstallWithModel, false, true);
  if (args.empty()) {
    return configurator.Run(false);
  }

  const auto menu_kind = MenuMaintenanceKind(argc, argv);
  const bool startup = args.size() == 1 && IsOption(args.front(), L"/startup-deploy");
  if (startup && !WanxiangDeploymentPending()) return 0;
  if (weasel::ValidMaintenanceKind(menu_kind)) {
    const bool offline = !FindWindowW(WEASEL_IPC_WINDOW, nullptr);
    SyncOutcome sync_outcome;
    const int result = menu_kind == weasel::MaintenanceKind::Deploy
        ? configurator.UpdateWorkspace() : configurator.SyncUserData(&sync_outcome);
    if (startup && result == weasel::kStartupDeploymentDeferred)
      return result;
    if (menu_kind == weasel::MaintenanceKind::Deploy && offline && !startup) {
      const auto partial = weasel::ReadPartialDeployment(WeaselUserDataPath() / L"build");
      if (result != 0)
        MessageBoxW(nullptr, L"部署未完成，请查看日志后重试。", L"万象拼音", MB_OK | MB_ICONWARNING);
      else if (partial && partial->degraded())
        MessageBoxW(nullptr, L"部分方案部署成功。请修复失败方案后重新部署。", L"万象拼音", MB_OK | MB_ICONWARNING);
    }
    if (menu_kind == weasel::MaintenanceKind::Sync && offline &&
        !FindWindowW(WEASEL_IPC_WINDOW, nullptr)) {
      if (result == 0) {
        // Recover a missing input service after a successful offline task.
        if (!weasel::LaunchInstalledCommand(WeaselSharedDataPath().parent_path().wstring(),
                                             L"WanxiangServer.exe", L"/start")) {
          MessageBoxW(nullptr, L"维护完成，但输入服务启动失败。请重启输入服务。",
                      L"万象拼音", MB_OK | MB_ICONWARNING);
          return 1;
        }
      } else {
        MessageBoxW(nullptr, sync_outcome.error.empty() ? L"维护未完成，请查看日志并重试。" : sync_outcome.error.c_str(),
                    L"万象拼音", MB_OK | MB_ICONWARNING);
      }
    }
    if (result == 0 && menu_kind == weasel::MaintenanceKind::Sync &&
        !sync_outcome.notice_delivered) {
      // The service may have been absent when the sync was invoked.
      // Keep an interactive result at the lower right without opening settings.
      sync_result = std::move(sync_outcome.directory);
    }
    return result;
  }
  if (IsOption(args.front(), L"/deploy") && args.size() == 1) {
    return configurator.UpdateWorkspace();
  }

  if (IsOption(args.front(), L"/resource")) {
    return resource_imports::RunCli(
        configurator, std::vector<std::wstring>(args.begin() + 1, args.end()));
  }

  if (IsOption(args.front(), L"/dict")) {
    return configurator.DictManagement(
        std::vector<std::wstring>(args.begin() + 1, args.end()));
  }

  if (IsOption(args.front(), L"/sync") && args.size() == 1) {
    return configurator.SyncUserData();
  }

  bool installing = IsOption(args.front(), L"/install") && args.size() == 1;
  return configurator.Run(installing);
}
