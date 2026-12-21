#include "stdafx.h"
#include "WeaselServerImpl.h"
#include <EditorContextWire.h>
#include <RuntimeSettingsWire.h>
#include <WanxiangWebDavBackground.h>
#include <mutex>
#include <chrono>
#include <Windows.h>
#include <resource.h>
#include <WeaselUtility.h>

namespace weasel {
class PipeServer : public PipeChannel<DWORD, PipeMessage> {
 public:
  using ServerRunner = std::function<void()>;
  using Respond = std::function<void(Msg)>;
  using ServerHandler = std::function<void(PipeMessage, Respond)>;

  PipeServer(std::wstring&& pn_cmd, SECURITY_ATTRIBUTES* s);

 public:
  void Listen(ServerHandler const& handler);
  /* Get a server runner */
  ServerRunner GetServerRunner(ServerHandler const& handler);

 private:
  void _ProcessPipeThread(HANDLE pipe, ServerHandler const& handler);
};
}  // namespace weasel

using namespace weasel;

extern CAppModule _Module;

static std::mutex g_api_mutex;
static constexpr UINT_PTR kRefreshColorTimer = 71;
static constexpr UINT_PTR kPrewarmExpiryTimer = 72;

ServerImpl::ServerImpl()
    : m_pRequestHandler(NULL),
      m_darkMode(IsUserDarkMode()),
      channel(std::make_unique<PipeServer>(GetPipeName(), sa.get_attr())) {
  m_hUser32Module = GetModuleHandle(_T("user32.dll"));
}

ServerImpl::~ServerImpl() {
  _Finailize();
}

void ServerImpl::_Finailize() {
  StopPrewarm(true);
  if (pipeThread != nullptr) {
    pipeThread->interrupt();
    pipeThread = nullptr;
  } else {
    // avoid finalize again
    return;
  }

  if (IsWindow()) {
    DestroyWindow();
  }
}

LRESULT ServerImpl::OnColorChange(UINT uMsg,
                                  WPARAM wParam,
                                  LPARAM lParam,
                                  BOOL& bHandled) {
  const BOOL dark = IsUserDarkMode();
  if (dark != m_darkMode) {
    // Theme broadcasts arrive on the UI thread, while maintenance/finalize
    // runs on the pipe worker. Never read Rime concurrently or block the UI
    // thread waiting for a worker that may be sending it window messages.
    std::unique_lock lock(g_api_mutex, std::try_to_lock);
    if (!lock.owns_lock()) {
      ::SetTimer(m_hWnd, kRefreshColorTimer, 100, nullptr);
      return 0;
    }
    m_darkMode = dark;
    if (m_pRequestHandler)
      m_pRequestHandler->UpdateColorTheme(m_darkMode);
  }
  ::KillTimer(m_hWnd, kRefreshColorTimer);
  // SystemUsesLightTheme can change independently of AppsUseLightTheme.
  // Queue the tray refresh, rather than contacting the shell during broadcast.
  PostMessage(WM_WEASEL_SERVICE_NOTIFY, 1, 0);
  return 0;
}

LRESULT ServerImpl::OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam,
                           BOOL& bHandled) {
  if (wParam == kPrewarmExpiryTimer) {
    std::unique_lock lock(g_api_mutex, std::try_to_lock);
    if (lock.owns_lock()) {
      ::KillTimer(m_hWnd, kPrewarmExpiryTimer);
      if (m_pRequestHandler) m_pRequestHandler->ReleaseIdleResources();
    }
    return 0;
  }
  if (wParam != kRefreshColorTimer) {
    bHandled = FALSE;
    return 0;
  }
  return OnColorChange(uMsg, wParam, lParam, bHandled);
}

LRESULT ServerImpl::OnCreate(UINT uMsg,
                             WPARAM wParam,
                             LPARAM lParam,
                             BOOL& bHandled) {
  // not neccessary...
  ::SetWindowText(m_hWnd, WEASEL_IPC_WINDOW);
  return 0;
}

LRESULT ServerImpl::OnClose(UINT uMsg,
                            WPARAM wParam,
                            LPARAM lParam,
                            BOOL& bHandled) {
  Stop();
  return 0;
}

