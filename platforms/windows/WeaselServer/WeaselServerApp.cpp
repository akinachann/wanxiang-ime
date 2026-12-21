#include "stdafx.h"
#include "WeaselServerApp.h"
#include <filesystem>

WeaselServerApp::WeaselServerApp()
    : m_handler(std::make_unique<RimeWithWeaselHandler>(&m_ui)),
      tray_icon(m_ui) {
  // m_handler.reset(new RimeWithWeaselHandler(&m_ui));
  LOG(INFO) << "WeaselServerApp constructed";
  m_server.SetRequestHandler(m_handler.get());
  SetupMenuHandlers();
}

WeaselServerApp::~WeaselServerApp() {}

int WeaselServerApp::Run() {
  LOG(INFO) << "starting IPC server window";
  if (!m_server.Start()) {
    LOG(ERROR) << "failed to start IPC server window";
    return -1;
  }
  LOG(INFO) << "IPC server window started";

  // The notice has its own nonactivating window, independent of the
  // candidate window, before any client can start a maintenance operation.
  if (!maintenance_notice_.Create())
    LOG(ERROR) << "Cannot create maintenance notification window.";

  // Automatic updating is deliberately disabled until the unified release feed exists.
  LOG(INFO) << "creating candidate UI";
  if (!m_ui.Create(m_server.GetHWnd())) {
    LOG(ERROR) << "failed to create candidate UI";
    return -1;
  }
  LOG(INFO) << "candidate UI created";

  LOG(INFO) << "initializing Rime handler";
  m_handler->Initialize();
  LOG(INFO) << "Rime handler initialized";
  m_handler->OnUpdateUI([this]() { tray_icon.RequestRefresh(); });

  LOG(INFO) << "creating tray icon";
  if (!tray_icon.Create(m_server.GetHWnd()))
    LOG(ERROR) << "failed to create tray icon";
  else
    LOG(INFO) << "tray icon created";
  m_server.SetTrayRefreshCallback(
      [this](bool check_theme, bool force) { tray_icon.ApplyRefresh(check_theme, force); });
  tray_icon.RequestRefresh();

  // An installation generation may require new compiled resources, but
  // never wait for an optional wizard or compile on the service UI thread.
  // The existing deployment transaction owns the engine and recovery lock.
  if (WanxiangDeploymentPending()) {
    LOG(INFO) << "Scheduling installation workspace deployment independently of settings.";
    maintenance_notice_.ScheduleStartupDeployment(
        (install_dir() / L"WanxiangDeployer.exe").wstring(),
        [] { return WanxiangDeploymentPending(); });
  }
  if (!webdav_schedule_.Start(m_server.GetHWnd(), install_dir() / L"WanxiangDeployer.exe",
                              [this] { return m_server.CanStartIdleMaintenance(); },
                              [this](std::optional<weasel::MaintenancePhase> phase) {
                                maintenance_notice_.SetScheduledSyncPhase(phase);
                              }))
    LOG(ERROR) << "Cannot attach scheduled WebDAV sync to the input service window.";
  LOG(INFO) << "entering IPC message loop";
  int ret = m_server.Run();
  LOG(INFO) << "IPC message loop returned: " << ret;

  webdav_schedule_.Stop();
  maintenance_notice_.Destroy();
  tray_icon.DisableRefresh();
  m_handler->Finalize();
  m_ui.Destroy();
  tray_icon.RemoveIcon();

  return ret;
}

void WeaselServerApp::SetupMenuHandlers() {
  std::filesystem::path dir = install_dir();
  m_server.AddMenuHandler(ID_WEASELTRAY_QUIT,
                          [this] { return m_server.Stop() == 0; });
  m_server.AddMenuHandler(ID_WEASELTRAY_DEPLOY, [this, dir] {
    return maintenance_notice_.Launch((dir / L"WanxiangDeployer.exe").wstring(),
                                       weasel::MaintenanceKind::Deploy);
  });
  m_server.AddMenuHandler(
      ID_WEASELTRAY_SETTINGS,
      std::bind(execute, dir / L"WanxiangDeployer.exe", std::wstring()));
  m_server.AddMenuHandler(
      ID_WEASELTRAY_DICT_MANAGEMENT,
      std::bind(execute, dir / L"WanxiangDeployer.exe", std::wstring(L"/dict")));
  m_server.AddMenuHandler(ID_WEASELTRAY_SYNC, [this, dir] {
    return maintenance_notice_.Launch((dir / L"WanxiangDeployer.exe").wstring(),
                                       weasel::MaintenanceKind::Sync);
  });
  m_server.AddMenuHandler(ID_WEASELTRAY_WIKI,
                          std::bind(open, L"https://github.com/amzxyz/wanxiang-ime"));
  m_server.AddMenuHandler(ID_WEASELTRAY_HOMEPAGE,
                          std::bind(open, L"https://github.com/amzxyz/wanxiang-ime"));
  m_server.AddMenuHandler(ID_WEASELTRAY_FORUM,
                          std::bind(open, L"https://github.com/amzxyz/wanxiang-ime/discussions"));
  m_server.AddMenuHandler(ID_WEASELTRAY_CHECKUPDATE, check_update);
  m_server.AddMenuHandler(ID_WEASELTRAY_INSTALLDIR, std::bind(explore, dir));
  m_server.AddMenuHandler(ID_WEASELTRAY_USERCONFIG,
                          std::bind(explore, WeaselUserDataPath()));
  m_server.AddMenuHandler(ID_WEASELTRAY_LOGDIR,
                          std::bind(explore, WeaselLogPath()));
}
