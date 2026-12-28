#include "stdafx.h"
#include <EditorContextWire.h>
#include <InputModeIcon.h>
#include <RimeWithWeasel.h>
#include <StringAlgorithm.hpp>
#include <WeaselConstants.h>
#include <WeaselStyleColor.h>
#include <WeaselUtility.h>
#include <WanxiangMaintenance.h>
#include <WanxiangDeployment.h>

#include <filesystem>
#include <map>
#include <array>
#include <chrono>
#include <cstring>
#include <vector>
#include <regex>
#include <rime_api.h>

#define TRANSPARENT_COLOR 0x00000000

using namespace weasel;

static RimeApi* rime_api;

int expand_ibus_modifier(int m) {
  return (m & 0xff) | ((m & 0xff00) << 16);
}

RimeWithWeaselHandler::RimeWithWeaselHandler(UI* ui)
    : m_ui(ui),
      m_active_session(0),
      m_disabled(true),
      m_current_dark_mode(false),
      m_show_notifications_time(1200),
      _UpdateUICallback(NULL) {
  LOG(INFO) << "constructing RimeWithWeaselHandler";
  m_ui->InServer() = true;
  rime_api = rime_get_api();
  assert(rime_api);
  m_last_session_id = GetCurrentProcessId();
  uint16_t msbit = 0;
  for (auto i = 31; i >= 0; i--) {
    if (m_last_session_id & (DWORD{1} << i)) {
      msbit = i;
      break;
    }
  }
  m_last_session_id <<= 31 - msbit;
  LOG(INFO) << "setting up Rime traits";
  _Setup();
  LOG(INFO) << "RimeWithWeaselHandler constructed";
}

RimeWithWeaselHandler::~RimeWithWeaselHandler() {
  m_show_notifications.clear();
  m_session_status_map.clear();
  m_global_ascii.Reset(false);
  m_app_options.clear();
}

bool add_session = false;
bool _UpdateUIStyleColor(RimeConfig* config,
                         UIStyle& style,
                         const std::string& color = std::string());
void _LoadAppOptions(RimeConfig* config, AppOptionsByAppName& app_options);
static void ApplyThemeStyle(RimeConfig* config, UIStyle& style, const std::string& theme);
static weasel::behavior::Values ReadBehaviorOverrides(RimeConfig* config) {
  weasel::behavior::Values values;
  const auto read = [&](const char* key) {
    const std::string path = std::string(weasel::behavior::kPath) + "/" + key;
    if (const char* raw = rime_api->config_get_cstring(config, path.c_str());
        raw && weasel::behavior::Valid(key, raw)) values[key] = raw;
  };
  for (auto key : weasel::behavior::kBooleanKeys) read(key);
  for (auto key : weasel::behavior::kOtherKeys) read(key);
  return values;
}
static void ApplyBehaviorOverrides(const weasel::behavior::Values& values, UIStyle& style) {
  weasel::behavior::Apply(values, style, [](const std::string& text) { return u8tow(text); });
  weasel::behavior::NormalizeLayout(style);
}


void _RefreshTrayIcon(const RimeSessionId session_id,
                      const std::function<void()> _UpdateUICallback) {
  // Dangerous, don't touch
  static char app_name[256] = {0};
  auto ret = rime_api->get_property(session_id, "client_app", app_name,
                                    sizeof(app_name) - 1);
  if (!ret || u8tow(app_name) == std::wstring(L"explorer.exe"))
    boost::thread th([=]() {
      ::Sleep(100);
      if (_UpdateUICallback)
        _UpdateUICallback();
    });
  else if (_UpdateUICallback)
    _UpdateUICallback();
}

void RimeWithWeaselHandler::_Setup() {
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
  rime_api->setup(&weasel_traits);
  rime_api->set_notification_handler(&RimeWithWeaselHandler::OnNotify, this);
}

void RimeWithWeaselHandler::Initialize() {
  InitializeRuntime(true);
}

void RimeWithWeaselHandler::InitializeRuntime(bool check_workspace) {
  if (m_initialized)
    return;
  m_disabled = _IsDeployerRunning() || WanxiangDeploymentPending();
  if (m_disabled) {
    if (m_ui) m_ui->status().disabled = true;
    return;
  }

  m_disabled = true;
  LoadWeaselLogLevelFromRegistry();
  LOG(INFO) << "Initializing la rime.";
  LOG(INFO) << "calling rime_api->initialize";
  rime_api->initialize(NULL);
  m_initialized = true;
  // Restore the installation ID/sync directory after finalize without
  // treating an ordinary maintenance operation as a workspace deployment.
  rime_api->deployer_initialize(nullptr);
  if (!rime_api->run_task("installation_update")) {
    LOG(ERROR) << "Cannot load Rime installation information.";
    Finalize();
    return;
  }
  const auto build = WeaselUserDataPath() / L"build";
  auto partial = ReadPartialDeployment(build);
  auto reject_workspace = [&] {
    LOG(ERROR) << "Workspace deployment is not safe to activate.";
    std::error_code ec;
    std::filesystem::remove(build / L".wanxiang-deployed", ec);
    Finalize();
  };
  if (!partial) {
    reject_workspace();
    return;
  }
  // An already-known partial batch must not trigger another expensive
  // failed compilation on server startup or each UserDB/sync operation.
  if (check_workspace && !partial->degraded()) {
    const bool launched = rime_api->start_maintenance(False);
    std::error_code ec;
    if (launched) std::filesystem::remove(build / L".wanxiang-deployed", ec);
    rime_api->join_maintenance_thread();
    if (launched) {
      if (ec) { reject_workspace(); return; }
      RimeDeploymentResult result{};
      const bool has_result = RIME_API_AVAILABLE(rime_api, get_deployment_result) &&
                              RIME_API_AVAILABLE(rime_api, free_deployment_result) &&
                              RIME_API_AVAILABLE(rime_api, deployment_has_other_failure);
      bool deployed = false;
      std::optional<PartialDeployment> new_partial;
      if (has_result && rime_api->get_deployment_result(&result)) {
        const bool other = rime_api->deployment_has_other_failure();
        deployed = result.success && !other;
        if (!deployed) new_partial = KnownPartialDeployment(result, other);
        rime_api->free_deployment_result(&result);
      }
      if (new_partial) {
        char initial[512]{};
        deployed = RIME_API_AVAILABLE(rime_api, get_initial_schema) &&
                   rime_api->get_initial_schema(initial, sizeof(initial)) &&
                   new_partial->ContainsInitial(initial);
      }
      if (deployed)
        deployed = rime_api->deploy_config_file("weasel.yaml", "config_version") &&
                   WritePartialDeployment(build, new_partial) &&
                   WriteDeploymentStamp(build, WEASEL_PRODUCT_VERSION);
      if (!deployed) {
        reject_workspace();
        return;
      }
      partial = new_partial ? *new_partial : PartialDeployment{};
    }
  }
  // After cross-process maintenance, native deployment results are no longer
  // present. Use the exact persisted batch to filter the in-memory default
  // list, not the source/compiled files. Verify the actual native initial
  // scheme before allowing any TSF session to open databases.
  if (partial->degraded()) {
    char initial[512]{};
    if (!FilterPartialSchemas(rime_api, *partial, m_partial_defaults) ||
        !RIME_API_AVAILABLE(rime_api, get_initial_schema) ||
        !rime_api->get_initial_schema(initial, sizeof(initial)) ||
        !partial->ContainsInitial(initial)) {
      reject_workspace();
      return;
    }
    LOG(WARNING) << "Activating successful schemes only after partial deployment.";
  }
  m_disabled = false;

  RimeConfig config = {NULL};
  m_global_ascii.Reset(false);
  m_app_options.clear();
  m_font_overrides.clear();
  m_show_notifications_time = 1200;
  m_force_notifications = false;
  m_behavior_overrides.clear();
  m_show_notifications_base = {{"always", true}};
  m_show_notifications = m_show_notifications_base;
  if (rime_api->config_open("weasel", &config)) {
    m_behavior_overrides = ReadBehaviorOverrides(&config);
    Bool force = False;
    if (rime_api->config_get_bool(&config, "wanxiang_notifications_global", &force))
      m_force_notifications = !!force;
    if (m_ui) {
      m_current_dark_mode = IsUserDarkMode();
      char theme[256] = {};
      if (m_current_dark_mode)
        rime_api->config_get_string(&config, "style/color_scheme_dark", theme, sizeof(theme));
      // Reset the base before loading the new theme, including optional layout keys.
      m_ui->style() = UIStyle();
      LoadWeaselUIStyle(&config, m_ui->style(), true, theme);
      m_theme_base_style = m_ui->style();
      m_font_overrides = ReadWanxiangFontOverrides(&config);
      weasel::font_settings::Apply(m_font_overrides, m_ui->style(),
          [](const std::string& text) { return u8tow(text); });
      ApplyBehaviorOverrides(m_behavior_overrides, m_ui->style());
      _UpdateShowNotifications(&config, true);
      m_base_style = m_ui->style();
      // Warm up UI resources with finalized style to avoid first-show latency.
      m_ui->Refresh();
      m_ui->Hide();
    }
    Bool global_ascii = false;
    if (rime_api->config_get_bool(&config, "global_ascii", &global_ascii))
      m_global_ascii.Reset(!!global_ascii);
    if (!rime_api->config_get_int(&config, "show_notifications_time",
                                  &m_show_notifications_time) ||
        m_show_notifications_time < 0 || m_show_notifications_time > 60000)
      m_show_notifications_time = 1200;
    _LoadAppOptions(&config, m_app_options);
    rime_api->config_close(&config);
  }
  m_last_schema_id.clear();
}