LRESULT ServerImpl::OnDestroy(UINT uMsg,
                              WPARAM wParam,
                              LPARAM lParam,
                              BOOL& bHandled) {
  bHandled = FALSE;
  return 1;
}

LRESULT ServerImpl::OnQueryEndSystemSession(UINT uMsg,
                                            WPARAM wParam,
                                            LPARAM lParam,
                                            BOOL& bHandled) {
  return TRUE;
}

LRESULT ServerImpl::OnEndSystemSession(UINT uMsg,
                                       WPARAM wParam,
                                       LPARAM lParam,
                                       BOOL& bHandled) {
  if (!wParam) return 0;
  StopPrewarm(true);
  if (m_pRequestHandler) {
    m_pRequestHandler->Finalize();
    m_pRequestHandler = nullptr;
  }
  return 0;
}

LRESULT ServerImpl::OnCommand(UINT uMsg,
                              WPARAM wParam,
                              LPARAM lParam,
                              BOOL& bHandled) {
  UINT uID = LOWORD(wParam);
  switch (uID) {
    case ID_WEASELTRAY_ENABLE_ASCII:
      m_pRequestHandler->SetOption(lParam, "ascii_mode", true);
      return 0;
    case ID_WEASELTRAY_DISABLE_ASCII:
      m_pRequestHandler->SetOption(lParam, "ascii_mode", false);
      return 0;
    default:;
  }

  std::map<UINT, CommandHandler>::iterator it = m_MenuHandlers.find(uID);
  if (it == m_MenuHandlers.end()) {
    bHandled = FALSE;
    return 0;
  }
  it->second();  // execute command
  return 0;
}

LRESULT ServerImpl::OnServiceNotifyMessage(UINT uMsg,
                                           WPARAM wParam,
                                           LPARAM lParam,
                                           BOOL& bHandled) {
  // Runs on the server message thread, NOT on a pipe worker thread and
  // without holding g_api_mutex, so that Shell_NotifyIcon inside the tray
  // update can never deadlock against the taskbar UI thread.
  if (m_trayRefreshCallback) {
    const bool force = uMsg == AppearanceRefreshMessage();
    m_trayRefreshCallback(force || wParam != 0, force);
  }
  return 0;
}

DWORD ServerImpl::OnCommand(WEASEL_IPC_COMMAND uMsg,
                            DWORD wParam,
                            DWORD lParam) {
  BOOL handled = TRUE;
  OnCommand(uMsg, wParam, lParam, handled);
  return handled;
}

HWND ServerImpl::Start() {
  std::wstring instanceName = L"WanxiangServer-";
  instanceName += getUsername();
  HANDLE hMutexOneInstance = ::CreateMutex(NULL, FALSE, instanceName.c_str());
  bool areYouOK = (::GetLastError() == ERROR_ALREADY_EXISTS ||
                   ::GetLastError() == ERROR_ACCESS_DENIED);

  if (areYouOK) {
    LOG(ERROR) << "another WeaselServer instance is already running";
    return 0;  // assure single instance
  }

  HWND hwnd = Create(NULL);
  if (!hwnd)
    LOG(ERROR) << "ServerImpl::Create failed, error: " << GetLastError();

  return hwnd;
}

int ServerImpl::Stop() {
  // DO NOT exit process or finalize here
  // Let WeaselServer handle this
  const DWORD thread = GetWindowThreadProcessId(m_hWnd, nullptr);
  return thread && PostThreadMessageW(thread, WM_QUIT, 0, 0) ? 0 : 1;
}

void ServerImpl::StopPrewarm(bool shutdown) {
  std::lock_guard guard(m_prewarm_control);
  m_prewarm_shutdown |= shutdown;
  if (m_hWnd) ::KillTimer(m_hWnd, kPrewarmExpiryTimer);
  m_prewarm_cancel.store(true, std::memory_order_relaxed);
  if (m_prewarm_worker.joinable())
    m_prewarm_worker.join();
}

