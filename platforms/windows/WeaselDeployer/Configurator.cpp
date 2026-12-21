#include "stdafx.h"
#include "WeaselDeployer.h"
#include "Configurator.h"
#include "ResourceImports.h"
#include "SettingsCenter.h"
#include <WeaselConstants.h>
#include <WeaselIPC.h>
#include <WanxiangRefresh.h>
#include <WanxiangSyncResult.h>
#include <WanxiangUserDictionaries.h>
#include <WanxiangSyncIdentity.h>
#include <WanxiangServiceControl.h>
#include <WeaselIPCData.h>
#include <WeaselUtility.h>
#pragma warning(disable : 4005)
#include <rime_api.h>
#include <rime_levers_api.h>
#pragma warning(default : 4005)
#include <WanxiangDeployment.h>
#include <WanxiangWebDavBackground.h>
#include <algorithm>
#include <atomic>
#include <optional>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include "WeaselDeployer.h"

namespace {

constexpr int kDictCliUsageError = 2;

bool IsDictCommand(const std::wstring& value, const wchar_t* command) {
  return _wcsicmp(value.c_str(), command) == 0;
}

RimeLeversApi* GetLeversApi() {
  RimeModule* levers = rime_get_api()->find_module("levers");
  if (!RIME_PROVIDED(levers, get_api))
    return nullptr;
  return (RimeLeversApi*)levers->get_api();
}

void PrintDictCliUsage() {
  std::wcerr << L"Usage: WanxiangDeployer.exe /dict <command> [arguments]\n"
             << L"Commands:\n"
             << L"  list\n"
             << L"  backup <dict-name>\n"
             << L"  restore <sync-dir>\\...\\<dict>.userdb.tsv\n"
             << L"  export <dict-name> <dict>.userdb.tsv\n"
             << L"  import <dict-name> <dict>.userdb.tsv\n";
}

std::optional<std::wstring> ReadInstallationString(const char* key) {
  auto* api = rime_get_api();
  RimeConfig config{};
  if (!api->user_config_open("installation", &config)) return std::nullopt;
  std::optional<std::wstring> result;
  if (const char* value = api->config_get_cstring(&config, key); value && *value)
    result = u8tow(value);
  api->config_close(&config);
  return result;
}

std::optional<std::filesystem::path> ReadConfiguredSyncDirectory() {
  const auto value = ReadInstallationString("sync_dir");
  if (!value) return std::nullopt;
  return std::filesystem::path(*value);
}

// EVO's narrow Windows path getter uses the system code page. Use the
// UTF-8 installation setting and the engine's current ID after installation_update.
std::filesystem::path UserDataSyncDir(RimeApi* rime) {
  const char* id = rime->get_user_id();
  const auto device = id ? u8tow(id) : std::wstring{};
  if (!weasel::ValidSyncId(device)) return {};
  const auto root = ReadConfiguredSyncDirectory().value_or(WeaselUserDataPath() / L"sync");
  std::error_code ec;
  auto path = std::filesystem::absolute(root / device, ec);
  return ec ? std::filesystem::path{} : path;
}

// Publish an export only after EVO finishes writing and closes it. A failed
// export must not truncate a snapshot the user chose to replace.
int ExportSnapshot(RimeLeversApi* api, const std::string& dict,
                   const std::filesystem::path& destination) {
  std::error_code ec;
  const auto target = std::filesystem::absolute(destination, ec);
  if (ec) return -1;
  struct PendingExport {
    std::filesystem::path path;
    ~PendingExport() {
      if (!path.empty()) {
        std::error_code ec;
        std::filesystem::remove(path, ec);
      }
    }
  } pending;
  const auto prefix = L".wanxiang-export-" + std::to_wstring(GetCurrentProcessId()) +
                      L"-" + std::to_wstring(GetTickCount64()) + L"-";
  for (unsigned i = 0; i < 16; ++i) {
    const auto file = target.parent_path() /
        (prefix + std::to_wstring(i) + weasel::kUserDbSnapshotSuffix);
    HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr,
                                CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
      CloseHandle(handle);
      pending.path = file;
      break;
    }
    if (GetLastError() != ERROR_FILE_EXISTS && GetLastError() != ERROR_ALREADY_EXISTS)
      return -1;
  }
  if (pending.path.empty()) return -1;
  const auto file = wtou8(pending.path.wstring());
  const int count = api->export_user_dict(dict.c_str(), file.c_str());
  if (count < 0 || !MoveFileExW(pending.path.c_str(), target.c_str(),
                                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    return -1;
  pending.path.clear();
  return count;
}

bool WriteInstallationId(const std::wstring& expected, const std::wstring& value) {
  auto* api = rime_get_api();
  RimeConfig config{};
  if (!api->user_config_open("installation", &config)) return false;
  const char* id = api->config_get_cstring(&config, "installation_id");
  const bool matches = id && u8tow(id) == expected;
  const auto utf8 = wtou8(value);
  const bool written = matches &&
      api->config_set_string(&config, "installation_id", utf8.c_str());
  const bool closed = api->config_close(&config);
  return written && closed;
}

}  // namespace

// Missing customization files are a normal, unmodified installation.
Configurator::Configurator() = default;

void Configurator::Initialize() {
  RIME_STRUCT(RimeTraits, weasel_traits);
  std::string shared_dir = wtou8(WeaselSharedDataPath().wstring());
  std::string user_dir = wtou8(WeaselUserDataPath().wstring());
  weasel_traits.shared_data_dir = shared_dir.c_str();
  weasel_traits.user_data_dir = user_dir.c_str();
  weasel_traits.prebuilt_data_dir = weasel_traits.shared_data_dir;
  std::string distribution_name = wtou8(get_weasel_ime_name());
  weasel_traits.distribution_name = distribution_name.c_str();
  weasel_traits.distribution_code_name = WEASEL_CODE_NAME;
  weasel_traits.distribution_version = WEASEL_PRODUCT_VERSION;
  weasel_traits.app_name = "rime.wanxiang-ime";
  std::string log_dir = WeaselLogPath().u8string();
  weasel_traits.log_dir = log_dir.c_str();
  RimeApi* rime_api = rime_get_api();
  assert(rime_api);
  rime_api->setup(&weasel_traits);
  LOG(INFO) << "WeaselDeployer reporting.";
  rime_api->deployer_initialize(NULL);
}

int Configurator::Run(bool installing) {
  return RunSettingsCenter(*this, installing);
}

int Configurator::WithMaintenance(const std::function<int()>& work,
                                  bool report_errors, weasel::MaintenanceKind kind,
                                  bool when_idle) {
  using namespace weasel;
  const int deferred = when_idle ? webdav::kScheduledSyncDeferred : kStartupDeploymentDeferred;
  // This gate is not the Rime ownership mutex: it remains held through
  // EndMaintenance, so another deploy/sync cannot start during activation.
  MaintenanceMutex operation(kMaintenanceOperationMutex);
  if (!operation) {
    RecordMaintenanceEvent("Maintenance admission failed: another operation owns the gate.");
    return deferred;
  }
  MaintenanceMutex rime_gate(kRimeMaintenanceMutex);
  if (!rime_gate) {
    RecordMaintenanceEvent("Maintenance admission failed: Rime workspace is owned.");
    if (report_errors) {
      MSG_BY_IDS(IDS_STR_DEPLOYING_WAIT, IDS_STR_WEASEL,
                 MB_OK | MB_ICONINFORMATION);
    }
    return deferred;
  }
  struct Lifecycle {
    MaintenanceKind kind;
    bool finished = false;
    explicit Lifecycle(MaintenanceKind value) : kind(value) {
      PostMaintenanceNotice(kind, MaintenancePhase::Preparing);
    }
    ~Lifecycle() {
      if (!finished) PostMaintenanceNotice(kind, MaintenancePhase::Failure);
    }
    void Finish(bool ok, bool partial) {
      finished = true;
      PostMaintenanceNotice(kind, !ok ? MaintenancePhase::Failure :
                            partial ? MaintenancePhase::Partial : MaintenancePhase::Success);
    }
  } lifecycle(kind);

  weasel::Client client;
  bool connected = false;
  bool server_expected = FindWindowW(WEASEL_IPC_WINDOW, nullptr) != nullptr;
  int result = 1;
  try {
    connected = client.Connect();
    // A just-created IPC window can precede the named-pipe listener.
    // Retry the startup race on the worker, never on the settings/UI thread.
    for (int i = 0; !connected && i < 30 &&
         FindWindowW(WEASEL_IPC_WINDOW, nullptr); ++i) {
      server_expected = true;
      Sleep(100);
      connected = client.Connect();
    }
    server_expected = server_expected || connected;
    // The server must acknowledge that the user's databases are closed.
    // A disappearing service may still be finalizing its databases.
    if ((!connected && (when_idle || server_expected || FindWindowW(WEASEL_IPC_WINDOW, nullptr))) ||
        (connected && !client.StartMaintenance(when_idle))) {
      if (when_idle) return deferred;
      RecordMaintenanceEvent("Cannot enter input service maintenance.");
    } else {
      result = work();
      if (result != 0)
        RecordMaintenanceEvent("Maintenance work failed: kind=" +
            std::to_string(static_cast<unsigned>(kind)) + ", result=" + std::to_string(result));
    }
  } catch (const std::exception& e) {
    RecordMaintenanceEvent(std::string("Settings operation failed: ") + e.what());
  } catch (...) {
    RecordMaintenanceEvent("Settings operation failed: unknown exception.");
  }
  RecordMaintenanceEvent("Maintenance work finished: kind=" +
      std::to_string(static_cast<unsigned>(kind)) + ", result=" + std::to_string(result));
  PostMaintenanceNotice(kind, MaintenancePhase::Resuming);
  rime_gate.Release();
  try {
    // Rime's existing gate is gone, but the operation gate is still owned.
    // Do not announce success until the service acknowledges activation.
    if (connected || client.Connect()) {
      if (!client.EndMaintenance()) {
        if (result != 0 && WanxiangDeploymentPending())
          RecordMaintenanceEvent("Input service remains paused until workspace deployment succeeds.");
        else {
          RecordMaintenanceEvent("Input service did not resume after maintenance.");
          result = 1;
        }
      }
    } else if (server_expected || FindWindowW(WEASEL_IPC_WINDOW, nullptr)) {
      RecordMaintenanceEvent("Input service disconnected during maintenance.");
      result = 1;
    }
  } catch (...) {
    RecordMaintenanceEvent("Cannot resume input service.");
    result = 1;
  }
  if (result == 0) NotifyFrontendAppearance(WEASEL_IPC_WINDOW);
  const auto partial = kind == MaintenanceKind::Deploy && result == 0
      ? ReadPartialDeployment(WeaselUserDataPath() / L"build") : std::nullopt;
  lifecycle.Finish(result == 0, partial && partial->degraded());
  RecordMaintenanceEvent("Maintenance lifecycle finished: kind=" +
      std::to_string(static_cast<unsigned>(kind)) + ", result=" + std::to_string(result));
  return result;
}

namespace {
struct MaintenanceNotifications {
  const DeploymentProgress* progress = nullptr;
  std::atomic<int> result{0};