void RimeWithWeaselHandler::PrewarmIdleResources(std::atomic<bool>& cancelled) {
  if (!m_initialized || m_disabled || m_prewarm_attempted ||
      !m_session_status_map.empty() || cancelled.load(std::memory_order_relaxed) ||
      !RIME_API_AVAILABLE(rime_api, get_initial_schema) ||
      !RIME_API_AVAILABLE(rime_api, prewarm_schema_interruptible) ||
      !RIME_API_AVAILABLE(rime_api, free_string_list) ||
      !RIME_API_AVAILABLE(rime_api, release_prewarm))
    return;
  m_prewarm_attempted = true;
  char schema[512] = {};
  if (!rime_api->get_initial_schema(schema, sizeof(schema)) || !schema[0])
    return;

  // Rime opens only read-only resources, not UserDB. Desktop sessions do
  // not use the mobile code-choice layers. Bound speculative work, and let
  // any foreground request interrupt it before acquiring the engine lock.
  struct Budget {
    std::atomic<bool>& cancelled;
    std::chrono::steady_clock::time_point deadline;
  } budget{cancelled, std::chrono::steady_clock::now() + std::chrono::milliseconds(350)};
  RimeStringList paths{};
  m_prewarm_pinned = rime_api->prewarm_schema_interruptible(
      schema, &paths, False, [](void* data) -> Bool {
        const auto& b = *static_cast<Budget*>(data);
        return (b.cancelled.load(std::memory_order_relaxed) ||
                std::chrono::steady_clock::now() >= b.deadline) ? True : False;
      }, &budget);
  rime_api->free_string_list(&paths);
  // A foreground request may have arrived at the final native checkpoint.
  if (!m_prewarm_pinned) {
    // Even a failure copying the result paths can leave native pins behind.
    rime_api->release_prewarm();
  } else if (cancelled.load(std::memory_order_relaxed)) {
    ReleasePrewarm();
  }
}

void RimeWithWeaselHandler::ReleasePrewarm() {
  if (m_prewarm_pinned && RIME_API_AVAILABLE(rime_api, release_prewarm))
    rime_api->release_prewarm();
  m_prewarm_pinned = false;
}

void RimeWithWeaselHandler::Finalize() {
  m_active_session = 0;
  m_disabled = true;
  m_session_status_map.clear();
  m_global_ascii.Reset(false);
  m_prewarm_attempted = false;
  if (m_initialized) {
    ReleasePrewarm();
    if (m_partial_defaults.ptr) rime_api->config_close(&m_partial_defaults);
    LOG(INFO) << "Finalizing la rime.";
    rime_api->finalize();
    m_initialized = false;
  }
}

DWORD RimeWithWeaselHandler::FindSession(WeaselSessionId ipc_id) {
  if (m_disabled)
    return 0;
  Bool found = rime_api->find_session(to_session_id(ipc_id));
  DLOG(INFO) << "Find session: session_id = " << to_session_id(ipc_id)
             << ", found = " << found;
  return found ? (ipc_id) : 0;
}

DWORD RimeWithWeaselHandler::AddSession(LPWSTR buffer, EatLine eat) {
  if (m_disabled) {
    if (_IsDeployerRunning())
      return 0;
    DLOG(INFO) << "Trying to resume service.";
    EndMaintenance();
    if (m_disabled)
      return 0;
  }
  RimeSessionId session_id = (RimeSessionId)rime_api->create_session();
  // The real session now owns its resources. Do not keep an extra pin for
  // the initial schema throughout the lifetime of a multi-session server.
  ReleasePrewarm();
  if (!session_id) {
    LOG(ERROR) << "Rime could not create an input session.";
    return 0;
  }
  // Clients can retain their IDs after maintenance clears the session map.
  do {
    ++m_last_session_id;
  } while (!m_last_session_id || m_session_status_map.count(m_last_session_id));
  const WeaselSessionId ipc_id = m_last_session_id;
  DLOG(INFO) << "Add session: created session_id = " << session_id
             << ", ipc_id = " << ipc_id;
  SessionStatus& session_status = new_session_status(ipc_id);
  session_status.style = m_base_style;
  session_status.session_id = session_id;
  _ReadClientInfo(ipc_id, buffer);
  const auto inherited = m_global_ascii.Inherit(_HasAppOption(session_status.app_name, "ascii_mode"));
  if (inherited && !!rime_api->get_option(session_id, "ascii_mode") != *inherited)
    rime_api->set_option(session_id, "ascii_mode", Bool(*inherited));

  RIME_STRUCT(RimeStatus, status);
  if (_PrepareSessionStatus(ipc_id, status))
    rime_api->free_status(&status);
  m_ui->style() = session_status.style;
  // show session's welcome message :-) if any
  if (eat) {
    _Respond(ipc_id, eat);
  }
  add_session = true;
  _UpdateUI(ipc_id);
  add_session = false;
  m_active_session = ipc_id;
  return ipc_id;
}

DWORD RimeWithWeaselHandler::RemoveSession(WeaselSessionId ipc_id) {
  if (m_ui)
    m_ui->Hide();
  if (m_disabled)
    return 0;
  DLOG(INFO) << "Remove session: session_id = " << to_session_id(ipc_id);
  // TODO: force committing? otherwise current composition would be lost
  rime_api->destroy_session(to_session_id(ipc_id));
  m_session_status_map.erase(ipc_id);
  m_active_session = 0;
  return 0;
}

void RimeWithWeaselHandler::UpdateColorTheme(BOOL darkMode) {
  if (!m_initialized || m_disabled)
    return;
  RimeConfig config = {NULL};
  if (rime_api->config_open("weasel", &config)) {
    if (m_ui) {
      m_current_dark_mode = darkMode;
      char theme[256] = {};
      if (m_current_dark_mode)
        rime_api->config_get_string(&config, "style/color_scheme_dark", theme, sizeof(theme));
      // Reset the base before loading the new theme, including optional layout keys.
      m_ui->style() = UIStyle();
      LoadWeaselUIStyle(&config, m_ui->style(), true, theme);
      m_theme_base_style = m_ui->style();
      m_font_overrides = ReadWanxiangFontOverrides(&config);
      weasel::font_settings::Apply(m_font_overrides, m_ui->style(),
          [](const std::string& text) { return u8tow(text); });
      m_behavior_overrides = ReadBehaviorOverrides(&config);
      ApplyBehaviorOverrides(m_behavior_overrides, m_ui->style());
      m_base_style = m_ui->style();
    }
    rime_api->config_close(&config);
  }

  for (auto& pair : m_session_status_map) {
    RIME_STRUCT(RimeStatus, status);
    if (rime_api->get_status(to_session_id(pair.first), &status)) {
      const std::string schema = status.schema_id ? status.schema_id : "";
      _LoadSchemaSpecificSettings(pair.first, schema == ".default" ? pair.second.app_schema_id : schema);
      _LoadAppInlinePreeditSet(pair.first);
      pair.second.__synced = false;
      rime_api->free_status(&status);
    }
  }
  const auto active = m_session_status_map.find(m_active_session);
  m_ui->style() = active == m_session_status_map.end() ? m_base_style : active->second.style;
  // The loop above visits background schemas; reload active notification rules
  // on the next status read instead of retaining the last background schema.
  m_last_schema_id.clear();
  m_ui->Refresh();
}

void RimeWithWeaselHandler::SetEditorContext(WeaselSessionId ipc_id,
                                             const EditorContext* context) {
#ifdef RIME_EVO_EDITOR_CONTEXT
  if (m_disabled || !RIME_API_AVAILABLE(rime_api, set_editor_context))
    return;
  const auto session = m_session_status_map.find(ipc_id);
  if (session == m_session_status_map.end() || !session->second.session_id)
    return;
  if (!context) {
    rime_api->set_editor_context(session->second.session_id, nullptr);
    return;
  }
  const auto to_utf8 = [](const std::optional<std::wstring>& text)
      -> std::optional<std::string> {
    if (!text)
      return std::nullopt;
    if (text->empty())
      return std::string();
    char buffer[RIME_EDITOR_CONTEXT_MAX_BYTES];
    const int length = WideCharToMultiByte(
        CP_UTF8, 0, text->data(), static_cast<int>(text->size()), buffer,
        static_cast<int>(sizeof(buffer)), nullptr, nullptr);
    if (!length)
      return std::nullopt;
    return std::string(buffer, length);
  };
  const auto before = to_utf8(context->before);
  const auto after = to_utf8(context->after);
  RIME_STRUCT(RimeEditorContext, editor);
  editor.id = context->id;
  if (before)
    editor.text_before = {before->data(), before->size()};
  if (after)
    editor.text_after = {after->data(), after->size()};
  editor.selection = static_cast<RimeEditorSelection>(context->selection);
  rime_api->set_editor_context(session->second.session_id, &editor);
#else
  (void)ipc_id;
  (void)context;
#endif
}

BOOL RimeWithWeaselHandler::ProcessKeyEvent(KeyEvent keyEvent,
                                            WeaselSessionId ipc_id,
                                            EatLine eat) {
  DLOG(INFO) << "Process key event: keycode = " << keyEvent.keycode
             << ", mask = " << keyEvent.mask << ", ipc_id = " << ipc_id;
  if (m_disabled)
    return FALSE;
  SessionStatus& session = get_session_status(ipc_id);
  session.caps_lock = weasel::CapsLockAfterKeyEvent(
      (keyEvent.mask & ibus::LOCK_MASK) != 0,
      keyEvent.keycode == ibus::Caps_Lock,
      (keyEvent.mask & ibus::RELEASE_MASK) != 0);
  // The zero-key focus refresh carries the lock bit only for the UI.
  // Keep the original synthetic event unchanged when calling Rime.
  if (!keyEvent.keycode)
    keyEvent.mask &= ~ibus::LOCK_MASK;
  RimeSessionId session_id = session.session_id;
  Bool handled = rime_api->process_key(session_id, keyEvent.keycode,
                                       expand_ibus_modifier(keyEvent.mask));
  // vim_mode when keydown only
  if (!handled && !(keyEvent.mask & ibus::Modifier::RELEASE_MASK)) {
    bool isVimBackInCommandMode =
        (keyEvent.keycode == ibus::Keycode::Escape) ||
        ((keyEvent.mask & (1 << 2)) &&
         (keyEvent.keycode == ibus::Keycode::XK_c ||
          keyEvent.keycode == ibus::Keycode::XK_C ||
          keyEvent.keycode == ibus::Keycode::XK_bracketleft));
    if (isVimBackInCommandMode &&
        rime_api->get_option(session_id, "vim_mode") &&
        !rime_api->get_option(session_id, "ascii_mode")) {
      rime_api->set_option(session_id, "ascii_mode", True);
    }
  }
  _Respond(ipc_id, eat);
  _UpdateUI(ipc_id);
  m_active_session = ipc_id;
  return (BOOL)handled;
}