void ServerImpl::SchedulePrewarm() {
  std::lock_guard guard(m_prewarm_control);
  if (m_prewarm_shutdown) return;
  m_prewarm_cancel.store(true, std::memory_order_relaxed);
  if (m_prewarm_worker.joinable())
    m_prewarm_worker.join();
  m_prewarm_cancel.store(false, std::memory_order_relaxed);
  try {
    m_prewarm_worker = std::thread([this] {
      // Give incoming TSF sessions priority. Never queue behind the API
      // mutex: the input or maintenance request is already doing real work.
      for (int i = 0; i < 15; ++i) {
        if (m_prewarm_cancel.load(std::memory_order_relaxed)) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      }
      std::unique_lock lock(g_api_mutex, std::try_to_lock);
      if (!lock.owns_lock() || m_prewarm_cancel.load(std::memory_order_relaxed) ||
          m_foreground_requests.load(std::memory_order_relaxed) != 0)
        return;
      if (m_pRequestHandler) {
        const bool background = SetThreadPriority(GetCurrentThread(),
                                                   THREAD_MODE_BACKGROUND_BEGIN);
        try {
          m_pRequestHandler->PrewarmIdleResources(m_prewarm_cancel);
        } catch (...) {
          // Warming is optional; never take down the input service.
        }
        if (background)
          SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END);
      }
    });
    // If no editor ever creates a session (e.g. idle login), discard the
    // speculative native pins as well. The window timer never blocks on Rime.
    ::SetTimer(m_hWnd, kPrewarmExpiryTimer, 30000, nullptr);
  } catch (...) {
    m_prewarm_cancel.store(true, std::memory_order_relaxed);
  }
}

int ServerImpl::Run() {
  // This workaround causes a VC internal error:
  // void PipeServer::Listen(ServerHandler handler);
  //
  // auto handler = boost::bind(&ServerImpl::HandlePipeMessage, this);
  // auto listener = boost::bind(&PipeServer::Listen, channel.get(), handler);
  //
  auto listener = [this](PipeMessage msg, PipeServer::Respond resp) -> void {
    // Menu maintenance is an asynchronous UI request, not an engine call.
    // Older resident TSF clients must not wait behind a compiling/resuming
    // engine. Only the server message thread decides whether to launch.
    if (msg.Msg == WEASEL_IPC_TRAY_COMMAND &&
        msg.wParam != ID_WEASELTRAY_ENABLE_ASCII &&
        msg.wParam != ID_WEASELTRAY_DISABLE_ASCII) {
      resp(::PostMessageW(m_hWnd, WM_COMMAND, msg.wParam, 0) ? 1 : 0);
      return;
    }
    // Signal cancellation before waiting for the engine lock. The native
    // prewarm callback observes this flag without calling back into Rime.
    struct ForegroundRequest {
      std::atomic<unsigned>& count;
      explicit ForegroundRequest(std::atomic<unsigned>& value) : count(value) { ++count; }
      ~ForegroundRequest() { --count; }
    } request(m_foreground_requests);
    m_prewarm_cancel.store(true, std::memory_order_relaxed);
    std::lock_guard guard(g_api_mutex);
    HandlePipeMessage(msg, resp);
  };
  SchedulePrewarm();
  pipeThread = std::make_unique<boost::thread>(
      [this, listener]() { channel->Listen(listener); });

  CMessageLoop theLoop;
  _Module.AddMessageLoop(&theLoop);
  int nRet = theLoop.Run();
  _Module.RemoveMessageLoop();
  StopPrewarm(true);
  return nRet;
}

DWORD ServerImpl::OnEcho(WEASEL_IPC_COMMAND uMsg, DWORD wParam, DWORD lParam) {
  if (!m_pRequestHandler)
    return 0;
  return m_pRequestHandler->FindSession(lParam);
}

DWORD ServerImpl::OnStartSession(WEASEL_IPC_COMMAND uMsg,
                                 DWORD wParam,
                                 DWORD lParam) {
  if (!m_pRequestHandler)
    return 0;
  return m_pRequestHandler->AddSession(
      reinterpret_cast<LPWSTR>(channel->ReceiveBuffer()),
      [this](std::wstring& msg) -> bool {
        *channel << msg;
        return true;
      });
}

DWORD ServerImpl::OnEndSession(WEASEL_IPC_COMMAND uMsg,
                               DWORD wParam,
                               DWORD lParam) {
  if (!m_pRequestHandler)
    return 0;
  return m_pRequestHandler->RemoveSession(lParam);
}