  static void Notify(void* object, RimeSessionId, const char* type,
                     const char* value) {
    auto& state = *static_cast<MaintenanceNotifications*>(object);
    if (!type || !value || std::strcmp(type, "deploy"))
      return;
    if (!std::strcmp(value, "start")) {
      if (state.progress && *state.progress)
        (*state.progress)(DeploymentStage::Compiling);
    } else if (!std::strcmp(value, "success")) {
      // Once any task fails, a later success must not hide the failure.
      int pending = 0;
      state.result.compare_exchange_strong(pending, 1);
    } else if (!std::strcmp(value, "failure")) {
      state.result = -1;
    }
  }
};

class ScopedNotifications {
 public:
  ScopedNotifications(RimeApi* api, MaintenanceNotifications* state)
      : api_(api) {
    api_->set_notification_handler(&MaintenanceNotifications::Notify, state);
  }
  ~ScopedNotifications() { api_->set_notification_handler(nullptr, nullptr); }
 private:
  RimeApi* api_;
};
}  // namespace

int Configurator::UpdateWorkspace(bool report_errors,
                                  const DeploymentProgress& progress,
                                  const std::function<bool()>& prepare) {
  const DeploymentProgress lifecycle_progress = [&](DeploymentStage stage) {
    using namespace weasel;
    if (stage == DeploymentStage::Compiling)
      PostMaintenanceNotice(MaintenanceKind::Deploy, MaintenancePhase::Working);
    else if (stage == DeploymentStage::Frontend)
      PostMaintenanceNotice(MaintenanceKind::Deploy, MaintenancePhase::Frontend);
    // WithMaintenance owns the authoritative Preparing/Resuming/terminal edges.
    if (progress) progress(stage);
  };
  const int result = WithMaintenance([&] {
    if (progress) progress(DeploymentStage::Preparing);
    if (!resource_imports::RecoverPending(*this)) return 1;
    if (prepare && !prepare()) return 1;
    return DeployWorkspaceInMaintenance(lifecycle_progress, true);
  }, report_errors, weasel::MaintenanceKind::Deploy);
  // A deployment launched without a server (CLI or wizard) must also bring
  // up the service. The engine and operation locks have both been released.
  if (result == 0 && !FindWindowW(WEASEL_IPC_WINDOW, nullptr) &&
      !weasel::LaunchInstalledCommand(WeaselSharedDataPath().parent_path().wstring(),
                                      L"WanxiangServer.exe", L"/start")) {
    RecordMaintenanceEvent("Deployment completed but could not launch input service.");
    return 1;
  }
  return result;
}

// Caller holds the server maintenance guard. Resource transactions need
// both deployment and rollback before the input service resumes.
int Configurator::DeployWorkspaceInMaintenance(const DeploymentProgress& progress,
                                                bool allow_partial) {
    // A failed compilation may already have replaced some binary files.
    // Invalidate the old success stamp before entering the compiler.
    const auto build = WeaselUserDataPath() / L"build";
    const auto stamp = build / L".wanxiang-deployed";
    std::error_code ec;
    std::filesystem::remove(stamp, ec);
    if (ec) {
      LOG(ERROR) << "Cannot invalidate previous deployment: " << ec.message();
      return 1;
    }
    ++workspace_revision_;
    RimeApi* rime = rime_get_api();
    bool deployed = false;
    std::set<std::string> compiled;
    std::optional<weasel::PartialDeployment> partial;
    if (RIME_API_AVAILABLE(rime, get_deployment_result) &&
        RIME_API_AVAILABLE(rime, free_deployment_result) &&
        RIME_API_AVAILABLE(rime, deployment_has_other_failure)) {
      MaintenanceNotifications state;
      state.progress = &progress;
      {
        ScopedNotifications notifications(rime, &state);
        const bool started = rime->start_maintenance(True);
        rime->join_maintenance_thread();
        RimeDeploymentResult result = {};
        if (started && rime->get_deployment_result(&result)) {
          const bool other = rime->deployment_has_other_failure();
          deployed = result.success && state.result == 1 && !other;
          if (allow_partial && !deployed && state.result == -1 &&
              RIME_API_AVAILABLE(rime, get_initial_schema)) {
            partial = weasel::KnownPartialDeployment(result, other);
            RimeConfig unused{};
            if (partial && !weasel::FilterPartialSchemas(rime, *partial, unused, false))
              partial.reset();
          }
          if (partial) {
            // The input service validates its actual initial schema after
            // restoring only this batch's successful schema list.
            deployed = true;
            for (const auto& id : partial->failed)
              LOG(WARNING) << "Schema deployment failed: " << id;
          }
          if (deployed) {
            const auto& schemas = result.schema_ids;
            for (size_t i = 0; i < schemas.size; ++i)
              if (schemas.list[i]) compiled.insert(schemas.list[i]);
          }
          rime->free_deployment_result(&result);
        }
      }
    } else {
      if (progress)
        progress(DeploymentStage::Compiling);
      deployed = rime->deploy();
    }
    if (deployed) {
      if (progress)
        progress(DeploymentStage::Frontend);
      deployed = rime->deploy_config_file("weasel.yaml", "config_version");
      if (deployed && !partial)
        resource_imports::PrepareInactiveDeclarations(compiled);
      if (deployed)
        deployed = weasel::WritePartialDeployment(build, partial);
    }
    if (deployed && !weasel::WriteDeploymentStamp(build, WEASEL_PRODUCT_VERSION)) {
      LOG(ERROR) << "Cannot record successful installation deployment.";
      std::filesystem::remove(stamp, ec);
      deployed = false;
    }
    if (progress)
      progress(DeploymentStage::Resuming);
    return deployed ? 0 : 1;
}

int Configurator::DictManagement() {
  return RunSettingsCenter(*this, false, true);
}

int Configurator::ListDictionaries() {
  // Listing must also work while settings or the input service owns the DBs.
  const auto names = weasel::DiscoverLocalUserDictionaries(WeaselUserDataPath());
  if (!names) {
    std::wcerr << L"Cannot read the UserDB directory.\n";
    return 1;
  }
  for (const auto& name : *names) std::wcout << name << L'\n';
  return 0;
}

int Configurator::DictManagement(const std::vector<std::wstring>& args,
                                 DictionaryOutcome* outcome) {
  if (args.empty()) return DictManagement();
  if (outcome) *outcome = {};
  const auto& command = args.front();
  const bool backup = IsDictCommand(command, L"backup");
  const bool restore = IsDictCommand(command, L"restore");
  const bool exporting = IsDictCommand(command, L"export");
  const bool importing = IsDictCommand(command, L"import");
  const size_t expected = backup || restore ? 2 : exporting || importing ? 3 : 0;
  if (args.size() != expected) {
    PrintDictCliUsage();
    return args.size() == 1 && IsDictCommand(command, L"help") ? 0 : kDictCliUsageError;
  }

  auto fail = [&](const std::wstring& message) {
    if (outcome) outcome->message = message;
    else std::wcerr << message << std::endl;
    RecordMaintenanceEvent("UserDB " + wtou8(command) + ": " + wtou8(message));
    return 1;
  };
  // Name checks do not require opening LevelDB or stopping the service.
  const auto name = restore ? weasel::DictionaryFromSnapshot(args[1]) : args[1];
  if (name.empty() || (!backup && weasel::DictionaryFromSnapshot(args.back()) != name))
    return fail(L"请使用与词典同名的 .userdb.tsv 快照");
  const auto names = weasel::DiscoverLocalUserDictionaries(WeaselUserDataPath());
  if (!names) return fail(L"无法读取用户词典目录，请检查目录权限");
  if (!std::binary_search(names->begin(), names->end(), name))
    return fail(L"本地没有对应的用户词典：" + name);
  std::error_code ec;
  if ((restore || importing) && !std::filesystem::is_regular_file(args.back(), ec))
    return fail(L"找不到用户词典快照，请重新选择文件");

  bool entered = false;
  bool completed = false;
  std::wstring output;
  const int result = WithMaintenance([&] {
    entered = true;
    auto* rime = rime_get_api();
    auto* api = GetLeversApi();
    if ((backup && !RIME_PROVIDED(api, backup_user_dict)) ||
        (restore && !RIME_PROVIDED(api, restore_user_dict)) ||
        (exporting && !RIME_PROVIDED(api, export_user_dict)) ||
        (importing && !RIME_PROVIDED(api, import_user_dict)))
      return fail(L"引擎缺少用户词典管理接口");
    if (!RIME_API_AVAILABLE(rime, run_task) || !rime->run_task("installation_update"))
      return fail(L"无法读取当前同步配置，请检查 installation.yaml");

    const auto dict = wtou8(name);
    if (backup) {
      const auto dir = UserDataSyncDir(rime);
      if (dir.empty()) return fail(L"无法确认当前设备同步目录");
      const auto snapshot = dir / (name + weasel::kUserDbSnapshotSuffix);
      if (!api->backup_user_dict(dict.c_str()) || !std::filesystem::is_regular_file(snapshot, ec))
        return fail(L"备份失败，请检查词典占用和同步目录权限");
      output = snapshot.wstring();
    } else if (restore) {
      if (!api->restore_user_dict(wtou8(args[1]).c_str()))
        return fail(L"恢复失败，请检查同步目录内的快照格式和词典占用");
    } else {
      const auto file = wtou8(args[2]);
      const int count = exporting ? ExportSnapshot(api, dict, args[2])
                                  : api->import_user_dict(dict.c_str(), file.c_str());
      if (count < 0)
        return fail(exporting ? L"导出失败，请检查词典占用和文件写入权限"
                              : L"导入失败，请检查 EVO 快照格式和词典占用");
      output = std::to_wstring(count);
    }
    completed = true;
    return 0;
  });
  if (outcome) outcome->completed = completed;
  if (result != 0) {
    if (completed) return fail(L"词典操作已完成，但输入服务恢复失败，请重启输入服务");
    if (!entered) return fail(L"未能暂停输入服务，未操作用户词典，请稍后重试");
    return result;
  }
  if (!outcome && !output.empty()) std::wcout << output << std::endl;
  if (outcome) {
    outcome->message = backup ? L"已备份到 " + output : restore ? L"已恢复词典 " + name :
        (exporting ? L"已导出 " : L"已导入 ") + output + L" 条记录";
  }
  return 0;
}

std::filesystem::path Configurator::SyncDirectory() const {
  auto configured = ReadConfiguredSyncDirectory();
  return configured ? *configured : WeaselUserDataPath() / L"sync";
}

int Configurator::SetSyncDirectory(const std::filesystem::path& directory) {
  std::error_code ec;
  if (!directory.is_absolute() || !std::filesystem::is_directory(directory, ec) || ec)
    return 1;
  // Use the native user-config API, not a text replacement of installation.yaml.
  // Serialize against sync/deploy; keep the installation ID and all other fields.
  return WithMaintenance([&] {
    auto* api = rime_get_api();
    RimeConfig config{};
    if (!api->user_config_open("installation", &config)) return 1;
    const char* id = api->config_get_cstring(&config, "installation_id");
    const auto utf8 = wtou8(directory.wstring());
    const bool written = id && *id &&
        api->config_set_string(&config, "sync_dir", utf8.c_str());
    const bool closed = api->config_close(&config);
    // The user_config component saves on close; check the persisted value.
    const auto saved = ReadConfiguredSyncDirectory();
    return written && closed && saved && *saved == directory ? 0 : 1;
  });
}

std::wstring Configurator::SyncId() const {
  return ReadInstallationString("installation_id").value_or(L"");
}

int Configurator::RenameSyncId(const std::wstring& expected_id,
                               const std::wstring& new_id, SyncIdChange* outcome) {
  if (outcome) *outcome = {};
  auto fail = [&](const wchar_t* message) {
    if (outcome) outcome->error = message;
    RecordMaintenanceEvent("Sync ID rename failed: " + wtou8(std::wstring(message)));
    return 1;
  };
  if (!weasel::ValidSyncId(new_id))
    return fail(L"同步 ID 不是合法的文件夹名称");
  if (expected_id == new_id) return 0;
  return WithMaintenance([&] {
    const auto old_id = SyncId();
    if (old_id != expected_id || !weasel::ValidSyncId(old_id))
      return fail(L"原同步 ID 无效或已变更，请刷新后重试");
    // Use the same device identity and root as EVO, never move any sibling
    // device's data or alter sync_dir as part of an identity change.
    if (!rime_get_api()->run_task("installation_update"))
      return fail(L"无法读取当前同步配置");
    const auto source = UserDataSyncDir(rime_get_api());
    if (source.empty() || source.filename() != std::filesystem::path(old_id))
      return fail(L"无法确认当前设备同步目录");
    const auto destination = source.parent_path() / new_id;
    const auto new_owner = wtou8(new_id);

    const auto renamed = weasel::RenameSyncDeviceDirectory(source, destination);
    switch (renamed) {
      case weasel::SyncDirectoryRename::Conflict:
        return fail(L"新同步 ID 已存在，请使用其他名称");
      case weasel::SyncDirectoryRename::CaseOnly:
        return fail(L"仅改变大小写时，请先改为其他名称");
      case weasel::SyncDirectoryRename::Unsafe:
        return fail(L"原同步目录不是普通文件夹，拒绝重命名");
      case weasel::SyncDirectoryRename::Failed:
        return fail(L"无法重命名同步文件夹，请检查权限和文件占用");
      default: break;
    }
    const bool have_directory = renamed == weasel::SyncDirectoryRename::Moved;
    weasel::SyncSnapshotOwnerChange snapshots(destination);
    auto reload_id = [&](const std::filesystem::path& path) {
      return rime_get_api()->run_task("installation_update") &&
             UserDataSyncDir(rime_get_api()) == path;
    };
    auto rollback = [&](const wchar_t* reason) {
      const auto saved = SyncId();
      if (saved == new_id) WriteInstallationId(new_id, old_id);
      if (SyncId() != old_id || !reload_id(source))
        return fail(L"同步 ID 配置回滚失败，原始快照已保留，请检查同步目录");
      if (have_directory) {
        if (weasel::RenameSyncDeviceDirectory(destination, source) !=
            weasel::SyncDirectoryRename::Moved)
          return fail(L"同步目录回滚失败，原始快照已保留，请检查同步目录");
        snapshots.Relocate(source);
      }
      const bool restored = snapshots.Restore();
      const bool cleaned = restored && snapshots.Cleanup();
      if (!restored || !cleaned)
        return fail(L"同步 ID 部分回滚失败，请检查日志及目录中的原始快照");
      return fail(reason);
    };

    // Existing snapshots keep their rows and record metadata. Only change the
    // owner header; local databases are updated by EVO on the next backup
    // or sync. In particular, Lua statistics databases are not dictionaries.
    if (have_directory && !snapshots.Prepare(new_owner))
      return rollback(L"无法准备用户词快照归属修改，原同步 ID 已保留");

    WriteInstallationId(old_id, new_id);
    if (SyncId() != new_id || !reload_id(destination))
      return rollback(L"无法保存或刷新同步 ID，原同步 ID 已保留");

    if (!snapshots.Publish())
      return rollback(L"无法更新已有用户词快照归属，原同步 ID 已保留");
    if (outcome) outcome->changed = true;
    if (!snapshots.Cleanup())
      RecordMaintenanceEvent("Sync ID changed; temporary original snapshots could not be removed.");
    // EndMaintenance reloads installation.yaml in the resident service.
    RecordMaintenanceEvent("Sync ID, device directory and existing snapshot owners updated successfully.");
    return 0;
  });
}

int Configurator::SyncUserData(SyncOutcome* outcome) {
  return SyncUserDataImpl(outcome, true);
}

int Configurator::SyncUserDataImpl(
    SyncOutcome* outcome, bool show_notice,
    const std::function<bool(const std::filesystem::path&)>& prepare,
    bool when_idle, const std::function<void()>& on_started) {
  if (outcome) *outcome = {};
  const auto kind = show_notice ? weasel::MaintenanceKind::Sync
                                : weasel::MaintenanceKind::None;
  // A sync cannot repair incompatible/missing compiled resources. Say why
  // before touching any user dictionaries, and allow the startup deploy to run.
  if (WanxiangDeploymentPending()) {
    if (outcome) outcome->error = L"方案尚未部署，请完成部署后同步";
    RecordMaintenanceEvent("Sync refused: workspace deployment is pending.");
    weasel::PostMaintenanceNotice(kind, weasel::MaintenancePhase::Rejected);
    return 1;
  }
  const auto partial = weasel::ReadPartialDeployment(WeaselUserDataPath() / L"build");
  if (!partial || partial->degraded()) {
    if (outcome) outcome->error = L"请先修复失败方案并完成部署，再同步用户数据";
    RecordMaintenanceEvent("Sync refused: the full deployed schema list is not safe.");
    weasel::PostMaintenanceNotice(kind, weasel::MaintenancePhase::Rejected);
    return 1;
  }
  const int result = WithMaintenance([&] {
    // Recheck under the maintenance gate: another process may have deployed
    // between the preliminary check and admission.
    const auto active = weasel::ReadPartialDeployment(WeaselUserDataPath() / L"build");
    if (!active || active->degraded() || WanxiangDeploymentPending()) {
      if (outcome) outcome->error = L"请先完成全部方案部署，再同步用户数据";
      return 1;
    }
    RimeApi* rime = rime_get_api();
    if (prepare &&
        (!RIME_API_AVAILABLE(rime, run_task) ||
         !rime->run_task("installation_update") ||
         !prepare(UserDataSyncDir(rime)))) {
      if (outcome) outcome->error = L"同步目录或设备 ID 已更改，请重新运行 WebDAV 同步";
      return 1;
    }
    // EVO uses the deploy notification channel for synchronization too.
    // Its start/terminal events are not a deployment of schemes.
    const DeploymentProgress progress = [kind](DeploymentStage stage) {
      if (stage == DeploymentStage::Compiling)
        weasel::PostMaintenanceNotice(kind, weasel::MaintenancePhase::Working);
    };
    MaintenanceNotifications state;
    state.progress = &progress;
    ScopedNotifications notifications(rime, &state);
    if (on_started) on_started();
    const bool started = rime->sync_user_data();
    rime->join_maintenance_thread();
    if (!started) {
      RecordMaintenanceEvent("Rime rejected the user-data sync request.");
      return 1;
    }
    if (state.result != 1) {
      RecordMaintenanceEvent("Rime user-data sync did not report success: " +
                             std::to_string(state.result.load()));
      return 1;
    }
    if (outcome) {
      outcome->data_synced = true;
      outcome->directory = UserDataSyncDir(rime);
    }
    return 0;
  }, false, kind, when_idle);
  // Only report a completed sync after the service has acknowledged resumption.
  if (show_notice && result == 0 && outcome && !outcome->directory.empty())
    outcome->notice_delivered = weasel::SendSyncCompletion(outcome->directory);
  return result;
}

int Configurator::SyncWebDav(const weasel::webdav::Settings& settings,
                             weasel::webdav::Outcome& outcome,
                             bool when_idle,
                             const weasel::webdav::StopRequested& stop_requested,
                             const std::function<void()>& on_started) {
  using namespace weasel::webdav;
  const auto stopped = [&] { return stop_requested && stop_requested(); };
  outcome = {};
  if (when_idle && (stopped() || !IdleForScheduledSync()))
    return kScheduledSyncDeferred;

  weasel::MaintenanceMutex operation(L"Local\\WanxiangIME.WebDAV.Sync");
  if (!operation) {
    outcome.error = L"已有 WebDAV 同步任务在执行";
    return when_idle ? kScheduledSyncDeferred : 1;
  }
  SyncOutcome local;
  const int exported = SyncUserDataImpl(&local, false, {}, when_idle, on_started);
  if (when_idle && exported == kScheduledSyncDeferred) return exported;
  if (exported != 0 || local.directory.empty()) {
    outcome.error = local.error.empty()
        ? L"无法导出本机用户词库快照，请检查同步 ID 和输入服务"
        : local.error;
    return 1;
  }

  int imported_result = 0;
  const auto apply = [&](const std::function<void()>& publish) {
    if (stopped()) return false;
    SyncOutcome imported;
    imported_result = SyncUserDataImpl(&imported, false, [&](const auto& actual) {
      if (actual != local.directory) return false;
      publish();
      return true;
    }, when_idle);
    if (imported_result != 0)
      outcome.error = imported.error.empty()
          ? L"未能完成 EVO 词库合并，请稍后重新同步"
          : imported.error;
    return imported_result == 0;
  };
  const bool ok = SyncSnapshots(settings, local.directory.parent_path(),
      WeaselUserDataPath() / L".webdav-state", local.directory.filename().wstring(),
      apply, outcome, stop_requested);
  if (when_idle && (imported_result == kScheduledSyncDeferred || stopped()))
    return kScheduledSyncDeferred;
  return ok ? 0 : 1;
}