void RimeWithWeaselHandler::CommitComposition(WeaselSessionId ipc_id) {
  DLOG(INFO) << "Commit composition: ipc_id = " << ipc_id;
  if (m_disabled)
    return;
  rime_api->commit_composition(to_session_id(ipc_id));
  _UpdateUI(ipc_id);
  m_active_session = ipc_id;
}

void RimeWithWeaselHandler::ClearComposition(WeaselSessionId ipc_id) {
  DLOG(INFO) << "Clear composition: ipc_id = " << ipc_id;
  if (m_disabled)
    return;
  rime_api->clear_composition(to_session_id(ipc_id));
  _UpdateUI(ipc_id);
  m_active_session = ipc_id;
}

void RimeWithWeaselHandler::SelectCandidateOnCurrentPage(
    size_t index,
    WeaselSessionId ipc_id) {
  DLOG(INFO) << "select candidate on current page, ipc_id = " << ipc_id
             << ", index = " << index;
  if (m_disabled)
    return;
  rime_api->select_candidate_on_current_page(to_session_id(ipc_id), index);
}

bool RimeWithWeaselHandler::HighlightCandidateOnCurrentPage(
    size_t index,
    WeaselSessionId ipc_id,
    EatLine eat) {
  DLOG(INFO) << "highlight candidate on current page, ipc_id = " << ipc_id
             << ", index = " << index;
  bool res = rime_api->highlight_candidate_on_current_page(
      to_session_id(ipc_id), index);
  _Respond(ipc_id, eat);
  _UpdateUI(ipc_id);
  return res;
}

bool RimeWithWeaselHandler::ChangePage(bool backward,
                                       WeaselSessionId ipc_id,
                                       EatLine eat) {
  DLOG(INFO) << "change page, ipc_id = " << ipc_id
             << (backward ? "backward" : "foreward");
  bool res = rime_api->change_page(to_session_id(ipc_id), backward);
  _Respond(ipc_id, eat);
  _UpdateUI(ipc_id);
  return res;
}

void RimeWithWeaselHandler::FocusIn(DWORD client_caps, WeaselSessionId ipc_id) {
  DLOG(INFO) << "Focus in: ipc_id = " << ipc_id
             << ", client_caps = " << client_caps;
  if (m_disabled)
    return;
  get_session_status(ipc_id).caps_lock =
      (client_caps & weasel::CLIENT_CAPS_LOCK_ON) != 0;
  _UpdateUI(ipc_id);
  m_active_session = ipc_id;
}

void RimeWithWeaselHandler::FocusOut(DWORD param, WeaselSessionId ipc_id) {
  DLOG(INFO) << "Focus out: ipc_id = " << ipc_id;
  if (m_ui)
    m_ui->Hide();
  m_active_session = 0;
  SetEditorContext(ipc_id, nullptr);
  if (!m_disabled && RIME_API_AVAILABLE(rime_api, cleanup_stale_sessions))
    rime_api->cleanup_stale_sessions();
}

void RimeWithWeaselHandler::UpdateInputPosition(RECT const& rc,
                                                WeaselSessionId ipc_id) {
  DLOG(INFO) << "Update input position: (" << rc.left << ", " << rc.top
             << "), ipc_id = " << ipc_id
             << ", m_active_session = " << m_active_session;
  if (m_ui)
    m_ui->UpdateInputPosition(rc);
  if (m_disabled)
    return;
  if (m_active_session != ipc_id) {
    _UpdateUI(ipc_id);
    m_active_session = ipc_id;
  }
}

std::string RimeWithWeaselHandler::m_message_type;
std::string RimeWithWeaselHandler::m_message_value;
std::string RimeWithWeaselHandler::m_message_label;
std::string RimeWithWeaselHandler::m_option_name;
std::mutex RimeWithWeaselHandler::m_notifier_mutex;

void RimeWithWeaselHandler::OnNotify(void* context_object,
                                     uintptr_t session_id,
                                     const char* message_type,
                                     const char* message_value) {
  // may be running in a thread when deploying rime
  RimeWithWeaselHandler* self =
      reinterpret_cast<RimeWithWeaselHandler*>(context_object);
  if (!self || !message_type || !message_value)
    return;
  // The deployer publishes the full operation lifecycle, including service
  // activation. Its reinitialization must not also show an old candidate tip.
  if (!strcmp(message_type, "deploy") &&
      weasel::MaintenanceMutexExists(weasel::kMaintenanceOperationMutex))
    return;
  std::lock_guard<std::mutex> lock(m_notifier_mutex);
  m_message_type = message_type;
  m_message_value = message_value;
  m_option_name = !strcmp(message_type, "schema") ? "schema" : "";
  m_message_label.clear();
  if (!strcmp(message_type, "option")) {
    Bool state = message_value[0] != '!';
    const char* option_name = message_value + !state;
    m_option_name = option_name;
    if (RIME_API_AVAILABLE(rime_api, get_state_label)) {
      const char* state_label = rime_api->get_state_label(session_id, option_name, state);
      if (state_label) m_message_label = state_label;
    }
  }
}

void RimeWithWeaselHandler::_ReadClientInfo(WeaselSessionId ipc_id,
                                            LPWSTR buffer) {
  std::string app_name;
  bool caps_lock = false;
  // parse request text
  wbufferstream bs(buffer, WEASEL_IPC_BUFFER_LENGTH);
  std::wstring line;
  while (bs.good()) {
    std::getline(bs, line);
    if (!bs.good())
      break;
    // file ends
    if (line == L".")
      break;
    const std::wstring kClientAppKey = L"session.client_app=";
    if (starts_with(line, kClientAppKey)) {
      std::wstring lwr = line;
      to_lower(lwr);
      app_name = wtou8(lwr.substr(kClientAppKey.length()));
    } else if (line == L"session.caps_lock=1") {
      caps_lock = true;
    }
  }
  SessionStatus& session_status = get_session_status(ipc_id);
  session_status.caps_lock = caps_lock;
  RimeSessionId session_id = session_status.session_id;
  session_status.app_name = app_name;
  if (!app_name.empty())
    rime_api->set_property(session_id, "client_app", app_name.c_str());
  _ApplyAppOptions(ipc_id);
}

bool RimeWithWeaselHandler::_HasAppOption(const std::string& app_name,
                                          const char* option) const {
  const auto it = m_app_options.find(app_name);
  return it != m_app_options.end() && it->second.count(option) != 0;
}

void RimeWithWeaselHandler::_ApplyAppOptions(WeaselSessionId ipc_id) {
  auto& session = get_session_status(ipc_id);
  const auto it = m_app_options.find(session.app_name);
  if (it == m_app_options.end()) return;
  for (const auto& option : it->second) {
    // Resolve inline preedit only after theme/schema/personal style is loaded.
    if (option.first == "inline_preedit") continue;
    if (!!rime_api->get_option(session.session_id, option.first.c_str()) == option.second)
      continue;
    DLOG(INFO) << "set app option: " << option.first << " = " << option.second;
    rime_api->set_option(session.session_id, option.first.c_str(), Bool(option.second));
  }
}

void RimeWithWeaselHandler::_GetCandidateInfo(CandidateInfo& cinfo,
                                              RimeContext& ctx) {
  cinfo.candies.resize(ctx.menu.num_candidates);
  cinfo.comments.resize(ctx.menu.num_candidates);
  cinfo.labels.resize(ctx.menu.num_candidates);
  const size_t select_key_count = ctx.menu.select_keys ? std::strlen(ctx.menu.select_keys) : 0;
  for (int i = 0; i < ctx.menu.num_candidates; ++i) {
    cinfo.candies[i].str = escape_string(u8tow(ctx.menu.candidates[i].text));
    if (ctx.menu.candidates[i].comment) {
      cinfo.comments[i].str =
          escape_string(u8tow(ctx.menu.candidates[i].comment));
    }
    if (RIME_STRUCT_HAS_MEMBER(ctx, ctx.select_labels) && ctx.select_labels) {
      cinfo.labels[i].str = escape_string(u8tow(ctx.select_labels[i]));
    } else if (static_cast<size_t>(i) < select_key_count) {
      cinfo.labels[i].str =
          escape_string(std::wstring(1, ctx.menu.select_keys[i]));
    } else {
      cinfo.labels[i].str = std::to_wstring((i + 1) % 10);
    }
  }
  cinfo.highlighted = ctx.menu.highlighted_candidate_index;
  cinfo.currentPage = ctx.menu.page_no;
  cinfo.is_last_page = ctx.menu.is_last_page;
}

bool RimeWithWeaselHandler::CanStartIdleMaintenance() {
  if (!m_initialized || m_disabled) return false;
  for (const auto& entry : m_session_status_map) {
    const auto session = entry.second.session_id;
    if (!session) continue;
    const char* input = rime_api->get_input(session);
    if (input && *input) return false;
  }
  return true;
}

bool RimeWithWeaselHandler::StartMaintenance() {
  // Finalize closes input sessions, UserDBs and read-only prewarm resources.
  // Only acknowledge the request after it has returned.
  Finalize();
  _UpdateUI(0);
  return m_disabled && !m_initialized;
}

bool RimeWithWeaselHandler::EndMaintenance() {
  if (m_disabled) {
    // The deployer has already completed and joined the requested operation.
    // Rechecking modification times here could launch a second deployment.
    InitializeRuntime(false);
    _UpdateUI(0);
  }
  return m_initialized && !m_disabled;
}