DWORD ServerImpl::OnKeyEvent(WEASEL_IPC_COMMAND uMsg,
                             DWORD wParam,
                             DWORD lParam) {
  if (!m_pRequestHandler /* || !m_pSharedMemory*/)
    return 0;

  const size_t bytes = channel->ReceivedBodyBytes();
  if (bytes) {
    const auto context =
        bytes % sizeof(wchar_t) == 0
            ? DecodeEditorContext(std::wstring_view(
                  reinterpret_cast<const wchar_t*>(channel->ReceivedBody()),
                  bytes / sizeof(wchar_t)))
            : std::nullopt;
    m_pRequestHandler->SetEditorContext(lParam, context ? &*context : nullptr);
  }
  auto eat = [this](std::wstring& msg) -> bool {
    *channel << msg;
    return true;
  };
  return m_pRequestHandler->ProcessKeyEvent(KeyEvent(wParam), lParam, eat);
}

DWORD ServerImpl::OnShutdownServer(WEASEL_IPC_COMMAND uMsg,
                                   DWORD wParam,
                                   DWORD lParam) {
  Stop();
  return 0;
}

DWORD ServerImpl::OnFocusIn(WEASEL_IPC_COMMAND uMsg,
                            DWORD wParam,
                            DWORD lParam) {
  if (!m_pRequestHandler)
    return 0;
  m_pRequestHandler->FocusIn(wParam, lParam);
  return 0;
}

DWORD ServerImpl::OnFocusOut(WEASEL_IPC_COMMAND uMsg,
                             DWORD wParam,
                             DWORD lParam) {
  if (!m_pRequestHandler)
    return 0;
  m_pRequestHandler->FocusOut(wParam, lParam);
  return 0;
}

DWORD ServerImpl::OnUpdateInputPosition(WEASEL_IPC_COMMAND uMsg,
                                        DWORD wParam,
                                        DWORD lParam) {
  if (!m_pRequestHandler)
    return 0;
  /*
   * 移位标志 = 1bit == 0
   * height: 0~127 = 7bit
   * top:-2048~2047 = 12bit（有符号）
   * left:-2048~2047 = 12bit（有符号）
   *
   * 高解析度下：
   * 移位标志 = 1bit == 1
   * height: 0~254 = 7bit（舍弃低1位）
   * top: -4096~4094 = 12bit（有符号，舍弃低1位）
   * left: -4096~4094 = 12bit（有符号，舍弃低1位）
   */
  RECT rc;
  int hi_res = (wParam >> 31) & 0x01;
  rc.left = ((wParam & 0x7ff) - (wParam & 0x800)) << hi_res;
  rc.top = (((wParam >> 12) & 0x7ff) - ((wParam >> 12) & 0x800)) << hi_res;
  const int width = 6;
  int height = ((wParam >> 24) & 0x7f) << hi_res;
  rc.right = rc.left + width;
  rc.bottom = rc.top + height;

  {
    using PPTLPFPMDPI = BOOL(WINAPI*)(HWND, LPPOINT);
    PPTLPFPMDPI PhysicalToLogicalPointForPerMonitorDPI =
        (PPTLPFPMDPI)::GetProcAddress(m_hUser32Module,
                                      "PhysicalToLogicalPointForPerMonitorDPI");
    POINT lt = {rc.left, rc.top};
    POINT rb = {rc.right, rc.bottom};
    PhysicalToLogicalPointForPerMonitorDPI(NULL, &lt);
    PhysicalToLogicalPointForPerMonitorDPI(NULL, &rb);
    rc = {lt.x, lt.y, rb.x, rb.y};
  }

  m_pRequestHandler->UpdateInputPosition(rc, lParam);
  return 0;
}

bool ServerImpl::CanStartIdleMaintenance() {
  std::unique_lock lock(g_api_mutex, std::try_to_lock);
  return lock.owns_lock() && m_pRequestHandler &&
         m_pRequestHandler->CanStartIdleMaintenance();
}

