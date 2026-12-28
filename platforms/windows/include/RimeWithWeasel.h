#pragma once
#include <WeaselIPC.h>
#include <WanxiangBehavior.h>
#include <WeaselUI.h>
#include <map>
#include <string>
#include <mutex>

#include <rime_api.h>

struct CaseInsensitiveCompare {
  bool operator()(const std::string& str1, const std::string& str2) const {
    std::string str1Lower, str2Lower;
    std::transform(str1.begin(), str1.end(), std::back_inserter(str1Lower),
                   [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; });
    std::transform(str2.begin(), str2.end(), std::back_inserter(str2Lower),
                   [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; });
    return str1Lower < str2Lower;
  }
};

typedef std::map<std::string, bool> AppOptions;
typedef std::map<std::string, AppOptions, CaseInsensitiveCompare>
    AppOptionsByAppName;

struct SessionStatus {
  SessionStatus() : style(weasel::UIStyle()), __synced(false), session_id(0) {}
  weasel::UIStyle style;
  bool pending_schema_notice = false;
  bool caps_lock = false;
  bool __synced;
  RimeSessionId session_id;
  std::string app_name;
  std::string app_schema_id;
};
typedef std::map<DWORD, SessionStatus> SessionStatusMap;
typedef DWORD WeaselSessionId;

void LoadWeaselUIStyle(RimeConfig* config,
                       weasel::UIStyle& style,
                       bool initialize = true,
                       const std::string& color_scheme = std::string());

// Apply the user's independent font selection only after resolving the theme.
// Theme editing/export deliberately uses LoadWeaselUIStyle without this layer.
weasel::font_settings::Values ReadWanxiangFontOverrides(RimeConfig* config);
bool ApplyWanxiangFontOverride(RimeConfig* config, weasel::UIStyle& style);

class RimeWithWeaselHandler : public weasel::RequestHandler {
 public:
  RimeWithWeaselHandler(weasel::UI* ui);
  virtual ~RimeWithWeaselHandler();
  virtual void Initialize();
  virtual void Finalize();
  void PrewarmIdleResources(std::atomic<bool>& cancelled) override;
  void ReleaseIdleResources() override { ReleasePrewarm(); }
  virtual DWORD FindSession(WeaselSessionId ipc_id);
  virtual DWORD AddSession(LPWSTR buffer, EatLine eat = 0);
  virtual DWORD RemoveSession(WeaselSessionId ipc_id);
  virtual BOOL ProcessKeyEvent(weasel::KeyEvent keyEvent,
                               WeaselSessionId ipc_id,
                               EatLine eat);
  virtual void CommitComposition(WeaselSessionId ipc_id);
  virtual void ClearComposition(WeaselSessionId ipc_id);
  virtual void SelectCandidateOnCurrentPage(size_t index,
                                            WeaselSessionId ipc_id);
  virtual bool HighlightCandidateOnCurrentPage(size_t index,
                                               WeaselSessionId ipc_id,
                                               EatLine eat);
  virtual bool ChangePage(bool backward, WeaselSessionId ipc_id, EatLine eat);
  virtual void FocusIn(DWORD param, WeaselSessionId ipc_id);
  virtual void FocusOut(DWORD param, WeaselSessionId ipc_id);
  void SetEditorContext(WeaselSessionId ipc_id,
                        const weasel::EditorContext* context) override;
  virtual void UpdateInputPosition(RECT const& rc, WeaselSessionId ipc_id);
  bool CanStartIdleMaintenance() override;
  bool StartMaintenance() override;
  bool EndMaintenance() override;
  virtual void SetOption(WeaselSessionId ipc_id,
                         const std::string& opt,
                         bool val);
  bool SelectRuntimeSetting(const std::string& schema, const std::string& group,
                            const std::vector<std::string>& values) override;
  virtual void UpdateColorTheme(BOOL darkMode);

  void OnUpdateUI(std::function<void()> const& cb);

 private:
  void _Setup();
  bool _IsDeployerRunning();
  void _UpdateUI(WeaselSessionId ipc_id);
  void _LoadSchemaSpecificSettings(WeaselSessionId ipc_id,
                                   const std::string& schema_id);
  void _LoadAppInlinePreeditSet(WeaselSessionId ipc_id);
  bool _PrepareSessionStatus(WeaselSessionId ipc_id, RimeStatus& status);
  void _PublishGlobalAscii(WeaselSessionId ipc_id, bool value);
  bool _ShowMessage(weasel::Context& ctx, weasel::Status& status);
  bool _Respond(WeaselSessionId ipc_id, EatLine eat);
  void _ReadClientInfo(WeaselSessionId ipc_id, LPWSTR buffer);
  void _ApplyAppOptions(WeaselSessionId ipc_id);
  bool _HasAppOption(const std::string& app_name, const char* option) const;
  void _GetCandidateInfo(weasel::CandidateInfo& cinfo, RimeContext& ctx);
  void _GetStatus(weasel::Status& stat,
                  WeaselSessionId ipc_id,
                  weasel::Context& ctx);
  void _GetContext(weasel::Context& ctx, RimeSessionId session_id);
  void _UpdateShowNotifications(RimeConfig* config, bool initialize = false);

  void _UpdateInlinePreeditStatus(WeaselSessionId ipc_id);

  RimeSessionId to_session_id(WeaselSessionId ipc_id) {
    const auto found = m_session_status_map.find(ipc_id);
    return found == m_session_status_map.end() ? 0 : found->second.session_id;
  }
  SessionStatus& get_session_status(WeaselSessionId ipc_id) {
    return m_session_status_map[ipc_id];
  }
  SessionStatus& new_session_status(WeaselSessionId ipc_id) {
    return m_session_status_map[ipc_id] = SessionStatus();
  }

  AppOptionsByAppName m_app_options;
  weasel::UI* m_ui;  // reference
  DWORD m_active_session;
  bool m_disabled;
  bool m_initialized = false;
  bool m_prewarm_attempted = false;
  bool m_prewarm_pinned = false;
  RimeConfig m_partial_defaults{};  // runtime-only filtered default configuration
  void ReleasePrewarm();
  void InitializeRuntime(bool check_workspace);
  std::string m_last_schema_id;
  weasel::UIStyle m_theme_base_style;  // resolved without personal overrides
  weasel::UIStyle m_base_style;        // effective fallback for new sessions
  weasel::font_settings::Values m_font_overrides;
  weasel::behavior::Values m_behavior_overrides;
  bool m_force_notifications = false;
  std::map<std::string, bool> m_show_notifications;
  std::map<std::string, bool> m_show_notifications_base;
  std::function<void()> _UpdateUICallback;

  static void OnNotify(void* context_object,
                       uintptr_t session_id,
                       const char* message_type,
                       const char* message_value);
  static std::string m_message_type;
  static std::string m_message_value;
  static std::string m_message_label;
  static std::string m_option_name;
  static std::mutex m_notifier_mutex;
  SessionStatusMap m_session_status_map;
  bool m_current_dark_mode;
  weasel::behavior::GlobalAsciiState m_global_ascii;
  int m_show_notifications_time;
  WeaselSessionId m_last_session_id;
};