bool RimeWithWeaselHandler::SelectRuntimeSetting(
    const std::string& schema, const std::string& group,
    const std::vector<std::string>& values) {
  if (m_disabled || !RIME_API_AVAILABLE(rime_api, select_setting))
    return false;
  // A persisted setting may change the resources selected on first use.
  ReleasePrewarm();
  if (m_partial_defaults.ptr) {
    bool allowed = false;
    const auto count = rime_api->config_list_size(&m_partial_defaults, "schema_list");
    for (size_t i = 0; i < count; ++i) {
      const auto key = "schema_list/@" + std::to_string(i) + "/schema";
      char id[512]{};
      if (rime_api->config_get_string(&m_partial_defaults, key.c_str(), id, sizeof(id)) &&
          schema == id) { allowed = true; break; }
    }
    if (!allowed) return false;
  }
  std::vector<const char*> selected;
  for (const auto& value : values)
    selected.push_back(value.c_str());
  // Apply to all live sessions of this schema, preserving composition.
  // If none is active, persist once through the session-independent API.
  bool matched = false;
  for (const auto& pair : m_session_status_map) {
    const RimeSessionId session = pair.second.session_id;
    char current[512] = {};
    if (!session || !rime_api->get_current_schema(session, current, sizeof(current)) ||
        schema != current)
      continue;
    matched = true;
    if (!rime_api->select_setting(session, schema.c_str(), group.c_str(),
                                  selected.data(), selected.size()))
      return false;
  }
  if (!matched && !rime_api->select_setting(0, schema.c_str(), group.c_str(),
                                           selected.data(), selected.size()))
    return false;
  if (m_active_session)
    _UpdateUI(m_active_session);
  return true;
}

void RimeWithWeaselHandler::SetOption(WeaselSessionId ipc_id,
                                      const std::string& opt,
                                      bool val) {
  if (!m_initialized || m_disabled) return;
  const auto apply = [&](WeaselSessionId id) {
    const auto found = m_session_status_map.find(id);
    if (found == m_session_status_map.end() || !found->second.session_id) return;
    const auto session = found->second.session_id;
    // Explicit switch selection follows EVO persistence and reset semantics.
    // The platform ASCII toggle must also work in schemes without an ASCII switch.
    if (RIME_API_AVAILABLE(rime_api, select_switch) &&
        rime_api->select_switch(session, opt.c_str(), val))
      return;
    if (opt == "ascii_mode") rime_api->set_option(session, opt.c_str(), val);
  };
  const auto target = ipc_id ? ipc_id : m_active_session;
  apply(target);
  if (opt == "ascii_mode") {
    const auto session = to_session_id(target);
    if (session)
      _PublishGlobalAscii(target, !!rime_api->get_option(session, "ascii_mode"));
    else if (!target)
      _PublishGlobalAscii(0, val);
  }
  _UpdateUI(target);
}

void RimeWithWeaselHandler::OnUpdateUI(std::function<void()> const& cb) {
  _UpdateUICallback = cb;
}

bool RimeWithWeaselHandler::_IsDeployerRunning() {
  // A status check must not create or transiently own the very mutex
  // which the deployer uses to reserve the workspace.
  return weasel::MaintenanceMutexExists(weasel::kRimeMaintenanceMutex);
}

void RimeWithWeaselHandler::_UpdateUI(WeaselSessionId ipc_id) {
  // if m_ui nullptr, _UpdateUI meaningless
  if (!m_ui)
    return;

  Status& weasel_status = m_ui->status();
  Context weasel_context;
  // A disabled/pending engine has no valid session or loaded modules.
  // Never query Rime after Finalize() just to refresh a tray icon.
  if (!m_initialized || m_disabled) {
    weasel_status.disabled = true;
    m_ui->Hide();
    m_ui->Update(weasel_context, weasel_status);
    if (_UpdateUICallback) _UpdateUICallback();
    return;
  }

  RimeSessionId session_id = to_session_id(ipc_id);

  if (!session_id) {
    weasel_status.disabled = false;
    weasel_status.composing = false;
    if (const auto mode = m_global_ascii.Inherit(false))
      weasel_status.ascii_mode = *mode;
    m_ui->Hide();
    m_ui->Update(weasel_context, weasel_status);
    if (_UpdateUICallback) _UpdateUICallback();
    return;
  }

  _GetStatus(weasel_status, ipc_id, weasel_context);

  SessionStatus& session_status = get_session_status(ipc_id);
  if (rime_api->get_option(session_id, "inline_preedit"))
    session_status.style.client_caps |= INLINE_PREEDIT_CAPABLE;
  else
    session_status.style.client_caps &= ~INLINE_PREEDIT_CAPABLE;

  const bool style_changed = m_ui->style() != session_status.style;
  m_ui->style() = session_status.style;

  if (!_ShowMessage(weasel_context, weasel_status)) {
    m_ui->Hide();
    m_ui->Update(weasel_context, weasel_status);
  }
  if (style_changed) m_ui->Refresh();

  _RefreshTrayIcon(session_id, _UpdateUICallback);

  {
    std::lock_guard<std::mutex> lock(m_notifier_mutex);
    m_message_type.clear();
    m_message_value.clear();
    m_message_label.clear();
    m_option_name.clear();
  }
}

void RimeWithWeaselHandler::_LoadSchemaSpecificSettings(
    WeaselSessionId ipc_id,
    const std::string& schema_id) {
  if (!m_ui)
    return;
  UIStyle& style = get_session_status(ipc_id).style;
  style = m_theme_base_style;
  RimeConfig config{};
  if (!rime_api->schema_open(schema_id.c_str(), &config)) {
    style = m_base_style;
    m_show_notifications = m_show_notifications_base;
    return;
  }
  _UpdateShowNotifications(&config);
  LoadWeaselUIStyle(&config, style, false);
  // load schema color style config
  const int BUF_SIZE = 255;
  char buffer[BUF_SIZE + 1] = {0};
  const auto update_color_scheme = [&]() {
    std::string color_name(buffer);
    RimeConfigIterator preset = {0};
    const bool schema_owns_theme = rime_api->config_begin_map(
        &preset, &config, ("preset_color_schemes/" + color_name).c_str());
    if (schema_owns_theme) rime_api->config_end(&preset);
    RimeConfig weaselconfig = {};
    if (rime_api->config_open("weasel", &weaselconfig)) {
      style = UIStyle();
      if (schema_owns_theme) {
        // Start from the global style, not the previously selected global theme.
        LoadWeaselUIStyle(&weaselconfig, style, false);
        ApplyThemeStyle(&config, style, color_name);
        _UpdateUIStyleColor(&config, style, color_name);
      } else {
        LoadWeaselUIStyle(&weaselconfig, style, true, color_name);
      }
      rime_api->config_close(&weaselconfig);
    } else if (schema_owns_theme) {
      ApplyThemeStyle(&config, style, color_name);
      _UpdateUIStyleColor(&config, style, color_name);
    }
    // Explicit schema style keys retain their precedence.
    LoadWeaselUIStyle(&config, style, false);
  };
  const char* key =
      m_current_dark_mode ? "style/color_scheme_dark" : "style/color_scheme";
  if (rime_api->config_get_string(&config, key, buffer, BUF_SIZE))
    update_color_scheme();
  // A deliberate personal font choice has precedence over both theme and
  // schema fonts. Other schema-specific appearance settings remain intact.
  weasel::font_settings::Apply(m_font_overrides, style,
      [](const std::string& text) { return u8tow(text); });
  ApplyBehaviorOverrides(m_behavior_overrides, style);
  // load schema icon start
  {
    const auto load_icon = [](RimeConfig& config, const char* key1,
                              const char* key2) {
      const auto user_dir = WeaselUserDataPath();
      const auto shared_dir = WeaselSharedDataPath();
      const int BUF_SIZE = 255;
      char buffer[BUF_SIZE + 1] = {0};
      if (rime_api->config_get_string(&config, key1, buffer, BUF_SIZE) ||
          (key2 != NULL &&
           rime_api->config_get_string(&config, key2, buffer, BUF_SIZE))) {
        auto resource = u8tow(buffer);
        if (fs::is_regular_file(user_dir / resource))
          return (user_dir / resource).wstring();
        else if (fs::is_regular_file(shared_dir / resource))
          return (shared_dir / resource).wstring();
      }
      return std::wstring();
    };
    style.current_zhung_icon =
        load_icon(config, "schema/icon", "schema/zhung_icon");
    style.current_ascii_icon = load_icon(config, "schema/ascii_icon", NULL);
    style.current_full_icon = load_icon(config, "schema/full_icon", NULL);
    style.current_half_icon = load_icon(config, "schema/half_icon", NULL);
  }
  // load schema icon end
  rime_api->config_close(&config);
}

void RimeWithWeaselHandler::_LoadAppInlinePreeditSet(WeaselSessionId ipc_id) {
  SessionStatus& session_status = get_session_status(ipc_id);
  // Use the complete client basename captured at session creation. Reading
  // into a shared 50-byte buffer truncated long names and could retain stale data.
  const auto& app_name = session_status.app_name;
  // The session style already resolves global defaults, selected theme,
  // schema style and any explicit personal behavior override. Only a more
  // specific app rule may replace it; fullscreen stays a hard constraint.
  const auto app = m_app_options.find(app_name);
  std::optional<bool> setting;
  if (app != m_app_options.end()) {
    const auto option = app->second.find("inline_preedit");
    if (option != app->second.end()) setting = option->second;
  }
  weasel::behavior::ApplyAppInline(session_status.style, setting);
  _UpdateInlinePreeditStatus(ipc_id);
}