DWORD ServerImpl::OnStartMaintenance(WEASEL_IPC_COMMAND uMsg,
                                     DWORD wParam,
                                     DWORD lParam) {
  if (!m_pRequestHandler) return 0;
  if (wParam && (!webdav::IdleForScheduledSync() ||
                 !m_pRequestHandler->CanStartIdleMaintenance()))
    return 0;
  StopPrewarm();
  return m_pRequestHandler->StartMaintenance() ? 1 : 0;
}

DWORD ServerImpl::OnEndMaintenance(WEASEL_IPC_COMMAND uMsg,
                                   DWORD wParam,
                                   DWORD lParam) {
  if (!m_pRequestHandler || !m_pRequestHandler->EndMaintenance()) return 0;
  SchedulePrewarm();
  return 1;
}

DWORD ServerImpl::OnCommitComposition(WEASEL_IPC_COMMAND uMsg,
                                      DWORD wParam,
                                      DWORD lParam) {
  if (m_pRequestHandler)
    m_pRequestHandler->CommitComposition(lParam);
  return 0;
}

DWORD ServerImpl::OnClearComposition(WEASEL_IPC_COMMAND uMsg,
                                     DWORD wParam,
                                     DWORD lParam) {
  if (m_pRequestHandler)
    m_pRequestHandler->ClearComposition(lParam);
  return 0;
}

DWORD ServerImpl::OnSelectCandidateOnCurrentPage(WEASEL_IPC_COMMAND uMsg,
                                                 DWORD wParam,
                                                 DWORD lParam) {
  if (m_pRequestHandler)
    m_pRequestHandler->SelectCandidateOnCurrentPage(wParam, lParam);
  return 0;
}

DWORD ServerImpl::OnHighlightCandidateOnCurrentPage(WEASEL_IPC_COMMAND uMsg,
                                                    DWORD wParam,
                                                    DWORD lParam) {
  if (m_pRequestHandler) {
    auto eat = [this](std::wstring& msg) -> bool {
      *channel << msg;
      return true;
    };
    m_pRequestHandler->HighlightCandidateOnCurrentPage(wParam, lParam, eat);
  }
  return 0;
}

DWORD ServerImpl::OnChangePage(WEASEL_IPC_COMMAND uMsg,
                               DWORD wParam,
                               DWORD lParam) {
  if (m_pRequestHandler) {
    auto eat = [this](std::wstring& msg) -> bool {
      *channel << msg;
      return true;
    };
    m_pRequestHandler->ChangePage(wParam, lParam, eat);
  }
  return 0;
}

DWORD ServerImpl::OnSelectRuntimeSetting(WEASEL_IPC_COMMAND,
                                         DWORD characters,
                                         DWORD count) {
  if (!m_pRequestHandler || characters > kMaxSettingsWireChars ||
      channel->ReceivedBodyBytes() != static_cast<size_t>(characters) * sizeof(wchar_t))
    return 0;
  RuntimeSettingsRequest request;
  if (!DecodeRuntimeSettings(reinterpret_cast<const wchar_t*>(channel->ReceivedBody()),
                             characters, count, &request))
    return 0;
  std::vector<std::string> values;
  for (const auto& value : request.values)
    values.push_back(wtou8(value));
  return m_pRequestHandler->SelectRuntimeSetting(wtou8(request.schema),
                                                wtou8(request.group), values) ? 1 : 0;
}

#define MAP_PIPE_MSG_HANDLE(__msg, __wParam, __lParam) \
  {                                                    \
    auto lParam = __lParam;                            \
    auto wParam = __wParam;                            \
    LRESULT _result = 0;                               \
    switch (__msg) {
#define PIPE_MSG_HANDLE(__msg, __func)       \
  case __msg:                                \
    _result = __func(__msg, wParam, lParam); \
    break;

#define END_MAP_PIPE_MSG_HANDLE(__result) \
  }                                       \
  __result = _result;                     \
  }

