#pragma once

#include "resource.h"
#include <resource.h>
#include <WeaselIPC.h>
#include <WeaselUI.h>
#include <RimeWithWeasel.h>
#include <WeaselUtility.h>
#include <filesystem>
#include <functional>
#include <memory>

#include "WeaselTrayIcon.h"
#include "MaintenanceNotice.h"
#include "WebDavScheduleRunner.h"

namespace fs = std::filesystem;

class WeaselServerApp {
 public:
  static bool execute(const fs::path& cmd, const std::wstring& args) {
    // Settings entry points are interactive; ordinary deployment and sync
    // are background commands, not an invitation to open settings.
    const bool background = cmd.filename().wstring() == L"WanxiangDeployer.exe" &&
                            (args == L"/sync" || args == L"/deploy" || args == L"/deploy-menu" ||
                             args == L"/sync-menu");
    const int show = background ? SW_HIDE : SW_SHOWNORMAL;
    return (uintptr_t)ShellExecuteW(NULL, NULL, cmd.c_str(), args.c_str(), NULL,
                                    show) > 32;
  }

  static bool explore(const fs::path& path) {
    std::wstring quoted_path(L"\"" + path.wstring() + L"\"");
    return (uintptr_t)ShellExecuteW(NULL, L"explore", quoted_path.c_str(), NULL,
                                    NULL, SW_SHOWNORMAL) > 32;
  }

  static bool open(const fs::path& path) {
    return (uintptr_t)ShellExecuteW(NULL, L"open", path.c_str(), NULL, NULL,
                                    SW_SHOWNORMAL) > 32;
  }

  static bool check_update() {
    return open(L"https://github.com/amzxyz/wanxiang-ime/releases");
  }

  static fs::path install_dir() {
    WCHAR exe_path[MAX_PATH] = {0};
    GetModuleFileNameW(GetModuleHandle(NULL), exe_path, _countof(exe_path));
    return fs::path(exe_path).remove_filename();
  }

 public:
  WeaselServerApp();
  ~WeaselServerApp();
  int Run();

 protected:
  void SetupMenuHandlers();

  weasel::Server m_server;
  weasel::UI m_ui;
  WeaselTrayIcon tray_icon;
  weasel::MaintenanceNotice maintenance_notice_;
  weasel::webdav::WebDavScheduleRunner webdav_schedule_;
  std::unique_ptr<RimeWithWeaselHandler> m_handler;
};