bool RimeWithWeaselHandler::_ShowMessage(Context& ctx, Status& status) {
  std::lock_guard<std::mutex> lock(m_notifier_mutex);
  if (m_message_type.empty() || m_message_value.empty())
    return m_ui->IsCountingDown();
  if (!m_show_notifications_time && m_message_type != "deploy")
    return false;
  const bool allowed = m_message_type == "deploy" ||
      (!add_session && (m_show_notifications.count(m_option_name) ||
                       m_show_notifications.count("always")));
  // Filter before touching the auxiliary text or status icon. A denied
  // notification must never leak into the normal candidate window.
  if (!allowed) return m_ui->IsCountingDown();
  // show as auxiliary string
  std::wstring& tips(ctx.aux.str);
  bool show_icon = false;
  if (m_message_type == "deploy") {
    if (m_message_value == "start")
      if (GetThreadUILanguage() == MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
        tips = L"Deploying RIME";
      else
        tips = L"正在部署 RIME";
    else if (m_message_value == "success")
      if (GetThreadUILanguage() == MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
        tips = L"Deployed";
      else
        tips = L"部署完成";
    else if (m_message_value == "failure") {
      if (GetThreadUILanguage() ==
          MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL))
        tips = L"有錯誤，請查看日誌 %TEMP%\\rime.wanxiang-ime\\rime.wanxiang-ime.*.INFO";
      else if (GetThreadUILanguage() ==
               MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED))
        tips = L"有错误，请查看日志 %TEMP%\\rime.wanxiang-ime\\rime.wanxiang-ime.*.INFO";
      else
        tips =
            L"There is an error, please check the logs "
            L"%TEMP%\\rime.wanxiang-ime\\rime.wanxiang-ime.*.INFO";
    }
  } else if (m_message_type == "schema") {
    tips = /*L"【" + */ status.schema_name /* + L"】"*/;
  } else if (m_message_type == "option") {
    status.type = SCHEMA;
    if (m_message_value == "!ascii_mode") {
      show_icon = true;
    } else if (m_message_value == "ascii_mode") {
      show_icon = true;
    } else
      tips = u8tow(m_message_label);

    if (m_message_value == "full_shape" || m_message_value == "!full_shape")
      status.type = FULL_SHAPE;
  }
  auto counter = m_ui->IsCountingDown();
  if (!show_icon && counter)
    return counter;
  m_ui->Update(ctx, status);
  // For icon-only notifications, status/context may be unchanged and Update()
  // can early-return; force a refresh before showing timeout tip.
  m_ui->Refresh();
  const int duration = m_show_notifications_time > 0 ? m_show_notifications_time : 1200;
  m_ui->ShowWithTimeout(duration);
  return true;
}
inline std::string _GetLabelText(const std::vector<Text>& labels,
                                 int id,
                                 const wchar_t* format) {
  wchar_t buffer[128];
  swprintf_s<128>(buffer, format, labels.at(id).str.c_str());
  return wtou8(std::wstring(buffer));
}

bool RimeWithWeaselHandler::_Respond(WeaselSessionId ipc_id, EatLine eat) {
  std::wstring body;
  body.reserve(4096);
  std::vector<const char*> actions;
  actions.reserve(8);

  SessionStatus& session_status = get_session_status(ipc_id);
  RimeSessionId session_id = session_status.session_id;
  RIME_STRUCT(RimeCommit, commit);
  if (rime_api->get_commit(session_id, &commit)) {
    actions.push_back("commit");
    std::wstring commit_text_w = escape_string(u8tow(commit.text));
    body.append(L"commit=").append(commit_text_w).append(L"\n");
    rime_api->free_commit(&commit);
  }

  bool is_composing = false;
  RIME_STRUCT(RimeStatus, status);
  static const std::wstring Bool_wstring[] = {L"0", L"1"};
  if (_PrepareSessionStatus(ipc_id, status)) {
    is_composing = !!status.is_composing;
    actions.push_back("status");
    body.append(L"status.ascii_mode=")
        .append(Bool_wstring[!!status.is_ascii_mode])
        .append(L"\n")
        .append(L"status.caps_lock=")
        .append(Bool_wstring[session_status.caps_lock])
        .append(L"\n")
        .append(L"status.composing=")
        .append(Bool_wstring[!!status.is_composing])
        .append(L"\n")
        .append(L"status.disabled=")
        .append(Bool_wstring[!!status.is_disabled])
        .append(L"\n")
        .append(L"status.full_shape=")
        .append(Bool_wstring[!!status.is_full_shape])
        .append(L"\n")
        .append(L"status.schema_id=")
        .append(status.schema_id ? u8tow(status.schema_id) : std::wstring())
        .append(L"\n");
    rime_api->free_status(&status);
  }

  RIME_STRUCT(RimeContext, ctx);
  if (rime_api->get_context(session_id, &ctx)) {
    bool has_candidates = ctx.menu.num_candidates > 0;
    CandidateInfo cinfo;
    if (has_candidates) {
      _GetCandidateInfo(cinfo, ctx);
    }
    if (is_composing) {
      const auto& preedit = ctx.composition.preedit;
      const auto& start = ctx.composition.sel_start;
      const auto& end = ctx.composition.sel_end;
      const auto& cursor = ctx.composition.cursor_pos;
      static const auto u8towstring = [](const char* u8str, int len = 0) {
        return std::to_wstring(utf8towcslen(u8str, len));
      };
      actions.push_back("ctx");
      switch (session_status.style.preedit_type) {
        case UIStyle::PREVIEW: {
          if (ctx.commit_text_preview) {
            const char* first_utf8 = ctx.commit_text_preview;
            const size_t first_len = std::strlen(first_utf8);
            const std::wstring first_w = escape_string(u8tow(first_utf8));
            const std::wstring tmp = u8towstring(first_utf8, (int)first_len);
            body.append(L"ctx.preedit=")
                .append(first_w)
                .append(L"\n")
                .append(L"ctx.preedit.cursor=")
                .append(u8towstring(first_utf8, 0))
                .append(L",")
                .append(tmp)
                .append(L",")
                .append(tmp)
                .append(L"\n");
            break;
          }
          // no preview, fall back to composition
        }
        case UIStyle::COMPOSITION: {
          body.append(L"ctx.preedit=")
              .append(escape_string(u8tow(preedit)))
              .append(L"\n");
          if (start <= end) {
            body.append(L"ctx.preedit.cursor=")
                .append(u8towstring(preedit, start))
                .append(L",")
                .append(u8towstring(preedit, end))
                .append(L",")
                .append(u8towstring(preedit, cursor))
                .append(L"\n");
          }
          break;
        }
        case UIStyle::PREVIEW_ALL: {
          body.append(L"ctx.preedit=")
              .append(escape_string(u8tow(preedit)))
              .append(L"  [");
          auto label_valid = session_status.style.label_font_point > 0;
          auto comment_valid = session_status.style.comment_font_point > 0;
          const std::wstring mark_text_w =
              session_status.style.mark_text.empty()
                  ? std::wstring(L"*")
                  : session_status.style.mark_text;
          for (auto i = 0; i < ctx.menu.num_candidates; i++) {
            std::wstring label_w;
            if (label_valid) {
              wchar_t buf_lbl[128];
              swprintf_s<128>(buf_lbl,
                              session_status.style.label_text_format.c_str(),
                              cinfo.labels.at(i).str.c_str());
              label_w = std::wstring(buf_lbl);
            }
            std::wstring comment_w =
                comment_valid ? cinfo.comments.at(i).str : std::wstring();
            std::wstring prefix_w = (i != ctx.menu.highlighted_candidate_index)
                                        ? std::wstring()
                                        : mark_text_w;
            body.append(L" ")
                .append(prefix_w)
                .append(escape_string(label_w))
                .append(escape_string(u8tow(ctx.menu.candidates[i].text)))
                .append(L" ")
                .append(escape_string(comment_w));
          }
          body.append(L" ]\n");
          if (start <= end) {
            body.append(L"ctx.preedit.cursor=")
                .append(u8towstring(preedit, start))
                .append(L",")
                .append(u8towstring(preedit, end))
                .append(L",")
                .append(u8towstring(preedit, cursor))
                .append(L"\n");
          }
          break;
        }
      }
    }
    if (has_candidates) {
      std::wstringstream ss;
      boost::archive::text_woarchive oa(ss);

      oa << cinfo;

      auto s = ss.str();
      body.append(L"ctx.cand=").append(std::move(s)).append(L"\n");
    }
    rime_api->free_context(&ctx);
  }

  // configuration information
  actions.push_back("config");
  body.append(L"config.inline_preedit=")
      .append(std::to_wstring((int)session_status.style.inline_preedit))
      .append(L"\n");
  body.append(L"config.inline_candidate_anchor=")
      .push_back(InlineCandidateAnchorWireValue(
          session_status.style.inline_candidate_anchor));
  body.push_back(L'\n');

  // style
  if (!session_status.__synced) {
    std::wstringstream ss;
    boost::archive::text_woarchive oa(ss);
    oa << session_status.style;

    actions.push_back("style");
    body.append(L"style=").append(ss.str()).append(L"\n");
    session_status.__synced = true;
  }

  // summarize: send header first to avoid vector head-insert cost
  std::wstring header;
  if (actions.empty()) {
    header = L"action=noop\n";
  } else {
    std::string actionList;
    actionList.reserve(64);
    for (size_t i = 0; i < actions.size(); ++i) {
      if (i > 0)
        actionList += ',';
      actionList += actions[i];
    }
    header = std::wstring(L"action=") + u8tow(actionList) + L"\n";
  }
  if (!eat(header))
    return false;

  body.append(L".\n");
  if (!eat(body))
    return false;

  return true;
}