template <typename _Resp>
void ServerImpl::HandlePipeMessage(PipeMessage pipe_msg, _Resp resp) {
  DWORD result;

  MAP_PIPE_MSG_HANDLE(pipe_msg.Msg, pipe_msg.wParam, pipe_msg.lParam)
  PIPE_MSG_HANDLE(WEASEL_IPC_ECHO, OnEcho)
  PIPE_MSG_HANDLE(WEASEL_IPC_START_SESSION, OnStartSession)
  PIPE_MSG_HANDLE(WEASEL_IPC_END_SESSION, OnEndSession)
  PIPE_MSG_HANDLE(WEASEL_IPC_PROCESS_KEY_EVENT, OnKeyEvent)
  PIPE_MSG_HANDLE(WEASEL_IPC_SHUTDOWN_SERVER, OnShutdownServer)
  PIPE_MSG_HANDLE(WEASEL_IPC_FOCUS_IN, OnFocusIn)
  PIPE_MSG_HANDLE(WEASEL_IPC_FOCUS_OUT, OnFocusOut)
  PIPE_MSG_HANDLE(WEASEL_IPC_UPDATE_INPUT_POS, OnUpdateInputPosition)
  PIPE_MSG_HANDLE(WEASEL_IPC_START_MAINTENANCE, OnStartMaintenance)
  PIPE_MSG_HANDLE(WEASEL_IPC_END_MAINTENANCE, OnEndMaintenance)
  PIPE_MSG_HANDLE(WEASEL_IPC_COMMIT_COMPOSITION, OnCommitComposition)
  PIPE_MSG_HANDLE(WEASEL_IPC_CLEAR_COMPOSITION, OnClearComposition);
  PIPE_MSG_HANDLE(WEASEL_IPC_SELECT_CANDIDATE_ON_CURRENT_PAGE,
                  OnSelectCandidateOnCurrentPage);
  PIPE_MSG_HANDLE(WEASEL_IPC_HIGHLIGHT_CANDIDATE_ON_CURRENT_PAGE,
                  OnHighlightCandidateOnCurrentPage);
  PIPE_MSG_HANDLE(WEASEL_IPC_CHANGE_PAGE, OnChangePage);
  PIPE_MSG_HANDLE(WEASEL_IPC_SELECT_RUNTIME_SETTING, OnSelectRuntimeSetting);
  PIPE_MSG_HANDLE(WEASEL_IPC_TRAY_COMMAND, OnCommand);
  END_MAP_PIPE_MSG_HANDLE(result);

  resp(result);
}

PipeServer::PipeServer(std::wstring&& pn_cmd, SECURITY_ATTRIBUTES* s)
    : PipeChannel(std::move(pn_cmd), s) {}

void PipeServer::Listen(ServerHandler const& handler) {
  for (;;) {
    HANDLE pipe = INVALID_HANDLE_VALUE;
    try {
      boost::this_thread::interruption_point();
      pipe = _ConnectServerPipe(pname);
      boost::thread th(
          [handler, pipe, this] { _ProcessPipeThread(pipe, handler); });
    } catch (DWORD ex) {
      _FinalizePipe(pipe);
    }
    boost::this_thread::interruption_point();
  }
}

PipeServer::ServerRunner PipeServer::GetServerRunner(
    ServerHandler const& handler) {
  return [&handler, this]() { Listen(handler); };
}

void PipeServer::_ProcessPipeThread(HANDLE pipe, ServerHandler const& handler) {
  try {
    for (;;) {
      Res msg;
      _Receive(pipe, &msg, sizeof(msg));
      handler(msg, [this, pipe](Msg resp) { _Send(pipe, resp); });
    }
  } catch (...) {
    _FinalizePipe(pipe);
  }
}

// weasel::Server

Server::Server() : m_pImpl(new ServerImpl) {}

Server::~Server() {
  if (m_pImpl)
    delete m_pImpl;
}

HWND Server::Start() {
  return m_pImpl->Start();
}

int Server::Stop() {
  return m_pImpl->Stop();
}

int Server::Run() {
  return m_pImpl->Run();
}

void Server::SetRequestHandler(RequestHandler* pHandler) {
  m_pImpl->SetRequestHandler(pHandler);
}

void Server::AddMenuHandler(UINT uID, CommandHandler handler) {
  m_pImpl->AddMenuHandler(uID, handler);
}

void Server::SetTrayRefreshCallback(std::function<void(bool, bool)> callback) {
  m_pImpl->SetTrayRefreshCallback(callback);
}

bool Server::CanStartIdleMaintenance() {
  return m_pImpl->CanStartIdleMaintenance();
}

HWND Server::GetHWnd() {
  return m_pImpl->m_hWnd;
}