// Blend foreground and background ARGB colors taking alpha into account.
// Returns an ABGR COLORREF with premultiplied alpha blended result.
static inline COLORREF blend_colors(COLORREF fcolor, COLORREF bcolor) {
  // Extract ARGB channels from both colors.
  BYTE fA = (fcolor >> 24) & 0xFF;
  BYTE fB = (fcolor >> 16) & 0xFF;
  BYTE fG = (fcolor >> 8) & 0xFF;
  BYTE fR = fcolor & 0xFF;
  BYTE bA = (bcolor >> 24) & 0xFF;
  BYTE bB = (bcolor >> 16) & 0xFF;
  BYTE bG = (bcolor >> 8) & 0xFF;
  BYTE bR = bcolor & 0xFF;
  // Convert alpha to [0,1]
  float fAlpha = fA / 255.0f;
  float bAlpha = bA / 255.0f;
  // Result alpha
  float retAlpha = fAlpha + (1 - fAlpha) * bAlpha;
  if (retAlpha <= 1e-6f) {
    // Fully transparent result — return background unchanged as fallback.
    return bcolor;
  }
  auto mix = [&](float fc, float bc) -> BYTE {
    return static_cast<BYTE>((fc * fAlpha + bc * bAlpha * (1 - fAlpha)) /
                             retAlpha);
  };
  BYTE retR = mix(fR, bR);
  BYTE retG = mix(fG, bG);
  BYTE retB = mix(fB, bB);
  BYTE outA = static_cast<BYTE>(retAlpha * 255.0f);
  return (static_cast<COLORREF>(outA) << 24) | (retB << 16) | (retG << 8) |
         retR;
}
// parse color value, with fallback value
static Bool _RimeGetColor(RimeConfig* config,
                          const std::string& key,
                          int& value,
                          const ColorFormat& fmt,
                          const unsigned int& fallback) {
  char color[256] = {0};
  if (!rime_api->config_get_string(config, key.c_str(), color, 256)) {
    value = fallback;
    return False;
  }
  unsigned int parsed = 0;
  if (!ParseColorValue(std::string(color), fmt, &parsed)) {
    value = fallback;
    return False;
  }
  value = static_cast<int>(parsed);
  return True;
}

template <typename T, size_t N>
using Array = std::array<std::pair<const char*, T>, N>;

// parset bool type configuration to T type value trueValue / falseValue
template <typename T>
void _RimeGetBool(RimeConfig* config,
                  const char* key,
                  bool cond,
                  T& value,
                  const T& trueValue = true,
                  const T& falseValue = false) {
  Bool tempb = False;
  if (rime_api->config_get_bool(config, key, &tempb) || cond)
    value = (!!tempb) ? trueValue : falseValue;
}
// parse string option to T type value, with fallback
template <typename T, size_t N>
void _RimeParseStringOptWithFallback(RimeConfig* config,
                                     const char* key,
                                     T& value,
                                     const Array<T, N>& arr,
                                     const T& fallback) {
  char str_buff[256] = {0};
  if (rime_api->config_get_string(config, key, str_buff, 255)) {
    for (size_t i = 0; i < N; ++i) {
      if (strcmp(arr[i].first, str_buff) == 0) {
        value = arr[i].second;
        return;
      }
    }
  }
  value = fallback;
}

template <typename T>
void _RimeGetIntStr(RimeConfig* config,
                    const char* key,
                    T& value,
                    const char* fb_key = nullptr,
                    const void* fb_value = nullptr,
                    const std::function<void(T&)>& func = nullptr) {
  if constexpr (std::is_same<T, int>::value) {
    if (!rime_api->config_get_int(config, key, &value) && fb_key != 0)
      rime_api->config_get_int(config, fb_key, &value);
  } else if constexpr (std::is_same<T, std::wstring>::value) {
    const int BUF_SIZE = 2047;
    char buffer[BUF_SIZE + 1] = {0};
    if (rime_api->config_get_string(config, key, buffer, BUF_SIZE) ||
        rime_api->config_get_string(config, fb_key, buffer, BUF_SIZE)) {
      value = u8tow(buffer);
    } else if (fb_value) {
      value = *(T*)fb_value;
    }
  }
  if (func)
    func(value);
}

// Helper to iterate a Rime map and invoke callback with key/path
static void ForEachRimeMap(
    RimeConfig* config,
    const std::string& path,
    const std::function<void(const char* key, const char* child_path)>& cb) {
  RimeConfigIterator iter;
  if (!rime_api->config_begin_map(&iter, config, path.c_str()))
    return;
  while (rime_api->config_next(&iter)) {
    cb(iter.key, iter.path);
  }
  rime_api->config_end(&iter);
}

// Helper to iterate a Rime list and invoke callback with item path
static void ForEachRimeList(
    RimeConfig* config,
    const std::string& path,
    const std::function<void(const char* item_path)>& cb) {
  RimeConfigIterator iter;
  if (!rime_api->config_begin_list(&iter, config, path.c_str()))
    return;
  while (rime_api->config_next(&iter)) {
    cb(iter.path);
  }
  rime_api->config_end(&iter);
}

void RimeWithWeaselHandler::_UpdateShowNotifications(RimeConfig* config,
                                                     bool initialize) {
  if (!initialize && m_force_notifications) {
    m_show_notifications = m_show_notifications_base;
    return;
  }
  Bool show_notifications = true;
  if (initialize)
    m_show_notifications_base.clear();
  m_show_notifications.clear();

  if (rime_api->config_get_bool(config, "show_notifications",
                                &show_notifications)) {
    // config read as bool, for global all on or off
    if (show_notifications)
      m_show_notifications["always"] = true;
    if (initialize)
      m_show_notifications_base = m_show_notifications;
  } else {
    // read as list using helper
    ForEachRimeList(config, "show_notifications", [&](const char* item_path) {
      char buffer[256] = {0};
      if (rime_api->config_get_string(config, item_path, buffer, 256))
        m_show_notifications[std::string(buffer)] = true;
    });
    if (initialize)
      m_show_notifications_base = m_show_notifications;
    if (m_show_notifications.empty()) {
      // not configured, or incorrect type
      if (initialize)
        m_show_notifications_base["always"] = true;
      m_show_notifications = m_show_notifications_base;
    }
  }
}

// Wanxiang themes may own a style map, in addition to standard Weasel colors.
// Apply it using the same parser as global style, without mutating the config.
static void ApplyThemeStyle(RimeConfig* config, UIStyle& style,
                            const std::string& theme) {
  if (theme.empty()) return;
  const auto path = "preset_color_schemes/" + theme + "/style";
  RimeConfigIterator map = {};
  if (!rime_api->config_begin_map(&map, config, path.c_str())) return;
  rime_api->config_end(&map);
  RimeConfig local = {}, item = {};
  if (rime_api->config_get_item(config, path.c_str(), &item) &&
      rime_api->config_init(&local) &&
      rime_api->config_set_item(&local, "style", &item))
    LoadWeaselUIStyle(&local, style, false);
  if (local.ptr) rime_api->config_close(&local);
  if (item.ptr) rime_api->config_close(&item);
}

// Load style parameters from `config` into `style`. When `initialize` is true,
// unset values are replaced with defaults; otherwise existing values are kept.
// A non-empty `color_scheme` selects that scheme instead of the active one.
void LoadWeaselUIStyle(RimeConfig* config,
                       UIStyle& style,
                       bool initialize,
                       const std::string& color_scheme) {
  if (!rime_api)
    rime_api = rime_get_api();
  if (!rime_api || !config)
    return;
  const std::function<void(std::wstring&)> rmspace = [](std::wstring& str) {
    str = std::regex_replace(str, std::wregex(L"\\s*(,|:|^|$)\\s*"), L"$1");
  };
  const std::function<void(int&)> _abs = [](int& value) { value = abs(value); };
  // get font faces
  _RimeGetIntStr(config, "style/font_face", style.font_face, 0, 0, rmspace);
  std::wstring* const pFallbackFontFace = initialize ? &style.font_face : NULL;
  _RimeGetIntStr(config, "style/label_font_face", style.label_font_face, 0,
                 pFallbackFontFace, rmspace);
  _RimeGetIntStr(config, "style/comment_font_face", style.comment_font_face, 0,
                 pFallbackFontFace, rmspace);
  // able to set label font/comment font empty, force fallback to font face.
  if (style.label_font_face.empty())
    style.label_font_face = style.font_face;
  if (style.comment_font_face.empty())
    style.comment_font_face = style.font_face;
  // get font points
  _RimeGetIntStr(config, "style/font_point", style.font_point);
  if (style.font_point <= 0)
    style.font_point = 12;
  _RimeGetIntStr(config, "style/label_font_point", style.label_font_point,
                 "style/font_point", 0, _abs);
  _RimeGetIntStr(config, "style/comment_font_point", style.comment_font_point,
                 "style/font_point", 0, _abs);
  _RimeGetIntStr(config, "style/candidate_abbreviate_length",
                 style.candidate_abbreviate_length, 0, 0, _abs);
  _RimeGetBool(config, "style/inline_preedit", initialize,
               style.inline_preedit);
  if (const auto* anchor = rime_api->config_get_cstring(
          config, "style/inline_candidate_anchor")) {
    if (const auto parsed = ParseInlineCandidateAnchor(anchor))
      style.inline_candidate_anchor = *parsed;
  }
  _RimeGetBool(config, "style/vertical_auto_reverse", initialize,
               style.vertical_auto_reverse);
  static constexpr Array<UIStyle::PreeditType, 3> _preeditArr = {
      {{"composition", UIStyle::COMPOSITION},
       {"preview", UIStyle::PREVIEW},
       {"preview_all", UIStyle::PREVIEW_ALL}}};
  _RimeParseStringOptWithFallback(config, "style/preedit_type",
                                  style.preedit_type, _preeditArr,
                                  style.preedit_type);
  static constexpr Array<UIStyle::AntiAliasMode, 5> _aliasModeArr = {
      {{"force_dword", UIStyle::FORCE_DWORD},
       {"cleartype", UIStyle::CLEARTYPE},
       {"grayscale", UIStyle::GRAYSCALE},
       {"aliased", UIStyle::ALIASED},
       {"default", UIStyle::DEFAULT}}};
  _RimeParseStringOptWithFallback(config, "style/antialias_mode",
                                  style.antialias_mode, _aliasModeArr,
                                  style.antialias_mode);
  static constexpr Array<UIStyle::HoverType, 3> _hoverTypeArr = {
      {{"none", UIStyle::HoverType::NONE},
       {"semi_hilite", UIStyle::HoverType::SEMI_HILITE},
       {"hilite", UIStyle::HoverType::HILITE}}};
  _RimeParseStringOptWithFallback(config, "style/hover_type", style.hover_type,
                                  _hoverTypeArr, style.hover_type);
  static constexpr Array<UIStyle::LayoutAlignType, 3> _alignType = {
      {{"top", UIStyle::ALIGN_TOP},
       {"center", UIStyle::ALIGN_CENTER},
       {"bottom", UIStyle::ALIGN_BOTTOM}}};
  _RimeParseStringOptWithFallback(config, "style/layout/align_type",
                                  style.align_type, _alignType,
                                  style.align_type);
  _RimeGetBool(config, "style/display_tray_icon", initialize,
               style.display_tray_icon);
  _RimeGetBool(config, "style/ascii_tip_follow_cursor", initialize,
               style.ascii_tip_follow_cursor);
  _RimeGetBool(config, "style/horizontal", initialize, style.layout_type,
               UIStyle::LAYOUT_HORIZONTAL, UIStyle::LAYOUT_VERTICAL);
  _RimeGetBool(config, "style/paging_on_scroll", initialize,
               style.paging_on_scroll);
  _RimeGetBool(config, "style/click_to_capture", initialize,
               style.click_to_capture, true, false);
  bool fullscreen = false;
  _RimeGetBool(config, "style/fullscreen", false, fullscreen);
  bool vertical_text = false;
  _RimeGetBool(config, "style/vertical_text", false, vertical_text);
  if (vertical_text) {
    if (fullscreen) {
      style.layout_type = UIStyle::LAYOUT_VERTICAL_TEXT_FULLSCREEN;
    } else {
      style.layout_type = UIStyle::LAYOUT_VERTICAL_TEXT;
    }
  } else {
    if (fullscreen) {
      style.layout_type = (style.layout_type == UIStyle::LAYOUT_HORIZONTAL)
                              ? UIStyle::LAYOUT_HORIZONTAL_FULLSCREEN
                              : UIStyle::LAYOUT_VERTICAL_FULLSCREEN;
    }
  }
  _RimeGetBool(config, "style/vertical_text_left_to_right", false,
               style.vertical_text_left_to_right);
  _RimeGetBool(config, "style/vertical_text_with_wrap", false,
               style.vertical_text_with_wrap);
  _RimeGetBool(config, "style/vertical_right_to_left", initialize,
               style.vertical_right_to_left);
  static constexpr Array<bool, 2> _text_orientation = {
      {{"horizontal", false}, {"vertical", true}}};
  bool _text_orientation_bool = false;
  _RimeParseStringOptWithFallback(config, "style/text_orientation",
                                  _text_orientation_bool, _text_orientation,
                                  _text_orientation_bool);
  if (_text_orientation_bool) {
    if (fullscreen) {
      style.layout_type = UIStyle::LAYOUT_VERTICAL_TEXT_FULLSCREEN;
    } else {
      style.layout_type = UIStyle::LAYOUT_VERTICAL_TEXT;
    }
  }
  _RimeGetIntStr(config, "style/label_format", style.label_text_format);
  _RimeGetIntStr(config, "style/mark_text", style.mark_text);
  _RimeGetIntStr(config, "style/layout/baseline", style.baseline, 0, 0, _abs);
  _RimeGetIntStr(config, "style/layout/linespacing", style.linespacing, 0, 0,
                 _abs);
  _RimeGetIntStr(config, "style/layout/min_width", style.min_width, 0, 0, _abs);
  _RimeGetIntStr(config, "style/layout/max_width", style.max_width, 0, 0, _abs);
  _RimeGetIntStr(config, "style/layout/min_height", style.min_height, 0, 0,
                 _abs);
  _RimeGetIntStr(config, "style/layout/max_height", style.max_height, 0, 0,
                 _abs);
  // layout (alternative to style/horizontal)
  static constexpr Array<UIStyle::LayoutType, 6> _layoutArr = {
      {{"vertical", UIStyle::LAYOUT_VERTICAL},
       {"horizontal", UIStyle::LAYOUT_HORIZONTAL},
       {"vertical_text", UIStyle::LAYOUT_VERTICAL_TEXT},
       {"vertical+fullscreen", UIStyle::LAYOUT_VERTICAL_FULLSCREEN},
       {"horizontal+fullscreen", UIStyle::LAYOUT_HORIZONTAL_FULLSCREEN},
       {"vertical_text+fullscreen", UIStyle::LAYOUT_VERTICAL_TEXT_FULLSCREEN}}};
  _RimeParseStringOptWithFallback(config, "style/layout/type",
                                  style.layout_type, _layoutArr,
                                  style.layout_type);
  // Keep fullscreen vertical-text mode stable even when layout/type is also
  // set. Otherwise layout/type can override the earlier
  // fullscreen+vertical_text combination and cause unintended column wrapping
  // behavior.
  if (fullscreen && (vertical_text || _text_orientation_bool)) {
    style.layout_type = UIStyle::LAYOUT_VERTICAL_TEXT_FULLSCREEN;
  }
  // disable max_width when full screen
  if (style.layout_type == UIStyle::LAYOUT_HORIZONTAL_FULLSCREEN ||
      style.layout_type == UIStyle::LAYOUT_VERTICAL_FULLSCREEN) {
    style.max_width = 0;
    style.inline_preedit = false;
  }
  _RimeGetIntStr(config, "style/layout/border", style.border,
                 "style/layout/border_width", 0, _abs);
  _RimeGetIntStr(config, "style/layout/margin_x", style.margin_x);
  _RimeGetIntStr(config, "style/layout/margin_y", style.margin_y);
  _RimeGetIntStr(config, "style/layout/spacing", style.spacing, 0, 0, _abs);
  _RimeGetIntStr(config, "style/layout/candidate_spacing",
                 style.candidate_spacing, 0, 0, _abs);
  _RimeGetIntStr(config, "style/layout/hilite_spacing", style.hilite_spacing, 0,
                 0, _abs);
  _RimeGetIntStr(config, "style/layout/hilite_padding_x",
                 style.hilite_padding_x, "style/layout/hilite_padding", 0,
                 _abs);
  _RimeGetIntStr(config, "style/layout/hilite_padding_y",
                 style.hilite_padding_y, "style/layout/hilite_padding", 0,
                 _abs);
  _RimeGetIntStr(config, "style/layout/shadow_radius", style.shadow_radius, 0,
                 0, _abs);
  _RimeGetIntStr(config, "style/layout/shadow_offset_x", style.shadow_offset_x);
  _RimeGetIntStr(config, "style/layout/shadow_offset_y", style.shadow_offset_y);
  // round_corner as alias of hilited_corner_radius
  _RimeGetIntStr(config, "style/layout/hilited_corner_radius",
                 style.round_corner, "style/layout/round_corner", 0, _abs);
  // corner_radius not set, fallback to round_corner
  _RimeGetIntStr(config, "style/layout/corner_radius", style.round_corner_ex,
                 "style/layout/round_corner", 0, _abs);
  // fix padding and spacing settings
  if (style.layout_type != UIStyle::LAYOUT_VERTICAL_TEXT) {
    // hilite_padding vs spacing
    // if hilite_padding over spacing, increase spacing
    style.spacing = max(style.spacing, style.hilite_padding_y * 2);
    // hilite_padding vs candidate_spacing
    if (style.layout_type == UIStyle::LAYOUT_VERTICAL_FULLSCREEN ||
        style.layout_type == UIStyle::LAYOUT_VERTICAL) {
      // vertical, if hilite_padding_y over candidate spacing,
      // increase candidate spacing
      style.candidate_spacing =
          max(style.candidate_spacing, style.hilite_padding_y * 2);
    } else {
      // horizontal, if hilite_padding_x over candidate
      // spacing, increase candidate spacing
      style.candidate_spacing =
          max(style.candidate_spacing, style.hilite_padding_x * 2);
    }
    // hilite_padding_x vs hilite_spacing
    if (!style.inline_preedit)
      style.hilite_spacing = max(style.hilite_spacing, style.hilite_padding_x);
  } else  // LAYOUT_VERTICAL_TEXT
  {
    // hilite_padding_x vs spacing
    // if hilite_padding over spacing, increase spacing
    style.spacing = max(style.spacing, style.hilite_padding_x * 2);
    // hilite_padding vs candidate_spacing
    // if hilite_padding_x over candidate
    // spacing, increase candidate spacing
    style.candidate_spacing =
        max(style.candidate_spacing, style.hilite_padding_x * 2);
    // vertical_text_with_wrap and hilite_padding_y over candidate_spacing
    if (style.vertical_text_with_wrap)
      style.candidate_spacing =
          max(style.candidate_spacing, style.hilite_padding_y * 2);
    // hilite_padding_y vs hilite_spacing
    if (!style.inline_preedit)
      style.hilite_spacing = max(style.hilite_spacing, style.hilite_padding_y);
  }
  if (style.layout_type == UIStyle::LAYOUT_VERTICAL_TEXT_FULLSCREEN) {
    style.max_height = 0;
  }
  // fix padding and margin settings
  int scale = style.margin_x < 0 ? -1 : 1;
  style.margin_x = scale * max(style.hilite_padding_x, abs(style.margin_x));
  scale = style.margin_y < 0 ? -1 : 1;
  style.margin_y = scale * max(style.hilite_padding_y, abs(style.margin_y));
  // get enhanced_position
  _RimeGetBool(config, "style/enhanced_position", initialize,
               style.enhanced_position, true, false);
  // get color scheme
  const int BUF_SIZE = 255;
  char buffer[BUF_SIZE + 1] = {0};
  if ((initialize && rime_api->config_get_string(config, "style/color_scheme",
                                                 buffer, BUF_SIZE)) ||
      !color_scheme.empty()) {
    const std::string selected = color_scheme.empty() ? buffer : color_scheme;
    ApplyThemeStyle(config, style, selected);
    _UpdateUIStyleColor(config, style, selected);
  }
}

weasel::font_settings::Values ReadWanxiangFontOverrides(RimeConfig* config) {
  weasel::font_settings::Values values;
  auto* api = rime_get_api();
  if (!api || !config) return values;
  const auto read = [&](const char* key) {
    const auto path = std::string(weasel::font_settings::kPath) + "/" + key;
    if (const char* raw = api->config_get_cstring(config, path.c_str());
        raw && weasel::font_settings::Valid(key, raw)) values[key] = raw;
  };
  for (auto key : weasel::font_settings::kFaceKeys) read(key);
  for (auto key : weasel::font_settings::kPointKeys) read(key);
  return values;
}

bool ApplyWanxiangFontOverride(RimeConfig* config, UIStyle& style) {
  const auto values = ReadWanxiangFontOverrides(config);
  weasel::font_settings::Apply(values, style,
      [](const std::string& text) { return u8tow(text); });
  return !values.empty();
}

// load color configs to style, by "style/color_scheme" or specific scheme name
// "color" which is default empty
static bool _UpdateUIStyleColor(RimeConfig* config,
                                UIStyle& style,
                                const std::string& color) {
  if (!rime_api)
    rime_api = rime_get_api();
  if (!rime_api || !config)
    return false;
  const int BUF_SIZE = 255;
  char buffer[BUF_SIZE + 1] = {0};
  std::string color_mark = "style/color_scheme";
  // color scheme
  if (rime_api->config_get_string(config, color_mark.c_str(), buffer,
                                  BUF_SIZE) ||
      !color.empty()) {
    std::string prefix("preset_color_schemes/");
    prefix += (color.empty()) ? buffer : color;
    // define color format, default abgr if not set
    ColorFormat fmt = COLOR_ABGR;
    static constexpr Array<ColorFormat, 3> _colorFmt = {
        {{"argb", COLOR_ARGB}, {"rgba", COLOR_RGBA}, {"abgr", COLOR_ABGR}}};
    _RimeParseStringOptWithFallback(config, (prefix + "/color_format").c_str(),
                                    fmt, _colorFmt, COLOR_ABGR);
#define COLOR(key, value, fallback) \
  _RimeGetColor(config, (prefix + "/" + key), value, fmt, fallback)
    COLOR("back_color", style.back_color, 0xffffffff);
    COLOR("shadow_color", style.shadow_color, 0);
    COLOR("prevpage_color", style.prevpage_color, 0);
    COLOR("nextpage_color", style.nextpage_color, 0);
    COLOR("text_color", style.text_color, 0xff000000);
    COLOR("candidate_text_color", style.candidate_text_color, style.text_color);
    COLOR("candidate_back_color", style.candidate_back_color, 0);
    COLOR("border_color", style.border_color, style.text_color);
    COLOR("hilited_text_color", style.hilited_text_color, style.text_color);
    COLOR("hilited_back_color", style.hilited_back_color, style.back_color);
    COLOR("hilited_candidate_text_color", style.hilited_candidate_text_color,
          style.hilited_text_color);
    COLOR("hilited_candidate_back_color", style.hilited_candidate_back_color,
          style.hilited_back_color);
    COLOR("hilited_candidate_shadow_color",
          style.hilited_candidate_shadow_color, 0);
    COLOR("hilited_shadow_color", style.hilited_shadow_color, 0);
    COLOR("candidate_shadow_color", style.candidate_shadow_color, 0);
    COLOR("candidate_border_color", style.candidate_border_color, 0);
    COLOR("hilited_candidate_border_color",
          style.hilited_candidate_border_color, 0);
    COLOR("label_color", style.label_text_color,
          blend_colors(style.candidate_text_color, style.candidate_back_color));
    COLOR("hilited_label_color", style.hilited_label_text_color,
          blend_colors(style.hilited_candidate_text_color,
                       style.hilited_candidate_back_color));
    COLOR("comment_text_color", style.comment_text_color,
          style.label_text_color);
    COLOR("hilited_comment_text_color", style.hilited_comment_text_color,
          style.hilited_label_text_color);
    COLOR("hilited_mark_color", style.hilited_mark_color, 0);
#undef COLOR
    return true;
  }
  return false;
}
static void _LoadAppOptions(RimeConfig* config,
                            AppOptionsByAppName& app_options) {
  app_options.clear();
  ForEachRimeMap(
      config, "app_options", [&](const char* app_key, const char* app_path) {
        AppOptions& options(app_options[app_key]);
        ForEachRimeMap(
            config, app_path, [&](const char* opt_key, const char* opt_path) {
              Bool value = False;
              if (rime_api->config_get_bool(config, opt_path, &value)) {
                options[opt_key] = !!value;
              }
            });
      });
}

void RimeWithWeaselHandler::_PublishGlobalAscii(WeaselSessionId ipc_id, bool value) {
  const auto source = m_session_status_map.find(ipc_id);
  if (ipc_id && (source == m_session_status_map.end() || !source->second.session_id))
    return;
  const bool app_override = source != m_session_status_map.end() &&
      _HasAppOption(source->second.app_name, "ascii_mode");
  if (!m_global_ascii.Observe(app_override, value)) return;
  for (const auto& pair : m_session_status_map) {
    if (pair.first != ipc_id && pair.second.session_id &&
        !_HasAppOption(pair.second.app_name, "ascii_mode") &&
        !!rime_api->get_option(pair.second.session_id, "ascii_mode") != value)
      rime_api->set_option(pair.second.session_id, "ascii_mode", Bool(value));
  }
}

bool RimeWithWeaselHandler::_PrepareSessionStatus(WeaselSessionId ipc_id, RimeStatus& status) {
  auto& session = get_session_status(ipc_id);
  if (!rime_api->get_status(session.session_id, &status)) return false;
  const std::string schema = status.schema_id ? status.schema_id : "";
  // The switcher menu reports .default but is not a real schema selection.
  if (schema.empty() || schema == ".default") return true;
  const bool changed = session.app_schema_id != schema;
  const bool switched = changed && !session.app_schema_id.empty();
  if (switched) {
    _ApplyAppOptions(ipc_id);
    if (const auto inherited = m_global_ascii.Inherit(_HasAppOption(session.app_name, "ascii_mode"))) {
      if (!!rime_api->get_option(session.session_id, "ascii_mode") != *inherited)
        rime_api->set_option(session.session_id, "ascii_mode", Bool(*inherited));
    }
    session.pending_schema_notice = true;
  }
  if (changed || m_last_schema_id != schema) {
    session.app_schema_id = schema;
    m_last_schema_id = schema;
    _LoadSchemaSpecificSettings(ipc_id, schema);
    _LoadAppInlinePreeditSet(ipc_id);
    session.__synced = false;
  }
  if (switched) {
    // RimeStatus owns strings. Re-read after changing options; never store a
    // shallow copy beyond free_status().
    rime_api->free_status(&status);
    status = {};
    RIME_STRUCT_INIT(RimeStatus, status);
    if (!rime_api->get_status(session.session_id, &status)) return false;
  }
  _PublishGlobalAscii(ipc_id, !!status.is_ascii_mode);
  return true;
}

void RimeWithWeaselHandler::_GetStatus(Status& stat,
                                       WeaselSessionId ipc_id,
                                       Context& ctx) {
  auto& session = get_session_status(ipc_id);
  RIME_STRUCT(RimeStatus, status);
  if (!_PrepareSessionStatus(ipc_id, status)) return;
  stat.schema_name = status.schema_name ? u8tow(status.schema_name) : std::wstring();
  stat.schema_id = status.schema_id ? u8tow(status.schema_id) : std::wstring();
  stat.ascii_mode = !!status.is_ascii_mode;
  stat.caps_lock = session.caps_lock;
  stat.composing = !!status.is_composing;
  stat.disabled = !!status.is_disabled;
  stat.full_shape = !!status.is_full_shape;
  rime_api->free_status(&status);
  if (session.pending_schema_notice) {
    session.pending_schema_notice = false;
    if (m_show_notifications.count("schema") && m_show_notifications_time > 0) {
      m_ui->style() = session.style;
      ctx.aux.str = stat.schema_name;
      m_ui->Update(ctx, stat);
      m_ui->Refresh();
      m_ui->ShowWithTimeout(m_show_notifications_time);
    }
  }
}

void RimeWithWeaselHandler::_GetContext(Context& weasel_context,
                                        RimeSessionId session_id) {
  RIME_STRUCT(RimeContext, ctx);
  if (rime_api->get_context(session_id, &ctx)) {
    if (ctx.composition.length > 0) {
      weasel_context.preedit.str = u8tow(ctx.composition.preedit);
      if (ctx.composition.sel_start < ctx.composition.sel_end) {
        TextAttribute attr;
        attr.type = HIGHLIGHTED;
        attr.range.start =
            utf8towcslen(ctx.composition.preedit, ctx.composition.sel_start);
        attr.range.end =
            utf8towcslen(ctx.composition.preedit, ctx.composition.sel_end);

        weasel_context.preedit.attributes.push_back(attr);
      }
    }
    if (ctx.menu.num_candidates) {
      CandidateInfo& cinfo(weasel_context.cinfo);
      _GetCandidateInfo(cinfo, ctx);
    }
    rime_api->free_context(&ctx);
  }
}

void RimeWithWeaselHandler::_UpdateInlinePreeditStatus(WeaselSessionId ipc_id) {
  if (!m_ui)
    return;
  SessionStatus& session_status = get_session_status(ipc_id);
  RimeSessionId session_id = session_status.session_id;
  // set inline_preedit option
  bool inline_preedit = session_status.style.inline_preedit;
  if (!!rime_api->get_option(session_id, "inline_preedit") != inline_preedit)
    rime_api->set_option(session_id, "inline_preedit", Bool(inline_preedit));
  if (inline_preedit)
    session_status.style.client_caps |= INLINE_PREEDIT_CAPABLE;
  else
    session_status.style.client_caps &= ~INLINE_PREEDIT_CAPABLE;
  // show soft cursor on weasel panel but not inline
  if (!!rime_api->get_option(session_id, "soft_cursor") != !inline_preedit)
    rime_api->set_option(session_id, "soft_cursor", Bool(!inline_preedit));
}
