#include "stdafx.h"
#include "SettingsCenter.h"
#include "resource.h"
#include "Configurator.h"
#include "ResourceImports.h"
#include "SettingsIcons.h"
#include "SettingsRuntimeSummary.h"
#include "UIStyleSettings.h"
#include "UIStyleSettingsDialog.h"
#include "InlineFontPreview.h"
#include "FontListDrag.h"
#include "WebDavClient.h"
#include <RimeWithWeasel.h>
#include <WeaselConstants.h>
#include <WeaselIPC.h>
#include <WanxiangAppearance.h>
#include <WanxiangAppDiscovery.h>
#include <WanxiangAppOptions.h>
#include <WanxiangGeneralSettings.h>
#include <WanxiangGeneralRegistry.h>
#include <WanxiangThemePersistence.h>
#include <WanxiangRefresh.h>
#include <WanxiangServiceControl.h>
#include <WanxiangSyncResult.h>
#include <WanxiangSyncIdentity.h>
#include <WanxiangModelResume.h>
#include <WanxiangUserDictionaries.h>
#include <WanxiangWebDavBackground.h>
#include <shlobj.h>
#include <WeaselUtility.h>
#include <rime_api.h>
#include <rime_levers_api.h>
#include <WanxiangDeployment.h>
#include <commctrl.h>
#include <cwchar>
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <uxtheme.h>
#include <shobjidl.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <array>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <thread>
#include <utility>
#include <vector>
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

namespace {
namespace fs = std::filesystem;
using Glyph = settings_icons::Glyph;

// The chrome palette is independent of the candidate-window theme preview.
using weasel::SettingsPalette;

constexpr COLORREF kWhite = RGB(255, 255, 255);
constexpr int kInitialWidth = 936, kInitialHeight = 680;
constexpr int kMinWidth = 760, kMinHeight = 520;
constexpr int kMaxWidth = 1000, kMaxHeight = 800;
constexpr UINT kJobDone = WM_APP + 51;
constexpr UINT kDeployStage = WM_APP + 52;
constexpr UINT kModelProgress = WM_APP + 55;
constexpr UINT kModelDownloadDone = WM_APP + 56;
constexpr UINT kPageRebuildWake = WM_APP + 58;
static_assert(kPageRebuildWake != kActivateWanxiangSettings &&
              kPageRebuildWake != kRequestBackgroundMaintenance);
constexpr UINT_PTR kModelInstallTimer = 8;
constexpr UINT_PTR kUserDictionaryRefreshTimer = 7;
constexpr wchar_t kPageClass[] = L"WanxiangSettingsPage";

enum class Page { Prepare, Deploy, Theme, CandidateStyle, General, Schemas, Applications, Dictionaries, WanxiangUpdate, Data, About };
enum class DictionaryView { Resources, UserWords, Library };
enum class ButtonKind { Normal, Primary, Navigation, NavigationChild, ThemeCard, ThemeAction, Preview, FontPreview, Disclosure, RuntimeSummary };
enum class StatusKind { Info, Busy, Success, Error };
enum class ModelPhase { Idle, Downloading, Cancelling, Ready, Installing };
enum class ModelResult { Success, Cancelled, Network, Http, Length, Space, File, Format, Install };

struct SchemaChoice {
  std::string id;
  std::wstring name;
};
struct ThemeChoice {
  ColorSchemeInfo info;
  weasel::UIStyle style;
};
struct RuntimeValue {
  std::string value;
  std::wstring label;
  bool selected;
  bool original;
};
struct RuntimeGroup {
  std::string id;
  std::wstring label;
  RimeSettingMode mode = kRimeSettingSingle;
  bool fixed = false;
  std::vector<RuntimeValue> values;
  bool Dirty() const {
    return std::any_of(values.begin(), values.end(),
                       [](const RuntimeValue& v) { return v.selected != v.original; });
  }
};
struct RuntimePage {
  bool loaded = false;
  std::vector<RuntimeGroup> groups;
};

RimeApi* Rime() { return rime_get_api(); }

RimeLeversApi* Levers() {
  auto* module = Rime()->find_module("levers");
  return module ? reinterpret_cast<RimeLeversApi*>(module->get_api()) : nullptr;
}

// CustomSettings::Load returns false for an absent patch, even when
// its base configuration loaded successfully. Absence is not an error and
// must not require manufacturing an empty custom.yaml. Existing unreadable
// or malformed files are still errors; never overwrite them on this path.
bool LoadOptionalCustomization(RimeLeversApi* api, RimeCustomSettings* settings,
                               const wchar_t* filename) {
  if (!api || !settings) return false;
  if (api->load_settings(settings)) return true;
  std::error_code ec;
  const auto status = fs::symlink_status(WeaselUserDataPath() / filename, ec);
  return status.type() == fs::file_type::not_found &&
         (!ec || ec == std::errc::no_such_file_or_directory);
}

class SwitcherOwner {
 public:
  explicit SwitcherOwner(RimeLeversApi* api)
      : api_(api), ptr(api->switcher_settings_init()) {}
  ~SwitcherOwner() {
    if (ptr)
      api_->custom_settings_destroy(reinterpret_cast<RimeCustomSettings*>(ptr));
  }
  RimeCustomSettings* Custom() const {
    return reinterpret_cast<RimeCustomSettings*>(ptr);
  }
  RimeSwitcherSettings* ptr;
 private:
  RimeLeversApi* api_;
};

bool Contains(const std::vector<std::string>& values, const std::string& value) {
  return std::find(values.begin(), values.end(), value) != values.end();
}

std::wstring PartialDeploymentStatus() {
  const auto partial = weasel::ReadPartialDeployment(WeaselUserDataPath() / L"build");
  if (!partial || !partial->degraded()) return {};
  std::wstring message = L"部分方案部署成功，以下方案暂不可用：";
  for (const auto& id : partial->failed) {
    if (message.size() > 100) { message += L"…"; break; }
    message += u8tow(id) + L" ";
  }
  return message;
}

std::vector<SchemaChoice> CompiledSchemas() {
  std::vector<SchemaChoice> schemas;
  const auto partial = weasel::ReadPartialDeployment(WeaselUserDataPath() / L"build");
  if (!partial) return schemas;
  RimeSchemaList list = {};
  if (Rime()->get_schema_list(&list)) {
    for (size_t i = 0; i < list.size; ++i) {
      const auto& item = list.list[i];
      if (item.schema_id && *item.schema_id &&
          (!partial->degraded() || partial->ContainsInitial(item.schema_id)))
        schemas.push_back({item.schema_id, u8tow(item.name ? item.name : item.schema_id)});
    }
  }
  Rime()->free_schema_list(&list);
  return schemas;
}

bool WorkspaceReady() {
  std::error_code ec;
  const auto build = WeaselUserDataPath() / L"build";
  if (!fs::is_regular_file(build / L"default.yaml", ec) ||
      !fs::is_regular_file(build / L"weasel.yaml", ec))
    return false;
  const auto schemas = CompiledSchemas();
  if (schemas.empty())
    return false;
  for (const auto& schema : schemas) {
    if (!fs::is_regular_file(build / (u8tow(schema.id) + L".schema.yaml"), ec))
      return false;
    RimeConfig config = {};
    if (!Rime()->schema_open(schema.id.c_str(), &config))
      return false;
    char id[512] = {};
    const bool valid = Rime()->config_get_string(&config, "schema/schema_id",
                                                id, sizeof(id)) &&
                       schema.id == id;
    Rime()->config_close(&config);
    if (!valid)
      return false;
  }
  return true;
}

// The completion generation is a record of the installer's explicit guide,
// not a reason to open that guide from a regular settings invocation.
constexpr wchar_t kOnboardingKey[] = L"Software\\Wanxiang\\IME";
constexpr wchar_t kOnboardingValue[] = L"SettingsOnboardingGeneration";

ULONGLONG InstallGeneration() {
  const auto marker = WeaselSharedDataPath().parent_path() / L"wanxiang-deployment.marker";
  WIN32_FILE_ATTRIBUTE_DATA info{};
  if (!GetFileAttributesExW(marker.c_str(), GetFileExInfoStandard, &info) ||
      (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
    return 0;
  ULARGE_INTEGER generation{};
  generation.LowPart = info.ftLastWriteTime.dwLowDateTime;
  generation.HighPart = info.ftLastWriteTime.dwHighDateTime;
  return generation.QuadPart;
}

bool RecordOnboarding(ULONGLONG generation) {
  if (!generation) return true;
  return RegSetKeyValueW(HKEY_CURRENT_USER, kOnboardingKey, kOnboardingValue,
                         REG_QWORD, &generation, sizeof(generation)) == ERROR_SUCCESS;
}

bool SaveSchemaSelection(const std::vector<std::string>& selection) {
  if (selection.empty())
    return false;
  auto* api = Levers();
  if (!api)
    return false;
  SwitcherOwner settings(api);
  if (!settings.ptr || !LoadOptionalCustomization(api, settings.Custom(), L"default.custom.yaml"))
    return false;
  // Reapplying the existing enabled list must not create a no-op patch.
  RimeSchemaList current{};
  std::vector<std::string> current_ids;
  if (api->get_selected_schema_list(settings.ptr, &current)) {
    for (size_t i = 0; i < current.size; ++i)
      if (current.list[i].schema_id) current_ids.emplace_back(current.list[i].schema_id);
  }
  api->schema_list_destroy(&current);
  if (selection == current_ids) return true;
  std::vector<const char*> ids;
  for (const auto& id : selection)
    ids.push_back(id.c_str());
  return api->select_schemas(settings.ptr, ids.data(), static_cast<int>(ids.size())) &&
         api->save_settings(settings.Custom());
}

std::wstring PickPath(HWND owner, bool folder, bool save = false,
                      const std::wstring& name = L"",
                      const std::wstring& resource_filter = L"",
                      const std::wstring& folder_title = L"",
                      const fs::path& initial_folder = {}) {
  CComPtr<IFileDialog> dialog;
  HRESULT hr = save
      ? dialog.CoCreateInstance(CLSID_FileSaveDialog)
      : dialog.CoCreateInstance(CLSID_FileOpenDialog);
  if (FAILED(hr))
    return {};
  DWORD flags = 0;
  dialog->GetOptions(&flags);
  flags |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
  if (folder)
    flags |= FOS_PICKFOLDERS;
  else if (!save)
    flags |= FOS_FILEMUSTEXIST;
  else
    flags |= FOS_OVERWRITEPROMPT;
  dialog->SetOptions(flags);
  if (!initial_folder.empty()) {
    CComPtr<IShellItem> initial;
    if (SUCCEEDED(SHCreateItemFromParsingName(initial_folder.c_str(), nullptr,
                                              IID_PPV_ARGS(&initial))))
      dialog->SetFolder(initial);
  }
  if (folder) {
    dialog->SetTitle(folder_title.empty() ? L"选择包含输入方案及配套资源的文件夹" : folder_title.c_str());
  } else {
    const bool snapshot = resource_filter.empty();
    if (!folder_title.empty()) dialog->SetTitle(folder_title.c_str());
    const COMDLG_FILTERSPEC filters[] = {
        {snapshot ? L"EVO 用户词典快照" :
         resource_filter == L"*.exe" ? L"应用程序" : L"构建资源文件",
         snapshot ? L"*.userdb.tsv" : resource_filter.c_str()},
        {L"所有文件", L"*.*"}};
    dialog->SetFileTypes(snapshot ? 1 : _countof(filters), filters);
    if (save && snapshot) dialog->SetDefaultExtension(L"tsv");
    if (!name.empty())
      dialog->SetFileName(name.c_str());
  }
  if (FAILED(dialog->Show(owner)))
    return {};
  CComPtr<IShellItem> result;
  if (FAILED(dialog->GetResult(&result)))
    return {};
  PWSTR path = nullptr;
  if (FAILED(result->GetDisplayName(SIGDN_FILESYSPATH, &path)))
    return {};
  std::wstring selected(path);
  CoTaskMemFree(path);
  return selected;
}

// Only additive build resources get a multi-select picker. The single-file
// dialog remains unchanged for auxiliary replacements, snapshots and folders.
std::vector<fs::path> PickResourcePaths(HWND owner, const std::wstring& filter, bool multiple) {
  if (!multiple) {
    auto path = PickPath(owner, false, false, L"", filter);
    return path.empty() ? std::vector<fs::path>{} : std::vector<fs::path>{fs::path(path)};
  }
  CComPtr<IFileOpenDialog> dialog;
  if (FAILED(dialog.CoCreateInstance(CLSID_FileOpenDialog))) return {};
  DWORD flags=0;
  if (FAILED(dialog->GetOptions(&flags)) ||
      FAILED(dialog->SetOptions(flags | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST |
                                FOS_FILEMUSTEXIST | FOS_ALLOWMULTISELECT))) return {};
  const COMDLG_FILTERSPEC filters[]={{L"构建资源文件",filter.c_str()},{L"所有文件",L"*.*"}};
  dialog->SetFileTypes(_countof(filters),filters);
  dialog->SetTitle(L"选择要导入的词库文件（支持多选）");
  if (FAILED(dialog->Show(owner))) return {};
  CComPtr<IShellItemArray> results;
  DWORD count=0;
  if (FAILED(dialog->GetResults(&results)) || FAILED(results->GetCount(&count))) return {};
  if (count>resource_imports::kMaxImportFiles) {
    MessageBoxW(owner,L"一次最多导入 128 个文件。",L"词库导入",MB_OK | MB_ICONWARNING);
    return {};
  }
  std::vector<fs::path> paths;
  paths.reserve(count);
  for (DWORD i=0;i<count;++i) {
    CComPtr<IShellItem> item;
    PWSTR path=nullptr;
    if (FAILED(results->GetItemAt(i,&item)) ||
        FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))) return {};
    paths.emplace_back(path);
    CoTaskMemFree(path);
  }
  return paths;
}

bool IsReparse(const fs::path& path) {
  DWORD attributes = GetFileAttributesW(path.c_str());
  return attributes != INVALID_FILE_ATTRIBUTES &&
         (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
}

// The same EVO model asset and header contract used by Android's WanxiangPackages
// and WanxiangPayload.evoModel. Never accept the legacy .gram file.
constexpr wchar_t kEvoModelName[] = L"wanxiang-lts-zh-hans.dlm";
constexpr char kEvoModelMagic[] = "Rime::EvoGrammar/2";

struct HttpHandle {
  HINTERNET handle = nullptr;
  explicit HttpHandle(HINTERNET value) : handle(value) {}
  ~HttpHandle() { if (handle) WinHttpCloseHandle(handle); }
  HttpHandle(const HttpHandle&) = delete;
  HttpHandle& operator=(const HttpHandle&) = delete;
  explicit operator bool() const { return handle != nullptr; }
};

class ModelStage {
 public:
  explicit ModelStage(const fs::path& directory) {
    wchar_t name[MAX_PATH] = {};
    if (GetTempFileNameW(directory.c_str(), L"wxd", 0, name))
      path = name;
  }
  ~ModelStage() {
    if (!path.empty()) {
      std::error_code ec;
      fs::remove(path, ec);
    }
  }
  ModelStage(const ModelStage&) = delete;
  ModelStage& operator=(const ModelStage&) = delete;
  fs::path path;
};

struct ModelPartial {
  fs::path part;
  fs::path checkpoint;
  fs::path temp;
  ModelPartial(const fs::path& dir, const wchar_t* source)
      : part(dir / (std::wstring(source) + L".part")),
        checkpoint(dir / (std::wstring(source) + L".resume")),
        temp(dir / (std::wstring(source) + L".resume.tmp")) {}

  static bool SafeFile(const fs::path& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES)
      return weasel::MissingSyncPath(GetLastError());
    return !(attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
  }

  bool Safe() const { return SafeFile(part) && SafeFile(checkpoint) && SafeFile(temp); }

  static bool Delete(const fs::path& path) {
    return DeleteFileW(path.c_str()) || weasel::MissingSyncPath(GetLastError());
  }

  bool Reset() const {
    // Invalidate the old validator BEFORE touching its bytes.
    return Safe() && Delete(checkpoint) && Delete(temp) && Delete(part);
  }

  std::uint64_t Read(std::wstring& etag, std::uint64_t& total) const {
    etag.clear();
    total = 0;
    std::error_code ec;
    if (!Safe() || fs::file_size(checkpoint, ec) > 2048 || ec) return 0;
    std::ifstream input(checkpoint, std::ios::binary);
    std::string tag, size;
    if (!std::getline(input, tag) || !std::getline(input, size)) return 0;
    etag.assign(tag.begin(), tag.end());
    const std::wstring number(size.begin(), size.end());
    if (!weasel::model_resume::StrongETag(etag) ||
        !weasel::model_resume::Number(number, total) ||
        total < weasel::model_resume::kMinBytes) return 0;
    const auto bytes = fs::file_size(part, ec);
    return !ec && bytes <= total ? bytes : 0;
  }

  bool Save(const std::wstring& etag, std::uint64_t total) const {
    if (!weasel::model_resume::StrongETag(etag)) return true;
    if (!Safe()) return false;
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out << std::string(etag.begin(), etag.end()) << '\n' << total << '\n';
    out.close();
    return out.good() && MoveFileExW(temp.c_str(), checkpoint.c_str(),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
  }
};

std::wstring ModelHeader(HINTERNET request, DWORD query) {
  wchar_t value[2048]{};
  DWORD length = sizeof(value);
  if (!WinHttpQueryHeaders(request, query, WINHTTP_HEADER_NAME_BY_INDEX,
                           value, &length, WINHTTP_NO_HEADER_INDEX))
    return {};
  return std::wstring(value, length / sizeof(wchar_t));
}

ModelResult DownloadEvoModelFrom(const ModelPartial& files,
                                 const wchar_t* host,
                                 const wchar_t* resource,
                                 const std::function<bool()>& cancelled,
                                 const std::function<void(DWORD, DWORD)>& progress,
                                 bool allow_restart = true) {
  if (cancelled()) return ModelResult::Cancelled;
  if (!files.Safe()) return ModelResult::File;
  std::wstring validator;
  std::uint64_t expected = 0;
  auto offset = files.Read(validator, expected);
  std::error_code ec;
  if (offset && offset == expected) {
    // A previous run reached EOF but did not publish. Revalidate the last
    // byte with If-Range instead of requesting an unsatisfiable range.
    --offset;
    fs::resize_file(files.part, offset, ec);
    if (ec) return ModelResult::File;
  }
  if (!offset && !files.Reset()) return ModelResult::File;
  HttpHandle session(WinHttpOpen(L"WanxiangIME/Windows", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  if (!session || !WinHttpSetTimeouts(session.handle, 15000, 15000, 15000, 15000))
    return ModelResult::Network;
  HttpHandle connection(WinHttpConnect(session.handle, host,
                                       INTERNET_DEFAULT_HTTPS_PORT, 0));
  if (!connection) return ModelResult::Network;
  if (cancelled()) return ModelResult::Cancelled;
  HttpHandle request(WinHttpOpenRequest(connection.handle, L"GET",
      resource, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
  if (!request) return ModelResult::Network;
  std::wstring headers = L"Accept-Encoding: identity\r\n";
  if (offset) headers += L"Range: bytes=" + std::to_wstring(offset) +
                         L"-\r\nIf-Range: " + validator + L"\r\n";
  DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
  if (!WinHttpSetOption(request.handle, WINHTTP_OPTION_REDIRECT_POLICY,
                        &redirect_policy, sizeof(redirect_policy)) ||
      !WinHttpSendRequest(request.handle, headers.c_str(), static_cast<DWORD>(headers.size()),
                          WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
      !WinHttpReceiveResponse(request.handle, nullptr))
    return cancelled() ? ModelResult::Cancelled : ModelResult::Network;
  if (cancelled()) return ModelResult::Cancelled;
  DWORD status = 0, length = sizeof(status);
  if (!WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                           WINHTTP_HEADER_NAME_BY_INDEX, &status, &length, WINHTTP_NO_HEADER_INDEX))
    return ModelResult::Http;
  const auto restart = [&]() {
    if (!files.Reset()) return ModelResult::File;
    return allow_restart && offset
        ? DownloadEvoModelFrom(files, host, resource, cancelled, progress, false)
        : ModelResult::Length;
  };
  if (status == 416 && offset) return restart();
  if (status != 200 && status != 206) return ModelResult::Http;
  const auto encoding = ModelHeader(request.handle, WINHTTP_QUERY_CONTENT_ENCODING);
  if (!encoding.empty() && _wcsicmp(encoding.c_str(), L"identity") != 0)
    return ModelResult::Format;
  const auto tag = ModelHeader(request.handle, WINHTTP_QUERY_ETAG);
  std::uint64_t body_bytes = 0;
  if (!weasel::model_resume::Number(ModelHeader(request.handle, WINHTTP_QUERY_CONTENT_LENGTH), body_bytes))
    return ModelResult::Length;
  if (status == 206) {
    if (!weasel::model_resume::ValidTail(ModelHeader(request.handle, WINHTTP_QUERY_CONTENT_RANGE),
                                       offset, expected, body_bytes) ||
        (!tag.empty() && tag != validator))
      return restart();
  } else {
    // Range ignored or model changed: discard old bytes and consume this
    // complete response, never concatenate representations.
    if (body_bytes < weasel::model_resume::kMinBytes) return ModelResult::Length;
    if (!files.Reset()) return ModelResult::File;
    expected = body_bytes;
    offset = 0;
    validator = tag;
  }

  progress(static_cast<DWORD>(offset), static_cast<DWORD>(expected));
  const auto space = fs::space(files.part.parent_path(), ec);
  if (ec || space.available < expected - offset + 32ULL * 1024 * 1024)
    return ModelResult::Space;
  if (cancelled()) return ModelResult::Cancelled;
  std::ofstream stream(files.part, std::ios::binary | (offset ? std::ios::app : std::ios::trunc));
  if (!stream || !files.Save(validator, expected)) return ModelResult::File;
  std::array<char, 64 * 1024> buffer{};
  std::uint64_t written = offset;
  ULONGLONG last_report = GetTickCount64();
  for (;;) {
    if (cancelled()) return ModelResult::Cancelled;
    DWORD received = 0;
    if (!WinHttpReadData(request.handle, buffer.data(),
                         static_cast<DWORD>(buffer.size()), &received))
      return cancelled() ? ModelResult::Cancelled : ModelResult::Network;
    if (cancelled()) return ModelResult::Cancelled;
    if (!received) break;
    if (received > expected - written) {
      stream.close();
      return files.Reset() ? ModelResult::Length : ModelResult::File;
    }
    stream.write(buffer.data(), received);
    if (!stream) return ModelResult::File;
    written += received;
    const auto now = GetTickCount64();
    if (now - last_report >= 150 || written == expected) {
      progress(static_cast<DWORD>(written), static_cast<DWORD>(expected));
      last_report = now;
    }
  }
  stream.close();
  if (!stream) return ModelResult::File;
  if (written != expected || fs::file_size(files.part, ec) != expected || ec)
    return ModelResult::Network;  // retain a valid prefix after interrupted EOF
  if (cancelled()) return ModelResult::Cancelled;
  std::ifstream file(files.part, std::ios::binary);
  char magic[sizeof(kEvoModelMagic)] = {};
  const bool valid = file.read(magic, sizeof(magic)) &&
                     std::memcmp(magic, kEvoModelMagic, sizeof(magic)) == 0;
  file.close();
  if (!valid) return files.Reset() ? ModelResult::Format : ModelResult::File;
  return cancelled() ? ModelResult::Cancelled : ModelResult::Success;
}

ModelResult DownloadEvoModel(const fs::path& cache, fs::path& output,
                             const std::function<bool()>& cancelled,
                             const std::function<void(DWORD, DWORD)>& progress) {
  const ModelPartial primary(cache, L"cnb"), mirror(cache, L"github");
  auto download = [&](const ModelPartial& partial, const wchar_t* host, const wchar_t* resource) {
    auto result = DownloadEvoModelFrom(partial, host, resource, cancelled, progress);
    if (result == ModelResult::Network && !cancelled()) {
      // Try the same origin once before switching mirrors, using its saved prefix.
      std::wstring etag;
      std::uint64_t total = 0;
      if (partial.Read(etag, total)) {
        progress(0, 0);
        result = DownloadEvoModelFrom(partial, host, resource, cancelled, progress);
      }
    }
    if (result == ModelResult::Success) output = partial.part;
    else {
      // Unvalidated bytes cannot be reused; keep only actual resumable prefixes.
      std::wstring etag;
      std::uint64_t total = 0;
      if (result != ModelResult::File && !partial.Read(etag, total)) partial.Reset();
    }
    return result;
  };
  auto cnb = [&] { return download(primary, L"cnb.cool",
      L"/amzxyz/rime-wanxiang/-/releases/download/model/wanxiang-lts-zh-hans.dlm"); };
  auto github = [&] { return download(mirror, L"github.com",
      L"/amzxyz/rime-wanxiang-data/releases/download/LTS/wanxiang-lts-zh-hans.dlm"); };
  // Prefer CNB for a new download, but continue a larger, previously saved
  // mirror prefix rather than downloading the same model again from zero.
  std::wstring etag;
  std::uint64_t total = 0;
  const auto primary_bytes = primary.Read(etag, total);
  const bool resume_mirror = mirror.Read(etag, total) > primary_bytes;
  const auto result = resume_mirror ? github() : cnb();
  if (cancelled()) return ModelResult::Cancelled;
  switch (result) {
    case ModelResult::Network:
    case ModelResult::Http:
    case ModelResult::Length:
    case ModelResult::Format:
      progress(0, 0);
      // Never use one origin's checkpoint or bytes against another origin.
      return resume_mirror ? cnb() : github();
    default:
      return result;
  }
}

bool IsWithin(const fs::path& parent, const fs::path& child) {
  auto a = parent.begin(), b = child.begin();
  for (; a != parent.end(); ++a, ++b) {
    if (b == child.end() || _wcsicmp(a->c_str(), b->c_str()))
      return false;
  }
  return true;
}

// Import source resources only. Never replace user data or follow junctions.
bool ImportSchemeFolder(const fs::path& source_dir, const fs::path& user_dir) {
  const auto source = fs::canonical(source_dir);
  const auto target = fs::weakly_canonical(user_dir);
  if (source == target)
    return true;
  if (IsWithin(source, target) || IsWithin(target, source))
    return false;
  bool has_schema = false;
  for (const auto& file : fs::directory_iterator(source)) {
    auto name = file.path().filename().wstring();
    if (file.is_regular_file() && !IsReparse(file.path()) &&
        name.size() >= 12 && name.substr(name.size() - 12) == L".schema.yaml")
      has_schema = true;
  }
  if (!has_schema)
    return false;

  const std::set<std::wstring> extensions = {
      L".yaml", L".txt", L".tsv", L".lua", L".json", L".bin", L".dlm",
      L".ico", L".png", L".jpg", L".jpeg", L".svg"};
  std::vector<std::pair<fs::path, fs::path>> files;
  for (fs::recursive_directory_iterator it(source), end; it != end; ++it) {
    const auto path = it->path();
    auto name = path.filename().wstring();
    std::transform(name.begin(), name.end(), name.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    // Match Android's scheme payload boundary, including UserDB snapshots.
    if (IsReparse(path) || name.front() == L'.' || name == L"build" ||
        name == L"sync" || name.find(L".userdb") != std::wstring::npos) {
      it.disable_recursion_pending();
      continue;
    }
    if (!it->is_regular_file() || name == L"user.yaml" || name == L"installation.yaml")
      continue;
    auto extension = path.extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    if (!extensions.count(extension))
      continue;
    auto relative = path.lexically_relative(source);
    auto destination = target;
    for (const auto& part : relative) {
      destination /= part;
      if (IsReparse(destination))
        return false;
    }
    if (fs::exists(destination)) {
      // Existing resources are deliberately retained, including user patches.
      if (!fs::is_regular_file(destination))
        return false;
      continue;
    }
    files.emplace_back(path, destination);
  }
  for (const auto& file : files) {
    fs::create_directories(file.second.parent_path());
    fs::copy_file(file.first, file.second, fs::copy_options::skip_existing);
  }
  return true;
}

COLORREF Blend(int abgr, COLORREF background) {
  const auto c = static_cast<unsigned int>(abgr);
  const unsigned a = c >> 24;
  return RGB((GetRValue(c) * a + GetRValue(background) * (255 - a)) / 255,
             (GetGValue(c) * a + GetGValue(background) * (255 - a)) / 255,
             (GetBValue(c) * a + GetBValue(background) * (255 - a)) / 255);
}

void Fill(HDC dc, const RECT& rect, COLORREF color) {
  HBRUSH brush = CreateSolidBrush(color);
  FillRect(dc, &rect, brush);
  DeleteObject(brush);
}

void Rounded(HDC dc, RECT rect, COLORREF fill, COLORREF border, int radius) {
  HBRUSH brush = CreateSolidBrush(fill);
  HPEN pen = CreatePen(PS_SOLID, 1, border);
  auto old_brush = SelectObject(dc, brush);
  auto old_pen = SelectObject(dc, pen);
  RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
  SelectObject(dc, old_pen);
  SelectObject(dc, old_brush);
  DeleteObject(brush);
  DeleteObject(pen);
}

void Text(HDC dc, RECT rect, const std::wstring& text, HFONT font,
          COLORREF color, UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS) {
  auto old = SelectObject(dc, font);
  SetTextColor(dc, color);
  SetBkMode(dc, TRANSPARENT);
  DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rect, flags | DT_NOPREFIX);
  SelectObject(dc, old);
}

struct ChildLayout {
  HWND window;
  int x, y, w, h;
};

struct ButtonInfo {
  ButtonKind kind;
  Page page = Page::Theme;
  size_t theme = 0;
  Glyph icon = Glyph::None;
};

struct PageIcon {
  Glyph glyph;
  int x, y, size;
};

Glyph PageGlyph(Page page) {
  switch (page) {
    case Page::Theme: return Glyph::Palette;
    case Page::CandidateStyle: return Glyph::Sliders;
    case Page::General: return Glyph::Sliders;
    case Page::Prepare:
    case Page::Schemas: return Glyph::Keyboard;
    case Page::Applications: return Glyph::Sliders;
    case Page::Dictionaries: return Glyph::Book;
    case Page::Deploy: return Glyph::Package;
    case Page::WanxiangUpdate: return Glyph::Download;
    case Page::Data: return Glyph::Folder;
    case Page::About: return Glyph::Info;
  }
  return Glyph::None;
}

// Keep the shell/application tile separate from the mark painted on the
// settings surface. Each cache holds at most one DPI/theme-specific HICON.
class SettingsBrandMark {
 public:
  ~SettingsBrandMark() { if (icon_) DestroyIcon(icon_); }
  SettingsBrandMark() = default;
  SettingsBrandMark(const SettingsBrandMark&) = delete;
  SettingsBrandMark& operator=(const SettingsBrandMark&) = delete;

  void Draw(HDC dc, int x, int y, int size, COLORREF backdrop) {
    const int brightness = 299 * GetRValue(backdrop) +
                           587 * GetGValue(backdrop) + 114 * GetBValue(backdrop);
    const UINT resource = brightness < 128000 ? IDI_WANXIANG_UI_LIGHT : IDI_WANXIANG_UI_DARK;
    if (!icon_ || resource_ != resource || size_ != size) {
      auto next = reinterpret_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),
          MAKEINTRESOURCEW(resource), IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
      if (!next) return;
      if (icon_) DestroyIcon(icon_);
      icon_ = next;
      resource_ = resource;
      size_ = size;
    }
    DrawIconEx(dc, x, y, icon_, size, size, 0, nullptr, DI_NORMAL);
  }

 private:
  HICON icon_ = nullptr;
  UINT resource_ = 0;
  int size_ = 0;
};

class SettingsCenter {
 public:
  SettingsCenter(Configurator& configurator, bool installing, bool dictionary_page)
      : configurator_(configurator), installing_(installing),
        dictionary_page_(dictionary_page), dark_theme_(IsUserDarkMode() != FALSE) {}
  ~SettingsCenter() {
    if (model_worker_.joinable()) {
      model_phase_.store(ModelPhase::Cancelling);
      model_worker_.join();
    }
    if (worker_.joinable())
      worker_.join();
    if (font_) DeleteObject(font_);
    if (small_) DeleteObject(small_);
    if (title_) DeleteObject(title_);
    if (section_) DeleteObject(section_);
    if (canvas_brush_) DeleteObject(canvas_brush_);
    if (surface_brush_) DeleteObject(surface_brush_);
  }

  int Run(bool download_model) {
    if (!Levers())
      return 1;
    ready_ = !WanxiangDeploymentPending() && WorkspaceReady();
    install_generation_ = InstallGeneration();
    deployment_pending_ = !ready_ || WanxiangDeploymentPending();
    // Only installer entries that request the guide may enter the wizard.
    wizard_ = installing_;
    LoadSchemas();
    if (ready_) {
      LoadThemes();
      RefreshRuntime();
    }
    DWORD expanded = 0, expanded_size = sizeof(expanded);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME",
                     L"SettingsDictionaryExpanded", RRF_RT_REG_DWORD, nullptr,
                     &expanded, &expanded_size) == ERROR_SUCCESS)
      dictionary_expanded_ = expanded != 0;
    page_ = wizard_ ? Page::Prepare :
        download_model ? Page::WanxiangUpdate : NormalEntryPage(dictionary_page_);
    if (page_ == Page::Dictionaries) {
      SetDictionaryExpanded(true);
      dictionary_view_ = DictionaryView::UserWords;
      LoadDictionaries();
    }
    const auto partial_status = ready_ ? PartialDeploymentStatus() : std::wstring{};
    SetStatus(deployment_pending_ ? L"方案尚未部署，请部署后使用" :
              !partial_status.empty() ? partial_status :
              wizard_ ? L"请完成设置引导" : L"部署完成",
              deployment_pending_ || wizard_ || !partial_status.empty()
                  ? StatusKind::Info : StatusKind::Success);
    INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES};
    InitCommonControlsEx(&controls);

    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW window = {};
    window.lpfnWndProc = WindowProc;
    window.hInstance = instance;
    window.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_DEPLOY));
    window.lpszClassName = kWanxiangSettingsWindowClass;
    RegisterClassW(&window);
    WNDCLASSW child = {};
    child.lpfnWndProc = PageProc;
    child.hInstance = instance;
    child.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    // The scrollable page erases with the same canvas colour as its controls.
    child.lpszClassName = kPageClass;
    RegisterClassW(&child);

    const RECT bounds = InitialBounds();
    hwnd_ = CreateWindowExW(WS_EX_CONTROLPARENT, kWanxiangSettingsWindowClass, L"万象拼音 · 设置",
        (WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX) | WS_CLIPCHILDREN,
        bounds.left, bounds.top, bounds.right - bounds.left,
        bounds.bottom - bounds.top, nullptr, nullptr, instance, this);
    if (!hwnd_)
      return 1;
    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    if (download_model) StartModelDownload(false);
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
      HWND previous_focus = GetFocus();
      if (!IsDialogMessageW(hwnd_, &message)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
      }
      // Outside DispatchMessage/IsDialogMessage: native combo/listbox code
      // has returned, including any nested popup message loop.
      FlushDeferredPageRebuild();
      HWND focus = GetFocus();
      if (focus && focus != previous_focus && IsWindow(page_hwnd_))
        EnsureFocusVisible(focus);
    }
    return result_;
  }

 private:
  static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    auto* self = reinterpret_cast<SettingsCenter*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
      self = static_cast<SettingsCenter*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
      self->hwnd_ = hwnd;
    }
    return self ? self->Handle(message, w, l) : DefWindowProcW(hwnd, message, w, l);
  }

  static LRESULT CALLBACK PageProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    auto* self = reinterpret_cast<SettingsCenter*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
      self = static_cast<SettingsCenter*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) {
      switch (message) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
          PAINTSTRUCT paint{};
          HDC dc = BeginPaint(hwnd, &paint);
          self->PaintPage(dc);
          EndPaint(hwnd, &paint);
          return 0;
        }
        case WM_COMMAND:
        case WM_DRAWITEM:
        case WM_MEASUREITEM:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORLISTBOX:
        case WM_VSCROLL:
        case WM_MOUSEWHEEL:
          return SendMessageW(self->hwnd_, message, w, l);
      }
    }
    return DefWindowProcW(hwnd, message, w, l);
  }

  struct SavedPlacement {
    DWORD version = 1;
    LONG x = 0, y = 0;
    LONG width = kInitialWidth, height = kInitialHeight;
  };

  static RECT FitToWorkArea(RECT rect, const RECT& work) {
    const LONG width = (std::min)((std::max)(1L, rect.right - rect.left), work.right - work.left);
    const LONG height = (std::min)((std::max)(1L, rect.bottom - rect.top), work.bottom - work.top);
    rect.left = (std::clamp)(rect.left, work.left, work.right - width);
    rect.top = (std::clamp)(rect.top, work.top, work.bottom - height);
    rect.right = rect.left + width;
    rect.bottom = rect.top + height;
    return rect;
  }

  RECT InitialBounds() {
    SavedPlacement saved{};
    DWORD size = sizeof(saved);
    const bool valid = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME",
        L"SettingsWindowPlacement", RRF_RT_REG_BINARY, nullptr, &saved, &size) == ERROR_SUCCESS &&
        size == sizeof(saved) && saved.version == 1 &&
        saved.width >= kMinWidth && saved.width <= kMaxWidth &&
        saved.height >= kMinHeight && saved.height <= kMaxHeight;
    POINT point{};
    GetCursorPos(&point);
    HMONITOR monitor = valid ? MonitorFromPoint(POINT{saved.x, saved.y}, MONITOR_DEFAULTTONULL) : nullptr;
    const bool restore_position = monitor != nullptr;
    if (!monitor) monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{sizeof(info)};
    RECT work{};
    if (GetMonitorInfoW(monitor, &info)) work = info.rcWork;
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    UINT dx = 96, dy = 96;
    if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dx, &dy))) {
      HDC dc = GetDC(nullptr);
      if (dc) {
        dx = GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(nullptr, dc);
      }
    }
    dpi_ = dx ? static_cast<int>(dx) : 96;
    const LONG width = (std::min)(static_cast<LONG>(Px(valid ? saved.width : kInitialWidth)),
                                  work.right - work.left);
    const LONG height = (std::min)(static_cast<LONG>(Px(valid ? saved.height : kInitialHeight)),
                                   work.bottom - work.top);
    const LONG left = restore_position ? saved.x : work.left + (work.right - work.left - width) / 2;
    const LONG top = restore_position ? saved.y : work.top + (work.bottom - work.top - height) / 2;
    return FitToWorkArea({left, top, left + width, top + height}, work);
  }

  void RememberPlacement() {
    if (!hwnd_ || IsIconic(hwnd_) || IsZoomed(hwnd_)) return;
    RECT rect{};
    if (!GetWindowRect(hwnd_, &rect)) return;
    SavedPlacement saved{};
    saved.x = rect.left;
    saved.y = rect.top;
    saved.width = (std::clamp)(Logical(rect.right - rect.left), kMinWidth, kMaxWidth);
    saved.height = (std::clamp)(Logical(rect.bottom - rect.top), kMinHeight, kMaxHeight);
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME", L"SettingsWindowPlacement",
                    REG_BINARY, &saved, sizeof(saved));
  }

  void KeepWindowVisible() {
    if (IsIconic(hwnd_)) return;
    RECT rect{};
    if (!GetWindowRect(hwnd_, &rect)) return;
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST), &info)) return;
    const RECT fitted = FitToWorkArea(rect, info.rcWork);
    if (!EqualRect(&fitted, &rect))
      SetWindowPos(hwnd_, nullptr, fitted.left, fitted.top, fitted.right - fitted.left,
                   fitted.bottom - fitted.top, SWP_NOZORDER | SWP_NOACTIVATE);
  }

  int Px(int logical) const { return MulDiv(logical, dpi_, 96); }
  int Logical(int pixels) const { return MulDiv(pixels, 96, dpi_); }
  static constexpr int kNav = 186, kHeader = 58, kFooter = 66, kMargin = 24;
  const std::array<Page, 8> nav_pages_ = {
      Page::Theme, Page::General, Page::Schemas, Page::Applications, Page::Dictionaries,
      Page::WanxiangUpdate, Page::Data, Page::About};
  const std::array<const wchar_t*, 8> nav_titles_ = {
      L"主题", L"通用设置", L"输入方案", L"应用偏好", L"词库管理", L"万象更新", L"数据管理", L"关于"};

  void Fonts() {
    const HFONT old_font = font_, old_small = small_, old_title = title_, old_section = section_;
    auto create = [&](int size, int weight) {
      return CreateFontW(-Px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE,
          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
          CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
    };
    font_ = create(15, FW_NORMAL);
    small_ = create(13, FW_NORMAL);
    title_ = create(23, FW_SEMIBOLD);
    section_ = create(15, FW_SEMIBOLD);
    // Existing page controls may survive a DPI change while an operation runs.
    for (const auto& item : children_) {
      auto previous = reinterpret_cast<HFONT>(SendMessageW(item.window, WM_GETFONT, 0, 0));
      HFONT next = previous == old_small ? small_ : previous == old_title ? title_ :
                   previous == old_section ? section_ : font_;
      SendMessageW(item.window, WM_SETFONT, reinterpret_cast<WPARAM>(next), FALSE);
      wchar_t cls[32]{};
      GetClassNameW(item.window, cls, _countof(cls));
      if (lstrcmpiW(cls, L"ComboBox") == 0) {
        SendMessageW(item.window, CB_SETITEMHEIGHT, 0, Px(30));
        SendMessageW(item.window, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), Px(28));
      }
    }
    for (HWND child : nav_)
      if (child) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    for (HWND child : dictionary_nav_)
      if (child) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    for (HWND child : theme_nav_)
      if (child) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    for (HWND child : {deploy_, primary_, back_, cancel_})
      if (child) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    for (HFONT old : {old_font, old_small, old_title, old_section})
      if (old) DeleteObject(old);
  }

  HWND Control(HWND parent, const wchar_t* cls, const std::wstring& text,
               DWORD style, DWORD ex = 0, HFONT font = nullptr) {
    HWND child = CreateWindowExW(ex, cls, text.c_str(), WS_CHILD | WS_VISIBLE | style,
        0, 0, 1, 1, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(++next_id_)),
        GetModuleHandleW(nullptr), nullptr);
    if (child)
      SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font ? font : font_), FALSE);
    return child;
  }
  HWND Button(HWND parent, const std::wstring& text, ButtonKind kind,
              std::function<void()> action, Page page = Page::Theme, size_t theme = 0,
              Glyph icon = Glyph::None) {
    HWND child = Control(parent, L"BUTTON", text, WS_TABSTOP | BS_OWNERDRAW);
    if (!child) return nullptr;
    SetWindowSubclass(child, ButtonVisualProc, 1, reinterpret_cast<DWORD_PTR>(this));
    buttons_[child] = {kind, page, theme, icon};
    actions_[child] = [action = std::move(action)](WORD code, HWND) {
      if (code == BN_CLICKED) action();
    };
    return child;
  }
  void Place(HWND child, int x, int y, int w, int h) {
    SetWindowPos(child, nullptr, Px(x), Px(y), Px((std::max)(1, w)), Px(h),
                 SWP_NOZORDER | SWP_NOACTIVATE);
  }
  void Add(HWND child, int x, int y, int w, int h) {
    if (!child) return;
    children_.push_back({child, x, y, w, h});
    if (in_card_) card_controls_.insert(child);
  }

  void RemoveTip(HWND child) {
    auto found = tips_.find(child);
    if (found == tips_.end()) return;
    if (tooltip_) {
      TOOLINFOW tool{sizeof(tool)};
      tool.hwnd = GetParent(child);
      tool.uId = reinterpret_cast<UINT_PTR>(child);
      tool.uFlags = TTF_IDISHWND;
      SendMessageW(tooltip_, TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    }
    tips_.erase(found);
  }

  void SetTip(HWND child, const std::wstring& text) {
    if (!tooltip_ || !child || text.empty()) return;
    RemoveTip(child);
    auto it = tips_.emplace(child, text).first;
    TOOLINFOW tool{sizeof(tool)};
    tool.hwnd = GetParent(child);
    tool.uId = reinterpret_cast<UINT_PTR>(child);
    tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    tool.lpszText = it->second.data();
    if (!SendMessageW(tooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool)))
      tips_.erase(it);
  }

  bool TextClipped(const std::wstring& text, HFONT font, int width, int height, bool wrap) {
    HDC dc = GetDC(hwnd_);
    if (!dc) return false;
    auto old = SelectObject(dc, font);
    RECT measured{0, 0, Px((std::max)(1, width)), 0};
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &measured,
              DT_CALCRECT | DT_NOPREFIX | (wrap ? DT_WORDBREAK : DT_SINGLELINE));
    SelectObject(dc, old);
    ReleaseDC(hwnd_, dc);
    return measured.right > Px(width) || measured.bottom > Px(height);
  }

  void Label(const std::wstring& text, int x, int y, int width, int height,
             bool title = false, bool use_small_font = false, bool section = false,
             bool full_tip = false) {
    const HFONT font = title ? title_ : use_small_font ? small_ : section ? section_ : font_;
    const bool tip = full_tip || TextClipped(text, font, width, height, true);
    HWND child = Control(page_hwnd_, L"STATIC", text,
        SS_LEFT | SS_NOPREFIX | (tip ? SS_NOTIFY : 0), 0, font);
    Add(child, x, y, width, height);
    if (tip) SetTip(child, text);
  }

  void IconLabel(Glyph icon, const std::wstring& text, int x, int y, int width,
                 int height, bool title = false, bool section = true) {
    const int size = title ? 22 : 18;
    page_icons_.push_back({icon, x, y + (title ? 4 : 3), size});
    Label(text, x + size + 8, y, (std::max)(1, width - size - 8), height,
          title, false, section);
  }

  void CopyText(const std::wstring& text) {
    bool ok = false;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
    if (memory) {
      void* data = GlobalLock(memory);
      if (data) {
        std::memcpy(data, text.c_str(), (text.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(memory);
        if (OpenClipboard(hwnd_)) {
          if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory)) {
            memory = nullptr;  // Clipboard owns the allocation.
            ok = true;
          }
          CloseClipboard();
        }
      }
      if (memory) GlobalFree(memory);
    }
    SetStatus(ok ? L"路径已复制" : L"无法访问剪贴板，请重试",
              ok ? StatusKind::Success : StatusKind::Error);
    UpdateChrome();
  }

  void Rule(int x, int y, int width) {
    rules_.push_back({x, y, x + width, y + 1});
  }

  void PaintPage(HDC dc) {
    RECT rect{};
    GetClientRect(page_hwnd_, &rect);
    Fill(dc, rect, palette_.canvas);
    if (page_ == Page::About)
      about_brand_.Draw(dc, Px(kMargin), Px(about_top_ - scroll_), Px(80), palette_.canvas);
    auto pixels = [this](const RECT& r) {
      return RECT{Px(r.left), Px(r.top - scroll_), Px(r.right), Px(r.bottom - scroll_)};
    };
    for (const auto& card : cards_) {
      RECT r = pixels(card);
      if (r.bottom > 0 && r.top < rect.bottom)
        Rounded(dc, r, palette_.surface, palette_.border, Px(12));
    }
    for (const auto& rule : rules_) {
      RECT r = pixels(rule);
      r.bottom = (std::max)(r.bottom, r.top + 1);
      if (r.bottom > 0 && r.top < rect.bottom) Fill(dc, r, palette_.border);
    }
    for (const auto& icon : page_icons_) {
      const int y = Px(icon.y - scroll_);
      if (y + Px(icon.size) > 0 && y < rect.bottom)
        settings_icons::Draw(dc, icon.glyph, Px(icon.x), y, Px(icon.size), palette_.accent);
    }
  }

  COLORREF ControlBackground(HWND hwnd) const {
    return GetParent(hwnd) == page_hwnd_ && !card_controls_.count(hwnd) ? palette_.canvas : palette_.surface;
  }

  void HoverMessage(HWND hwnd, UINT message) {
    if (message == WM_MOUSEMOVE && hot_ != hwnd) {
      HWND previous = hot_;
      hot_ = hwnd;
      if (previous && IsWindow(previous)) InvalidateRect(previous, nullptr, FALSE);
      TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
      TrackMouseEvent(&track);
      InvalidateRect(hwnd, nullptr, FALSE);
    } else if ((message == WM_MOUSELEAVE || message == WM_NCDESTROY) && hot_ == hwnd) {
      hot_ = nullptr;
      if (message != WM_NCDESTROY) InvalidateRect(hwnd, nullptr, FALSE);
    }
  }

  static LRESULT CALLBACK ButtonVisualProc(HWND hwnd, UINT message, WPARAM w,
                                           LPARAM l, UINT_PTR id, DWORD_PTR data) {
    auto* self = reinterpret_cast<SettingsCenter*>(data);
    self->HoverMessage(hwnd, message);
    const bool check = (GetWindowLongPtrW(hwnd, GWL_STYLE) & BS_TYPEMASK) == BS_AUTOCHECKBOX;
    // Keep native checkbox state, tab stops, keyboard handling and accessibility.
    if (check && message == WM_PAINT) {
      PAINTSTRUCT paint{};
      HDC dc = BeginPaint(hwnd, &paint);
      self->DrawCheckbox(hwnd, dc);
      EndPaint(hwnd, &paint);
      return 0;
    }
    if (check && message == WM_PRINTCLIENT) {
      self->DrawCheckbox(hwnd, reinterpret_cast<HDC>(w));
      return 0;
    }
    if (check && message == WM_ERASEBKGND) return 1;
    if (message == WM_NCDESTROY) {
      RemoveWindowSubclass(hwnd, ButtonVisualProc, id);
      return DefSubclassProc(hwnd, message, w, l);
    }
    const LRESULT result = DefSubclassProc(hwnd, message, w, l);
    switch (message) {
      case BM_SETCHECK: case BM_SETSTATE:
      case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE:
      case WM_LBUTTONDOWN: case WM_LBUTTONUP:
      case WM_KEYDOWN: case WM_KEYUP: case WM_CAPTURECHANGED:
      case WM_UPDATEUISTATE: case WM_THEMECHANGED:
        if (IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
        break;
    }
    return result;
  }

  void DrawCheckbox(HWND hwnd, HDC dc) {
    RECT rect{};
    GetClientRect(hwnd, &rect);
    const bool enabled = IsWindowEnabled(hwnd) != FALSE;
    const bool checked = SendMessageW(hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool pressed = (SendMessageW(hwnd, BM_GETSTATE, 0, 0) & BST_PUSHED) != 0;
    const bool hot = enabled && hot_ == hwnd;
    const int size = Px(17);
    const int cy = (rect.top + rect.bottom) / 2;
    RECT box{Px(2), cy - size / 2, Px(2) + size, cy - size / 2 + size};
    const auto background = ControlBackground(hwnd);
    Fill(dc, rect, background);
    Rounded(dc, box, checked ? (enabled ? palette_.accent : palette_.field_border) :
            hot ? (pressed ? palette_.pressed : palette_.hover) : palette_.surface,
            enabled ? (checked || hot ? palette_.accent : palette_.field_border) : palette_.border, Px(4));
    if (checked) {
      HPEN pen = CreatePen(PS_SOLID, (std::max)(1, Px(2)), palette_.on_accent);
      auto old = SelectObject(dc, pen);
      MoveToEx(dc, box.left + Px(4), cy, nullptr);
      LineTo(dc, box.left + Px(7), cy + Px(3));
      LineTo(dc, box.left + Px(13), cy - Px(4));
      SelectObject(dc, old);
      DeleteObject(pen);
    }
    RECT label = rect;
    label.left = box.right + Px(9);
    label.right -= Px(2);
    const int length = GetWindowTextLengthW(hwnd);
    std::wstring value(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(hwnd, value.data(), length + 1);
    value.resize(length);
    Text(dc, label, value, font_, enabled ? palette_.ink : palette_.muted);
    if (enabled && GetFocus() == hwnd &&
        !(SendMessageW(hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
      InflateRect(&label, 0, -Px(4));
      DrawFocusRect(dc, &label);
    }
  }
  HWND PageButton(const std::wstring& text, int x, int y, int w, int h,
                  std::function<void()> action, ButtonKind kind = ButtonKind::Normal) {
    HWND child = Button(page_hwnd_, text, kind, std::move(action));
    Add(child, x, y, w, h);
    if (kind == ButtonKind::Disclosure || TextClipped(text, font_, w - 12, h, false))
      SetTip(child, text);
    return child;
  }
  HWND IconButton(Glyph icon, const std::wstring& text, int x, int y, int w, int h,
                  std::function<void()> action, ButtonKind kind = ButtonKind::Normal) {
    HWND child = Button(page_hwnd_, text, kind, std::move(action), Page::Theme, 0, icon);
    Add(child, x, y, w, h);
    if (TextClipped(text, font_, (std::max)(1, w - 34), h, false))
      SetTip(child, text);
    return child;
  }

  HWND Checkbox(const std::wstring& title, int x, int y, int w, bool selected,
                bool enabled, std::function<void(bool)> change) {
    HWND child = Control(page_hwnd_, L"BUTTON", title,
                         WS_TABSTOP | BS_AUTOCHECKBOX | BS_NOTIFY);
    if (!child) return nullptr;
    SetWindowSubclass(child, ButtonVisualProc, 1, reinterpret_cast<DWORD_PTR>(this));
    SendMessageW(child, BM_SETCHECK, selected ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(child, enabled);
    actions_[child] = [change = std::move(change)](WORD code, HWND ctl) {
      if (code == BN_CLICKED)
        change(SendMessageW(ctl, BM_GETCHECK, 0, 0) == BST_CHECKED);
    };
    Add(child, x, y, w, 30);
    if (!enabled || TextClipped(title, font_, w - 30, 30, false))
      SetTip(child, enabled ? title : title + L"（当前不可修改）");
    return child;
  }
  static std::wstring ComboText(HWND combo, LRESULT index) {
    if (index == CB_ERR) return {};
    const LRESULT length = SendMessageW(combo, CB_GETLBTEXTLEN, index, 0);
    if (length == CB_ERR) return {};
    std::wstring value(static_cast<size_t>(length) + 1, L'\0');
    const LRESULT copied = SendMessageW(combo, CB_GETLBTEXT, index,
                                      reinterpret_cast<LPARAM>(value.data()));
    if (copied == CB_ERR) return {};
    value.resize(static_cast<size_t>(copied));
    return value;
  }

  void DrawCombo(HWND combo, HDC dc) {
    RECT rect;
    GetClientRect(combo, &rect);
    const bool disabled = !IsWindowEnabled(combo);
    const bool dropped = SendMessageW(combo, CB_GETDROPPEDSTATE, 0, 0) != FALSE;
    const bool focused = GetFocus() == combo || dropped;
    const bool hot = !disabled && hot_ == combo;
    const COLORREF border = disabled ? palette_.border : focused || hot ? palette_.accent : palette_.field_border;
    Fill(dc, rect, ControlBackground(combo));
    Rounded(dc, rect, disabled ? palette_.canvas : dropped ? palette_.pressed : hot ? palette_.hover : palette_.surface,
            border, Px(8));

    RECT label = rect;
    label.left += Px(11);
    label.right -= Px(30);
    Text(dc, label, ComboText(combo, SendMessageW(combo, CB_GETCURSEL, 0, 0)),
         font_, disabled ? palette_.muted : palette_.ink);

    const int cx = rect.right - Px(16);
    const int cy = (rect.top + rect.bottom) / 2;
    const int size = Px(16);
    settings_icons::Draw(dc, dropped ? Glyph::ChevronUp : Glyph::ChevronDown,
                         cx - size / 2, cy - size / 2, size,
                         disabled ? palette_.muted : palette_.accent);

    if (!disabled && GetFocus() == combo && !dropped &&
        !(SendMessageW(combo, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
      InflateRect(&label, -Px(2), -Px(5));
      DrawFocusRect(dc, &label);
    }
  }

  static LRESULT CALLBACK ComboProc(HWND hwnd, UINT message, WPARAM w,
                                    LPARAM l, UINT_PTR id, DWORD_PTR data) {
    auto* self = reinterpret_cast<SettingsCenter*>(data);
    self->HoverMessage(hwnd, message);
    // Scrolling the page over a closed selector must not change its value.
    if (message == WM_MOUSEWHEEL && !SendMessageW(hwnd, CB_GETDROPPEDSTATE, 0, 0))
      return SendMessageW(self->hwnd_, message, w, l);
    // Retain the native combo's popup, keyboard navigation, notifications
    // and accessibility; only replace the collapsed field's presentation.
    if (message == WM_PAINT) {
      PAINTSTRUCT paint;
      HDC dc = BeginPaint(hwnd, &paint);
      self->DrawCombo(hwnd, dc);
      EndPaint(hwnd, &paint);
      return 0;
    }
    if (message == WM_PRINTCLIENT) {
      self->DrawCombo(hwnd, reinterpret_cast<HDC>(w));
      return 0;
    }
    if (message == WM_ERASEBKGND) return 1;
    if (message == WM_NCDESTROY) {
      RemoveWindowSubclass(hwnd, ComboProc, id);
      return DefSubclassProc(hwnd, message, w, l);
    }
    const LRESULT result = DefSubclassProc(hwnd, message, w, l);
    switch (message) {
      case WM_SETFOCUS:
      case WM_KILLFOCUS:
      case WM_ENABLE:
      case WM_LBUTTONDOWN:
      case WM_LBUTTONUP:
      case WM_KEYDOWN:
      case WM_CHAR:
      case WM_SYSKEYDOWN:
      case WM_MOUSEWHEEL:
      case WM_THEMECHANGED:
      case WM_UPDATEUISTATE:
      case CB_SETCURSEL:
      case CB_SHOWDROPDOWN:
        // Selection-driven rebuilds are deferred until the native control
        // has returned to the settings message loop.
        if (IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
        break;
    }
    return result;
  }

  HWND Combo(const std::vector<std::wstring>& options, int selected,
             int x, int y, int w, bool enabled, std::function<void(int)> change) {
    HWND child = Control(page_hwnd_, L"COMBOBOX", L"",
        WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_HASSTRINGS |
        CBS_OWNERDRAWFIXED);
    if (!child) return nullptr;
    SendMessageW(child, CB_SETITEMHEIGHT, 0, Px(30));
    SendMessageW(child, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), Px(28));
    SetWindowSubclass(child, ComboProc, 1, reinterpret_cast<DWORD_PTR>(this));
    for (const auto& option : options)
      SendMessageW(child, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(option.c_str()));
    SendMessageW(child, CB_SETCURSEL, selected, 0);
    EnableWindow(child, enabled);
    combo_controls_.insert(child);
    actions_[child] = [change = std::move(change)](WORD code, HWND ctl) {
      InvalidateRect(ctl, nullptr, FALSE);
      if (code == CBN_SELCHANGE)
        change(static_cast<int>(SendMessageW(ctl, CB_GETCURSEL, 0, 0)));
    };
    Add(child, x, y, w, 240);  // Native combo height includes the popup.
    return child;
  }

  void ApplyAppearance() {
    high_contrast_ = weasel::ChromeHighContrast();
    const bool dark = !high_contrast_ && IsUserDarkMode() != FALSE;
    dark_palette_ = dark;
    palette_ = weasel::NativeSettingsPalette(dark, high_contrast_);
    HBRUSH canvas = CreateSolidBrush(palette_.canvas);
    HBRUSH surface = CreateSolidBrush(palette_.surface);
    if (canvas) {
      if (canvas_brush_) DeleteObject(canvas_brush_);
      canvas_brush_ = canvas;
    }
    if (surface) {
      if (surface_brush_) DeleteObject(surface_brush_);
      surface_brush_ = surface;
    }
    BOOL value = dark;
    // 20 is DWMWA_USE_IMMERSIVE_DARK_MODE on current Windows versions.
    if (FAILED(DwmSetWindowAttribute(hwnd_, 20, &value, sizeof(value))))
      DwmSetWindowAttribute(hwnd_, 19, &value, sizeof(value));
    // Optional per-window non-client colors (34/35/36); older systems simply
    // keep their native title bar. Never override an accessibility theme.
    constexpr COLORREF system_default = 0xffffffffu;
    const COLORREF caption = high_contrast_ ? system_default : palette_.header;
    const COLORREF caption_text = high_contrast_ ? system_default : palette_.heading;
    const COLORREF window_border = high_contrast_ ? system_default : palette_.menu_border;
    DwmSetWindowAttribute(hwnd_, 34, &window_border, sizeof(window_border));
    DwmSetWindowAttribute(hwnd_, 35, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd_, 36, &caption_text, sizeof(caption_text));
    if (model_progress_) {
      SendMessageW(model_progress_, PBM_SETBARCOLOR, 0, palette_.accent);
      SendMessageW(model_progress_, PBM_SETBKCOLOR, 0, palette_.border);
    }
    RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
  }

  void CreateControls() {
    ApplyAppearance();
    Fonts();
    tooltip_ = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
        WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
        CW_USEDEFAULT, CW_USEDEFAULT, hwnd_, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (tooltip_)
      SendMessageW(tooltip_, TTM_SETMAXTIPWIDTH, 0, Px(520));
    page_hwnd_ = CreateWindowExW(WS_EX_CONTROLPARENT, kPageClass, L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPCHILDREN,
        0, 0, 1, 1, hwnd_, nullptr, GetModuleHandleW(nullptr), this);
    for (size_t i = 0; i < nav_.size(); ++i) {
      Page target = nav_pages_[i];
      nav_[i] = Button(hwnd_, nav_titles_[i], ButtonKind::Navigation,
                       [this, target] {
                         if (target == Page::Dictionaries) ToggleDictionaryMenu();
                         else if (target == Page::Theme) ToggleThemeMenu();
                         else Navigate(target);
                       }, target);
      // Create the children directly after their parent in native tab order.
      if (target == Page::Theme) {
        theme_nav_[0] = Button(hwnd_, L"配色", ButtonKind::NavigationChild,
            [this] { Navigate(Page::Theme); }, Page::Theme, 0, Glyph::Palette);
        theme_nav_[1] = Button(hwnd_, L"候选样式", ButtonKind::NavigationChild,
            [this] { Navigate(Page::CandidateStyle); }, Page::CandidateStyle, 0, Glyph::Sliders);
      }
      if (target == Page::Dictionaries) {
        dictionary_nav_[0] = Button(hwnd_, L"词库导入", ButtonKind::NavigationChild,
            [this] { OpenDictionaryView(DictionaryView::Resources); },
            Page::Dictionaries, 0, Glyph::PackagePlus);
        dictionary_nav_[1] = Button(hwnd_, L"用户词管理", ButtonKind::NavigationChild,
            [this] { OpenDictionaryView(DictionaryView::UserWords); },
            Page::Dictionaries, 0, Glyph::Database);
      }
    }
    deploy_ = Button(hwnd_, L"部署", ButtonKind::Primary, [this] {
      if (page_ == Page::Schemas)
        SaveRuntime([this] { StartDeploy(Page::Schemas, SchemaDirty()); });
      else if (DiscardChanges())
        StartDeploy(page_, false);
    }, Page::Theme, 0, Glyph::Package);
    primary_ = Button(hwnd_, L"应用", ButtonKind::Primary, [this] { Primary(); },
                      Page::Theme, 0, Glyph::Check);
    cancel_ = Button(hwnd_, L"取消下载", ButtonKind::Normal, [this] { RequestModelCancel(); },
                     Page::Theme, 0, Glyph::Close);
    back_ = Button(hwnd_, L"上一步", ButtonKind::Normal, [this] {
      if (!wizard_ || busy_ || !DiscardChanges()) return;
      if (page_ == Page::Schemas) ChangePage(Page::Theme);
      else if (page_ == Page::Theme) ChangePage(Page::Prepare);
    }, Page::Theme, 0, Glyph::ArrowLeft);
    Layout();
  }

  void Layout() {
    if (!page_hwnd_) return;
    RECT area;
    GetClientRect(hwnd_, &area);
    const int w = Logical(area.right), h = Logical(area.bottom);
    Place(page_hwnd_, kNav, kHeader, w - kNav, (std::max)(1, h - kHeader - kFooter));
    // Height changes only require scrolling; defer rebuilding during a resize
    // gesture or a core operation, then restore the focused control.
    if (busy_ || sizing_ || PageWidth() == built_width_) {
      ScrollTo(scroll_);
      UpdateChrome();
    } else {
      RebuildLayout();
    }
    InvalidateRect(hwnd_, nullptr, TRUE);
  }

  int PageWidth() const {
    RECT rect{};
    GetClientRect(page_hwnd_, &rect);
    return (std::max)(300, Logical(rect.right) - 2 * kMargin - 8);
  }

  void EnsureFocusVisible(HWND focus) {
    for (const auto& child : children_) {
      if (focus != child.window && !IsChild(child.window, focus)) continue;
      RECT rect{};
      GetClientRect(page_hwnd_, &rect);
      RECT control{};
      GetClientRect(child.window, &control);
      const int bottom = child.y + Logical(control.bottom);
      const int view = Logical(rect.bottom);
      if (child.y < scroll_)
        ScrollTo(child.y);
      else if (bottom > scroll_ + view)
        ScrollTo((std::min)(child.y, bottom - view));
      break;
    }
  }

  void RebuildLayout() {
    HWND focus = GetFocus();
    size_t index = children_.size();
    for (size_t i = 0; i < children_.size(); ++i)
      if (children_[i].window == focus) { index = i; break; }
    const bool restore = index < children_.size();
    BuildPage();
    if (restore && index < children_.size() && IsWindowEnabled(children_[index].window)) {
      SetFocus(children_[index].window);
      EnsureFocusVisible(children_[index].window);
    }
  }

  void ClearPage() {
    KillTimer(hwnd_, kUserDictionaryRefreshTimer);
    dictionary_combo_ = nullptr;
    dictionary_buttons_.clear();
    app_search_ = app_list_ = app_detail_ = app_path_ = app_custom_name_ =
        app_custom_state_ = app_custom_list_ = app_custom_add_ = app_custom_remove_ = nullptr;
    app_custom_keys_.clear();
    app_option_controls_.clear();
    runtime_summary_buttons_.clear();
    font_preview_hwnd_ = nullptr;
    font_summary_ = {};
    font_available_ = font_ordered_ = font_repair_ = nullptr;
    combo_controls_.clear();
    for (const auto& child : children_) {
      RemoveTip(child.window);
      actions_.erase(child.window);
      buttons_.erase(child.window);
      runtime_controls_.erase(child.window);
      DestroyWindow(child.window);
    }
    children_.clear();
    card_controls_.clear();
    cards_.clear();
    rules_.clear();
    page_icons_.clear();
    in_card_ = false;
    hot_ = nullptr;
    progress_ = nullptr;
    stage_label_ = nullptr;
    model_progress_ = nullptr;
    model_label_ = nullptr;
  }

  void ScrollTo(int position) {
    RECT r;
    GetClientRect(page_hwnd_, &r);
    int view = Logical(r.bottom);
    scroll_ = (std::max)(0, (std::min)(position, (std::max)(0, content_height_ - view)));
    SCROLLINFO si = {sizeof(si), SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL};
    si.nMin = 0;
    si.nMax = (std::max)(0, content_height_ - 1);
    si.nPage = static_cast<UINT>((std::max)(1, view));
    si.nPos = scroll_;
    SetScrollInfo(page_hwnd_, SB_VERT, &si, TRUE);
    HDWP batch = children_.empty() ? nullptr : BeginDeferWindowPos(static_cast<int>(children_.size()));
    for (const auto& child : children_) {
      if (!batch) break;
      batch = DeferWindowPos(batch, child.window, nullptr, Px(child.x), Px(child.y - scroll_),
                            Px((std::max)(1, child.w)), Px(child.h),
                            SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (!batch || !EndDeferWindowPos(batch))
      for (const auto& child : children_)
        Place(child.window, child.x, child.y - scroll_, child.w, child.h);
    InvalidateRect(page_hwnd_, nullptr, FALSE);
  }

  void DeferPageRebuild() {
    if (page_rebuild_pending_) return;
    page_rebuild_pending_ = true;
    // Wake GetMessage even when the notification came from SendMessage on
    // another thread. The wake handler itself must never destroy controls.
    PostMessageW(hwnd_, kPageRebuildWake, 0, 0);
  }

  void FlushDeferredPageRebuild() {
    if (!page_rebuild_pending_ || combo_change_depth_ ||
        !IsWindow(hwnd_) || !IsWindow(page_hwnd_)) return;
    // Arrow navigation can emit several CBN_SELCHANGE notifications while
    // the list is open. Keep it alive until its selection is committed/closed.
    for (HWND combo : combo_controls_)
      if (SendMessageW(combo, CB_GETDROPPEDSTATE, 0, 0)) return;
    RebuildLayout();
  }

  void BuildPage() {
    if (!page_hwnd_) return;
    if (combo_change_depth_) {
      DeferPageRebuild();
      return;
    }
    page_rebuild_pending_ = false;
    const int old_scroll = scroll_;
    SendMessageW(page_hwnd_, WM_SETREDRAW, FALSE, 0);
    ClearPage();
    int width = PageWidth();
    built_width_ = width;
    int y = 24;
    switch (page_) {
      case Page::Prepare:
      case Page::Schemas: BuildSchemas(width, y); break;
      case Page::Deploy: BuildDeploy(width, y); break;
      case Page::Theme: BuildThemes(width, y); break;
      case Page::CandidateStyle: BuildCandidateStyle(width, y); break;
      case Page::General: BuildGeneral(width, y); break;
      case Page::Applications: BuildApplications(width, y); break;
      case Page::Dictionaries: BuildDictionaries(width, y); break;
      case Page::WanxiangUpdate: BuildWanxiangUpdate(width, y); break;
      case Page::Data: BuildData(width, y); break;
      case Page::About: BuildAbout(width, y); break;
    }
    content_height_ = y + 24;
    ScrollTo(old_scroll);
    EnableWindow(page_hwnd_, !busy_ || page_ == Page::Deploy || runtime_saving_);
    SendMessageW(page_hwnd_, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(page_hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    UpdateChrome();
    if (page_ == Page::WanxiangUpdate && model_phase_.load() != ModelPhase::Idle)
      UpdateDownloadUi();
  }

  void Heading(const std::wstring& heading, const std::wstring& subtitle, int width, int& y) {
    const Glyph icon = page_ == Page::Dictionaries
        ? dictionary_view_ == DictionaryView::UserWords ? Glyph::Database :
          dictionary_view_ == DictionaryView::Library ? Glyph::Layers : Glyph::PackagePlus
        : PageGlyph(page_);
    IconLabel(icon, heading, kMargin, y, width, 32, true);
    y += 38;
    if (!subtitle.empty()) {
      Label(subtitle, kMargin, y, width, 36, false, true);
      y += 44;
    }
  }

  void LayoutNavigation(int height) {
    const bool expanded = !wizard_ && dictionary_expanded_;
    const bool theme_expanded = !wizard_ && theme_expanded_;
    const int count = wizard_ ? 4 : static_cast<int>(nav_.size() +
        (expanded ? dictionary_nav_.size() : 0) + (theme_expanded ? theme_nav_.size() : 0));
    const int step = (std::clamp)((height - kHeader - kFooter - 18) / count, 24, 44);
    int y = kHeader + 9;
    dictionary_branch_ = {};
    theme_branch_ = {};
    for (size_t i = 0; i < nav_.size(); ++i) {
      if (wizard_ && i >= 4) break;
      Place(nav_[i], 12, y, kNav - 24, step - 4);
      y += step;
      if (nav_pages_[i] == Page::Theme && theme_expanded) {
        theme_branch_ = RECT{25, y + 2, 26, y + step * 2 - 6};
        for (HWND child : theme_nav_) {
          Place(child, 34, y, kNav - 46, step - 4);
          y += step;
        }
      }
      if (nav_pages_[i] == Page::Dictionaries && expanded) {
        // The green branch is painted on the sidebar, not inside buttons.
        dictionary_branch_ = RECT{25, y + 2, 26, y + step * 2 - 6};
        for (HWND child : dictionary_nav_) {
          Place(child, 34, y, kNav - 46, step - 4);
          y += step;
        }
      }
    }
  }

  void UpdateChrome() {
    // Reserve the wider primary slot throughout the guide, so the longer
    // action label fits without moving buttons between steps. Revert to the
    // regular footer geometry when Finish switches out of wizard mode.
    RECT footer_area{};
    GetClientRect(hwnd_, &footer_area);
    const int w = Logical(footer_area.right), h = Logical(footer_area.bottom);
    const int primary_width = wizard_ ? 176 : 108;
    Place(deploy_, w - 216, h - 49, 82, 34);
    Place(cancel_, w - 332 - (wizard_ ? 78 : 0), h - 49, 108, 34);
    Place(primary_, w - 18 - primary_width, h - 49, primary_width, 34);
    Place(back_, w - 18 - primary_width - 98, h - 49, 90, 34);

    static constexpr std::array<Page, 4> steps = {
        Page::Prepare, Page::Deploy, Page::Theme, Page::Schemas};
    static constexpr std::array<const wchar_t*, 4> step_names = {
        L"1  准备方案", L"2  部署", L"3  主题", L"4  输入方式"};
    for (size_t i = 0; i < nav_.size(); ++i) {
      const bool show = !wizard_ || i < steps.size();
      if (show) {
        SetWindowTextW(nav_[i], wizard_ ? step_names[i] : nav_titles_[i]);
        buttons_[nav_[i]].page = wizard_ ? steps[i] : nav_pages_[i];
      }
      ShowWindow(nav_[i], show ? SW_SHOW : SW_HIDE);
      EnableWindow(nav_[i], !busy_ && !wizard_ && CanNavigate(nav_pages_[i]));
      InvalidateRect(nav_[i], nullptr, TRUE);
    }
    const bool show_theme_children = !wizard_ && theme_expanded_;
    for (HWND child : theme_nav_) {
      ShowWindow(child, show_theme_children ? SW_SHOW : SW_HIDE);
      EnableWindow(child, show_theme_children && !busy_ && ready_);
      InvalidateRect(child, nullptr, TRUE);
    }
    const bool show_children = !wizard_ && dictionary_expanded_;
    for (HWND child : dictionary_nav_) {
      ShowWindow(child, show_children ? SW_SHOW : SW_HIDE);
      EnableWindow(child, show_children && !busy_ && ready_);
      InvalidateRect(child, nullptr, TRUE);
    }
    LayoutNavigation(h);
    const bool normal = !wizard_ && page_ != Page::Deploy;
    const bool can_deploy = normal && (ready_ || page_ == Page::Schemas);
    ShowWindow(deploy_, can_deploy ? SW_SHOW : SW_HIDE);
    const bool show_back = wizard_ && (page_ == Page::Theme || page_ == Page::Schemas);
    ShowWindow(back_, show_back ? SW_SHOW : SW_HIDE);
    EnableWindow(back_, show_back && !busy_);
    EnableWindow(deploy_, can_deploy && !busy_ &&
                             (page_ != Page::Schemas || !selected_.empty()));
    std::wstring primary = L"应用";
    bool enabled = !busy_;
    if (page_ == Page::Prepare) {
      primary = DeploymentRequired() ? L"开始部署（下一步）" : L"下一步";
      enabled = enabled && !selected_.empty();
    } else if (page_ == Page::Deploy) {
      primary = busy_ ? L"部署中…" : L"重试部署";
    } else if (wizard_) {
      primary = page_ == Page::Schemas ? (SchemaDirty() ? L"部署" : L"完成") : L"下一步";
      if (page_ == Page::Schemas) enabled = enabled && !selected_.empty();
    } else {
      enabled = enabled && CanApplyCurrentPage() && CurrentDirty() &&
                (page_ != Page::Schemas || !selected_.empty()) &&
                (!IsPersonalSettingsPage(page_) || GeneralValid());
    }
    auto& primary_info = buttons_[primary_];
    primary_info.icon = page_ == Page::Deploy ? (busy_ ? Glyph::None : Glyph::Refresh) :
        page_ == Page::Prepare && DeploymentRequired() ? Glyph::Package :
        wizard_ && page_ != Page::Schemas ? Glyph::ArrowRight :
        wizard_ && page_ == Page::Schemas && SchemaDirty() ? Glyph::Package : Glyph::Check;
    SetWindowTextW(primary_, primary.c_str());
    // Preserve the rightmost Apply slot even on action-only pages.
    // The button is disabled rather than hidden when nothing can be applied.
    ShowWindow(primary_, SW_SHOW);
    EnableWindow(primary_, enabled);
    const auto phase = model_phase_.load();
    shown_model_phase_ = phase;
    const bool show_cancel = (wizard_ || page_ == Page::WanxiangUpdate) &&
        (phase == ModelPhase::Downloading || phase == ModelPhase::Cancelling || phase == ModelPhase::Ready);
    ShowWindow(cancel_, show_cancel ? SW_SHOW : SW_HIDE);
    EnableWindow(cancel_, show_cancel && (phase == ModelPhase::Downloading || phase == ModelPhase::Ready));
    SetWindowTextW(cancel_, phase == ModelPhase::Cancelling ? L"正在取消…" : L"停止下载");
    if (normal) {
      // Keep the deployment action in the same footer slot on every page.
      buttons_[deploy_].kind = CurrentDirty() ? ButtonKind::Normal : ButtonKind::Primary;
      InvalidateRect(deploy_, nullptr, TRUE);
    }
    InvalidateRect(primary_, nullptr, TRUE);
    InvalidateRect(hwnd_, nullptr, TRUE);
  }

  void RememberPageScroll() {
    if (page_ == Page::Deploy) return;
    scroll_positions_[page_] = scroll_;
    if (page_ == Page::Dictionaries)
      dictionary_scroll_[dictionary_view_] = scroll_;
  }

  void SetDictionaryExpanded(bool expanded) {
    if (dictionary_expanded_ == expanded) return;
    dictionary_expanded_ = expanded;
    const DWORD value = expanded ? 1 : 0;
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Wanxiang\\IME",
                    L"SettingsDictionaryExpanded", REG_DWORD, &value, sizeof(value));
  }

  void ChangePage(Page page, std::optional<DictionaryView> dictionary = std::nullopt) {
    RememberPageScroll();
    if (wizard_ && page == Page::Schemas && page_ != Page::Schemas) {
      // Expose the selected schemas' real runtime controls without requiring
      // a new user to discover the disclosure arrows first.
      for (const auto& id : selected_)
        if (std::any_of(compiled_.begin(), compiled_.end(),
                        [&](const auto& schema) { return schema.id == id; }))
          expanded_schemas_.insert(id);
      scroll_positions_[page] = 0;
    }
    page_ = page;
    scroll_ = page == Page::Deploy ? 0 : scroll_positions_[page];
    if (page == Page::Applications) LoadAppRules();
    if (page == Page::Theme || page == Page::CandidateStyle) theme_expanded_ = true;
    if (IsPersonalSettingsPage(page)) LoadGeneralSettings();
    if (page == Page::Dictionaries) {
      if (dictionary) {
        dictionary_view_ = *dictionary;
        SetDictionaryExpanded(true);
      }
      if (dictionary_view_ != DictionaryView::Library) attach_target_.reset();
      if (dictionary_view_ == DictionaryView::UserWords) LoadDictionaries();
      scroll_ = dictionary_scroll_[dictionary_view_];
    }
    BuildPage();
    if (page == Page::Applications && !busy_) ScanApplications();
    if (page == Page::Dictionaries && dictionary_view_ != DictionaryView::UserWords &&
        !resource_loaded_ && !busy_)
      ReloadResourceCatalog(false);
  }

  Page NormalEntryPage(bool dictionary) const {
    // Missing/outdated compiled resources are repaired in the ordinary
    // input-scheme page; there is no implicit four-step onboarding.
    if (!ready_ || deployment_pending_) return Page::Schemas;
    return dictionary ? Page::Dictionaries : Page::Theme;
  }

  static bool IsPersonalSettingsPage(Page page) {
    return page == Page::General || page == Page::CandidateStyle;
  }
  void ToggleThemeMenu() {
    if (busy_ || wizard_ || !ready_) return;
    if (page_ != Page::Theme && page_ != Page::CandidateStyle) {
      Navigate(Page::Theme);
      return;
    }
    theme_expanded_ = !theme_expanded_;
    UpdateChrome();
  }

  bool CanNavigate(Page page) const {
    return ready_ || page == Page::Schemas || page == Page::Data || page == Page::About ||
           page == Page::WanxiangUpdate;
  }

  void Navigate(Page page) {
    if (busy_ || wizard_ || !CanNavigate(page) || page == page_)
      return;
    if (DiscardChanges())
      ChangePage(page);
  }

  void SetStatus(std::wstring message, StatusKind kind) {
    status_ = std::move(message);
    status_kind_ = kind;
  }

  bool DeploymentRequired() const {
    return !ready_ || deployment_pending_ || SchemaDirty();
  }

  void FinishOnboarding() {
    if (DeploymentRequired() || RuntimeDirty() || ThemeDirty()) {
      SetStatus(L"请先完成部署并保存当前设置", StatusKind::Error);
      UpdateChrome();
      return;
    }
    // Only the final user action records completion, not a successful deploy.
    if (InstallGeneration() != install_generation_ ||
        !RecordOnboarding(install_generation_)) {
      SetStatus(L"无法记录设置引导完成状态，请重试", StatusKind::Error);
      UpdateChrome();
      return;
    }
    wizard_ = false;
    // Invalidate shell icon caches in the actual desktop user's session.
    // This does not claim to unload any resident text-service binary.
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    weasel::NotifyFrontendAppearance(WEASEL_IPC_WINDOW);
    SetStatus(L"设置引导已完成", StatusKind::Success);
    // Retain the same window and the user's current input scheme page.
    BuildPage();
  }

  bool ThemeDirty() const { return themes_selected_ != themes_original_; }
  bool SchemaDirty() const { return selected_ != original_selection_; }
  bool RuntimeDirty() const {
    for (const auto& schema : runtime_)
      for (const auto& group : schema.second.groups)
        if (group.Dirty()) return true;
    return false;
  }
  bool AppRulesDirty() const { return app_rules_loaded_ && app_draft_ != app_original_; }
  bool CanApplyCurrentPage() const {
    return page_ == Page::Theme || page_ == Page::Schemas ||
           page_ == Page::Applications || IsPersonalSettingsPage(page_);
  }
  bool CurrentDirty() const {
    if (page_ == Page::Applications) return AppRulesDirty();
    if (IsPersonalSettingsPage(page_)) return GeneralDirty();
    if (page_ == Page::Theme) return ThemeDirty();
    if (page_ == Page::Schemas) return SchemaDirty() || RuntimeDirty();
    if (page_ == Page::Prepare) return SchemaDirty();
    return false;
  }
  bool DiscardChanges() {
    if (!CurrentDirty())
      return true;
    if (MessageBoxW(hwnd_, L"此页有未应用的设置，是否放弃这些修改？",
                    L"万象拼音", MB_YESNO | MB_ICONQUESTION) != IDYES)
      return false;
    if (page_ == Page::Theme) themes_selected_ = themes_original_;
    if (page_ == Page::Applications) app_draft_ = app_original_;
    if (IsPersonalSettingsPage(page_)) ResetGeneralDraft();
    if (page_ == Page::Schemas || page_ == Page::Prepare) selected_ = original_selection_;
    if (page_ == Page::Schemas)
      for (auto& schema : runtime_)
        for (auto& group : schema.second.groups)
          for (auto& value : group.values) value.selected = value.original;
    return true;
  }

  void LoadSchemas() {
    schemas_.clear();
    selected_.clear();
    auto* api = Levers();
    if (!api) return;
    SwitcherOwner settings(api);
    if (!settings.ptr) return;
    // The source list is available even before the first compilation.
    api->load_settings(settings.Custom());
    RimeSchemaList available = {}, selected = {};
    api->get_available_schema_list(settings.ptr, &available);
    api->get_selected_schema_list(settings.ptr, &selected);
    for (size_t i = 0; i < available.size; ++i) {
      const auto& item = available.list[i];
      if (item.schema_id && item.name)
        schemas_.push_back({item.schema_id, u8tow(item.name)});
    }
    for (size_t i = 0; i < selected.size; ++i) {
      const auto& item = selected.list[i];
      if (item.schema_id && std::any_of(schemas_.begin(), schemas_.end(),
          [&](const auto& schema) { return schema.id == item.schema_id; }))
        selected_.emplace_back(item.schema_id);
    }
    api->schema_list_destroy(&available);
    api->schema_list_destroy(&selected);
    original_selection_ = selected_;
    if (selected_.empty() && !ready_) {
      auto builtin = std::find_if(schemas_.begin(), schemas_.end(),
                                  [](const auto& s) { return s.id == "wanxiang"; });
      if (builtin != schemas_.end()) selected_.push_back(builtin->id);
    }
    compiled_ = ready_ ? CompiledSchemas() : std::vector<SchemaChoice>{};
    if (ready_ && selected_.empty()) {
      for (const auto& schema : compiled_)
        selected_.push_back(schema.id);
      original_selection_ = selected_;
    }
    for (auto it = expanded_schemas_.begin(); it != expanded_schemas_.end();) {
      if (std::none_of(compiled_.begin(), compiled_.end(), [&](const auto& schema) {
            return schema.id == *it;
          }))
        it = expanded_schemas_.erase(it);
      else
        ++it;
    }
  }

  void BuildSchemas(int width, int& y) {
    Heading(page_ == Page::Prepare ? L"准备输入方案" :
            wizard_ ? L"设置输入方式" : L"输入方案",
        page_ == Page::Prepare
            ? (DeploymentRequired()
                   ? L"至少勾选一个输入方案，也可导入其他方案。点击右下角「开始部署（下一步）」，部署成功后自动进入主题设置。"
                   : L"当前方案已部署。可调整启用方案，或点击「下一步」进入主题设置。")
            : wizard_
                ? L"为已启用的方案选择输入类型（全拼、双拼等）、辅助码与模糊音。确认后点击完成。"
                : deployment_pending_
                    ? L"当前方案需要部署。可选择启用的方案，点击「部署」恢复输入服务。"
                    : L"勾选启用的方案，展开各方案设置输入类型、辅助码等。仅方案列表变更需要部署。",
        width, y);
    int x = kMargin;
    const bool builtin = std::any_of(schemas_.begin(), schemas_.end(),
                                     [](const auto& s) { return s.id == "wanxiang"; });
    auto default_button = IconButton(Glyph::Package, L"使用内置万象", x, y, 142, 34, [this] {
      selected_ = {"wanxiang"};
      BuildPage();
    });
    EnableWindow(default_button, builtin);
    IconButton(Glyph::FolderOpen, L"导入方案文件夹", x + 152, y, 148, 34, [this] { Import(); });
    const bool compact = width < 404;
    if (compact) y += 44;
    IconButton(Glyph::Refresh, L"刷新列表", compact ? x : x + 310, y, 94, 34, [this] {
      auto previous = selected_;
      LoadSchemas();
      selected_.clear();
      for (const auto& id : previous)
        if (std::any_of(schemas_.begin(), schemas_.end(),
            [&](const auto& schema) { return schema.id == id; }))
          selected_.push_back(id);
      BuildPage();
    });
    y += 50;
    if (schemas_.empty()) {
      Label(L"未检测到可用方案，请导入包含 .schema.yaml 的文件夹。",
            x, y, width, 48);
      y += 58;
      return;
    }
    auto ordered = schemas_;
    std::stable_sort(ordered.begin(), ordered.end(), [&](const auto& a, const auto& b) {
      auto ai = std::find(selected_.begin(), selected_.end(), a.id);
      auto bi = std::find(selected_.begin(), selected_.end(), b.id);
      return ai < bi;
    });
    for (const auto& schema : ordered) {
      const int top = y;
      in_card_ = true;
      y += 12;
      const bool checked = Contains(selected_, schema.id);
      const bool deployed = std::any_of(compiled_.begin(), compiled_.end(),
          [&](const auto& item) { return item.id == schema.id; });
      // Reuse the deployed runtime cache; do not reopen configs for a
      // collapsed card. Unsupported schemes have no invented settings.
      const auto cached = runtime_.find(schema.id);
      const auto* runtime = page_ == Page::Schemas && checked && deployed &&
                            cached != runtime_.end() ? &cached->second : nullptr;
      const bool expandable = runtime && (!runtime->loaded || !runtime->groups.empty());
      const bool expanded = expandable && expanded_schemas_.count(schema.id) != 0;
      const auto summary = runtime ? settings_summary::InputType(*runtime)
                                   : settings_summary::InputSummary{};
      const int right = x + width - 12;
      const int status_right = right;
      Checkbox(schema.name, x + 12, y, (std::max)(80, status_right - x - 116),
               checked, true, [this, id = schema.id](bool value) {
        auto found = std::find(selected_.begin(), selected_.end(), id);
        if (value && found == selected_.end()) selected_.push_back(id);
        else if (!value && found != selected_.end()) selected_.erase(found);
        BuildPage();
      });
      if (checked && !selected_.empty() && selected_.front() == schema.id) {
        Label(L"首选方案", status_right - 84, y + 6, 84, 24, false, true, true);
      } else if (checked) {
        IconButton(Glyph::Star, L"设为首选", status_right - 100, y, 100, 30, [this, id = schema.id] {
          selected_.erase(std::remove(selected_.begin(), selected_.end(), id), selected_.end());
          selected_.insert(selected_.begin(), id);
          BuildPage();
        });
      }
      // Reuse the existing secondary line: scheme ID on the left, one
      // input-type capsule and a discoverable expansion link on the right.
      int detail_right = right;
      if (expandable) {
        const auto toggle = [this, id = schema.id] {
          if (!expanded_schemas_.erase(id)) expanded_schemas_.insert(id);
          BuildPage();
        };
        constexpr int link_width = 100;
        PageButton(expanded ? L"收起设置" : L"更多设置", right - link_width,
                   y + 29, link_width, 25, toggle, ButtonKind::Disclosure);
        detail_right -= link_width + 8;
        if (!summary.label.empty()) {
          const int chip_width = (std::min)(170, (std::max)(48, detail_right - (x + 40) - 72));
          HWND chip = PageButton(summary.label, detail_right - chip_width, y + 29,
                                 chip_width, 25, toggle, ButtonKind::RuntimeSummary);
          if (chip) {
            runtime_summary_buttons_[chip] = schema.id;
            SetTip(chip, L"输入类型：" + summary.label + L" · 点击展开或收起设置");
          }
          detail_right -= chip_width + 8;
        }
      }
      Label(u8tow(schema.id), x + 40, y + 31,
            (std::max)(1, detail_right - (x + 40)), 22, false, true);
      y += 54;
      if (page_ == Page::Schemas && checked && !deployed) {
        Label(L"部署后可设置此方案的运行时选项。", x + 40, y, width - 64, 28, false, true);
        y += 32;
      }
      if (expanded) {
        Rule(x + 14, y, width - 28);
        y += 14;
        BuildRuntime(schema.id, x + 20, width - 40, y);
        Label(L"运行时设置即时生效，无需重新部署", x + 20, y, width - 40, 24, false, true);
        y += 28;
      }
      in_card_ = false;
      y += 10;
      cards_.push_back({x, top, x + width, y});
      y += 12;
    }
  }

  void Import() {
    const auto folder = PickPath(hwnd_, true);
    if (folder.empty()) return;
    std::set<std::string> before;
    for (const auto& s : schemas_) before.insert(s.id);
    auto previous = selected_;
    RunJob(L"正在导入方案资源…", [this, folder] {
      return configurator_.WithMaintenance([&] {
        return ImportSchemeFolder(fs::path(folder), WeaselUserDataPath()) ? 0 : 1;
      });
    }, [this, before, previous](bool ok) {
      LoadSchemas();
      std::vector<std::string> added;
      for (const auto& s : schemas_)
        if (!before.count(s.id)) added.push_back(s.id);
      if (ok && wizard_ && !added.empty())
        selected_ = added.size() == 1 ? added : std::vector<std::string>{};
      else {
        selected_.clear();
        for (const auto& id : previous)
          if (std::any_of(schemas_.begin(), schemas_.end(),
              [&](const auto& s) { return s.id == id; }))
            selected_.push_back(id);
      }
      SetStatus(ok ? L"导入完成；同名资源未覆盖，请勾选所需方案"
                   : L"导入未完成，请核对源文件夹与用户目录",
                ok ? StatusKind::Success : StatusKind::Error);
      BuildPage();
    });
  }

  static const wchar_t* StageLabel(DeploymentStage stage) {
    switch (stage) {
      case DeploymentStage::Preparing: return L"正在准备部署环境…";
      case DeploymentStage::Compiling: return L"正在编译方案、词库和资源…";
      case DeploymentStage::Frontend: return L"正在部署前端配置…";
      case DeploymentStage::Resuming: return L"正在恢复输入服务…";
    }
    return L"正在部署…";
  }

  void BuildDeploy(int width, int& y) {
    Heading(busy_ ? L"正在准备输入环境" : L"部署未完成",
            busy_ ? (wizard_ ? L"部署成功后，自动进入下一阶段。"
                              : L"部署完成后返回设置页面。")
                  : L"请检查日志或返回方案选择，修正问题后重试。", width, y);
    y += 48;
    stage_label_ = Control(page_hwnd_, L"STATIC",
        busy_ ? StageLabel(stage_) : L"未能成功完成方案与前端配置部署。",
        SS_CENTER | SS_NOPREFIX, 0, font_);
    Add(stage_label_, kMargin, y, width, 30);
    y += 40;
    if (busy_) {
      progress_ = Control(page_hwnd_, PROGRESS_CLASSW, L"", PBS_MARQUEE);
      Add(progress_, kMargin + 12, y, width - 24, 10);
      SendMessageW(progress_, PBM_SETMARQUEE, TRUE, 32);
      y += 48;
      Label(L"请勿关闭设置窗口，正在等待真实部署结果。", kMargin, y, width, 36, false, true);
      y += 46;
    } else {
      RimeDeploymentResult result = {};
      if (RIME_API_AVAILABLE(Rime(), get_deployment_result) &&
          RIME_API_AVAILABLE(Rime(), free_deployment_result) &&
          Rime()->get_deployment_result(&result)) {
        for (size_t i = 0; i < result.failed_schemas.size; ++i) {
          Label(L"未成功部署：" + u8tow(result.failed_schemas.list[i]),
                kMargin, y, width, 28);
          y += 32;
        }
        Rime()->free_deployment_result(&result);
      }
      IconButton(Glyph::ArrowLeft, L"返回方案选择", kMargin, y, 138, 34, [this] {
        ChangePage(wizard_ ? Page::Prepare : Page::Schemas);
      });
      IconButton(Glyph::File, L"查看日志", kMargin + 148, y, 100, 34, [] {
        ShellExecuteW(nullptr, L"open", WeaselLogPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      });
      y += 50;
    }
  }

  bool RequestBackgroundMaintenance(weasel::MaintenanceKind kind, bool startup = false) {
    // The wizard is not an engine lifecycle state. Use persisted choices,
    // not the user's unconfirmed selections. Never raise or navigate the GUI.
    const HWND popup = GetLastActivePopup(hwnd_);
    if (!weasel::ValidMaintenanceKind(kind) || weasel::MaintenanceOperationActive() ||
        busy_ || !IsWindowEnabled(hwnd_) ||
        (popup && popup != hwnd_ && IsWindowVisible(popup))) {
      if (!startup) RecordMaintenanceEvent("Background maintenance refused: settings owner busy.");
      return false;
    }
    if (kind == weasel::MaintenanceKind::Sync) {
      if (!ready_ || WanxiangDeploymentPending()) {
        RecordMaintenanceEvent("Synchronization refused: workspace deployment pending.");
        SetStatus(L"方案尚未部署，部署完成后可同步", StatusKind::Error);
        UpdateChrome();
        return false;
      }
      return Sync();
    }
    // A pending installation must recover even on the first wizard page.
    // Do not discard or commit a draft as a side effect of automatic deploy.
    const bool pending = WanxiangDeploymentPending();
    if (startup && !pending) return false;
    if ((SchemaDirty() && !pending) || ThemeDirty() || RuntimeDirty() || AppRulesDirty() || GeneralDirty()) {
      if (!startup) RecordMaintenanceEvent("Background deploy refused: unsaved settings.");
      return false;
    }
    const bool draft = SchemaDirty();
    const auto draft_selection = selected_;
    background_deploy_ = true;
    auto catalog = std::make_shared<resource_imports::Catalog>();
    const auto revision = configurator_.WorkspaceRevision();
    RunJob(L"正在后台部署…", [this, catalog, revision] {
      const int result = configurator_.UpdateWorkspace();
      if (revision != configurator_.WorkspaceRevision() && !WanxiangDeploymentPending())
        *catalog = resource_imports::ReadCatalog();
      return result;
    }, [this, draft, draft_selection, catalog, revision](bool ok) {
      background_deploy_ = false;
      ready_ = !WanxiangDeploymentPending() && WorkspaceReady();
      deployment_pending_ = !ready_ || WanxiangDeploymentPending();
      if (!deployment_pending_ && revision != configurator_.WorkspaceRevision()) {
        LoadSchemas();
        if (draft && !close_after_maintenance_) {
          selected_.clear();
          for (const auto& id : draft_selection)
            if (std::any_of(schemas_.begin(), schemas_.end(),
                            [&](const auto& s) { return s.id == id; }))
              selected_.push_back(id);
        }
        RefreshRuntime();
        LoadThemes();
        if (page_ == Page::Applications) LoadAppRules();
        if (IsPersonalSettingsPage(page_)) LoadGeneralSettings();
        resources_ = std::move(*catalog);
        resource_loaded_ = true;
        const auto partial_status = PartialDeploymentStatus();
        SetStatus(!ok ? L"编译已完成，但服务恢复失败，请查看日志" :
                  partial_status.empty() ? L"部署完成" : partial_status,
                  !ok ? StatusKind::Error : partial_status.empty()
                      ? StatusKind::Success : StatusKind::Info);
        if (page_ == Page::Dictionaries) LoadDictionaries();
      } else {
        if (!ready_) InvalidateDeploymentMetadata();
        SetStatus(L"部署失败，请查看日志后重试", StatusKind::Error);
      }
      BuildPage();
    });
    return true;
  }

  void StartDeploy(Page target, bool save_selection) {
    if (busy_ || weasel::MaintenanceOperationActive() ||
        (save_selection && selected_.empty()))
      return;
    deploy_target_ = target;
    deploy_save_selection_ = save_selection;
    const auto selection = selected_;
    const HWND hwnd = hwnd_;
    stage_ = DeploymentStage::Preparing;
    RememberPageScroll();
    page_ = Page::Deploy;
    scroll_ = 0;
    auto catalog = std::make_shared<resource_imports::Catalog>();
    const auto revision = configurator_.WorkspaceRevision();
    RunJob(L"正在部署…", [this, hwnd, selection, save_selection, catalog, revision] {
      const int result = configurator_.UpdateWorkspace(false,
          [hwnd](DeploymentStage stage) {
            PostMessageW(hwnd, kDeployStage, static_cast<WPARAM>(stage), 0);
          }, [selection, save_selection] {
            return !save_selection || SaveSchemaSelection(selection);
          });
      if (revision != configurator_.WorkspaceRevision() && !WanxiangDeploymentPending())
        *catalog = resource_imports::ReadCatalog();
      return result;
    }, [this, target, catalog, revision](bool ok) {
      ready_ = !WanxiangDeploymentPending() && WorkspaceReady();
      deployment_pending_ = !ready_ || WanxiangDeploymentPending();
      const bool changed = revision != configurator_.WorkspaceRevision();
      if (ready_ && changed) {
        LoadSchemas();
        RefreshRuntime();
        LoadThemes();
        resources_ = std::move(*catalog);
        resource_loaded_ = true;
      } else if (!ready_) {
        InvalidateDeploymentMetadata();
      }
      if (!ok || deployment_pending_) {
        // Keep the entry mode and retry controls on failure.
        SetStatus(ready_ && changed ? L"编译已完成，但服务恢复失败，请查看日志" :
                                     L"部署失败，请修正后重试", StatusKind::Error);
        BuildPage();
        return;
      }
      const auto partial_status = PartialDeploymentStatus();
      SetStatus(partial_status.empty() ? L"部署完成" : partial_status,
                partial_status.empty() ? StatusKind::Success : StatusKind::Info);
      ChangePage(target);
    });
    BuildPage();
  }

  struct AppOptionField {
    const char* key;
    const wchar_t* label;
    const wchar_t* first;
    const wchar_t* second;
    bool first_value;
  };
  static constexpr AppOptionField kCommonAppOptions[] = {
      {"ascii_mode", L"初始输入", L"中文", L"英文", false},
      {"ascii_punct", L"中标/英标", L"中标", L"英标", false},
      {"full_shape", L"全角/半角", L"全角", L"半角", true},
      {"inline_preedit", L"行内预编辑", L"开启", L"关闭", true},
      {"vim_mode", L"Vim 模式", L"开启", L"关闭", true}};

  static bool CommonAppOption(const std::string& key) {
    for (const auto& field : kCommonAppOptions)
      if (key == field.key) return true;
    return false;
  }
  static std::wstring ControlText(HWND control) {
    if (!control) return {};
    const int length = GetWindowTextLengthW(control);
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(control, text.data(), length + 1);
    text.resize(static_cast<size_t>(copied));
    return text;
  }
  static bool FirstAppOptionValue(const std::string& key) {
    for (const auto& field : kCommonAppOptions)
      if (key == field.key) return field.first_value;
    return true;
  }
  static int AppOptionIndex(const std::string& key, std::optional<bool> value) {
    return !value.has_value() ? 0 : *value == FirstAppOptionValue(key) ? 1 : 2;
  }
  std::string SelectedAppKey() const {
    return weasel::app_options::Key(wtou8(app_selected_));
  }
  bool HasSelectedApp() const {
    return app_rules_loaded_ && !app_selected_.empty() &&
           app_choices_.count(app_selected_) != 0;
  }
  void LoadAppRules() {
    app_rules_loaded_ = false;
    app_original_.clear();
    app_draft_.clear();
    try {
      const auto compiled = WeaselUserDataPath() / L"build" / L"weasel.yaml";
      if (!fs::is_regular_file(compiled)) return;
      const auto document = weasel::theme::Parse(weasel::theme::ReadThemeFile(compiled));
      app_original_ = weasel::app_options::ReadRules(document);
      app_draft_ = app_original_;
      app_rules_loaded_ = true;
    } catch (...) {}
  }
  void ScanApplications() {
    auto result = std::make_shared<weasel::app_discovery::Catalog>();
    RunJob(L"正在识别本机程序…", [result] {
      *result = weasel::app_discovery::Scan();
      return 0;
    }, [this, result](bool ok) {
      if (ok) app_discovered_ = std::move(*result);
      SetStatus(!app_rules_loaded_ ? L"无法读取应用规则，请重新部署" :
                ok ? L"已更新本机程序列表" : L"程序扫描失败，请重试",
                ok && app_rules_loaded_ ? StatusKind::Success : StatusKind::Error);
      FilterApplications();
      UpdateChrome();
    });
  }
  void PickApplication() {
    const auto path = PickPath(hwnd_, false, false, L"", L"*.exe", L"选择应用程序");
    if (path.empty()) return;
    const fs::path file(path);
    const auto exe = file.filename().wstring();
    if (!weasel::app_options::ValidApp(wtou8(exe))) {
      SetStatus(L"请选择 EXE 应用程序", StatusKind::Error);
      UpdateChrome();
      return;
    }
    weasel::app_discovery::Add(app_manual_, exe,
        weasel::app_discovery::FileDescription(file), path, false, false, false);
    app_selected_ = weasel::app_discovery::Fold(exe);
    app_query_.clear();
    if (app_search_) SetWindowTextW(app_search_, L"");
    FilterApplications();
  }
  void FilterApplications() {
    if (!app_list_) return;
    namespace discovery = weasel::app_discovery;
    app_choices_ = app_discovered_;
    discovery::Merge(app_choices_, app_manual_);
    // A saved rule remains editable even when its program is not installed or running.
    for (const auto* rules : {&app_original_, &app_draft_})
      for (const auto& rule : *rules) {
        const auto exe = u8tow(rule.first);
        if (!app_choices_.count(discovery::Fold(exe)))
          discovery::Add(app_choices_, exe, exe, L"", false, false, false);
      }
    const auto configured = [&](const std::wstring& key) {
      return app_draft_.count(weasel::app_options::Key(wtou8(key))) != 0;
    };
    app_visible_.clear();
    for (const auto& item : app_choices_)
      if (discovery::Matches(item.second, app_query_)) app_visible_.push_back(item.first);
    std::stable_sort(app_visible_.begin(), app_visible_.end(), [&](const auto& a, const auto& b) {
      const auto& x = app_choices_.at(a);
      const auto& y = app_choices_.at(b);
      const int xr = configured(a) ? 0 : x.visible ? 1 : x.running ? 2 : 3;
      const int yr = configured(b) ? 0 : y.visible ? 1 : y.running ? 2 : 3;
      if (xr != yr) return xr < yr;
      const auto xn = discovery::Fold(x.name), yn = discovery::Fold(y.name);
      return xn == yn ? a < b : xn < yn;
    });
    updating_apps_ = true;
    SendMessageW(app_list_, WM_SETREDRAW, FALSE, 0);
    SendMessageW(app_list_, LB_RESETCONTENT, 0, 0);
    int selected = -1;
    for (size_t i = 0; i < app_visible_.size(); ++i) {
      const auto& key = app_visible_[i];
      const auto& app = app_choices_.at(key);
      std::wstring label = app.name;
      if (discovery::Fold(app.name) != discovery::Fold(app.exe)) label += L"  ·  " + app.exe;
      label += configured(key) ? L"  [已设置]" :
          app.visible ? L"  [运行中]" : app.running ? L"  [后台进程]" :
          app.installed ? L"  [开始菜单]" : L"";
      SendMessageW(app_list_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
      if (key == app_selected_) selected = static_cast<int>(i);
    }
    // A search/refresh must not silently retarget the editor to the first
    // result. Keep an explicit selection only while it is still visible.
    const auto previous = app_selected_;
    app_selected_ = selected < 0 ? std::wstring() : app_visible_[selected];
    SendMessageW(app_list_, LB_SETCURSEL, selected, 0);
    SendMessageW(app_list_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(app_list_, nullptr, TRUE);
    updating_apps_ = false;
    UpdateAppDetails(previous != app_selected_);
  }
  void UpdateCustomAppOption() {
    if (!app_custom_state_ || !app_custom_add_ || !app_custom_remove_) return;
    const auto option = wtou8(ControlText(app_custom_name_));
    const bool enabled = HasSelectedApp() && weasel::app_options::ValidOption(option) &&
                         !CommonAppOption(option);
    const auto current = enabled ? weasel::app_options::Get(app_draft_, SelectedAppKey(), option)
                                 : std::nullopt;
    EnableWindow(app_custom_state_, enabled);
    SendMessageW(app_custom_state_, CB_SETCURSEL, current.value_or(true) ? 0 : 1, 0);
    EnableWindow(app_custom_add_, enabled);
    EnableWindow(app_custom_remove_, enabled && current.has_value());
    SetWindowTextW(app_custom_add_, current.has_value() ? L"更新" : L"添加");
    if (app_custom_list_) {
      const auto selected = std::find(app_custom_keys_.begin(), app_custom_keys_.end(), option);
      SendMessageW(app_custom_list_, LB_SETCURSEL,
          selected == app_custom_keys_.end() ? -1 :
              static_cast<int>(selected - app_custom_keys_.begin()), 0);
    }
    InvalidateRect(app_custom_state_, nullptr, FALSE);
    InvalidateRect(app_custom_add_, nullptr, TRUE);
    InvalidateRect(app_custom_remove_, nullptr, TRUE);
  }
  void RefreshCustomAppOptions() {
    if (!app_custom_list_) return;
    app_custom_keys_.clear();
    SendMessageW(app_custom_list_, WM_SETREDRAW, FALSE, 0);
    SendMessageW(app_custom_list_, LB_RESETCONTENT, 0, 0);
    if (HasSelectedApp()) {
      const auto entry = app_draft_.find(SelectedAppKey());
      if (entry != app_draft_.end()) {
        for (const auto& option : entry->second) {
          if (CommonAppOption(option.first)) continue;
          app_custom_keys_.push_back(option.first);
          const auto label = u8tow(option.first) + (option.second ? L"  ·  开启" : L"  ·  关闭");
          SendMessageW(app_custom_list_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        }
      }
    }
    EnableWindow(app_custom_list_, HasSelectedApp());
    SendMessageW(app_custom_list_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(app_custom_list_, nullptr, TRUE);
    UpdateCustomAppOption();
  }
  void CommitCustomAppOption(bool remove) {
    const auto option = wtou8(ControlText(app_custom_name_));
    if (!HasSelectedApp() || !weasel::app_options::ValidOption(option) || CommonAppOption(option)) return;
    if (remove) {
      if (!weasel::app_options::Get(app_draft_, SelectedAppKey(), option).has_value()) return;
      weasel::app_options::Set(app_draft_, SelectedAppKey(), option, std::nullopt);
    } else {
      const auto index = SendMessageW(app_custom_state_, CB_GETCURSEL, 0, 0);
      if (index != 0 && index != 1) return;
      weasel::app_options::Set(app_draft_, SelectedAppKey(), option, index == 0);
    }
    // Clear the entry box for the next rule, leaving all previously added
    // rows visible and independently editable. Only Apply persists the draft.
    updating_apps_ = true;
    SetWindowTextW(app_custom_name_, L"");
    updating_apps_ = false;
    RefreshCustomAppOptions();
    UpdateChrome();
  }
  void UpdateAppDetails(bool changed) {
    if (!app_detail_) return;
    updating_apps_ = true;
    const bool found = app_choices_.count(app_selected_) != 0;
    const bool enabled = HasSelectedApp();
    std::wstring caption = app_visible_.empty() && !app_query_.empty()
        ? L"未找到匹配的应用" : L"请先选择应用";
    std::wstring paths;
    if (found) {
      const auto& app = app_choices_.at(app_selected_);
      caption = L"当前应用：" + app.name;
      if (weasel::app_discovery::Fold(app.name) != weasel::app_discovery::Fold(app.exe))
        caption += L"  (" + app.exe + L")";
      for (const auto& path : app.paths) {
        if (!paths.empty()) paths += L"\n";
        paths += path;
      }
    }
    SetWindowTextW(app_detail_, caption.c_str());
    SetTip(app_detail_, caption);
    const std::wstring path_line = !app_rules_loaded_ ? L"无法读取应用规则，请重新部署后重试" :
        !found ? (app_visible_.empty() && !app_query_.empty()
            ? L"换一个搜索关键词，或者手动选择 EXE" : L"选中应用后即可编辑设置") :
        paths.empty() ? L"仅按 EXE 文件名匹配" : paths.substr(0, paths.find(L'\n'));
    SetWindowTextW(app_path_, path_line.c_str());
    SetTip(app_path_, found && app_rules_loaded_ && !paths.empty() ? paths : path_line);
    for (const auto& item : app_option_controls_) {
      EnableWindow(item.second, enabled);
      SendMessageW(item.second, CB_SETCURSEL,
          enabled ? AppOptionIndex(item.first, weasel::app_options::Get(app_draft_, SelectedAppKey(), item.first)) : 0, 0);
      InvalidateRect(item.second, nullptr, FALSE);
    }
    if (changed) SetWindowTextW(app_custom_name_, L"");
    EnableWindow(app_custom_name_, enabled);
    RefreshCustomAppOptions();
    updating_apps_ = false;
  }
  void ChangeAppOption(const std::string& key, int index) {
    if (updating_apps_ || !HasSelectedApp() || index < 0 || index > 2 ||
        !weasel::app_options::ValidOption(key)) return;
    weasel::app_options::Set(app_draft_, SelectedAppKey(), key,
        index == 0 ? std::nullopt : std::optional<bool>(index == 1 ? FirstAppOptionValue(key) : !FirstAppOptionValue(key)));
    UpdateAppDetails(false);
    UpdateChrome();
  }
  void BuildApplications(int width, int& y) {
    Heading(L"应用偏好", L"", width, y);
    Label(L"1. 选择应用窗口", kMargin, y, width, 27, false, false, true);
    y += 30;
    Label(L"搜索并选中要设置的软件，同名 EXE 共用一套规则。", kMargin, y, width, 36, false, true);
    y += 38;
    app_search_ = Control(page_hwnd_, L"EDIT", app_query_,
        WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE);
    if (app_search_) {
      SendMessageW(app_search_, EM_SETLIMITTEXT, 256, 0);
      SendMessageW(app_search_, EM_SETCUEBANNER, TRUE,
                   reinterpret_cast<LPARAM>(L"搜索软件名、EXE 或路径"));
      actions_[app_search_] = [this](WORD code, HWND ctl) {
        if (code == EN_CHANGE && !updating_apps_) {
          app_query_ = ControlText(ctl);
          FilterApplications();
        }
      };
      Add(app_search_, kMargin, y, width - 206, 34);
    }
    IconButton(Glyph::Refresh, L"刷新", kMargin + width - 196, y, 82, 34,
               [this] { ScanApplications(); });
    IconButton(Glyph::FolderOpen, L"选择 EXE", kMargin + width - 104, y, 104, 34,
               [this] { PickApplication(); });
    y += 44;
    app_list_ = Control(page_hwnd_, L"LISTBOX", L"",
        WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, WS_EX_CLIENTEDGE);
    Add(app_list_, kMargin, y, width, 148);
    actions_[app_list_] = [this](WORD code, HWND ctl) {
      if (code != LBN_SELCHANGE || updating_apps_) return;
      const auto index = SendMessageW(ctl, LB_GETCURSEL, 0, 0);
      if (index >= 0 && static_cast<size_t>(index) < app_visible_.size()) {
        app_selected_ = app_visible_[index];
        UpdateAppDetails(true);
      }
    };
    y += 164;
    GeneralSection(L"2. 设置窗口内的输入行为", width, y);
    app_detail_ = Control(page_hwnd_, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_NOTIFY,
                          0, section_);
    Add(app_detail_, kMargin, y, width, 26);
    y += 26;
    app_path_ = Control(page_hwnd_, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_NOTIFY, 0, small_);
    Add(app_path_, kMargin, y, width, 24);
    y += 34;
    for (const auto& field : kCommonAppOptions) {
      Label(field.label, kMargin, y + 3, 142, 28);
      const auto key = std::string(field.key);
      app_option_controls_[key] = Combo({L"不单独设置", field.first, field.second}, 0,
          kMargin + 152, y, width - 152, false,
          [this, key](int index) { ChangeAppOption(key, index); });
      y += 38;
    }
    y += 6;
    Rule(kMargin, y, width);
    y += 12;
    Label(L"自定义选项（高级）", kMargin, y + 3, width - 106, 28, false, false, true);
    app_custom_remove_ = IconButton(Glyph::Trash, L"删除", kMargin + width - 90, y, 90, 32,
        [this] { CommitCustomAppOption(true); });
    SetTip(app_custom_remove_, L"删除选中的自定义规则，恢复默认");
    y += 40;
    app_custom_name_ = Control(page_hwnd_, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE);
    const int state_width = 100, add_width = 82, gap = 8;
    const int name_width = width - state_width - add_width - 2 * gap;
    if (app_custom_name_) {
      SendMessageW(app_custom_name_, EM_SETLIMITTEXT, 128, 0);
      SendMessageW(app_custom_name_, EM_SETCUEBANNER, TRUE,
                   reinterpret_cast<LPARAM>(L"option 原始名称"));
      actions_[app_custom_name_] = [this](WORD code, HWND) {
        if (code == EN_CHANGE && !updating_apps_) UpdateCustomAppOption();
      };
      Add(app_custom_name_, kMargin, y, name_width, 32);
    }
    app_custom_state_ = Combo({L"开启", L"关闭"}, 0,
        kMargin + name_width + gap, y, state_width, false, [](int) {});
    app_custom_add_ = IconButton(Glyph::Check, L"添加", kMargin + width - add_width, y, add_width, 32,
        [this] { CommitCustomAppOption(false); });
    y += 40;
    app_custom_list_ = Control(page_hwnd_, L"LISTBOX", L"",
        WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, WS_EX_CLIENTEDGE);
    Add(app_custom_list_, kMargin, y, width, 108);
    SetTip(app_custom_list_, L"选中已有规则可修改开关状态或删除");
    actions_[app_custom_list_] = [this](WORD code, HWND ctl) {
      if (code != LBN_SELCHANGE || updating_apps_) return;
      const auto index = SendMessageW(ctl, LB_GETCURSEL, 0, 0);
      if (index < 0 || static_cast<size_t>(index) >= app_custom_keys_.size()) return;
      const auto name = u8tow(app_custom_keys_[index]);
      updating_apps_ = true;
      SetWindowTextW(app_custom_name_, name.c_str());
      updating_apps_ = false;
      UpdateCustomAppOption();
    };
    y += 118;
    Label(L"自定义选项需方案支持；全部改动在点击右下角「应用」后生效。", kMargin, y, width, 38, false, true);
    y += 44;
    FilterApplications();
  }
  void SaveAppRules() {
    if (!AppRulesDirty()) return;
    const auto changes = weasel::app_options::Diff(app_original_, app_draft_);
    RunJob(L"正在应用程序专属设置…", [this, changes] {
      return configurator_.WithMaintenance([&] {
        const auto user = WeaselUserDataPath();
        const auto custom = user / L"weasel.custom.yaml";
        const auto compiled = user / L"build" / L"weasel.yaml";
        return weasel::theme::WithCustomizationRollback(Rime(), custom, compiled, [&] {
          auto root = weasel::theme::Parse(weasel::theme::ReadThemeFile(custom));
          const auto effective = weasel::theme::Parse(weasel::theme::ReadThemeFile(compiled));
          weasel::app_options::StoreChanges(root, effective, changes);
          return weasel::theme::SaveNativeCustomization(Rime(), custom, root) &&
              weasel::theme::DeployVerified(Rime(), custom, compiled,
                  [&](const YAML::Node& output) { return weasel::app_options::Matches(output, changes); });
        }, [] { RecordMaintenanceEvent("Application preferences rollback failed."); }) ? 0 : 1;
      });
    }, [this](bool ok) {
      if (ok) LoadAppRules();
      SetStatus(ok && app_rules_loaded_ ? L"应用偏好已生效" : L"应用偏好保存或部署失败，请查看日志",
                ok && app_rules_loaded_ ? StatusKind::Success : StatusKind::Error);
      BuildPage();
    });
  }

  void LoadThemes() {
    themes_.clear();
    themes_selected_ = {};
    themes_original_ = {};
    auto* api = Levers();
    if (!api) return;
    UIStyleSettings settings;
    if (!LoadOptionalCustomization(api, settings.settings(), L"weasel.custom.yaml")) return;
    settings.InitFontSettings();
    themes_selected_[0] = settings.GetActiveColorScheme();
    themes_selected_[1] = settings.GetDarkColorScheme();
    if (themes_selected_[1].empty())
      themes_selected_[1] = themes_selected_[0];
    themes_original_ = themes_selected_;
    std::vector<ColorSchemeInfo> presets;
    if (!settings.GetPresetColorSchemes(&presets)) return;
    for (auto& info : presets) {
      weasel::UIStyle style;
      settings.SelectColorScheme(info.color_scheme_id);
      if (settings.LoadPreviewStyle(&style))
        themes_.push_back({std::move(info), std::move(style)});
    }
  }
  size_t SelectedTheme() const {
    const auto& selected = themes_selected_[dark_theme_ ? 1 : 0];
    for (size_t i = 0; i < themes_.size(); ++i)
      if (themes_[i].info.color_scheme_id == selected) return i;
    return themes_.size();
  }

  // Global settings show the current global scope, not a transient option
  // from an arbitrary input window. Schema/app exceptions remain runtime-only.
  weasel::UIStyle ResolvedStyle() const {
    auto style = general_base_style_;
    weasel::font_settings::Apply(font_draft_, style,
        [](const std::string& value) { return u8tow(value); });
    weasel::behavior::Apply(general_draft_.overrides, style,
        [](const std::string& value) { return u8tow(value); });
    weasel::behavior::NormalizeLayout(style);
    return style;
  }

  static void SetOverride(weasel::behavior::Values& draft,
      const weasel::behavior::Values& original, const std::string& key,
      const std::string& value, const std::string& inherited) {
    // Returning to an inherited value without an original override is a
    // no-op. Existing explicitly pinned values remain pinned until reset.
    if (!original.count(key) && value == inherited) draft.erase(key);
    else draft[key] = value;
  }

  static std::wstring& FontFace(weasel::UIStyle& fonts, size_t role) {
    return role == 0 ? fonts.font_face : role == 1 ? fonts.label_font_face : fonts.comment_font_face;
  }
  static const std::wstring& FontFace(const weasel::UIStyle& fonts, size_t role) {
    return role == 0 ? fonts.font_face : role == 1 ? fonts.label_font_face : fonts.comment_font_face;
  }
  static int& FontPoint(weasel::UIStyle& fonts, size_t role) {
    return role == 0 ? fonts.font_point : role == 1 ? fonts.label_font_point : fonts.comment_font_point;
  }
  weasel::UIStyle FontSeed() const {
    auto seed = ResolvedStyle();
    if (seed.font_face.empty()) seed.font_face = L"Microsoft YaHei";
    if (seed.label_font_face.empty()) seed.label_font_face = seed.font_face;
    if (seed.comment_font_face.empty()) seed.comment_font_face = seed.font_face;
    if (seed.font_point < 1 || seed.font_point > 200) seed.font_point = 12;
    if (seed.label_font_point < 0 || seed.label_font_point > 200) seed.label_font_point = seed.font_point;
    if (seed.comment_font_point < 0 || seed.comment_font_point > 200) seed.comment_font_point = seed.font_point;
    return seed;
  }
  void ResetFontSizeText() {
    auto fonts = FontSeed();
    for (size_t role = 0; role < 3; ++role)
      font_size_text_[role] = std::to_wstring(FontPoint(fonts, role));
  }
  std::wstring FontExpression(size_t role) const {
    const auto key = weasel::font_settings::kFaceKeys[role];
    const auto found = font_draft_.find(key);
    if (found != font_draft_.end() && (!found->second.empty() || role == 0))
      return u8tow(found->second);
    return FontFace(FontSeed(), role);
  }
  void SetFontFace(size_t role, const std::wstring& face) {
    auto base = general_base_style_;
    auto inherited = FontFace(base, role);
    if (inherited.empty()) inherited = base.font_face.empty() ? L"Microsoft YaHei" : base.font_face;
    SetOverride(font_draft_, font_original_, weasel::font_settings::kFaceKeys[role],
                wtou8(face), wtou8(inherited));
  }
  void SetFontPoint(size_t role, int point) {
    auto base = general_base_style_;
    SetOverride(font_draft_, font_original_, weasel::font_settings::kPointKeys[role],
                std::to_string(point), std::to_string(FontPoint(base, role)));
  }
  void ResetFontField(size_t role, bool point) {
    RequestPersonalOverrideCleanup();
    font_draft_.erase(point ? weasel::font_settings::kPointKeys[role] :
                             weasel::font_settings::kFaceKeys[role]);
    if (point) {
      auto fonts = FontSeed();
      font_size_text_[role] = std::to_wstring(FontPoint(fonts, role));
    }
    FontChanged();
    BuildPage();
  }
  bool FontDraftValid() const {
    if (page_ != Page::CandidateStyle) return true;
    auto fonts = FontSeed();
    for (size_t role = 0; role < 3; ++role) {
      int point = 0;
      const auto key = weasel::font_settings::kFaceKeys[role];
      const auto face = font_draft_.find(key);
      if (face != font_draft_.end()) {
        const auto previous = font_original_.find(key);
        const bool unchanged = previous != font_original_.end() && previous->second == face->second;
        if (!unchanged && (!weasel::font_settings::Valid(key, face->second) ||
            (!face->second.empty() && !weasel::font_preview::Valid(u8tow(face->second))))) return false;
      }
      if (!weasel::behavior::ParseNumber(wtou8(font_size_text_[role]), 200, point) ||
          (role == 0 && point == 0) || point != FontPoint(fonts, role)) return false;
    }
    return true;
  }
  void FontChanged() {
    if (font_preview_hwnd_) InvalidateRect(font_preview_hwnd_, nullptr, FALSE);
    if (!FontDraftValid())
      SetStatus(L"请检查字体表达式和字号（候选 1–200，序号及注释 0–200）", StatusKind::Error);
    else if (status_kind_ == StatusKind::Error)
      SetStatus(L"设置尚未应用", StatusKind::Info);
    UpdateChrome();
  }
  static std::wstring FontSummary(const weasel::font_preview::FontOrder& order) {
    if (order.families.empty()) return L"跟随系统";
    const auto& names = order.families;
    return names.size() == 1 ? names.front() :
        names.front() + L"  ·  共 " + std::to_wstring(names.size()) + L" 款";
  }
  int CheckedFont(const std::wstring& name) const {
    const int index = font_order_.Index(name);
    const auto alias = font_english_names_.find(name);
    return index < 0 && alias != font_english_names_.end() ? font_order_.Index(alias->second) : index;
  }
  void FilterFonts() {
    if (!font_available_) return;
    const auto filter = weasel::app_discovery::Fold(font_query_);
    SendMessageW(font_available_, WM_SETREDRAW, FALSE, 0);
    SendMessageW(font_available_, LB_RESETCONTENT, 0, 0);
    font_visible_.clear();
    for (const auto& name : font_families_) {
      if (!filter.empty() && weasel::app_discovery::Fold(name).find(filter) == std::wstring::npos) {
        const auto alias = font_english_names_.find(name);
        if (alias == font_english_names_.end() ||
            weasel::app_discovery::Fold(alias->second).find(filter) == std::wstring::npos) continue;
      }
      if (SendMessageW(font_available_, LB_ADDSTRING, 0,
                       reinterpret_cast<LPARAM>(name.c_str())) >= 0)
        font_visible_.push_back(name);
    }
    if (!font_visible_.empty()) SendMessageW(font_available_, LB_SETCURSEL, 0, 0);
    SendMessageW(font_available_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(font_available_, nullptr, TRUE);
  }
  void ShowFontOrder(int selected) {
    SendMessageW(font_ordered_, WM_SETREDRAW, FALSE, 0);
    SendMessageW(font_ordered_, LB_RESETCONTENT, 0, 0);
    for (const auto& name : font_order_.families)
      SendMessageW(font_ordered_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
    if (!font_order_.families.empty())
      SendMessageW(font_ordered_, LB_SETCURSEL,
          (std::clamp)(selected, 0, static_cast<int>(font_order_.families.size()) - 1), 0);
    SendMessageW(font_ordered_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(font_ordered_, nullptr, TRUE);
    InvalidateRect(font_available_, nullptr, FALSE);
  }
  void CommitFontOrder(weasel::font_preview::FontOrder next, int selected) {
    const auto face = next.Expression();
    if (wtou8(face).size() > 1024 || !weasel::font_preview::Valid(face)) {
      SetStatus(L"字体列表过长或名称无效，请先移除部分字体", StatusKind::Error);
      UpdateChrome();
      return;
    }
    SetFontFace(font_role_, face);
    font_order_ = std::move(next);
    ShowFontOrder(selected);
    SetWindowTextW(font_summary_[font_role_], FontSummary(font_order_).c_str());
    if (font_repair_) EnableWindow(font_repair_, FALSE);
    SetStatus(L"设置尚未应用", StatusKind::Info);
    FontChanged();
  }
  void EditFontOrder(HWND source, int row, int gap) {
    const auto& names = source == font_available_ ? font_visible_ : font_order_.families;
    if (row < 0 || static_cast<size_t>(row) >= names.size()) return;
    const auto& name = names[row];
    auto next = font_order_;
    const int current = source == font_available_ ? CheckedFont(name) : row;
    int selected = current;
    if (gap < 0 && current >= 0) {
      if (!next.Remove(current)) {
        SetStatus(L"请至少保留一种字体，也可以恢复默认", StatusKind::Info);
        UpdateChrome();
        return;
      }
    } else {
      if (gap < 0) gap = static_cast<int>(next.families.size());
      selected = next.Place(current < 0 ? name : font_order_.families[current], gap);
      if (selected < 0) return;
      if (selected == current) { ShowFontOrder(selected); return; }
    }
    CommitFontOrder(std::move(next), selected);
  }
  void DrawFontRow(const DRAWITEMSTRUCT& item) {
    const bool available = item.hwndItem == font_available_;
    const auto& names = available ? font_visible_ : font_order_.families;
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    Fill(item.hDC, item.rcItem, selected ? palette_.selection : palette_.surface);
    if (item.itemID >= names.size()) return;
    const auto& name = names[item.itemID];
    const int row = static_cast<int>(item.itemID);
    RECT label = item.rcItem;
    label.left += Px(6);
    RECT mark = label;
    mark.right = mark.left + Px(26);
    if (available) {
      const bool checked = CheckedFont(name) >= 0;
      const LONG cy = (mark.top + mark.bottom) / 2;
      RECT box{mark.left, cy - Px(8), mark.left + Px(16), cy + Px(8)};
      Rounded(item.hDC, box, checked ? palette_.accent : palette_.surface,
              checked ? palette_.accent : palette_.field_border, Px(4));
      if (checked) settings_icons::Draw(item.hDC, Glyph::Check, box.left, box.top,
                                         Px(16), palette_.on_accent);
    } else {
      Text(item.hDC, mark, std::to_wstring(row + 1), small_, palette_.muted);
    }
    label.left = mark.right;
    label.right -= Px(5);
    Text(item.hDC, label, name, font_, selected ? palette_.selected_text : palette_.ink);
    if (item.itemState & ODS_FOCUS) DrawFocusRect(item.hDC, &item.rcItem);
    const int gap = font_drag_.Gap();
    if (!available && (row == gap || row + 1 == gap)) {
      RECT line = item.rcItem;
      if (row == gap) line.bottom = line.top + Px(2);
      else line.top = line.bottom - Px(2);
      Fill(item.hDC, line, palette_.accent);
    }
  }
  void BuildFontOrder(const std::wstring& role_name, int width, int& y) {
    namespace fp = weasel::font_preview;
    const auto face = FontExpression(font_role_);
    auto order = fp::FontOrder::Read(face);
    if (!order) {
      Label(L"当前字体配置无法解析，请先恢复该项默认字体。", kMargin, y, width, 30);
      y += 38;
      return;
    }
    if (font_families_.empty()) font_families_ = fp::InstalledFamilies(font_english_names_);
    font_order_ = std::move(*order);
    const auto& base = FontFace(general_base_style_, font_role_);
    const auto legacy = fp::LegacyChoice(face, base);
    if (!legacy.empty()) {
      Label(L"旧版可能只将「" + legacy + L"」用于符号。", kMargin, y + 4, width - 146, 28);
      font_repair_ = PageButton(L"修复旧版选择", kMargin + width - 140, y, 140, 32,
          [this, legacy] {
            auto restored = weasel::font_preview::FontOrder::Read(FontFace(general_base_style_, font_role_));
            if (restored && restored->Place(legacy, 0) == 0)
              CommitFontOrder(std::move(*restored), 0);
          });
      SetTip(font_repair_, L"恢复默认符号范围，将旧版选中的字体置顶。点击应用后保存。");
      y += 40;
    }
    Label(L"勾选字体依次追加，拖到右侧可指定位置。缺字时按顺序查找。", kMargin, y, width, 28, false, true);
    y += 30;
    const int left = (width - 12) / 2, right = width - left - 12;
    const int rx = kMargin + left + 12;
    HWND search = Control(page_hwnd_, L"EDIT", font_query_, WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE);
    SendMessageW(search, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"搜索已安装字体"));
    SendMessageW(search, EM_SETLIMITTEXT, 128, 0);
    Add(search, kMargin, y, left, 32);
    actions_[search] = [this](WORD code, HWND ctl) {
      if (code == EN_CHANGE) { font_query_ = ControlText(ctl); FilterFonts(); }
    };
    Label(role_name + L" · 使用顺序", rx, y + 4, right, 28, false, false, true);
    y += 38;
    const DWORD style = WS_TABSTOP | WS_VSCROLL | LBS_HASSTRINGS | LBS_OWNERDRAWFIXED |
                        LBS_NOINTEGRALHEIGHT | LBS_NOTIFY;
    font_available_ = Control(page_hwnd_, L"LISTBOX", L"", style, WS_EX_CLIENTEDGE);
    font_ordered_ = Control(page_hwnd_, L"LISTBOX", L"", style, WS_EX_CLIENTEDGE);
    Add(font_available_, kMargin, y, left, 184);
    Add(font_ordered_, rx, y, right, 184);
    if (!font_available_ || !font_ordered_) return;
    font_drag_.Attach(font_available_, font_ordered_, [this](HWND source, int row, int gap) {
      EditFontOrder(source, row, gap);
    });
    FilterFonts();
    ShowFontOrder(0);
    y += 190;
    PageButton(L"设为首选", kMargin, y, left, 30, [this] {
      const int row = static_cast<int>(SendMessageW(font_available_, LB_GETCURSEL, 0, 0));
      EditFontOrder(font_available_, row, 0);
    });
    const int cell = (right - 12) / 4;
    const std::array<const wchar_t*, 4> actions{L"置顶", L"上移", L"下移", L"移除"};
    for (int i = 0; i < 4; ++i) {
      PageButton(actions[i], rx + i * (cell + 4), y, cell, 30, [this, i] {
        int row = static_cast<int>(SendMessageW(font_ordered_, LB_GETCURSEL, 0, 0));
        if (row < 0 || (i == 1 && row == 0)) return;
        const int gaps[] = {0, row - 1, row + 2, -1};
        EditFontOrder(font_ordered_, row, gaps[i]);
      });
    }
    y += 38;
    weasel::font_preview::Attributes attrs;
    std::vector<weasel::font_preview::Mapping> mappings;
    weasel::font_preview::Parse(face, attrs, mappings);
    const std::vector<std::wstring> style_values{L"", L"italic", L"oblique"};
    GeneralChoice(L"字形", {L"正常", L"斜体", L"倾斜"},
        attrs.style == DWRITE_FONT_STYLE_ITALIC ? 1 : attrs.style == DWRITE_FONT_STYLE_OBLIQUE ? 2 : 0,
        width, y, [this, style_values](int index) {
          if (index < 0 || index >= 3) return;
          SetFontFace(font_role_, weasel::font_preview::SetAttribute(
              FontExpression(font_role_), false, style_values[index]));
          BuildPage();
        });
    const std::vector<std::wstring> weight_values{L"thin", L"extra_light", L"light",
        L"", L"medium", L"semi_bold", L"bold", L"extra_bold", L"black", L"extra_black"};
    const std::vector<DWRITE_FONT_WEIGHT> weights{DWRITE_FONT_WEIGHT_THIN,
        DWRITE_FONT_WEIGHT_EXTRA_LIGHT, DWRITE_FONT_WEIGHT_LIGHT, DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_WEIGHT_BOLD,
        DWRITE_FONT_WEIGHT_EXTRA_BOLD, DWRITE_FONT_WEIGHT_BLACK, DWRITE_FONT_WEIGHT_EXTRA_BLACK};
    auto current_weight = std::find(weights.begin(), weights.end(), attrs.weight);
    GeneralChoice(L"字重", {L"极细", L"特细", L"细", L"正常", L"中等", L"半粗", L"粗", L"特粗", L"黑", L"特黑"},
        current_weight == weights.end() ? 3 : static_cast<int>(current_weight-weights.begin()),
        width, y, [this, weight_values](int index) {
          if (index < 0 || index >= static_cast<int>(weight_values.size())) return;
          SetFontFace(font_role_, weasel::font_preview::SetAttribute(
              FontExpression(font_role_), true, weight_values[index]));
          BuildPage();
        });
  }
  void BuildFonts(int width, int& y) {
    Label(L"字体与字号", kMargin, y, width, 27, false, false, true);
    y += 32;
    auto fonts = FontSeed();
    const std::array<const wchar_t*, 3> roles{L"候选文字", L"候选序号", L"注释文字"};
    const int label_width = 120, point_width = 64, gap = 8, reset_width = 30;
    for (size_t role = 0; role < roles.size(); ++role) {
      const bool open = font_picker_open_ && font_role_ == role;
      IconButton(open ? Glyph::ChevronDown : Glyph::ChevronRight, roles[role], kMargin,
          y, label_width - gap, 32, [this, role] {
            font_picker_open_ = !font_picker_open_ || font_role_ != role;
            font_role_ = role;
            font_query_.clear();
            BuildPage();
          }, open ? ButtonKind::Primary : ButtonKind::Normal);
      const auto order = weasel::font_preview::FontOrder::Read(FontFace(fonts, role));
      const auto summary = order ? FontSummary(*order) : L"请检查字体配置";
      const int family_width = (std::max)(70, width - label_width - point_width - gap*4 - 2*reset_width - 24);
      font_summary_[role] = Control(page_hwnd_, L"STATIC", summary,
          SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS | SS_NOTIFY);
      Add(font_summary_[role], kMargin+label_width, y+5, family_width, 28);
      actions_[font_summary_[role]] = [this, role](WORD code, HWND) {
        if (code == STN_CLICKED) {
          font_role_ = role;
          font_picker_open_ = true;
          font_query_.clear();
          BuildPage();
        }
      };
      const int family_reset_x = kMargin + label_width + family_width + gap;
      const auto reset_face = IconButton(Glyph::Refresh, L"", family_reset_x, y, reset_width, 32,
          [this, role] { ResetFontField(role, false); });
      SetTip(reset_face, std::wstring(L"恢复默认") + roles[role] + L"字体");
      const int point_x = family_reset_x + reset_width + gap;
      const auto point = Control(page_hwnd_, L"EDIT", font_size_text_[role],
          WS_TABSTOP | ES_AUTOHSCROLL | ES_NUMBER, WS_EX_CLIENTEDGE);
      if (point) {
        SendMessageW(point, EM_SETLIMITTEXT, 3, 0);
        actions_[point] = [this, role](WORD code, HWND ctl) {
          if (code != EN_CHANGE) return;
          font_size_text_[role] = ControlText(ctl);
          int value = 0;
          if (weasel::behavior::ParseNumber(wtou8(font_size_text_[role]), 200, value) &&
              (role != 0 || value > 0)) SetFontPoint(role, value);
          FontChanged();
        };
        Add(point, point_x, y, point_width, 32);
        SetTip(point, role == 0 ? L"候选字号：1–200 pt" : L"字号：0–200 pt，0 隐藏");
      }
      Label(L"pt", point_x + point_width + 4, y+4, 22, 28);
      const auto reset_point = IconButton(Glyph::Refresh, L"", kMargin + width - reset_width, y, reset_width, 32,
          [this, role] { ResetFontField(role, true); });
      SetTip(reset_point, std::wstring(L"恢复默认") + roles[role] + L"字号");
      y += 40;
    }
    if (font_picker_open_) BuildFontOrder(roles[font_role_], width, y);
    // All three roles preview in the same embedded control, at their draft
    // sizes. Zero-sized labels/comments are intentionally not drawn.
    font_preview_hwnd_ = Control(page_hwnd_, L"STATIC",
        weasel::font_preview::kCandidateSample, SS_OWNERDRAW | SS_NOPREFIX);
    Add(font_preview_hwnd_, kMargin, y, width, 130);
    y += 142;
  }

  void RequestPersonalOverrideCleanup() {
    try {
      auto root = weasel::theme::Parse(weasel::theme::ReadThemeFile(
          WeaselUserDataPath() / L"weasel.custom.yaml"));
      cleanup_personal_overrides_ |= weasel::theme::PruneEmptyPersonalOverrides(root);
    } catch (...) {
      // The normal save path reports unreadable/invalid customization files.
    }
  }
  void ResetGeneralDraft() {
    cleanup_personal_overrides_ = false;
    general_draft_ = general_original_;
    registry_draft_ = registry_original_;
    font_draft_ = font_original_;
    ResetFontSizeText();
    general_duration_text_ = std::to_wstring(general_draft_.duration);
    general_length_text_ = std::to_wstring(ResolvedStyle().candidate_abbreviate_length);
  }
  bool GeneralValid() const {
    int number = 0;
    return general_loaded_ && FontDraftValid() &&
        weasel::behavior::ParseNumber(wtou8(general_duration_text_), 60000, number) &&
        (page_ != Page::CandidateStyle ||
         weasel::behavior::ParseNumber(wtou8(general_length_text_), 4096, number)) &&
        weasel::general::Valid(general_draft_);
  }
  bool GeneralDirty() const {
    return IsPersonalSettingsPage(page_) && general_loaded_ &&
        (cleanup_personal_overrides_ || !GeneralValid() || general_draft_ != general_original_ ||
         registry_draft_ != registry_original_ || font_draft_ != font_original_);
  }
  void LoadNotificationChoices() {
    notification_choices_.clear();
    notification_choices_["schema"] = L"输入方案切换";
    notification_choices_["ascii_mode"] = L"中英文切换";
    notification_choices_["ascii_punct"] = L"中英文标点";
    notification_choices_["full_shape"] = L"全角 / 半角";
    auto* api = Rime();
    const auto add = [&](const std::string& key, const std::wstring& label) {
      if (key != "always" && weasel::general::ValidOption(key) &&
          notification_choices_.size() < 512)
        notification_choices_.emplace(key, label.empty() ? u8tow(key) : label);
    };
    for (const auto& schema : compiled_) {
      RimeConfig config{};
      if (!api->schema_open(schema.id.c_str(), &config)) continue;
      const auto get = [&](const std::string& path) {
        const char* raw = api->config_get_cstring(&config, path.c_str());
        return raw ? std::string(raw) : std::string();
      };
      RimeConfigIterator switches{};
      if (api->config_begin_list(&switches, &config, "switches")) {
        while (api->config_next(&switches)) {
          const std::string path = switches.path;
          const auto key = get(path + "/name");
          const auto off = get(path + "/states/@0");
          const auto on = get(path + "/states/@1");
          if (!key.empty())
            add(key, !off.empty() && !on.empty() ? u8tow(off + " / " + on) : u8tow(key));
          RimeConfigIterator options{};
          if (api->config_begin_list(&options, &config, (path + "/options").c_str())) {
            int index = 0;
            while (api->config_next(&options)) {
              const auto option = get(options.path);
              const auto label = get(path + "/states/@" + std::to_string(index++));
              add(option, u8tow(label));
            }
            api->config_end(&options);
          }
        }
        api->config_end(&switches);
      }
      api->config_close(&config);
    }
    for (const auto& key : general_draft_.options)
      notification_choices_.emplace(key, u8tow(key));
  }
  void LoadGeneralSettings() {
    general_loaded_ = false;
    try {
      const auto built = WeaselUserDataPath() / L"build" / L"weasel.yaml";
      const auto bytes = weasel::theme::ReadThemeFile(built);
      if (bytes.empty()) return;
      const auto compiled = weasel::theme::Parse(bytes);
      general_original_ = weasel::general::Read(compiled);
      font_original_ = weasel::theme::ReadFontOverrides(compiled);
      RimeConfig config{};
      if (!Rime()->config_open("weasel", &config)) return;
      char theme[256]{};
      if (IsUserDarkMode()) Rime()->config_get_string(&config, "style/color_scheme_dark", theme, sizeof(theme));
      general_base_style_ = weasel::UIStyle();
      LoadWeaselUIStyle(&config, general_base_style_, true, theme);
      Rime()->config_close(&config);
      registry_original_ = weasel::general::ReadRegistry();
      ResetGeneralDraft();
      LoadNotificationChoices();
      general_loaded_ = true;
    } catch (...) {
      general_loaded_ = false;
    }
  }
  void GeneralSection(const std::wstring& title, int width, int& y) {
    Rule(kMargin, y, width);
    y += 14;
    Label(title, kMargin, y, width, 27, false, false, true);
    y += 32;
  }
  void GeneralChoice(const std::wstring& title, const std::vector<std::wstring>& choices,
                     int selected, int width, int& y, std::function<void(int)> change,
                     const std::wstring& help = L"") {
    const int col = (std::clamp)(width / 2, 170, 270);
    Label(title, kMargin, y + 3, width - col - 12, 28);
    const auto combo = Combo(choices, selected, kMargin + width - col, y, col, true,
                           std::move(change));
    if (!help.empty()) SetTip(combo, help);
    y += 40;
  }
  std::string BehaviorValue(const weasel::UIStyle& style, const std::string& key) const {
    return weasel::behavior::Get(style, key,
        [](const std::wstring& text) { return wtou8(text); });
  }
  void SetBehavior(const std::string& key, const std::string& value) {
    SetOverride(general_draft_.overrides, general_original_.overrides,
                key, value, BehaviorValue(general_base_style_, key));
  }
  void ResetBehavior(const std::string& key) {
    RequestPersonalOverrideCleanup();
    general_draft_.overrides.erase(key);
    if (key == "candidate_abbreviate_length")
      general_length_text_ = std::to_wstring(ResolvedStyle().candidate_abbreviate_length);
    if (GeneralValid() && status_kind_ == StatusKind::Error)
      SetStatus(L"设置尚未应用", StatusKind::Info);
    BuildPage();
  }
  void BehaviorChoice(const char* field, const std::wstring& title,
                      const std::vector<std::pair<std::string, std::wstring>>& values,
                      int width, int& y, const std::wstring& help = L"") {
    const std::string key(field);
    const auto style = ResolvedStyle();
    const auto current = BehaviorValue(style, key);
    std::vector<std::wstring> labels;
    int selected = -1;
    for (const auto& value : values) {
      labels.push_back(value.second);
      if (current == value.first) selected = static_cast<int>(labels.size()) - 1;
    }
    // A legacy custom label pattern can be inherited without replacing it.
    if (selected < 0) {
      selected = static_cast<int>(labels.size());
      labels.push_back(u8tow(current));
    }
    const int reset = 30, col = (std::clamp)(width / 2, 170, 270);
    Label(title, kMargin, y + 3, width - col - 12, 28);
    const bool enabled = key != "inline_preedit" || !weasel::behavior::FullscreenDisablesInline(style);
    const auto combo = Combo(labels, selected, kMargin + width - col, y, col - reset - 8,
        enabled, [this, key, values](int index) {
          if (index < 0 || index >= static_cast<int>(values.size())) return;
          SetBehavior(key, values[index].first);
          if (key == "antialias_mode" && font_preview_hwnd_)
            InvalidateRect(font_preview_hwnd_, nullptr, FALSE);
          UpdateChrome();
        });
    if (!enabled) SetTip(combo, L"当前全屏布局不支持行内预编辑");
    else if (!help.empty()) SetTip(combo, help);
    const auto button = IconButton(Glyph::Refresh, L"", kMargin + width - reset, y, reset, 32,
        [this, key] { ResetBehavior(key); });
    SetTip(button, L"恢复默认：" + title);
    y += 40;
  }
  void GeneralNumber(const std::wstring& title, bool duration, int width, int& y) {
    const int col = (std::clamp)(width / 2, 170, 270), reset = 30;
    Label(title, kMargin, y + 3, width - col - 12, 28);
    const auto& value = duration ? general_duration_text_ : general_length_text_;
    auto input = Control(page_hwnd_, L"EDIT", value,
        WS_TABSTOP | ES_AUTOHSCROLL | ES_NUMBER, WS_EX_CLIENTEDGE);
    if (input) {
      SendMessageW(input, EM_SETLIMITTEXT, 5, 0);
      SendMessageW(input, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(
          duration ? L"0–60000" : L"0 不限制"));
      actions_[input] = [this, duration](WORD code, HWND ctl) {
        if (code != EN_CHANGE) return;
        auto& draft = duration ? general_duration_text_ : general_length_text_;
        draft = ControlText(ctl);
        int number = 0;
        if (weasel::behavior::ParseNumber(wtou8(draft), duration ? 60000 : 4096, number)) {
          if (duration) general_draft_.duration = number;
          else SetBehavior("candidate_abbreviate_length", std::to_string(number));
        }
        if (!GeneralValid())
          SetStatus(L"请检查数值范围或至少勾选一个提示项目", StatusKind::Error);
        else if (status_kind_ == StatusKind::Error)
          SetStatus(L"设置尚未应用", StatusKind::Info);
        UpdateChrome();
      };
      Add(input, kMargin + width - col, y, duration ? col : col - reset - 8, 32);
      if (!duration) SetTip(input, L"0 不限制候选文字长度");
    }
    if (!duration) {
      const auto button = IconButton(Glyph::Refresh, L"", kMargin + width - reset, y, reset, 32,
          [this] { ResetBehavior("candidate_abbreviate_length"); });
      SetTip(button, L"恢复默认：" + title);
    }
    y += 39;
  }
  void BuildNotificationOptions(int width, int& y) {
    const bool wide = width >= 510;
    const int cols = wide ? 2 : 1;
    const int cell = width / cols;
    int index = 0;
    for (const auto& item : notification_choices_) {
      const auto key = item.first;
      const auto label = item.second == u8tow(key) ? item.second :
          item.second + L" · " + u8tow(key);
      Checkbox(label, kMargin + (index % cols) * cell, y + (index / cols) * 32,
          cell - 10, general_draft_.options.count(key) != 0, true,
          [this, key](bool checked) {
            if (checked) general_draft_.options.insert(key);
            else general_draft_.options.erase(key);
            if (!GeneralValid()) SetStatus(L"至少勾选一个提示项目，或关闭提示", StatusKind::Error);
            else SetStatus(L"设置尚未应用", StatusKind::Info);
            UpdateChrome();
          });
      ++index;
    }
    y += ((index + cols - 1) / cols) * 32 + 6;
    HWND input = Control(page_hwnd_, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE);
    if (input) {
      SendMessageW(input, EM_SETLIMITTEXT, 256, 0);
      SendMessageW(input, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"其他方案 option"));
      Add(input, kMargin, y, width - 106, 32);
    }
    IconButton(Glyph::Check, L"添加", kMargin + width - 96, y, 96, 32,
        [this, input] {
          const auto key = wtou8(ControlText(input));
          if (!weasel::general::ValidOption(key) || key == "always") {
            SetStatus(L"请输入有效的 option 名称", StatusKind::Error); UpdateChrome(); return;
          }
          notification_choices_[key] = u8tow(key);
          general_draft_.options.insert(key);
          BuildPage();
        });
    y += 42;
  }
  void BuildCandidateStyle(int width, int& y) {
    Heading(L"候选样式", L"全局个人样式，恢复按钮移除单项覆盖。", width, y);
    if (!general_loaded_) {
      Label(L"无法读取已部署的前端配置，请重新部署或重试。", kMargin, y, width, 40);
      y += 46;
      IconButton(Glyph::Refresh, L"重新读取", kMargin, y, 126, 34,
          [this] { LoadGeneralSettings(); BuildPage(); });
      y += 44;
      return;
    }
    IconButton(Glyph::Refresh, L"恢复候选样式默认", kMargin, y, 180, 32, [this] {
      RequestPersonalOverrideCleanup();
      font_draft_.clear();
      for (const auto* key : {"antialias_mode", "layout_type", "layout_align_type",
          "vertical_auto_reverse", "vertical_right_to_left", "vertical_text_left_to_right",
          "vertical_text_with_wrap", "label_format", "preedit_type", "candidate_abbreviate_length"})
        general_draft_.overrides.erase(key);
      ResetFontSizeText();
      general_length_text_ = std::to_wstring(ResolvedStyle().candidate_abbreviate_length);
      SetStatus(L"设置尚未应用", StatusKind::Info);
      BuildPage();
    });
    y += 42;
    BuildFonts(width, y);
    GeneralSection(L"字体渲染", width, y);
    BehaviorChoice("antialias_mode", L"抗锯齿方式",
        {{"default", L"系统默认"}, {"cleartype", L"ClearType"},
         {"grayscale", L"灰度"}, {"aliased", L"无抗锯齿"}}, width, y);
    GeneralSection(L"候选布局", width, y);
    BehaviorChoice("layout_type", L"候选排列",
        {{"horizontal", L"横排"}, {"vertical", L"竖排"},
         {"vertical_text", L"文字竖排"}, {"horizontal+fullscreen", L"横排全屏"},
         {"vertical+fullscreen", L"竖排全屏"}, {"vertical_text+fullscreen", L"文字竖排全屏"}}, width, y);
    BehaviorChoice("layout_align_type", L"对齐方式",
        {{"top", L"顶部"}, {"center", L"居中"}, {"bottom", L"底部"}}, width, y);
    const std::vector<std::pair<std::string, std::wstring>> on_off = {
        {"true", L"开启"}, {"false", L"关闭"}};
    BehaviorChoice("vertical_auto_reverse", L"竖排自动反转", on_off, width, y,
        L"竖排候选窗口移动到光标上方时反转候选顺序。");
    BehaviorChoice("vertical_right_to_left", L"竖直布局方向",
        {{"false", L"从左到右"}, {"true", L"从右到左"}}, width, y);
    BehaviorChoice("vertical_text_left_to_right", L"文字竖排方向",
        {{"false", L"从右到左"}, {"true", L"从左到右"}}, width, y);
    BehaviorChoice("vertical_text_with_wrap", L"竖排自动换行", on_off, width, y);
    GeneralSection(L"候选显示", width, y);
    BehaviorChoice("label_format", L"候选序号格式",
        {{"%s.", L"1."}, {"%s", L"1"}, {"[%s]", L"[1]"},
         {"%s)", L"1)"}, {"%s、", L"1、"}, {"", L"不显示"}}, width, y);
    BehaviorChoice("preedit_type", L"预编辑显示内容",
        {{"composition", L"编码"}, {"preview", L"预览"}, {"preview_all", L"完整预览"}}, width, y);
    GeneralNumber(L"候选文字最大显示长度", false, width, y);
  }

  void BuildGeneral(int width, int& y) {
    using N = weasel::general::Notifications;
    Heading(L"通用设置", L"", width, y);
    if (!general_loaded_) {
      Label(L"无法读取已部署的前端配置，请重新部署或重试。", kMargin, y, width, 40);
      y += 46;
      IconButton(Glyph::Refresh, L"重新读取", kMargin, y, 126, 34,
          [this] { LoadThemes(); LoadGeneralSettings(); BuildPage(); });
      y += 44;
      return;
    }
    GeneralSection(L"输入行为", width, y);
    GeneralChoice(L"跨窗口共享中英文状态", {L"关闭", L"开启"},
        general_draft_.global_ascii ? 1 : 0, width, y,
        [this](int index) { if (index >= 0) general_draft_.global_ascii = index == 1; UpdateChrome(); },
        L"有应用专属初始输入模式的窗口不参与全局同步。");
    GeneralChoice(L"系统输入法开关行为", {L"切换中英文", L"真正启用 / 停用输入法"},
        registry_draft_.toggle_ime ? 1 : 0, width, y,
        [this](int index) { if (index >= 0) registry_draft_.toggle_ime = index == 1; UpdateChrome(); },
        L"控制 Windows 的输入法开关事件（例如系统设置的 Ctrl+Space），不是更改快捷键。");
    const std::vector<std::pair<std::string, std::wstring>> on_off = {
        {"true", L"开启"}, {"false", L"关闭"}};
    BehaviorChoice("inline_preedit", L"行内预编辑", on_off, width, y,
        L"应用专属行内预编辑优先；全屏横排或竖直候选窗口不启用行内预编辑。");
    GeneralSection(L"候选窗口交互", width, y);
    BehaviorChoice(
        "inline_candidate_anchor", L"候选窗对齐",
        {{"auto", L"自动"},
         {"preedit_start", L"预编辑起点"},
         {"caret", L"输入光标"}},
        width, y,
        L"仅在行内预编辑时生效。选预编辑起点后，拼音变长时候选窗仍对齐开头。");
    BehaviorChoice("paging_on_scroll", L"鼠标滚轮行为",
        {{"true", L"翻页"}, {"false", L"逐项选择"}}, width, y);
    BehaviorChoice("hover_type", L"鼠标悬停行为",
        {{"none", L"无效果"}, {"semi_hilite", L"仅高亮"}, {"hilite", L"切换候选"}}, width, y);
    BehaviorChoice("enhanced_position", L"候选窗口增强定位", on_off, width, y);
    GeneralSection(L"状态提示", width, y);
    GeneralChoice(L"状态变化提示", {L"全部", L"关闭", L"自定义项目"},
        static_cast<int>(general_draft_.notifications), width, y,
        [this](int index) {
          if (index < 0 || index > 2) return;
          general_draft_.notifications = static_cast<N>(index);
          if (general_draft_.notifications == N::Selected && general_draft_.options.empty())
            general_draft_.options.insert("ascii_mode");
          BuildPage();
        });
    if (general_draft_.notifications == N::Selected)
      BuildNotificationOptions(width, y);
    Checkbox(L"允许输入方案单独定义提示项目", kMargin, y, width,
        !general_draft_.force_notifications, true, [this](bool checked) {
          general_draft_.force_notifications = !checked;
          UpdateChrome();
        });
    y += 36;
    GeneralNumber(L"提示持续时间（毫秒）", true, width, y);
    BehaviorChoice("ascii_tip_follow_cursor", L"状态提示位置",
        {{"true", L"跟随鼠标指针"}, {"false", L"原输入位置"}}, width, y);
    BehaviorChoice("display_tray_icon", L"系统托盘图标", on_off, width, y,
        L"关闭后可从开始菜单打开输入法设置。");
    GeneralSection(L"高级设置", width, y);
    IconButton(Glyph::Sliders, general_advanced_ ? L"收起高级设置" : L"展开高级设置",
        kMargin, y, 170, 34, [this] { general_advanced_ = !general_advanced_; BuildPage(); });
    y += 44;
    if (general_advanced_) {
      const std::vector<std::string> languages{"auto", "chs", "cht", "eng"};
      auto language = std::find(languages.begin(), languages.end(), registry_draft_.language);
      GeneralChoice(L"原生对话框语言", {L"跟随系统", L"简体中文", L"繁體中文", L"English"},
          language == languages.end() ? 0 : static_cast<int>(language - languages.begin()),
          width, y, [this, languages](int index) {
            if (index >= 0 && index < static_cast<int>(languages.size()))
              registry_draft_.language = languages[index];
            UpdateChrome();
          }, L"重启后生效；当前统一设置中心仍以简体中文显示。");
      GeneralChoice(L"前端调试日志", {L"关闭", L"开启"}, registry_draft_.log ? 1 : 0,
          width, y, [this](int index) { if (index >= 0) registry_draft_.log = index == 1; UpdateChrome(); },
          L"用于排查问题，日常使用建议关闭。");
      BehaviorChoice("click_to_capture", L"点击候选窗口截图", on_off, width, y,
          L"截图会写入剪贴板，可能覆盖当前剪贴板。");
    }
  }
  void SaveGeneral() {
    if (!GeneralDirty() || !GeneralValid()) return;
    const auto before = general_original_, after = general_draft_;
    const auto registry_before = registry_original_, registry_after = registry_draft_;
    const auto fonts_before = font_original_, fonts = font_draft_;
    const bool font_changed = fonts != fonts_before;
    const bool style_page = page_ == Page::CandidateStyle;
    const bool yaml_changed = before != after || font_changed || cleanup_personal_overrides_;
    RunJob(style_page ? L"正在应用候选样式…" : L"正在应用通用设置…",
        [this, before, after, registry_before, registry_after,
         fonts_before, fonts, font_changed, yaml_changed] {
      return configurator_.WithMaintenance([&] {
        const auto user = WeaselUserDataPath();
        const auto custom = user / L"weasel.custom.yaml";
        const auto compiled = user / L"build" / L"weasel.yaml";
        if (!yaml_changed)
          return weasel::general::WriteRegistry(registry_before, registry_after) ? 0 : 1;
        return weasel::theme::WithCustomizationRollback(Rime(), custom, compiled, [&] {
          auto root = weasel::theme::Parse(weasel::theme::ReadThemeFile(custom));
          const auto effective = weasel::theme::Parse(weasel::theme::ReadThemeFile(compiled));
          weasel::general::Store(root, effective, before, after);
          if (font_changed) weasel::theme::StoreFontChanges(root, effective, fonts_before, fonts);
          weasel::theme::PruneEmptyPersonalOverrides(root);
          const auto removed = [&](const char* key) {
            return !weasel::theme::HasPersonalOverridePatch(root, key) &&
                weasel::theme::Member(effective, key).IsDefined();
          };
          const bool font_removed = removed(weasel::font_settings::kPath);
          const bool behavior_removed = removed(weasel::behavior::kPath);
          return weasel::theme::SaveNativeCustomization(Rime(), custom, root) &&
              weasel::theme::DeployVerified(Rime(), custom, compiled, [&](const YAML::Node& output) {
                return (!font_removed || !weasel::theme::Member(output, weasel::font_settings::kPath).IsDefined()) &&
                    (!behavior_removed || !weasel::theme::Member(output, weasel::behavior::kPath).IsDefined()) &&
                    weasel::general::Matches(output, before, after) &&
                    (!font_changed || weasel::theme::FontChangesMatch(output, fonts_before, fonts));
              }) && weasel::general::WriteRegistry(registry_before, registry_after);
        }, [] { RecordMaintenanceEvent("General settings rollback failed."); }) ? 0 : 1;
      });
    }, [this, registry_before, registry_after, style_page](bool ok) {
      if (ok) {
        LoadThemes();
        LoadGeneralSettings();
        LoadWeaselLogLevelFromRegistry();
      }
      SetStatus(ok && general_loaded_ ?
          (style_page ? L"候选样式已应用" : registry_before.language != registry_after.language ?
              L"通用设置已应用，原生界面语言将在重启后生效" : L"通用设置已应用") :
          (style_page ? L"候选样式保存或服务恢复失败，请查看日志" :
                        L"通用设置保存或服务恢复失败，请查看日志"),
          ok && general_loaded_ ? StatusKind::Success : StatusKind::Error);
      BuildPage();
    });
  }


  void BuildThemes(int width, int& y) {
    Heading(wizard_ ? L"选择候选窗口主题" : L"配色",
            wizard_ ? L"选择喜欢的浅色或深色主题，保留默认配色也可以。点击下一步设置输入方式。"
                    : L"",
            width, y);
    auto light = IconButton(Glyph::Sun, dark_theme_ ? L"浅色主题" : L"✓ 浅色主题",
        kMargin, y, 116, 34, [this] { dark_theme_ = false; BuildPage(); },
        dark_theme_ ? ButtonKind::Normal : ButtonKind::Primary);
    auto dark = IconButton(Glyph::Moon, dark_theme_ ? L"✓ 深色主题" : L"深色主题",
        kMargin + 126, y, 116, 34, [this] { dark_theme_ = true; BuildPage(); },
        dark_theme_ ? ButtonKind::Primary : ButtonKind::Normal);
    (void)light; (void)dark;
    if (width < 372) y += 44;
    IconButton(Glyph::Edit, L"新建主题", kMargin + width - 118, y, 118, 34,
               [this] {
                 const auto active = SelectedTheme();
                 OpenThemeEditor(active < themes_.size() ? themes_[active].info.color_scheme_id :
                     themes_.empty() ? std::string() : themes_.front().info.color_scheme_id, true);
               });
    y += 48;
    if (themes_.empty()) {
      Label(L"当前前端配置没有预设主题。", kMargin, y, width, 42);
      y += 50;
      return;
    }
    Label(L"候选窗口配色预览", kMargin, y, width, 24, false, true);
    y += 28;
    size_t active = SelectedTheme();
    if (active < themes_.size()) {
      HWND preview = Button(page_hwnd_, L"", ButtonKind::Preview, [] {}, Page::Theme, active);
      SetWindowLongPtrW(preview, GWL_STYLE, GetWindowLongPtrW(preview, GWL_STYLE) & ~WS_TABSTOP);
      Add(preview, kMargin, y, width, 104);
      y += 118;
    }
    const int cols = width >= 570 ? 3 : 2;
    const int card_width = (width - (cols - 1) * 12) / cols;
    for (bool custom : {true, false}) {
      Label(custom ? L"自定义主题" : L"预设主题", kMargin, y, width, 24, false, true);
      y += 28;
      size_t position = 0;
      for (size_t i = 0; i < themes_.size(); ++i) {
        if (themes_[i].info.custom != custom) continue;
        const auto id = themes_[i].info.color_scheme_id;
        const auto name = u8tow(themes_[i].info.name);
        const int x = kMargin + static_cast<int>(position % cols) * (card_width + 12);
        const int top = y + static_cast<int>(position / cols) * 106;
        HWND card = Button(page_hwnd_, name, ButtonKind::ThemeCard, [this, id] {
          themes_selected_[dark_theme_ ? 1 : 0] = id;
          BuildPage();
        }, Page::Theme, i);
        SetWindowLongPtrW(card, GWL_STYLE, GetWindowLongPtrW(card, GWL_STYLE) | WS_CLIPSIBLINGS);
        Add(card, x, top, card_width, 94);
        auto action = [&](Glyph glyph, const std::wstring& label, int offset,
                          std::function<void()> callback) {
          HWND child = Button(page_hwnd_, label, ButtonKind::ThemeAction,
                              std::move(callback), Page::Theme, i, glyph);
          SetWindowLongPtrW(child, GWL_STYLE, GetWindowLongPtrW(child, GWL_STYLE) | WS_CLIPSIBLINGS);
          Add(child, x + card_width - 33, top + offset, 27, 26);
          SetTip(child, label);
          SetWindowPos(child, HWND_TOP, 0, 0, 0, 0,
                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        };
        action(Glyph::Edit, L"编辑 " + name, 7, [this, id] { OpenThemeEditor(id, false); });
        if (custom)
          action(Glyph::Trash, L"删除 " + name, 62, [this, id] { RemoveTheme(id); });
        ++position;
      }
      if (position == 0 && custom) {
        Label(L"新建或另存的主题在这里显示。", kMargin, y, width, 30);
        y += 38;
      }
      y += static_cast<int>((position + cols - 1) / cols) * 106;
    }
  }

  void SaveThemes(std::function<void()> then) {
    if (!ThemeDirty()) {
      then();
      return;
    }
    const auto selected = themes_selected_;
    const auto original = themes_original_;
    RunJob(L"正在应用主题…", [this, selected, original] {
      return configurator_.WithMaintenance([&] {
        const auto user = WeaselUserDataPath();
        return weasel::theme::WithCustomizationRollback(Rime(), user / L"weasel.custom.yaml",
            user / L"build" / L"weasel.yaml", [&] {
          auto* api = Levers();
          if (!api) return false;
          UIStyleSettings settings;
          if (!LoadOptionalCustomization(api, settings.settings(), L"weasel.custom.yaml")) return false;
          for (size_t i = 0; i < 2; ++i) {
            if (selected[i] == original[i]) continue;
            if (!api->customize_string(settings.settings(),
                    i ? "style/color_scheme_dark" : "style/color_scheme",
                    selected[i].c_str())) return false;
          }
          if (!api->save_settings(settings.settings())) return false;
          return UIStyleSettings::DeploySelectedThemes(
              selected[0] == original[0] ? std::string() : selected[0],
              selected[1] == original[1] ? std::string() : selected[1]);
        }, [] { RecordMaintenanceEvent("Theme selection rollback failed."); }) ? 0 : 1;
      });
    }, [this, then = std::move(then)](bool ok) {
      if (ok) {
        LoadThemes();
        SetStatus(L"主题已应用", StatusKind::Success);
        BuildPage();
        then();
      } else {
        SetStatus(L"主题应用失败，请查看日志后重试", StatusKind::Error);
        BuildPage();
      }
    });
  }

  void RestoreThemeDraft(const std::array<std::string, 2>& draft) {
    LoadThemes();
    for (size_t i = 0; i < draft.size(); ++i)
      if (std::any_of(themes_.begin(), themes_.end(), [&](const ThemeChoice& item) {
            return item.info.color_scheme_id == draft[i];
          })) themes_selected_[i] = draft[i];
  }

  void OpenThemeEditor(const std::string& source, bool create) {
    auto* api = Levers();
    if (!api) return;
    UIStyleSettings settings;
    if (!LoadOptionalCustomization(api, settings.settings(), L"weasel.custom.yaml")) {
      SetStatus(L"读取主题配置失败", StatusKind::Error);
      UpdateChrome();
      return;
    }
    UIStyleSettingsDialog editor(&settings, source, create);
    if (editor.DoModal(hwnd_) != IDOK || editor.saved_code.empty()) return;
    const auto draft = themes_selected_;
    RunJob(L"正在保存主题…", [this, id = editor.saved_id, code = editor.saved_code,
                              create = editor.created] {
      return configurator_.WithMaintenance([&] {
        const auto user = WeaselUserDataPath();
        const auto custom = user / L"weasel.custom.yaml", compiled = user / L"build" / L"weasel.yaml";
        const auto expected = weasel::theme::Import(code).theme;
        return weasel::theme::WithCustomizationRollback(Rime(), custom, compiled, [&] {
          return UIStyleSettings::WriteTheme(id, code, create) &&
              weasel::theme::DeployVerified(Rime(), custom, compiled, [&](const YAML::Node& output) {
                return weasel::theme::SameConfig(
                    weasel::theme::Member(weasel::theme::Member(output, "preset_color_schemes"), id),
                    expected);
              });
        }, [] { RecordMaintenanceEvent("Theme edit rollback failed."); }) ? 0 : 1;
      });
    }, [this, draft](bool ok) {
      if (ok) RestoreThemeDraft(draft);
      SetStatus(ok ? L"主题已保存" : L"主题保存或部署失败，请查看日志",
                ok ? StatusKind::Success : StatusKind::Error);
      BuildPage();
    });
  }

  void RemoveTheme(const std::string& id) {
    auto entry = std::find_if(themes_.begin(), themes_.end(), [&](const ThemeChoice& item) {
      return item.info.color_scheme_id == id && item.info.custom;
    });
    if (entry == themes_.end()) return;
    auto fallback = std::find_if(themes_.begin(), themes_.end(), [&](const ThemeChoice& item) {
      return !item.info.custom && item.info.color_scheme_id != id;
    });
    if (fallback == themes_.end()) fallback = std::find_if(themes_.begin(), themes_.end(),
        [&](const ThemeChoice& item) { return item.info.color_scheme_id != id; });
    if (fallback == themes_.end()) return;
    const auto replacement = fallback->info.color_scheme_id;
    if (MessageBoxW(hwnd_, (L"删除自定义主题「" + u8tow(entry->info.name) +
          L"」？如果正在使用，将切换到其他可用主题。").c_str(),
          L"删除主题", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    auto draft = themes_selected_;
    for (auto& selected : draft) if (selected == id) selected = replacement;
    RunJob(L"正在删除主题…", [this, id, replacement] {
      return configurator_.WithMaintenance([&] {
        const auto user = WeaselUserDataPath();
        const auto custom = user / L"weasel.custom.yaml", compiled = user / L"build" / L"weasel.yaml";
        const auto original = weasel::theme::Parse(weasel::theme::ReadThemeFile(compiled));
        const auto old_style = weasel::theme::Member(original, "style");
        return weasel::theme::WithCustomizationRollback(Rime(), custom, compiled, [&] {
          return UIStyleSettings::DeleteTheme(id, replacement) &&
              weasel::theme::DeployVerified(Rime(), custom, compiled, [&](const YAML::Node& output) {
                const auto presets = weasel::theme::Member(output, "preset_color_schemes");
                if (weasel::theme::Member(presets, id).IsDefined()) return false;
                const auto style = weasel::theme::Member(output, "style");
                for (const auto* key : {"color_scheme", "color_scheme_dark"}) {
                  const auto prior = weasel::theme::Member(old_style, key);
                  const auto actual = weasel::theme::Member(style, key);
                  if (prior.IsScalar() && prior.Scalar() == id) {
                    if (!actual.IsScalar() || actual.Scalar() != replacement) return false;
                  } else if (!weasel::theme::SameConfig(actual, prior)) return false;
                }
                return true;
              });
        }, [] { RecordMaintenanceEvent("Theme removal rollback failed."); }) ? 0 : 1;
      });
    }, [this, draft](bool ok) {
      if (ok) RestoreThemeDraft(draft);
      SetStatus(ok ? L"自定义主题已删除" : L"删除主题失败，请查看日志",
                ok ? StatusKind::Success : StatusKind::Error);
      BuildPage();
    });
  }

  RuntimePage& Runtime(const std::string& schema) {
    auto found = runtime_.find(schema);
    if (found != runtime_.end()) return found->second;
    RuntimePage entry;
    auto* api = Rime();
    if (!RIME_API_AVAILABLE(api, get_settings) ||
        !RIME_API_AVAILABLE(api, get_setting_info) ||
        !RIME_API_AVAILABLE(api, get_setting) ||
        !RIME_API_AVAILABLE(api, select_setting) ||
        !RIME_API_AVAILABLE(api, free_string_list) ||
        !RIME_API_AVAILABLE(api, free_setting_values))
      return runtime_.emplace(schema, std::move(entry)).first->second;
    // Pin ConfigData during the entire batch, just as the Android bridge does.
    // EVO's component otherwise keeps only weak references to parsed configs.
    struct ConfigPin {
      RimeApi* api;
      RimeConfig config = {};
      ~ConfigPin() { if (config.ptr) api->config_close(&config); }
    };
    ConfigPin schema_config{api};
    ConfigPin user_config{api};
    if (RIME_API_AVAILABLE(api, schema_open))
      api->schema_open(schema.c_str(), &schema_config.config);
    if (RIME_API_AVAILABLE(api, user_config_open))
      api->user_config_open("user", &user_config.config);
    RimeStringList groups = {};
    if (!api->get_settings(schema.c_str(), &groups))
      return runtime_.emplace(schema, std::move(entry)).first->second;
    entry.loaded = true;
    for (size_t i = 0; i < groups.size; ++i) {
      RuntimeGroup group;
      group.id = groups.list[i];
      char label[2048] = {};
      Bool fixed = False;
      if (!api->get_setting_info(schema.c_str(), group.id.c_str(), label, sizeof(label), &fixed)) {
        entry.loaded = false;
        break;
      }
      group.label = u8tow(*label ? label : group.id.c_str());
      group.fixed = fixed != False;
      RimeSettingValue* values = nullptr;
      size_t count = 0;
      if (!api->get_setting(0, schema.c_str(), group.id.c_str(), &group.mode, &values, &count)) {
        entry.loaded = false;
        break;
      }
      for (size_t j = 0; j < count; ++j) {
        auto& value = values[j];
        group.values.push_back({value.value, u8tow(value.label ? value.label : value.value),
                                value.selected != False, value.selected != False});
      }
      api->free_setting_values(values, count);
      entry.groups.push_back(std::move(group));
    }
    api->free_string_list(&groups);
    if (!entry.loaded) entry.groups.clear();
    // Prefer input method controls at the top; all names/values still come from the engine.
    const auto rank = [](const std::string& id) {
      if (id == "input_types") return 0;
      if (id == "page_size") return 1;
      if (id == "aux_types") return 2;
      if (id == "fuzzy_types") return 3;
      return 4;
    };
    std::stable_sort(entry.groups.begin(), entry.groups.end(), [&](const auto& a, const auto& b) {
      return rank(a.id) < rank(b.id);
    });
    return runtime_.emplace(schema, std::move(entry)).first->second;
  }

  void InvalidateDeploymentMetadata() {
    compiled_.clear();
    runtime_.clear();
    resources_ = {};
    resource_loaded_ = false;
    attach_target_.reset();
  }

  void RefreshRuntime() {
    runtime_.clear();
    for (const auto& schema : compiled_)
      Runtime(schema.id);
  }

  void UpdateRuntimeSummaryButtons() {
    // Update the confirmed state only, including intermediate acknowledgments
    // in a queued batch. Never rebuild a focused runtime control for a badge.
    for (const auto& item : runtime_summary_buttons_) {
      const auto found = runtime_.find(item.second);
      if (found == runtime_.end()) continue;
      const auto summary = settings_summary::InputType(found->second);
      SetWindowTextW(item.first, summary.label.c_str());
      SetTip(item.first, L"输入类型：" + summary.label + L" · 点击展开或收起设置");
      InvalidateRect(item.first, nullptr, FALSE);
    }
  }

  void BuildRuntime(const std::string& schema, int x, int width, int& y) {
    auto& data = runtime_.at(schema);
    if (!data.loaded) {
      Label(L"无法读取方案运行时设置。请重新部署或重试。", x, y, width, 36);
      y += 42;
      IconButton(Glyph::Refresh, L"重试读取", x, y, 110, 34, [this, schema] {
        runtime_.erase(schema);
        BuildPage();
      });
      y += 48;
      return;
    }
    if (data.groups.empty()) {
      Label(L"此方案未声明运行时设置。", x, y, width, 36);
      y += 48;
    }
    for (size_t i = 0; i < data.groups.size(); ++i) {
      auto& group = data.groups[i];
      const bool single = group.mode != kRimeSettingMultiple && group.mode != kRimeSettingBoolean;
      const bool inline_field = single && width >= 450;
      const int field_x = inline_field ? x + 180 : x;
      const int field_width = (std::min)(width - (field_x - x), 360);
      if (i != 0) {
        Rule(x, y, width);
        y += 12;
      }
      Label(group.label + (group.fixed ? L"（方案固定）" : L""),
            x, y + (inline_field ? 6 : 0), inline_field ? 172 : width, 26, false, false, true);
      if (!inline_field) y += 30;
      if (group.mode == kRimeSettingMultiple) {
        // Do not distribute short fuzzy-syllable labels across the entire window.
        // Keep a compact left-aligned grid; long labels can fall back to one column.
        const int grid_width = (std::min)(width, 440);
        int longest = 0;
        HDC dc = GetDC(page_hwnd_);
        if (dc) {
          auto old_font = SelectObject(dc, font_);
          for (const auto& value : group.values) {
            SIZE extent{};
            if (GetTextExtentPoint32W(dc, value.label.c_str(),
                                      static_cast<int>(value.label.size()), &extent))
              longest = (std::max)(longest, Logical(extent.cx));
          }
          SelectObject(dc, old_font);
          ReleaseDC(page_hwnd_, dc);
        }
        const int cols = grid_width >= 400 && longest + 36 <= grid_width / 2 ? 2 : 1;
        const int cell_width = cols == 2 ? (std::min)(grid_width / 2, (std::max)(124, longest + 42))
                                        : (std::min)(width, (std::max)(grid_width, longest + 36));
        for (size_t j = 0; j < group.values.size(); ++j) {
          HWND control = Checkbox(group.values[j].label, x + static_cast<int>(j % cols) * cell_width,
              y + static_cast<int>(j / cols) * 30, cell_width - 6,
              group.values[j].selected, !group.fixed,
              [this, schema, i, j](bool checked) {
                runtime_.at(schema).groups[i].values[j].selected = checked;
                SaveRuntime([] {});
              });
          if (control && !group.fixed) runtime_controls_.insert(control);
        }
        y += static_cast<int>((group.values.size() + cols - 1) / cols) * 30 + 12;
      } else if (group.mode == kRimeSettingBoolean) {
        auto on = std::find_if(group.values.begin(), group.values.end(),
                               [](const auto& v) { return v.value == "true"; });
        if (on != group.values.end()) {
          HWND control = Checkbox(on->label, x, y, width, on->selected, !group.fixed,
              [this, schema, i](bool checked) {
                for (auto& v : runtime_.at(schema).groups[i].values)
                  v.selected = v.value == (checked ? "true" : "false");
                SaveRuntime([] {});
              });
          if (control && !group.fixed) runtime_controls_.insert(control);
          y += 42;
        }
      } else {
        std::vector<std::wstring> labels;
        int index = -1;
        for (size_t j = 0; j < group.values.size(); ++j) {
          labels.push_back(group.values[j].label);
          if (group.values[j].selected) index = static_cast<int>(j);
        }
        HWND control = Combo(labels, index, field_x, y, field_width, !group.fixed,
              [this, schema, i](int selected) {
                if (selected < 0) return;
                auto& values = runtime_.at(schema).groups[i].values;
                for (size_t j = 0; j < values.size(); ++j)
                  values[j].selected = j == static_cast<size_t>(selected);
                SaveRuntime([] {});
              });
        if (control && !group.fixed) runtime_controls_.insert(control);
        y += 42;
      }
    }
  }

  void SaveRuntime(std::function<void()> then) {
    // New edits remain in the UI model while the immutable batch is in flight.
    // The completion handler will send the newest outstanding state next.
    if (busy_) return;
    if (!RuntimeDirty()) {
      then();
      return;
    }
    struct Change {
      std::string schema, group;
      std::vector<std::string> values;
    };
    std::vector<Change> changes;
    for (const auto& schema : runtime_)
      for (const auto& group : schema.second.groups)
        if (!group.fixed && group.Dirty()) {
          Change change{schema.first, group.id, {}};
          for (const auto& value : group.values)
            if (value.selected) change.values.push_back(value.value);
          changes.push_back(std::move(change));
        }
    RunJob(L"正在应用输入设置…", [this, changes] {
      // The running input service owns user.yaml and the live sessions.
      // Do not restart the service or redeploy merely to change a setting.
      weasel::Client client;
      if (client.Connect()) {
        for (const auto& change : changes)
          if (!client.SelectRuntimeSetting(change.schema, change.group, change.values))
            return 1;
        return 0;
      }
      // A stopped service has no live sessions. Use the same core API
      // under the maintenance guard; never write YAML directly.
      return configurator_.WithMaintenance([&] {
        auto* api = Rime();
        for (const auto& change : changes) {
          std::vector<const char*> values;
          for (const auto& v : change.values) values.push_back(v.c_str());
          if (!api->select_setting(0, change.schema.c_str(), change.group.c_str(),
                                   values.data(), values.size()))
            return 1;
        }
        return 0;
      });
    }, [this, changes, then = std::move(then)](bool ok) {
      if (ok) {
        // Acknowledge only the submitted snapshot, never newer UI edits.
        for (const auto& change : changes) {
          auto& groups = runtime_.at(change.schema).groups;
          for (auto& group : groups) {
            if (group.id != change.group) continue;
            for (auto& value : group.values)
              value.original = std::find(change.values.begin(), change.values.end(),
                                         value.value) != change.values.end();
          }
        }
        UpdateRuntimeSummaryButtons();
        if (RuntimeDirty()) {
          SaveRuntime(std::move(then));
          return;
        }
        SetStatus(L"输入设置已应用 · 即时生效", StatusKind::Success);
        if (PageWidth() != built_width_) RebuildLayout();
        else UpdateChrome();
        then();
      } else {
        // Re-read the real state after a possibly partially applied batch.
        // Retain the user's desired values as a retryable draft.
        std::map<std::pair<std::string, std::string>, std::vector<std::string>> desired;
        for (const auto& schema : runtime_)
          for (const auto& group : schema.second.groups)
            if (!group.fixed && (group.Dirty() ||
                std::any_of(changes.begin(), changes.end(), [&](const auto& sent) {
                  return sent.schema == schema.first && sent.group == group.id;
                }))) {
              auto& values = desired[{schema.first, group.id}];
              for (const auto& value : group.values)
                if (value.selected) values.push_back(value.value);
            }
        RefreshRuntime();
        for (auto& schema : runtime_)
          for (auto& group : schema.second.groups) {
            const auto it = desired.find({schema.first, group.id});
            if (!group.fixed && it != desired.end())
              for (auto& value : group.values)
                value.selected = std::find(it->second.begin(), it->second.end(),
                                           value.value) != it->second.end();
          }
        SetStatus(L"部分输入设置未能保存，可点击应用重试", StatusKind::Error);
        RebuildLayout();
      }
    }, true);
  }

  using ResourceKind = resource_imports::Kind;
  using ResourceAction = resource_imports::Action;
  using ResourceRequest = resource_imports::Request;

  static Glyph ResourceGlyph(ResourceKind kind) {
    switch (kind) {
      case ResourceKind::Dictionary: return Glyph::Book;
      case ResourceKind::Rewrite: return Glyph::Rewrite;
      case ResourceKind::Auxiliary: return Glyph::Sliders;
    }
    return Glyph::Layers;
  }

  static const wchar_t* ResourceKindLabel(ResourceKind kind) {
    switch (kind) {
      case ResourceKind::Dictionary: return L"词库";
      case ResourceKind::Rewrite: return L"Rewrite 滤镜";
      case ResourceKind::Auxiliary: return L"辅助码";
    }
    return L"资源";
  }

  void ToggleDictionaryMenu() {
    if (busy_ || wizard_ || !ready_) return;
    if (page_ != Page::Dictionaries) {
      OpenDictionaryView(DictionaryView::Resources);
      return;
    }
    // Collapsing the group leaves the active content page alone.
    SetDictionaryExpanded(!dictionary_expanded_);
    UpdateChrome();
  }

  void OpenDictionaryView(DictionaryView view) {
    if (busy_ || wizard_ || !ready_) return;
    if (page_ != Page::Dictionaries && !DiscardChanges()) return;
    if (page_ == Page::Dictionaries && dictionary_view_ == view &&
        (view == DictionaryView::UserWords ||
         (view == DictionaryView::Resources && resource_loaded_))) {
      SetDictionaryExpanded(true);
      if (view == DictionaryView::UserWords) RefreshUserDictionaryList();
      UpdateChrome();
      return;
    }
    ChangePage(Page::Dictionaries, view);
  }

  void BuildDictionaries(int width, int& y) {
    switch (dictionary_view_) {
      case DictionaryView::Resources: BuildResourceImports(width, y); break;
      case DictionaryView::UserWords: BuildUserWords(width, y); break;
      case DictionaryView::Library: BuildResourceLibrary(width, y); break;
    }
  }

  // A catalog refresh may compile declarations without deploying the
  // workspace; asset-only operations may also leave the engine unchanged.
  void RefreshAfterResourceOperation(size_t revision) {
    const bool pending = WanxiangDeploymentPending();
    if (!pending && revision == configurator_.WorkspaceRevision()) return;
    ready_ = !pending && WorkspaceReady();
    deployment_pending_ = !ready_;
    if (ready_) {
      LoadSchemas();
      RefreshRuntime();
      LoadThemes();
    } else {
      InvalidateDeploymentMetadata();
    }
  }

  void ReloadResourceCatalog(bool refresh) {
    if (busy_) return;
    const auto revision = configurator_.WorkspaceRevision();
    auto result = std::make_shared<resource_imports::Catalog>();
    auto error = std::make_shared<std::string>();
    RunJob(refresh ? L"正在准备构建资源声明…" : L"正在读取词库资源…",
           [this, result, error, refresh] {
             const int code = refresh ? resource_imports::RefreshDeclarations(configurator_, *error) : 0;
             *result = resource_imports::ReadCatalog();
             return code || !result->error.empty() ? 1 : 0;
           }, [this, result, error, revision](bool ok) {
             RefreshAfterResourceOperation(revision);
             resources_ = std::move(*result);
             resource_loaded_ = true;
             SetStatus(ok ? L"构建资源已读取" :
                       L"构建资源读取失败：" + u8tow(!error->empty() ? *error :
                           !resources_.error.empty() ? resources_.error : "Maintenance unavailable"),
                       ok ? StatusKind::Success : StatusKind::Error);
             BuildPage();
           });
  }

  void RunResourceRequest(ResourceRequest request,
                          std::wstring success = L"资源已更新") {
    if (busy_) return;
    auto error = std::make_shared<std::string>();
    auto result = std::make_shared<resource_imports::Catalog>();
    const bool from_library = attach_target_.has_value();
    const auto revision = configurator_.WorkspaceRevision();
    RunJob(L"正在更新构建资源…",
           [this, request, error, result] {
             const int code = resource_imports::Apply(configurator_, request, *error);
             *result = resource_imports::ReadCatalog();
             return code;
           }, [this, error, result, from_library, revision,
                success = std::move(success)](bool ok) {
             const bool deployed = revision != configurator_.WorkspaceRevision();
             RefreshAfterResourceOperation(revision);
             resources_ = std::move(*result);
             resource_loaded_ = true;
             if (ok) {
               if (from_library) {
                 dictionary_view_ = DictionaryView::Resources;
                 attach_target_.reset();
                 scroll_ = 0;
               }
             }
             SetStatus(ok ? success + (deployed ? L" · 已部署" : L"") :
                       L"资源操作失败：" + u8tow(error->empty() ? "Maintenance unavailable" : *error),
                       ok ? StatusKind::Success : StatusKind::Error);
             if (!ok) MessageBoxW(hwnd_, status_.c_str(), L"词库导入", MB_OK | MB_ICONERROR);
             BuildPage();
           });
  }

  size_t ResourceOwners(ResourceKind kind, const std::string& symbol) const {
    size_t count = 0;
    for (const auto& scheme : resources_.schemes)
      if (std::any_of(scheme.resources.begin(), scheme.resources.end(), [&](const auto& r) {
            return r.kind == kind && r.symbol == symbol;
          })) ++count;
    return count;
  }

  void ImportResource(const std::string& scheme, const resource_imports::Resource& resource,
                      const std::string& replace_file = {}) {
    const auto paths = PickResourcePaths(hwnd_,
        L"*" + u8tow(std::string(resource_imports::Suffix(resource.kind))),
        replace_file.empty() && resource.kind != ResourceKind::Auxiliary);
    if (paths.empty()) return;
    const auto file = paths.front().filename().u8string();
    if (!replace_file.empty() && file != replace_file) {
      MessageBoxW(hwnd_, L"重新导入请选择原文件名。不同文件名请使用新增资源。",
                  L"词库导入", MB_OK | MB_ICONINFORMATION);
      return;
    }
    const auto message = L"将所选 " + std::to_wstring(paths.size()) + L" 个文件加入资源库，并挂载到 " +
        u8tow(resource.label) + L"。同名构建资源由所有声明它的方案共享；整批只部署一次，失败时恢复原文件。";
    if (MessageBoxW(hwnd_, message.c_str(), L"词库导入", MB_YESNO | MB_ICONQUESTION) != IDYES)
      return;
    ResourceRequest request{ResourceAction::Import, resource.kind, scheme, resource.symbol, file, paths.front()};
    if (paths.size()>1)
      for (const auto& path : paths) request.imports.push_back({path.filename().u8string(),path});
    RunResourceRequest(std::move(request),
        L"已将 " + std::to_wstring(paths.size()) + L" 个文件挂载到「" +
        u8tow(resource.label) + L"」");
  }

  void BuildResourceImports(int width, int& y) {
    Heading(L"词库导入", L"取消勾选可临时停用。移除挂载后，文件仍在资源库。",
            width, y);
    IconButton(Glyph::Refresh, L"刷新构建资源", kMargin, y, 128, 34,
               [this] { ReloadResourceCatalog(true); });
    IconButton(Glyph::Layers, L"资源库", kMargin + 138, y, 98, 34,
               [this] { attach_target_.reset(); OpenDictionaryView(DictionaryView::Library); });
    y += 46;
    if (!resource_loaded_) {
      Label(L"正在读取构建资源…", kMargin, y, width, 28, false, true);
      y += 36;
      return;
    }
    if (!resources_.error.empty()) {
      Label(L"资源读取异常：" + u8tow(resources_.error), kMargin, y, width, 58);
      y += 66;
      return;
    }
    if (resources_.incomplete) {
      Label(L"部分方案尚未编译声明。导入时会先准备这些声明；也可点击刷新构建资源。",
            kMargin, y, width, 44, false, true);
      y += 52;
    }
    if (resources_.schemes.empty()) {
      Label(L"当前没有可管理的输入方案。", kMargin, y, width, 38);
      y += 46;
      return;
    }
    std::vector<std::wstring> labels;
    int index = 0;
    for (size_t i = 0; i < resources_.schemes.size(); ++i) {
      const auto& s = resources_.schemes[i];
      labels.push_back(u8tow(s.name) + L"  ·  " + u8tow(s.id));
      if (s.id == resource_scheme_) index = static_cast<int>(i);
    }
    resource_scheme_ = resources_.schemes[index].id;
    IconLabel(Glyph::Keyboard, L"输入方案", kMargin, y, width, 26);
    y += 30;
    Combo(labels, index, kMargin, y, (std::min)(width, 390), true, [this](int selected) {
      if (selected < 0 || static_cast<size_t>(selected) >= resources_.schemes.size()) return;
      resource_scheme_ = resources_.schemes[selected].id;
      BuildPage();
    });
    y += 46;
    const auto& scheme = resources_.schemes[index];
    if (!scheme.error.empty()) {
      Label(L"此方案需要刷新构建声明：" + u8tow(scheme.error), kMargin, y, width, 54);
      y += 62;
      return;
    }
    if (scheme.resources.empty()) {
      Label(L"此方案没有声明可管理的构建资源。", kMargin, y, width, 40);
      y += 48;
      return;
    }
    for (auto kind : {ResourceKind::Dictionary, ResourceKind::Rewrite, ResourceKind::Auxiliary}) {
      bool first = true;
      for (const auto& resource : scheme.resources) {
        if (resource.kind != kind) continue;
        if (first) {
          IconLabel(ResourceGlyph(kind), ResourceKindLabel(kind), kMargin, y, width, 28);
          y += 34;
          first = false;
        }
        const int top = y, x = kMargin + 12, inner = width - 24;
        in_card_ = true;
        y += 12;
        const bool inline_actions = resource.importable && inner >= 500;
        const int title_width = inline_actions ? inner - 254 : inner;
        const int title_y = y;
        IconLabel(ResourceGlyph(kind), u8tow(resource.label), x, y, title_width, 28);
        y += 30;
        auto owners = ResourceOwners(kind, resource.symbol);
        std::wstring description = u8tow(resource.symbol);
        if (owners > 1) description += L"  ·  " + std::to_wstring(owners) + L" 个方案共享";
        Label(description, x + 26, y, title_width - 26, 26, false, true);
        y += 28;
        if (resource.importable) {
          const int action_x = inline_actions ? x + inner - 244 : x;
          const int action_y = inline_actions ? title_y + 9 : y;
          IconButton(Glyph::FileIn, L"导入文件", action_x, action_y, 104, 32,
                     [this, id = scheme.id, resource] { ImportResource(id, resource); });
          IconButton(Glyph::Link, L"挂载已有资源", action_x + 114, action_y, 130, 32,
                     [this, id = scheme.id, resource] {
                       attach_target_ = ResourceRequest{ResourceAction::Attach, resource.kind,
                                                        id, resource.symbol, {}, {}};
                       OpenDictionaryView(DictionaryView::Library);
                     });
          if (!inline_actions) y += 40;
        }
        if (!resource.warning.empty()) {
          Label(L"挂载状态异常：" + u8tow(resource.warning), x, y, inner, 44, false, true);
          y += 50;
        }
        if (!resource.importable) {
          Label(L"无法追加此资源：" + u8tow(resource.reason), x, y, inner, 46, false, true);
          y += 54;
        }
        bool has_binding = false;
        for (const auto& b : resources_.bindings) {
          if (b.kind != kind || b.symbol != resource.symbol) continue;
          has_binding = true;
          Rule(x, y, inner);
          y += 9;
          const auto asset = std::find_if(resources_.assets.begin(), resources_.assets.end(),
              [&](const auto& a) { return a.kind == b.kind && a.file == b.file; });
          const bool missing = asset == resources_.assets.end() || asset->missing;
          const auto text = asset == resources_.assets.end() ? b.file : asset->name;
          const auto label = u8tow(text) + (missing ? L"（文件缺失）" : L"");
          Checkbox(label, x, y, inner, b.enabled,
                   b.enabled || (!missing && resource.importable),
                   [this, id = scheme.id, b](bool enabled) {
                     RunResourceRequest({enabled ? ResourceAction::Enable : ResourceAction::Disable,
                                         b.kind, id, b.symbol, b.file, {}});
                   });
          y += 32;
          const bool downloaded = asset != resources_.assets.end() && asset->downloaded;
          Label(u8tow(b.file) + (downloaded ? L" · 方案附加包" : L""),
                x + 22, y, inner - 22, 24, false, true);
          y += 28;
          auto replace = IconButton(Glyph::FileIn, L"重新导入", x, y, 100, 30,
                   [this, id = scheme.id, resource, b] { ImportResource(id, resource, b.file); });
          EnableWindow(replace, resource.importable);
          IconButton(Glyph::Unlink, L"移除挂载", x + 110, y, 104, 30, [this, id = scheme.id, b] {
            const auto prompt = b.kind == ResourceKind::Auxiliary
                                    ? L"移除挂载并恢复方案的辅助码？文件仍保留在资源库。"
                                    : L"移除这个共享资源的挂载？文件仍保留在资源库。";
            if (MessageBoxW(hwnd_, prompt,
                            L"词库导入", MB_YESNO | MB_ICONQUESTION) == IDYES)
              RunResourceRequest({ResourceAction::RemoveBinding, b.kind, id, b.symbol, b.file, {}});
          });
          y += 40;
        }
        if (!has_binding) {
          Label(L"尚未导入附加资源", x, y, inner, 26, false, true);
          y += 30;
        }
        y += 4;
        in_card_ = false;
        cards_.push_back({kMargin, top, kMargin + width, y});
        y += 12;
      }
    }
  }

  void BuildResourceLibrary(int width, int& y) {
    IconButton(Glyph::ArrowLeft, L"返回词库导入", kMargin, y, 142, 30,
               [this] { OpenDictionaryView(DictionaryView::Resources); });
    y += 42;
    Heading(attach_target_ ? L"选择已有资源" : L"资源库",
            attach_target_ ? L"选择同类型文件并挂载到当前构建资源。"
                           : L"这里保留所有已导入的文件。移除挂载不会自动删除文件。",
            width, y);
    if (!resource_loaded_) {
      Label(L"正在读取资源库…", kMargin, y, width, 28);
      y += 36;
      return;
    }
    if (!resources_.error.empty()) {
      Label(u8tow(resources_.error), kMargin, y, width, 54);
      y += 62;
      IconButton(Glyph::Refresh, L"刷新构建资源", kMargin, y, 128, 32,
                 [this] { ReloadResourceCatalog(true); });
      y += 42;
      return;
    }
    bool any = false;
    for (const auto& asset : resources_.assets) {
      if (attach_target_ && attach_target_->kind != asset.kind) continue;
      any = true;
      const int top = y, x = kMargin + 12, inner = width - 24;
      in_card_ = true;
      y += 12;
      IconLabel(ResourceGlyph(asset.kind), u8tow(asset.name), x, y, inner, 28);
      y += 30;
      size_t used = 0;
      for (const auto& b : resources_.bindings)
        if (b.kind == asset.kind && b.file == asset.file) ++used;
      Label(std::wstring(ResourceKindLabel(asset.kind)) + L" · " + u8tow(asset.file) +
            L" · " + std::to_wstring(used) + L" 处挂载" +
            (asset.missing ? L" · 文件缺失" : L""), x, y, inner, 44, false, true);
      y += 48;
      if (attach_target_) {
        auto request = *attach_target_;
        request.file = asset.file;
        auto button = IconButton(Glyph::Link, L"挂载", x, y, 92, 32,
                         [this, request] { RunResourceRequest(request); }, ButtonKind::Primary);
        EnableWindow(button, !asset.missing);
      } else {
        auto button = IconButton(Glyph::Trash, L"删除文件", x, y, 108, 32, [this, asset] {
          if (MessageBoxW(hwnd_, L"删除资源库中的这个文件？此操作不能撤销。",
                          L"词库导入", MB_YESNO | MB_ICONWARNING) == IDYES)
            RunResourceRequest({ResourceAction::DeleteAsset, asset.kind, {}, {}, asset.file, {}});
        });
        EnableWindow(button, used == 0);
      }
      y += 44;
      in_card_ = false;
      cards_.push_back({kMargin, top, kMargin + width, y});
      y += 12;
    }
    if (!any) {
      Label(attach_target_ ? L"没有同类型资源，请返回并导入文件。" : L"资源库为空。",
            kMargin, y, width, 38);
      y += 46;
    }
  }

  bool LoadDictionaries() {
    // Discover local database directories without opening LevelDB handles.
    // The input service can own every active UserDB exclusively; opening
    // them from the settings process is neither necessary nor reliable.
    auto names = weasel::DiscoverLocalUserDictionaries(WeaselUserDataPath());
    const bool was_failed = dictionary_scan_failed_;
    dictionary_scan_failed_ = !names.has_value();
    if (!names) {
      dictionaries_.clear();
      dictionary_.clear();
      if (!was_failed)
        RecordMaintenanceEvent("Cannot enumerate local UserDB directories.");
      return !was_failed;
    }
    const bool changed = was_failed || dictionaries_ != *names;
    dictionaries_ = std::move(*names);
    if (std::find(dictionaries_.begin(), dictionaries_.end(), dictionary_) == dictionaries_.end())
      dictionary_ = dictionaries_.empty() ? L"" : dictionaries_.front();
    return changed;
  }

  std::vector<std::wstring> DictionaryOptions() const {
    if (dictionaries_.empty()) {
      return {dictionary_scan_failed_ ? L"无法读取用户词库目录" : L"暂无用户词典"};
    }
    return dictionaries_;
  }

  void RefreshUserDictionaryList() {
    if (busy_ || !IsWindowEnabled(hwnd_) || page_ != Page::Dictionaries ||
        dictionary_view_ != DictionaryView::UserWords || !dictionary_combo_ ||
        weasel::MaintenanceOperationActive() ||
        SendMessageW(dictionary_combo_, CB_GETDROPPEDSTATE, 0, 0))
      return;
    if (!LoadDictionaries()) return;
    // Update only the dictionary selector and its actions. Do not rebuild
    // the page or discard a sync-ID edit while a new database appears.
    SendMessageW(dictionary_combo_, WM_SETREDRAW, FALSE, 0);
    SendMessageW(dictionary_combo_, CB_RESETCONTENT, 0, 0);
    for (const auto& name : DictionaryOptions())
      SendMessageW(dictionary_combo_, CB_ADDSTRING, 0,
                   reinterpret_cast<LPARAM>(name.c_str()));
    const auto selected = std::find(dictionaries_.begin(), dictionaries_.end(), dictionary_);
    SendMessageW(dictionary_combo_, CB_SETCURSEL,
                 dictionaries_.empty() ? 0 :
                     static_cast<WPARAM>(selected - dictionaries_.begin()), 0);
    const bool available = !dictionary_scan_failed_ && !dictionary_.empty();
    EnableWindow(dictionary_combo_, available);
    SendMessageW(dictionary_combo_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(dictionary_combo_, nullptr, TRUE);
    for (HWND button : dictionary_buttons_) EnableWindow(button, available);
  }

  void BuildUserWords(int width, int& y) {
    Heading(L"用户词管理", L"使用「词典名.userdb.tsv」快照。操作词典时会短暂停止输入。", width, y);
    const int top = y, left = kMargin + 16, inner = width - 32;
    in_card_ = true;
    y += 16;
    IconLabel(Glyph::Database, L"用户词典", left, y, inner - 94, 26);
    IconButton(Glyph::Refresh, L"同步", left + inner - 84, y - 3, 84, 32,
               [this] { Sync(); });
    y += 40;
    Label(L"同步目录", left, y, inner, 24, false, false, true);
    y += 28;
    const auto sync_dir = configurator_.SyncDirectory();
    Label(sync_dir.wstring(), left, y, inner, 42, false, true, false, true);
    y += 46;
    IconButton(Glyph::Folder, L"更改路径", left, y, 118, 34,
               [this, sync_dir] { ChangeSyncDirectory(sync_dir); });
    IconButton(Glyph::FolderOpen, L"打开同步目录", left + 128, y, 146, 34,
               [this, sync_dir] { OpenSyncDirectory(sync_dir); });
    y += 47;
    Label(L"同步 ID", left, y, inner, 24, false, false, true);
    y += 28;
    const auto sync_id = configurator_.SyncId();
    HWND id_edit = Control(page_hwnd_, L"EDIT", sync_id,
        WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL);
    SendMessageW(id_edit, EM_LIMITTEXT, 255, 0);
    Add(id_edit, left, y, inner - 142, 34);
    SetTip(id_edit, L"设备 ID 对应同步目录下的设备文件夹名称");
    auto rename = IconButton(Glyph::Edit, L"修改同步 ID", left + inner - 132,
        y, 132, 34, [this, id_edit, sync_id] {
          ChangeSyncId(id_edit, sync_id);
        });
    EnableWindow(id_edit, !sync_id.empty());
    EnableWindow(rename, !sync_id.empty());
    y += 40;
    if (sync_id.empty()) {
      Label(L"尚未生成同步 ID，请先完成部署。", left, y, inner, 24, false, true);
      y += 28;
    }
    y += 7;
    Rule(left, y, inner);
    y += 15;
    const int selected = static_cast<int>(std::find(dictionaries_.begin(),
        dictionaries_.end(), dictionary_) - dictionaries_.begin());
    const bool available = !dictionary_scan_failed_ && !dictionaries_.empty();
    dictionary_combo_ = Combo(DictionaryOptions(), selected, left, y,
        (std::min)(inner, 390), available, [this](int i) {
          if (i >= 0 && static_cast<size_t>(i) < dictionaries_.size())
            dictionary_ = dictionaries_[i];
        });
    y += 48;
    Rule(left, y, inner);
    y += 15;
    struct Operation { const wchar_t* label; const wchar_t* command; Glyph icon; };
    static constexpr std::array<Operation, 4> operations = {{
        {L"备份", L"backup", Glyph::Archive}, {L"恢复", L"restore", Glyph::History},
        {L"导出", L"export", Glyph::FileOut}, {L"导入", L"import", Glyph::FileIn}}};
    const int columns = inner >= 382 ? 4 : 2;
    const int button_width = (std::min)(112, (inner - (columns - 1) * 10) / columns);
    for (size_t i = 0; i < operations.size(); ++i) {
      const auto& op = operations[i];
      auto button = IconButton(op.icon, op.label,
          left + static_cast<int>(i % columns) * (button_width + 10),
          y + static_cast<int>(i / columns) * 44, button_width, 34,
          [this, command = std::wstring(op.command)] { DictOperation(command); });
      dictionary_buttons_.push_back(button);
      EnableWindow(button, available);
    }
    // Only this page observes the user directory. Refresh its names, not DB
    // contents, at a modest cadence while the page is visible.
    SetTimer(hwnd_, kUserDictionaryRefreshTimer, 2000, nullptr);
    y += static_cast<int>((operations.size() + columns - 1) / columns) * 44 + 4;
    in_card_ = false;
    cards_.push_back({kMargin, top, kMargin + width, y});
    y += 16;
    BuildWebDav(width, y);
  }

  struct WebDavForm {
    weasel::webdav::detail::AddressFields address;
    std::wstring username, password;
    weasel::webdav::ScheduleMode schedule_mode = weasel::webdav::ScheduleMode::Off;
    unsigned interval_minutes = 60;
    std::wstring daily_time = L"03:00";
  };

  static constexpr unsigned kWebDavIntervals[] = {15, 30, 60, 120, 240, 480, 720, 1440};

  void LoadWebDavSchedule(WebDavForm& draft) {
    using namespace weasel::webdav;
    const auto schedule = ReadScheduleConfiguration().schedule;
    draft.schedule_mode = schedule.mode;
    if (schedule.mode == ScheduleMode::Interval) {
      draft.interval_minutes = schedule.minutes;
    } else if (schedule.mode == ScheduleMode::Daily) {
      wchar_t time[6]{};
      std::swprintf(time, _countof(time), L"%02u:%02u",
                    schedule.minutes / 60, schedule.minutes % 60);
      draft.daily_time = time;
    }
  }

  void BuildWebDav(int width, int& y) {
    const int top = y, left = kMargin + 16, inner = width - 32;
    in_card_ = true;
    y += 16;
    IconLabel(Glyph::Globe, L"WebDAV 同步", left, y, inner - 112, 26);
    IconButton(webdav_open_ ? Glyph::ChevronUp : Glyph::ChevronDown,
               webdav_open_ ? L"收起设置" : L"展开设置",
               left + inner - 106, y - 3, 106, 32, [this] {
                 webdav_open_ = !webdav_open_;
                 if (webdav_open_ && !webdav_draft_) {
                   auto& draft = webdav_draft_.emplace();
                   std::wstring error;
                   if (auto saved = weasel::webdav::LoadSettings(error)) {
                     if (auto address = weasel::webdav::detail::SplitAddress(
                             saved->server)) {
                       draft.address = std::move(*address);
                       if (!saved->collection.empty()) {
                         if (!draft.address.directory.empty()) draft.address.directory += L'/';
                         draft.address.directory += saved->collection;
                       }
                     }
                     draft.username = std::move(saved->username);
                     draft.password = std::move(saved->password);
                   }
                   LoadWebDavSchedule(draft);
                   if (!error.empty()) SetStatus(error, StatusKind::Error);
                 }
                 BuildPage();
               });
    y += 43;
    if (webdav_open_ && webdav_draft_) {
      using weasel::webdav::detail::ResolveAddress;
      auto& draft = *webdav_draft_;
      constexpr int label_width = 104, protocol_width = 98, port_width = 110;
      const int field_x = left + label_width, field_width = inner - label_width;
      auto edit = [&](const std::wstring& value, int x, int w,
                      unsigned limit, DWORD extra = 0) {
        HWND input = Control(page_hwnd_, L"EDIT", value,
                             WS_TABSTOP | ES_AUTOHSCROLL | extra, WS_EX_CLIENTEDGE);
        if (input) {
          SendMessageW(input, EM_SETLIMITTEXT, limit, 0);
          Add(input, x, y, w, 34);
        }
        return input;
      };
      HWND preview = Control(page_hwnd_, L"STATIC", L"",
                             SS_LEFT | SS_NOPREFIX | SS_NOTIFY, 0, small_);
      const auto update_preview = [this, preview] {
        if (!preview) return;
        const auto& fields = webdav_draft_->address;
        const auto address = ResolveAddress(fields);
        std::wstring text = L"示例 https://nas.example.com:5006/home/rime-sync/";
        const auto directory = address ? address->RelativeDirectory() : std::nullopt;
        if (!fields.directory.empty() && !fields.RelativeDirectory()) {
          text = L"远端目录请填写相对路径，开头不能加 /";
        } else if (address && directory) {
          text = L"同步地址 " + address->Origin() + *directory + L"/";
        }
        SetWindowTextW(preview, text.c_str());
        SetTip(preview, text);
      };

      Label(L"服务器地址", left, y + 5, label_width - 8, 26);
      const auto protocol = Combo({L"https", L"http"}, draft.address.secure ? 0 : 1,
          field_x, y + 1, protocol_width, true, [this, update_preview](int index) {
            webdav_draft_->address.secure = index == 0;
            update_preview();
          });
      const auto host = edit(draft.address.host, field_x + protocol_width + 8,
                             field_width - protocol_width - port_width - 8, 1024);
      SendMessageW(host, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"nas.example.com"));
      const int port_x = left + inner - port_width;
      Label(L"端口", port_x + 8, y + 5, 32, 26);
      const auto port = edit(draft.address.port, port_x + 44, port_width - 44, 5, ES_NUMBER);
      SendMessageW(port, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"默认"));
      y += 42;

      Label(L"远端目录", left, y + 5, label_width - 8, 26);
      const auto directory = edit(draft.address.directory, field_x, field_width, 512);
      SendMessageW(directory, EM_SETCUEBANNER, TRUE,
                   reinterpret_cast<LPARAM>(L"home/rime-sync"));
      y += 40;
      Label(L"相对路径开头不能加 /，例如 home/rime-sync。",
            left, y, inner, 22, false, true);
      y += 23;
      if (preview) Add(preview, left, y, inner, 36);
      y += 43;

      if (host) actions_[host] = [this, protocol, port, directory, update_preview](WORD code, HWND ctl) {
        auto& fields = webdav_draft_->address;
        if (code == EN_CHANGE) {
          fields.host = ControlText(ctl);
          update_preview();
        } else if (code == EN_KILLFOCUS) {
          const auto address = ResolveAddress(fields);
          if (!address) return;
          fields = *address;
          SendMessageW(protocol, CB_SETCURSEL, fields.secure ? 0 : 1, 0);
          if (ControlText(ctl) != fields.host) SetWindowTextW(ctl, fields.host.c_str());
          if (ControlText(port) != fields.port) SetWindowTextW(port, fields.port.c_str());
          if (ControlText(directory) != fields.directory)
            SetWindowTextW(directory, fields.directory.c_str());
          update_preview();
        }
      };
      if (port) actions_[port] = [this, update_preview](WORD code, HWND ctl) {
        if (code != EN_CHANGE) return;
        webdav_draft_->address.port = ControlText(ctl);
        update_preview();
      };
      if (directory) actions_[directory] = [this, update_preview](WORD code, HWND ctl) {
        if (code != EN_CHANGE) return;
        webdav_draft_->address.directory = ControlText(ctl);
        update_preview();
      };
      update_preview();

      for (bool secret : {false, true}) {
        Label(secret ? L"密码或授权码" : L"用户名", left, y + 5, label_width - 8, 26);
        const auto input = edit(secret ? draft.password : draft.username,
            field_x, field_width, secret ? 512 : 256, secret ? ES_PASSWORD : 0);
        if (input) actions_[input] = [this, secret](WORD code, HWND ctl) {
          if (code != EN_CHANGE) return;
          auto& field = secret ? webdav_draft_->password : webdav_draft_->username;
          field = ControlText(ctl);
        };
        y += 42;
      }
      using namespace weasel::webdav;
      constexpr int mode_width = 118;
      Label(L"定时同步", left, y + 5, label_width - 8, 26);
      Combo({L"关闭", L"固定间隔", L"每天定点"}, static_cast<int>(draft.schedule_mode),
            field_x, y + 1, mode_width, true, [this](int index) {
              if (index < 0 || index > static_cast<int>(ScheduleMode::Daily)) return;
              webdav_draft_->schedule_mode = static_cast<ScheduleMode>(index);
              BuildPage();
            });
      const int schedule_x = field_x + mode_width + 8;
      const int schedule_width = field_width - mode_width - 8;
      if (draft.schedule_mode == ScheduleMode::Interval) {
        std::vector<std::wstring> labels;
        int selected = 2;
        for (unsigned minutes : kWebDavIntervals) {
          if (minutes == draft.interval_minutes) selected = static_cast<int>(labels.size());
          labels.push_back(minutes < 60 ? L"每 " + std::to_wstring(minutes) + L" 分钟"
                                        : L"每 " + std::to_wstring(minutes / 60) + L" 小时");
        }
        Combo(labels, selected, schedule_x, y + 1, schedule_width, true, [this](int index) {
          if (index >= 0 && static_cast<size_t>(index) < _countof(kWebDavIntervals))
            webdav_draft_->interval_minutes = kWebDavIntervals[index];
        });
      } else if (draft.schedule_mode == ScheduleMode::Daily) {
        const auto time = edit(draft.daily_time, schedule_x, schedule_width, 5);
        if (time) {
          SendMessageW(time, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"HH:mm"));
          actions_[time] = [this](WORD code, HWND ctl) {
            if (code == EN_CHANGE) webdav_draft_->daily_time = ControlText(ctl);
          };
        }
      }
      y += 42;
      if (draft.schedule_mode != ScheduleMode::Off) {
        Label(L"保存后生效。输入服务运行且电脑空闲时执行。", left, y, inner, 22,
              false, true);
        y += 30;
      }

      constexpr int gap = 8;
      const int button = (inner - 2 * gap) / 3;
      IconButton(Glyph::Check, L"保存设置", left, y, button, 34,
                 [this] { SaveWebDavConfig(true); });
      IconButton(Glyph::Link, L"测试连接", left + button + gap, y, button, 34,
                 [this] { TestWebDav(); });
      IconButton(Glyph::Refresh, L"保存并同步", left + 2 * (button + gap),
                 y, button, 34, [this] { StartWebDav(); }, ButtonKind::Primary);
      y += 48;
      const auto last = ReadScheduledSyncResult();
      std::tm local{};
      if (last.finished_at > 0 && LocalSyncTime(last.finished_at, local)) {
        wchar_t time[32]{};
        if (std::wcsftime(time, _countof(time), L"%Y-%m-%d %H:%M", &local)) {
          auto line = std::wstring(last.exit_code == 0 ? L"上次定时同步成功  " :
                                                         L"上次定时同步失败  ");
          Label(line + time, left, y - 5, inner, 24, false, true);
          y += 25;
        }
      }
    }
    in_card_ = false;
    cards_.push_back({kMargin, top, kMargin + width, y});
    y += 16;
  }

  std::optional<weasel::webdav::Settings> ReadWebDavConfig(bool allow_clear = false) {
    if (busy_ || !webdav_draft_) return std::nullopt;
    const auto& draft = *webdav_draft_;
    if (allow_clear && weasel::webdav::detail::Trim(draft.address.host).empty())
      return weasel::webdav::Settings{};
    const auto address = weasel::webdav::detail::ResolveAddress(draft.address);
    const auto directory = address ? address->RelativeDirectory() : std::nullopt;
    if (!address || !directory) {
      SetStatus(address ? L"远端目录请填写相对路径，开头不能加 /"
                        : L"请填写有效的服务器地址和端口（1–65535）", StatusKind::Error);
      UpdateChrome();
      return std::nullopt;
    }
    return weasel::webdav::Settings{address->Origin(), *directory,
                                    draft.username, draft.password};
  }

  std::optional<weasel::webdav::Settings> SaveWebDavConfig(bool report) {
    auto settings = ReadWebDavConfig(report);
    if (!settings) return std::nullopt;
    using namespace weasel::webdav;
    Schedule schedule;
    if (!settings->server.empty()) {
      const auto& draft = *webdav_draft_;
      schedule.mode = draft.schedule_mode;
      if (schedule.mode == ScheduleMode::Interval) {
        schedule.minutes = draft.interval_minutes;
      } else if (schedule.mode == ScheduleMode::Daily) {
        const auto minutes = ParseDailyTime(draft.daily_time);
        if (!minutes) {
          SetStatus(L"定时时间请使用 24 小时格式，例如 03:00", StatusKind::Error);
          UpdateChrome();
          return std::nullopt;
        }
        schedule.minutes = *minutes;
      }
    }
    std::wstring error;
    const auto previous = LoadSettings(error);
    const bool target_changed = !previous || previous->server != settings->server ||
        previous->collection != settings->collection || previous->username != settings->username ||
        previous->password != settings->password;
    if (!SaveSettings(*settings, error)) {
      SetStatus(error, StatusKind::Error);
      UpdateChrome();
      return std::nullopt;
    }
    const auto current = ReadScheduleConfiguration();
    if (!(schedule == current.schedule) || (target_changed && schedule.mode != ScheduleMode::Off)) {
      if (!WriteScheduleConfiguration(schedule)) {
        SetStatus(L"连接配置已保存，定时同步设置写入失败", StatusKind::Error);
        UpdateChrome();
        return std::nullopt;
      }
      const HWND server = FindWindowW(WEASEL_IPC_WINDOW, nullptr);
      const auto message = ScheduleChangedMessage();
      if (server && message) PostMessageW(server, message, 0, 0);
    }
    if (settings->server.empty()) webdav_draft_->schedule_mode = ScheduleMode::Off;
    if (report) {
      SetStatus(settings->server.empty() ? L"已清除 WebDAV 设置" : L"WebDAV 设置已保存",
                StatusKind::Success);
      if (settings->server.empty()) BuildPage();
      UpdateChrome();
    }
    return settings;
  }

  void TestWebDav() {
    auto settings = ReadWebDavConfig();
    if (!settings) return;
    auto error = std::make_shared<std::wstring>();
    RunJob(L"正在测试 WebDAV 连接…",
           [settings = std::move(*settings), error] {
             return weasel::webdav::TestConnection(settings, *error) ? 0 : 1;
           }, [this, error](bool ok) {
      SetStatus(ok ? L"WebDAV 远端目录可访问"
                   : error->empty() ? L"WebDAV 连接测试失败" : *error,
                ok ? StatusKind::Success : StatusKind::Error);
      UpdateChrome();
    });
  }

  void StartWebDav() {
    if (weasel::MaintenanceOperationActive()) return;
    auto settings = SaveWebDavConfig(false);
    if (!settings) return;
    auto result = std::make_shared<weasel::webdav::Outcome>();
    RunJob(L"正在通过 WebDAV 同步用户词库…",
           [this, settings = std::move(*settings), result] {
             return configurator_.SyncWebDav(settings, *result);
           }, [this, result](bool ok) {
             auto summary = L"上传 " + std::to_wstring(result->uploaded) +
                            L" 个，下载 " + std::to_wstring(result->downloaded) + L" 个";
             if (result->conflicts)
               summary += L"，同名冲突 " + std::to_wstring(result->conflicts) + L" 个";
             if (ok) {
               SetStatus(L"WebDAV 同步完成，" + summary, StatusKind::Success);
               UpdateChrome();
               return;
             }
             SetStatus(L"WebDAV 同步有未完成项，" + summary, StatusKind::Error);
             UpdateChrome();
             auto details = result->error.empty() ? summary : result->error + L"\n" + summary;
             for (size_t i = 0; i < result->failures.size() && i < 4; ++i)
               details += L"\n" + result->failures[i];
             if (result->failures.size() > 4)
               details += L"\n另有 " + std::to_wstring(result->failures.size() - 4) + L" 项失败";
             MessageBoxW(hwnd_, details.c_str(), L"WebDAV 同步", MB_OK | MB_ICONWARNING);
           });
  }

  void ChangeSyncId(HWND edit, const std::wstring& original) {
    if (busy_ || weasel::MaintenanceOperationActive() || !edit) return;
    const int length = GetWindowTextLengthW(edit);
    std::wstring id(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(edit, id.data(), length + 1);
    id.resize(length);
    if (id == original) return;
    if (!weasel::ValidSyncId(id)) {
      SetStatus(L"请输入合法的同步 ID（文件夹名称）", StatusKind::Error);
      UpdateChrome();
      return;
    }
    auto outcome = std::make_shared<SyncIdChange>();
    RunJob(L"正在更新同步 ID 和用户词典归属…", [this, original, id, outcome] {
      return configurator_.RenameSyncId(original, id, outcome.get());
    }, [this, outcome](bool ok) {
      SetStatus(ok ? L"同步 ID 已更新" :
          !outcome->error.empty() ? outcome->error :
          outcome->changed ? L"同步 ID 已更新，但输入服务恢复失败" :
                            L"无法更新同步 ID，请查看日志",
          ok ? StatusKind::Success : StatusKind::Error);
      BuildPage();
    });
  }

  void ChangeSyncDirectory(const fs::path& current) {
    if (busy_ || weasel::MaintenanceOperationActive()) return;
    const auto selected = PickPath(hwnd_, true, false, L"", L"", L"选择用户词同步目录", current);
    if (selected.empty() || fs::path(selected) == current) return;
    RunJob(L"正在保存同步目录…", [this, selected] {
      return configurator_.SetSyncDirectory(fs::path(selected));
    }, [this](bool ok) {
      SetStatus(ok ? L"同步目录已更新" : L"无法更新同步目录，请查看日志",
                ok ? StatusKind::Success : StatusKind::Error);
      BuildPage();
    });
  }

  void OpenSyncDirectory(const fs::path& directory) {
    // Opening a not-yet-used default sync directory is useful before the
    // first sync; create only the selected root, never any user-data backup.
    std::error_code ec;
    const auto path = fs::absolute(directory, ec);
    if (!ec) fs::create_directories(path, ec);
    if (ec || reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", path.c_str(),
                                                      nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
      SetStatus(L"无法打开同步目录，请检查路径和权限", StatusKind::Error);
      UpdateChrome();
    }
  }

  void DictOperation(const std::wstring& op) {
    if (busy_ || dictionary_scan_failed_ || dictionary_.empty()) return;
    const bool restore = op == L"restore";
    auto target = dictionary_;
    std::vector<std::wstring> args{op};
    if (!restore) args.push_back(target);
    if (op != L"backup") {
      const auto root = restore ? configurator_.SyncDirectory() : fs::path{};
      const auto expected = target + weasel::kUserDbSnapshotSuffix;
      const auto file = PickPath(hwnd_, false, op == L"export",
                                 restore ? L"" : expected, L"", L"", root);
      if (file.empty()) return;
      const auto name = weasel::DictionaryFromSnapshot(file);
      if (restore) {
        if (!std::binary_search(dictionaries_.begin(), dictionaries_.end(), name)) {
          MessageBoxW(hwnd_, L"请选择与本地词典同名的 .userdb.tsv 快照。",
                      L"恢复用户词典", MB_OK | MB_ICONWARNING);
          return;
        }
        std::error_code ec;
        const auto directory = fs::canonical(root, ec);
        const auto snapshot = fs::canonical(file, ec);
        if (directory.empty() || ec || !IsWithin(directory, snapshot)) {
          MessageBoxW(hwnd_, L"恢复仅适用于同步目录内的快照。其他位置的快照请使用「导入」。",
                      L"恢复用户词典", MB_OK | MB_ICONWARNING);
          return;
        }
        target = name;
      } else if (name != target) {
        const auto message = L"当前词典的快照文件名应为 " + expected;
        MessageBoxW(hwnd_, message.c_str(), L"用户词管理", MB_OK | MB_ICONWARNING);
        return;
      }
      args.push_back(file);
      if (restore || op == L"import") {
        const auto message = L"将以下快照合并到本地词典「" + target + L"」？\n\n" + file;
        if (MessageBoxW(hwnd_, message.c_str(), L"用户词管理",
                        MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES)
          return;
      }
    }
    auto outcome = std::make_shared<DictionaryOutcome>();
    RunJob(L"正在处理用户词典…",
           [this, args, outcome] { return configurator_.DictManagement(args, outcome.get()); },
           [this, target, outcome](bool ok) {
             if (outcome->completed) dictionary_ = target;
             LoadDictionaries();
             SetStatus(outcome->message.empty() ? L"词典操作失败，请查看日志" : outcome->message,
                       ok ? StatusKind::Success : StatusKind::Error);
             BuildPage();
           });
  }

  static std::wstring ModelFeedback(ModelResult result) {
    switch (result) {
      case ModelResult::Success: return L"DLM 模型文件已更新。";
      case ModelResult::Cancelled: return L"下载已停止，原模型未被替换；有效断点已保留。";
      case ModelResult::Network: return L"网络连接或读取超时，重试时将继续有效断点。";
      case ModelResult::Http: return L"发布服务器未返回可下载的模型，请检查发布页。";
      case ModelResult::Length: return L"下载文件长度不完整或不符合要求，请重试。";
      case ModelResult::Space: return L"磁盘可用空间不足或无法读取。";
      case ModelResult::File: return L"无法创建或写入临时文件，请检查用户目录权限。";
      case ModelResult::Format: return L"下载文件不是受支持的 EVO 模型，原模型未被替换。";
      case ModelResult::Install: return L"无法安全替换模型，请检查输入服务和文件权限。";
    }
    return L"模型更新失败。";
  }

  void BuildWanxiangUpdate(int width, int& y) {
    Heading(L"万象更新", L"从万象官方 EVO 资源更新语法模型。", width, y);
    const auto model = WeaselUserDataPath() / kEvoModelName;
    const int top = y;
    const int x = kMargin + 16, inner_width = width - 32;
    in_card_ = true;
    y += 16;
    IconLabel(Glyph::Layers, L"语法模型（DLM）", x, y, inner_width, 28);
    y += 34;
    Label(model.wstring(), x, y, inner_width, 42, false, true, false, true);
    y += 48;
    std::error_code ec;
    const auto size = fs::is_regular_file(model, ec) && !IsReparse(model)
        ? fs::file_size(model, ec) : 0;
    Label(!ec && size ? L"当前用户模型：" + std::to_wstring(size / (1024 * 1024)) + L" MiB"
                       : L"尚未安装用户模型（可能使用内置模型）",
          x, y, (std::max)(100, inner_width - 104), 32, false, true);
    IconButton(Glyph::Copy, L"复制路径", x + inner_width - 94, y, 94, 30,
               [this, model] { CopyText(model.wstring()); });
    y += 40;
    const auto phase = model_phase_.load();
    if (phase != ModelPhase::Idle) {
      model_label_ = Control(page_hwnd_, L"STATIC", L"正在连接发布服务器…",
                             SS_LEFT | SS_NOPREFIX, 0, small_);
      Add(model_label_, x, y, inner_width, 28);
      y += 32;
      model_progress_ = Control(page_hwnd_, PROGRESS_CLASSW, L"", PBS_SMOOTH);
      Add(model_progress_, x, y, inner_width, 12);
      SendMessageW(model_progress_, PBM_SETRANGE32, 0, 1000);
      SetWindowTheme(model_progress_, L"", L"");
      SendMessageW(model_progress_, PBM_SETBARCOLOR, 0, palette_.accent);
      SendMessageW(model_progress_, PBM_SETBKCOLOR, 0, palette_.border);
      y += 28;
      Label(L"下载可在后台继续，关闭窗口将最小化；安装时才短暂暂停输入服务。",
            x, y, inner_width, 40, false, true);
      y += 46;
    } else {
      const bool retry = model_has_result_ && model_result_ != ModelResult::Success;
      IconButton(retry ? Glyph::Refresh : Glyph::Download, retry ? L"重试更新" : L"更新语法模型", x, y, 144, 34,
                 [this] { UpdateEvoModel(); }, ButtonKind::Primary);
      IconButton(Glyph::External, L"查看发布页", x + 154, y, 118, 34, [] {
        ShellExecuteW(nullptr, L"open", L"https://github.com/amzxyz/rime-wanxiang-data/releases/tag/LTS",
                      nullptr, nullptr, SW_SHOWNORMAL);
      });
      y += 50;
      if (model_has_result_) {
        Rule(x, y, inner_width);
        y += 12;
        Label(model_result_ == ModelResult::Success ? L"更新成功" :
              model_result_ == ModelResult::Cancelled ? L"已取消" : L"更新未完成",
              x, y, inner_width, 26, false, false, true);
        y += 30;
        Label(ModelFeedback(model_result_), x, y, inner_width, 48, false, true);
        y += 54;
      }
    }
    Rule(x, y, inner_width);
    y += 12;
    Label(L"完整下载并检查 EVO 文件头与长度后，原子替换模型；不会修改用户词典或方案配置。",
          x, y, inner_width, 48, false, true);
    y += 56;
    in_card_ = false;
    cards_.push_back({kMargin, top, kMargin + width, y});
    y += 12;
  }

  void UpdateDownloadUi() {
    const auto phase = model_phase_.load();
    if (phase == ModelPhase::Idle) return;
    std::wstring text;
    if (phase == ModelPhase::Cancelling) {
      text = L"正在取消，等待当前网络请求结束…";
    } else if (phase == ModelPhase::Ready) {
      text = L"下载完成，等待其他维护任务结束后安装…";
    } else if (phase == ModelPhase::Installing) {
      text = L"下载及格式检查完成，正在安全替换模型…";
    } else if (!model_total_) {
      text = L"正在连接发布服务器…";
    } else {
      const double mib = 1024.0 * 1024.0;
      const double seconds = (std::max)(0.001, (GetTickCount64() - model_started_) / 1000.0);
      wchar_t detail[160]{};
      swprintf_s(detail, _countof(detail), L"%.1f / %.1f MiB   ·   %u%%   ·   %.1f MiB/s",
                 model_written_ / mib, model_total_ / mib,
                 static_cast<unsigned>(static_cast<std::uint64_t>(model_written_) * 100 / model_total_),
                 (model_written_ - model_start_written_) / mib / seconds);
      text = detail;
    }
    if (model_taskbar_) {
      model_taskbar_->SetProgressState(hwnd_, model_total_ ? TBPF_NORMAL : TBPF_INDETERMINATE);
      if (model_total_) model_taskbar_->SetProgressValue(hwnd_, model_written_, model_total_);
    }
    if (model_label_) SetWindowTextW(model_label_, text.c_str());
    if (model_progress_) {
      const auto position = model_total_ ?
          static_cast<int>(static_cast<std::uint64_t>(model_written_) * 1000 / model_total_) : 0;
      SendMessageW(model_progress_, PBM_SETPOS, position, 0);
    }
    if ((page_ == Page::WanxiangUpdate || (wizard_ && status_kind_ != StatusKind::Error)) &&
        (!busy_ || phase == ModelPhase::Installing)) {
      if (phase == ModelPhase::Cancelling)
        SetStatus(L"正在停止模型下载…", StatusKind::Busy);
      else if (phase == ModelPhase::Ready)
        SetStatus(L"模型下载完成，等待安装", StatusKind::Busy);
      else if (phase == ModelPhase::Installing)
        SetStatus(L"正在安装模型…", StatusKind::Busy);
      else if (model_total_)
        SetStatus(L"正在下载模型 · " +
                  std::to_wstring(static_cast<std::uint64_t>(model_written_) * 100 / model_total_) + L"%",
                  StatusKind::Busy);
      else
        SetStatus(L"正在连接模型发布服务器…", StatusKind::Busy);
    }
    if (phase != shown_model_phase_) UpdateChrome();
    else {
      RECT footer{};
      GetClientRect(hwnd_, &footer);
      footer.top = footer.bottom - Px(kFooter);
      InvalidateRect(hwnd_, &footer, FALSE);
    }
  }

  void FinishModel() {
    KillTimer(hwnd_, kModelInstallTimer);
    model_phase_.store(ModelPhase::Idle);
    model_has_result_ = true;
    model_gate_.reset();
    if (model_taskbar_) model_taskbar_->SetProgressState(hwnd_, TBPF_NOPROGRESS);
    if (!busy_) {
      SetStatus(ModelFeedback(model_result_),
                model_result_ == ModelResult::Success ? StatusKind::Success :
                model_result_ == ModelResult::Cancelled ? StatusKind::Info : StatusKind::Error);
    }
    if (page_ == Page::WanxiangUpdate) BuildPage();
    else UpdateChrome();
    if (IsIconic(hwnd_)) {
      FLASHWINFO flash{sizeof(flash), hwnd_, FLASHW_TRAY, 3, 0};
      FlashWindowEx(&flash);
    }
  }

  bool RequestModelCancel() {
    ModelPhase expected = ModelPhase::Downloading;
    if (model_phase_.compare_exchange_strong(expected, ModelPhase::Cancelling)) {
      UpdateDownloadUi();
      return true;
    }
    if (expected == ModelPhase::Ready) {
      model_result_ = ModelResult::Cancelled;
      FinishModel();
      return true;
    }
    return expected == ModelPhase::Cancelling;
  }

  void QueueModelInstall() {
    model_phase_.store(ModelPhase::Ready);
    UpdateDownloadUi();
    // The download owner is independent of settings/maintenance. Wait for
    // a running deployment, sync, or modal dialog before entering maintenance.
    if (!SetTimer(hwnd_, kModelInstallTimer, 500, nullptr)) {
      model_result_ = ModelResult::Install;
      FinishModel();
    }
  }

  void FinishModelDownload() {
    if (model_worker_.joinable()) model_worker_.join();
    if (model_phase_.load() == ModelPhase::Cancelling)
      model_result_ = ModelResult::Cancelled;
    if (model_result_ == ModelResult::Success) QueueModelInstall();
    else FinishModel();
  }

  void TryInstallModel() {
    if (model_phase_.load() != ModelPhase::Ready || busy_ ||
        !IsWindowEnabled(hwnd_) || weasel::MaintenanceOperationActive()) return;
    KillTimer(hwnd_, kModelInstallTimer);
    model_phase_.store(ModelPhase::Installing);
    model_result_ = ModelResult::Install;
    model_install_deferred_ = false;
    UpdateDownloadUi();
    const auto target = model_root_ / kEvoModelName;
    const auto cache = model_root_ / L".wanxiang-model-download";
    const auto staged = model_staged_;
    RunJob(L"正在安全替换模型…", [this, target, cache, staged] {
      const int result = configurator_.WithMaintenance([&] {
        std::error_code ec;
        if (fs::canonical(WeaselUserDataPath(), ec) != target.parent_path() || ec) return 1;
        if (IsReparse(cache) || IsReparse(target) || !ModelPartial::SafeFile(staged)) return 1;
        DWORD attributes = GetFileAttributesW(target.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY))
          return 1;
        const DWORD flags = MOVEFILE_WRITE_THROUGH |
            (replace_model_ ? MOVEFILE_REPLACE_EXISTING : 0);
        if (!MoveFileExW(staged.c_str(), target.c_str(), flags)) return 1;
        return 0;
      }, false);
      // Another process may have won the maintenance gate after our check.
      model_install_deferred_ = result == weasel::kStartupDeploymentDeferred;
      if (result == 0) {
        ModelPartial(cache, L"cnb").Reset();
        ModelPartial(cache, L"github").Reset();
        model_result_ = ModelResult::Success;
      }
      return result;
    }, [this](bool ok) {
      if (model_install_deferred_) {
        QueueModelInstall();
        return;
      }
      if (!ok) model_result_ = ModelResult::Install;
      FinishModel();
    });
  }

  void UpdateEvoModel() {
    if (busy_ || model_phase_.load() != ModelPhase::Idle) return;
    if (MessageBoxW(hwnd_, L"下载官方 DLM 模型并替换当前用户模型？下载期间可继续使用输入法和设置，关闭窗口将最小化并继续下载。",
                    L"万象更新", MB_YESNO | MB_ICONQUESTION) != IDYES)
      return;
    StartModelDownload(true);
  }

  void StartModelDownload(bool replace) {
    if (busy_ || model_phase_.load() != ModelPhase::Idle) return;
    // An upgrade must not replace a user's own model without confirmation.
    // Also deny replacement at publication if a file appears mid-transfer.
    const auto user = WeaselUserDataPath();
    std::error_code ec;
    if (!replace && fs::exists(user / kEvoModelName, ec)) {
      SetStatus(L"已保留现有语法模型，可在万象更新中手动更新", StatusKind::Info);
      UpdateChrome();
      return;
    }
    replace_model_ = replace;
    // Held by the UI owner until download AND publication are finished.
    model_gate_ = std::make_unique<weasel::MaintenanceMutex>(L"WanxiangModelDownloadMutex");
    if (!*model_gate_) {
      model_gate_.reset();
      SetStatus(L"已有模型下载任务正在运行", StatusKind::Info);
      return;
    }
    const HWND window = hwnd_;
    model_has_result_ = false;
    model_result_ = ModelResult::File;
    model_written_ = model_total_ = model_start_written_ = 0;
    model_started_ = GetTickCount64();
    if (!model_taskbar_ && SUCCEEDED(model_taskbar_.CoCreateInstance(CLSID_TaskbarList))) {
      if (FAILED(model_taskbar_->HrInit())) model_taskbar_.Release();
    }
    model_phase_.store(ModelPhase::Downloading);
    if (page_ == Page::WanxiangUpdate) BuildPage();
    else UpdateDownloadUi();
    try {
      model_worker_ = std::thread([this, user, window] {
        try {
          std::error_code ec;
          // The finish page can launch before the first deployment creates AppData.
          if (user == WanxiangDefaultUserDataPath()) fs::create_directories(user, ec);
          if (!ec) model_root_ = fs::canonical(user, ec);
          if (!ec && fs::is_directory(model_root_, ec) && !ec) {
            const auto cache = model_root_ / L".wanxiang-model-download";
            fs::create_directory(cache, ec);
            if (!ec && fs::is_directory(cache, ec) && !ec && !IsReparse(cache)) {
              model_result_ = DownloadEvoModel(cache, model_staged_,
                  [this] { return model_phase_.load() == ModelPhase::Cancelling; },
                  [window](DWORD written, DWORD total) {
                    PostMessageW(window, kModelProgress, static_cast<WPARAM>(written),
                                 static_cast<LPARAM>(total));
                  });
            }
          }
        } catch (...) {
          model_result_ = ModelResult::File;
        }
        PostMessageW(window, kModelDownloadDone, 0, 0);
      });
    } catch (...) {
      FinishModel();
    }
  }

  // The deployer and server both bind Rime's paths at startup. Release the
  // old server first and let a fresh deployer reopen the new workspace.
  static int SwitchUserDirectory(const fs::path& target, bool reset) {
    const auto root = WeaselSharedDataPath().parent_path();
    std::error_code ec;
    const auto folder = fs::weakly_canonical(target, ec);
    if (ec || !folder.is_absolute() || folder == folder.root_path() ||
        target.native().size() >= 240 || folder.native().size() >= 240)
      return 1;
    const auto program = fs::canonical(root, ec);
    if (ec || IsWithin(program, folder) || IsWithin(folder, program)) return 1;
    fs::create_directories(folder, ec);
    if (ec || !fs::is_directory(folder, ec)) return 1;
    {
      ModelStage probe(folder);
      if (probe.path.empty()) return 1;
    }

    weasel::MaintenanceMutex guard(weasel::kMaintenanceOperationMutex);
    if (!guard) return 1;
    HWND server = FindWindowW(WEASEL_IPC_WINDOW, nullptr);
    if (server) {
      DWORD pid = 0;
      GetWindowThreadProcessId(server, &pid);
      HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
      if (!process) return 1;
      const auto reply = weasel::SendServiceControl(WEASEL_IPC_SHUTDOWN_SERVER, 0, pid);
      const DWORD wait = WaitForSingleObject(process,
          reply == weasel::ControlReply::Accepted ? 15000 : 2000);
      CloseHandle(process);
      if (wait != WAIT_OBJECT_0) return 1;
    }
    const auto status = reset
        ? RegDeleteKeyValueW(HKEY_CURRENT_USER, kOnboardingKey, L"UserDataDir")
        : RegSetKeyValueW(HKEY_CURRENT_USER, kOnboardingKey, L"UserDataDir", REG_SZ,
              target.c_str(), static_cast<DWORD>((target.native().size() + 1) * sizeof(wchar_t)));
    if (status == ERROR_SUCCESS || (reset && status == ERROR_FILE_NOT_FOUND))
      return 0;
    guard.Release();
    if (server) weasel::LaunchInstalledCommand(root.wstring(), L"WanxiangServer.exe", L"/start");
    return 1;
  }

  void ChooseUserDirectory(bool reset) {
    if (model_phase_.load() != ModelPhase::Idle) {
      SetStatus(L"请先完成或停止模型下载，再切换用户目录", StatusKind::Info);
      return;
    }
    if (busy_ || weasel::MaintenanceOperationActive()) return;
    const auto current = WeaselUserDataPath();
    const auto target = reset ? WanxiangDefaultUserDataPath() :
        fs::path(PickPath(hwnd_, true, false, L"", L"", L"选择用户数据目录", current));
    if (target.empty()) return;
    if (!reset && !_wcsicmp(current.c_str(), target.c_str())) return;
    const std::wstring prompt = L"将使用以下用户数据目录：\n\n" + target.wstring() +
        L"\n\n旧目录的文件会保留，不会自动迁移。设置窗口将关闭，输入服务会短暂停止，"
        L"重新部署后自动启动。是否继续？";
    if (MessageBoxW(hwnd_, prompt.c_str(), L"切换用户数据目录",
                    MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES) return;
    RunJob(L"正在切换用户数据目录…",
           [target, reset] { return SwitchUserDirectory(target, reset); },
           [this](bool ok) {
             if (!ok) {
               SetStatus(L"切换失败，请检查目录权限、路径长度和输入服务状态", StatusKind::Error);
               UpdateChrome();
               return;
             }
             RememberPlacement();
             result_ = kUserDirectoryChanged;
             DestroyWindow(hwnd_);
           });
  }

  void BuildData(int width, int& y) {
    Heading(L"数据管理", L"管理方案、语言模型与用户数据。", width, y);
    IconLabel(Glyph::Folder, L"用户数据目录", kMargin, y, width, 26);
    y += 32;
    Label(WeaselUserDataPath().wstring(), kMargin, y, width, 44, false, true, false, true);
    y += 48;
    IconButton(Glyph::FolderOpen, L"更改目录", kMargin, y, 118, 34,
               [this] { ChooseUserDirectory(false); });
    IconButton(Glyph::Refresh, L"恢复默认目录", kMargin + 128, y, 136, 34,
               [this] { ChooseUserDirectory(true); });
    y += 48;
    IconButton(Glyph::FolderOpen, L"打开文件夹", kMargin, y, 118, 34, [] {
      ShellExecuteW(nullptr, L"open", WeaselUserDataPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    });
    IconButton(Glyph::Copy, L"复制路径", kMargin + 128, y, 100, 34,
               [this] { CopyText(WeaselUserDataPath().wstring()); });
    if (width < 368) {
      y += 44;
      IconButton(Glyph::File, L"查看部署日志", kMargin, y, 130, 34, [] {
        ShellExecuteW(nullptr, L"open", WeaselLogPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      });
    } else {
      IconButton(Glyph::File, L"查看部署日志", kMargin + 238, y, 130, 34, [] {
        ShellExecuteW(nullptr, L"open", WeaselLogPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      });
    }
    y += 62;
  }

  void BuildAbout(int width, int& y) {
    about_top_ = y;
    const int inset = 98;
    Label(L"万象输入法", kMargin + inset, y + 14, width - inset, 32, true);
    Label(L"WANXIANG IME", kMargin + inset, y + 47, width - inset, 24, false, true);
    y += 96;
    Label(L"基于 Rime 的开放输入法平台", kMargin, y, width, 30, false, true);
    y += 34;
    Label(L"Windows · " + u8tow(WEASEL_PRODUCT_VERSION), kMargin, y, width, 28);
    y += 38;
    Label(L"librime-evo / Lua / Octagram", kMargin, y, width, 28);
    y += 44;
    IconButton(Glyph::Globe, L"项目主页", kMargin, y, 116, 34, [] {
      ShellExecuteW(nullptr, L"open", L"https://github.com/amzxyz/wanxiang-ime",
                    nullptr, nullptr, SW_SHOWNORMAL);
    });
    IconButton(Glyph::Download, L"检查版本", kMargin + 126, y, 116, 34, [] {
      ShellExecuteW(nullptr, L"open", L"https://github.com/amzxyz/wanxiang-ime/releases",
                    nullptr, nullptr, SW_SHOWNORMAL);
    });
    y += 50;
  }

  bool Sync() {
    if (busy_ || weasel::MaintenanceOperationActive()) return false;
    auto outcome = std::make_shared<SyncOutcome>();
    RunJob(L"正在同步用户数据…", [this, outcome] { return configurator_.SyncUserData(outcome.get()); },
           [this, outcome](bool ok) {
             if (ok && !outcome->notice_delivered && !outcome->directory.empty())
               sync_result_.Show(outcome->directory);
             SetStatus(ok ? L"同步完成" : outcome->data_synced
                 ? L"数据已同步，但输入服务恢复失败，请查看日志"
                 : outcome->error.empty() ? L"同步失败，请查看日志" : outcome->error,
                 ok ? StatusKind::Success : StatusKind::Error);
             // Sync only changes user data. Keep deployment-scoped declarations.
             if (page_ == Page::Dictionaries && dictionary_view_ == DictionaryView::UserWords) {
               LoadDictionaries();
               BuildPage();
             } else if (PageWidth() != built_width_) {
               RebuildLayout();
             } else {
               UpdateChrome();
             }
           });
    return true;
  }

  void Primary() {
    if (busy_) return;
    switch (page_) {
      case Page::Prepare:
        if (selected_.empty()) return;
        if (!DeploymentRequired()) ChangePage(Page::Theme);
        else StartDeploy(Page::Theme, true);
        break;
      case Page::Deploy: StartDeploy(deploy_target_, deploy_save_selection_); break;
      case Page::Theme:
        SaveThemes([this] { if (wizard_) ChangePage(Page::Schemas); }); break;
      case Page::Applications: SaveAppRules(); break;
      case Page::CandidateStyle:
      case Page::General: SaveGeneral(); break;
      case Page::Schemas:
        SaveRuntime([this] {
          if (SchemaDirty()) {
            StartDeploy(Page::Schemas, true);
            return;
          }
          if (wizard_) FinishOnboarding();
        });
        break;
      default: break;
    }
  }

  void RunJob(const std::wstring& status, std::function<int()> work,
              std::function<void(bool)> completion, bool runtime_job = false) {
    if (busy_) return;
    busy_ = true;
    runtime_saving_ = runtime_job;
    SetStatus(status, StatusKind::Busy);
    completion_ = std::move(completion);
    if (runtime_job) {
      for (const auto& child : children_) {
        if (actions_.count(child.window) && !runtime_controls_.count(child.window) &&
            IsWindowEnabled(child.window)) {
          suspended_controls_.push_back(child.window);
          EnableWindow(child.window, FALSE);
        }
      }
    } else {
      EnableWindow(page_hwnd_, FALSE);
    }
    UpdateChrome();
    HWND hwnd = hwnd_;
    try {
      worker_ = std::thread([hwnd, work = std::move(work)] {
        int result = 1;
        try {
          result = work();
        } catch (...) {
          result = 1;
        }
        PostMessageW(hwnd, kJobDone, result, 0);
      });
    } catch (...) {
      FinishJob(false);
    }
  }

  void FinishJob(bool ok) {
    if (worker_.joinable()) worker_.join();
    busy_ = false;
    runtime_saving_ = false;
    for (HWND child : suspended_controls_)
      if (IsWindow(child)) EnableWindow(child, TRUE);
    suspended_controls_.clear();
    EnableWindow(page_hwnd_, TRUE);
    auto callback = std::move(completion_);
    if (callback) callback(ok);
    if (!busy_ && deferred_settings_action_) {
      const auto action = *deferred_settings_action_;
      deferred_settings_action_.reset();
      PostMessageW(hwnd_, kActivateWanxiangSettings, action, 0);
    }
    if (close_after_maintenance_ && !busy_) {
      close_after_maintenance_ = false;
      PostMessageW(hwnd_, WM_CLOSE, 0, 0);
    }
  }

  void DrawTheme(HDC dc, RECT rect, size_t index, bool preview, bool focus) {
    if (index >= themes_.size()) return;
    const auto& theme = themes_[index];
    const bool selected = index == SelectedTheme();
    const auto& style = theme.style;
    const COLORREF bg = Blend(style.back_color, kWhite);
    const COLORREF text = Blend(style.candidate_text_color, bg);
    const COLORREF hi = Blend(style.hilited_candidate_back_color, bg);
    const COLORREF hi_text = Blend(style.hilited_candidate_text_color, hi);
    Fill(dc, rect, palette_.canvas);
    Rounded(dc, rect, palette_.surface, selected || focus ? palette_.accent : palette_.border, Px(12));
    RECT sample = rect;
    InflateRect(&sample, -Px(8), -Px(8));
    if (!preview) { sample.bottom -= Px(25); sample.right -= Px(30); }
    Rounded(dc, sample, bg, bg, Px(8));
    RECT line = sample;
    line.left += Px(9);
    line.right -= Px(9);
    line.top += Px(4);
    line.bottom = line.top + Px(22);
    Text(dc, line, L"wan xiang pin yin", small_, Blend(style.text_color, bg));
    const int first_width = preview ? Px(142) : (std::min)(Px(84), static_cast<int>((line.right - line.left) * 0.55));
    line.top += Px(23); line.bottom = line.top + Px(26);
    RECT first = line;
    first.right = first.left + first_width;
    Rounded(dc, first, hi, hi, Px(6));
    first.left += Px(5);
    Text(dc, first, preview ? L"1 万象拼音" : L"1 万象", font_, hi_text);
    line.left += first_width + Px(7);
    Text(dc, line, preview ? L"2 万象    3 拼音" : L"2 拼音", small_, text);
    if (!preview) {
      RECT caption = rect;
      caption.left += Px(10); caption.right -= Px(theme.info.custom ? 36 : 10);
      caption.top = rect.bottom - Px(30); caption.bottom -= Px(3);
      Text(dc, caption, (selected ? L"✓ " : L"") + u8tow(theme.info.name),
           small_, selected ? palette_.heading : palette_.ink);
    }
  }

  LRESULT DrawItem(const DRAWITEMSTRUCT& item) {
    if (item.CtlType == ODT_LISTBOX && item.hwndItem &&
        (item.hwndItem == font_available_ || item.hwndItem == font_ordered_)) {
      DrawFontRow(item);
      return TRUE;
    }
    if (item.CtlType == ODT_COMBOBOX) {
      const bool edit = (item.itemState & ODS_COMBOBOXEDIT) != 0;
      const bool selected = !edit && (item.itemState & ODS_SELECTED);
      const bool disabled = (item.itemState & ODS_DISABLED) != 0;
      Fill(item.hDC, item.rcItem, selected ? palette_.selection : palette_.surface);
      RECT label = item.rcItem;
      label.left += Px(9);
      label.right -= Px(5);
      if (item.itemID != static_cast<UINT>(-1))
        Text(item.hDC, label, ComboText(item.hwndItem, item.itemID), font_,
             disabled ? palette_.muted : selected ? palette_.selected_text : palette_.ink);
      if (selected && (item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT))
        DrawFocusRect(item.hDC, &item.rcItem);
      return TRUE;
    }
    if (item.hwndItem == font_preview_hwnd_ && font_preview_hwnd_) {
      RECT box = item.rcItem;
      Fill(item.hDC, box, palette_.canvas);
      Rounded(item.hDC, box, palette_.surface, palette_.border, Px(12));
      InflateRect(&box, -Px(10), -Px(8));
      const auto fonts = FontSeed();
      if (!weasel::font_preview::Draw(item.hDC, box, fonts, palette_.surface,
                                    palette_.ink, palette_.muted, static_cast<float>(Px(96)))) {
        Text(item.hDC, box, weasel::font_preview::kCandidateSample, font_, palette_.ink);
      }
      return TRUE;
    }
    auto found = buttons_.find(item.hwndItem);
    if (found == buttons_.end()) return FALSE;
    const auto& info = found->second;
    RECT rect = item.rcItem;
    HDC dc = item.hDC;
    if (info.kind == ButtonKind::ThemeCard || info.kind == ButtonKind::Preview) {
      DrawTheme(dc, rect, info.theme, info.kind == ButtonKind::Preview, (item.itemState & ODS_FOCUS) != 0);
      return TRUE;
    }
    bool disabled = (item.itemState & ODS_DISABLED) != 0;
    if (info.kind == ButtonKind::ThemeAction) {
      const auto bg = disabled ? palette_.surface : (item.itemState & ODS_SELECTED)
          ? palette_.pressed : hot_ == item.hwndItem ? palette_.hover : palette_.surface;
      Fill(dc, rect, palette_.surface);
      Rounded(dc, rect, bg, (item.itemState & ODS_FOCUS) ? palette_.accent : bg, Px(6));
      const int size = Px(16);
      settings_icons::Draw(dc, info.icon, (rect.left + rect.right - size) / 2,
                           (rect.top + rect.bottom - size) / 2, size,
                           disabled ? palette_.muted : palette_.ink);
      return TRUE;
    }
    if (info.kind == ButtonKind::RuntimeSummary || info.kind == ButtonKind::Disclosure) {
      const int length = GetWindowTextLengthW(item.hwndItem);
      std::wstring label(static_cast<size_t>(length) + 1, L'\0');
      GetWindowTextW(item.hwndItem, label.data(), length + 1);
      label.resize(length);
      const bool hovered = !disabled && hot_ == item.hwndItem;
      const bool pressed = !disabled && (item.itemState & ODS_SELECTED);
      Fill(dc, rect, ControlBackground(item.hwndItem));
      if (info.kind == ButtonKind::RuntimeSummary) {
        const auto owner = runtime_summary_buttons_.find(item.hwndItem);
        const auto data = owner != runtime_summary_buttons_.end()
            ? runtime_.find(owner->second) : runtime_.end();
        const auto summary = data != runtime_.end()
            ? settings_summary::InputType(data->second) : settings_summary::InputSummary{};
        const auto tone = settings_summary::Colors(summary.key,
            dark_palette_, high_contrast_);
        auto old = SelectObject(dc, small_);
        SIZE measured{};
        GetTextExtentPoint32W(dc, label.c_str(), static_cast<int>(label.size()), &measured);
        SelectObject(dc, old);
        const int max_width = static_cast<int>(rect.right - rect.left);
        const int pill_width = (std::min)(max_width, (std::max)(Px(48), static_cast<int>(measured.cx) + Px(20)));
        RECT pill{rect.right - pill_width, rect.top + Px(1), rect.right, rect.bottom - Px(1)};
        const COLORREF background = disabled ? palette_.canvas : pressed ? palette_.pressed : tone.background;
        const COLORREF foreground = disabled ? palette_.muted : tone.foreground;
        Rounded(dc, pill, background, hovered || pressed ? tone.foreground :
                high_contrast_ ? GetSysColor(COLOR_WINDOWTEXT) : background, Px(24));
        pill.left += Px(9);
        pill.right -= Px(9);
        Text(dc, pill, label, small_, foreground, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
      } else {
        if (hovered || pressed)
          Rounded(dc, rect, pressed ? palette_.pressed : palette_.hover,
                  palette_.border, Px(8));
        const COLORREF color = disabled ? palette_.muted : palette_.heading;
        RECT text = rect;
        text.right -= Px(20);
        Text(dc, text, label, small_, color, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        const int size = Px(14);
        settings_icons::Draw(dc, !label.empty() && label.front() == L'收'
            ? Glyph::ChevronUp : Glyph::ChevronDown, rect.right - Px(17),
            (rect.top + rect.bottom - size) / 2, size, color);
      }
      if ((item.itemState & ODS_FOCUS) && !disabled) {
        RECT focus = item.rcItem;
        InflateRect(&focus, -2, -2);
        DrawFocusRect(dc, &focus);
      }
      return TRUE;
    }
    const bool child_nav = info.kind == ButtonKind::NavigationChild;
    const bool navigation = child_nav || info.kind == ButtonKind::Navigation;
    const bool theme_group = !wizard_ && info.kind == ButtonKind::Navigation && info.page == Page::Theme;
    const bool dictionary_group = !wizard_ && info.kind == ButtonKind::Navigation && info.page == Page::Dictionaries;
    const bool group = theme_group || dictionary_group;
    const bool group_expanded = theme_group ? theme_expanded_ : dictionary_expanded_;
    const bool theme_child = child_nav && (item.hwndItem == theme_nav_[0] || item.hwndItem == theme_nav_[1]);
    bool selected = theme_child ? info.page == page_ :
        child_nav ? page_ == Page::Dictionaries &&
          (item.hwndItem == dictionary_nav_[1] ? dictionary_view_ == DictionaryView::UserWords
                                               : dictionary_view_ != DictionaryView::UserWords)
        : navigation && (info.page == page_ || (theme_group && page_ == Page::CandidateStyle));
    bool primary = info.kind == ButtonKind::Primary;
    COLORREF surrounding = navigation ? palette_.sidebar : ControlBackground(item.hwndItem);
    COLORREF background = selected ? (child_nav && !high_contrast_ ? palette_.surface : palette_.selection)
                                   : primary ? palette_.accent :
        navigation ? surrounding : palette_.surface;
    if (disabled && primary) background = palette_.border;
    if (!disabled && hot_ == item.hwndItem && !selected)
      background = primary ? palette_.accent_hover : palette_.hover;
    if (!disabled && (item.itemState & ODS_SELECTED))
      background = primary ? palette_.accent_pressed : palette_.pressed;
    Fill(dc, rect, surrounding);
    const COLORREF border = navigation
        ? weasel::NavigationBorder(palette_, background, item.itemState,
              static_cast<UINT>(SendMessageW(item.hwndItem, WM_QUERYUISTATE, 0, 0)),
              selected, high_contrast_)
        : selected || primary ? background : palette_.border;
    Rounded(dc, rect, background, border, Px(9));
    wchar_t buffer[256] = {};
    GetWindowTextW(item.hwndItem, buffer, _countof(buffer));
    COLORREF color = disabled ? palette_.muted : primary ? palette_.on_accent : selected ? palette_.selected_text : palette_.ink;
    UINT align = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
    if (navigation) {
      const int cy = (rect.top + rect.bottom) / 2;
      if (selected && (!group || !group_expanded)) {
        RECT indicator{rect.left + Px(2), cy - Px(10), rect.left + Px(4), cy + Px(10)};
        Rounded(dc, indicator, palette_.accent, palette_.accent, Px(3));
        color = palette_.selected_text;
      }
      const int size = Px(child_nav ? 16 : 19);
      const int left = rect.left + Px(child_nav ? 10 : 12);
      settings_icons::Draw(dc, child_nav ? info.icon : PageGlyph(info.page),
                           left, cy - size / 2, size, color);
      rect.left = left + size + Px(8);
      rect.right -= Px(7);
      if (group) {
        const int arrow = Px(15);
        settings_icons::Draw(dc, group_expanded ? Glyph::ChevronDown : Glyph::ChevronRight,
                             rect.right - arrow, cy - arrow / 2, arrow, color);
        rect.right -= arrow + Px(4);
      }
      align = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
    } else if (info.icon != Glyph::None) {
      // Center the icon and text as a single group, retaining a small gap
      // at either edge even for long translated captions.
      const int size = Px(16), gap = Px(5), margin = Px(6);
      const auto old_font = SelectObject(dc, font_);
      SIZE text_size{};
      GetTextExtentPoint32W(dc, buffer, lstrlenW(buffer), &text_size);
      SelectObject(dc, old_font);
      const int available = (std::max)(0, static_cast<int>(rect.right - rect.left) - 2 * margin);
      const int group_width = (std::min)(available, size + gap + static_cast<int>(text_size.cx));
      const int left = rect.left + (std::max)(margin, (static_cast<int>(rect.right - rect.left) - group_width) / 2);
      settings_icons::Draw(dc, info.icon, left, (rect.top + rect.bottom - size) / 2, size, color);
      rect.left = left + size + gap;
      rect.right -= margin;
      align = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
    }
    Text(dc, rect, buffer, child_nav ? small_ : selected ? section_ : font_, color, align);
    if (!navigation && (item.itemState & ODS_FOCUS) && !disabled) {
      RECT focus = item.rcItem;
      InflateRect(&focus, -3, -3);
      DrawFocusRect(dc, &focus);
    }
    return TRUE;
  }

  LRESULT Handle(UINT message, WPARAM w, LPARAM l) {
    switch (message) {
      case WM_CREATE: CreateControls(); return 0;
      case WM_SETTINGCHANGE:
      case WM_SYSCOLORCHANGE:
      case WM_THEMECHANGED:
        ApplyAppearance();
        return 0;
      case WM_SIZE:
        if (w != SIZE_MINIMIZED) Layout();
        return 0;
      case WM_ENTERSIZEMOVE:
        sizing_ = true;
        return 0;
      case WM_EXITSIZEMOVE:
        sizing_ = false;
        KeepWindowVisible();
        Layout();
        RememberPlacement();
        return 0;
      case WM_DISPLAYCHANGE:
        KeepWindowVisible();
        return 0;
      case kRequestBackgroundMaintenance:
        // w == 0 is the previous deploy-only request; l marks startup recovery.
        return RequestBackgroundMaintenance(w == 0 ? weasel::MaintenanceKind::Deploy :
            static_cast<weasel::MaintenanceKind>(w), l != 0) ? 1 : 0;
      case kActivateWanxiangSettings: {
        // Old launchers may still send action 2. Never foreground for it.
        if (w == 2) return RequestBackgroundMaintenance(weasel::MaintenanceKind::Deploy) ? 1 : 0;
        if (w == kDownloadModel || w == kInstallWithModel) {
          close_after_maintenance_ = false;
          if (busy_) {
            deferred_settings_action_ = w;
            return 0;
          }
          if (w == kDownloadModel && !wizard_ && !CurrentDirty() && IsWindowEnabled(hwnd_))
            ChangePage(Page::WanxiangUpdate);
          StartModelDownload(false);
          // A download alone must not dismiss a running guide or discard edits.
          if (w == kInstallWithModel) w = 3;
        }
        if (w == 0 || w == 1) {
          // Reopening regular settings cancels a pending window close, not
          // the engine work. Retain a dictionary shortcut even when ordinary
          // settings are busy (for example, loading the resource catalog).
          close_after_maintenance_ = false;
          if (busy_ && (wizard_ || w == 1)) {
            deferred_settings_action_ = w;
            if (wizard_) return 0;
            // Foreground ordinary settings now; FinishJob will replay the
            // requested navigation once all chained work has completed.
          }
        }
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        else if (!IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_SHOW);
        HWND top = GetLastActivePopup(hwnd_);
        if (!IsWindowVisible(top)) top = hwnd_;
        if (!SetForegroundWindow(top)) {
          FLASHWINFO flash{sizeof(flash), hwnd_, FLASHW_TRAY, 2, 0};
          FlashWindowEx(&flash);
        }
        if (!busy_ && top == hwnd_) {
          if (w == 3 && !wizard_ && DiscardChanges()) {
            // Installer guide, with or without a concurrent model download.
            install_generation_ = InstallGeneration();
            deployment_pending_ = !ready_ || WanxiangDeploymentPending();
            wizard_ = true;
            SetStatus(L"请完成设置引导", StatusKind::Info);
            ChangePage(Page::Prepare);
          } else if ((w == 0 || w == 1) && wizard_ && DiscardChanges()) {
            // An explicit normal settings request exits an active guide
            // without recording it as completed or applying its drafts.
            wizard_ = false;
            deployment_pending_ = !ready_ || WanxiangDeploymentPending();
            SetStatus(deployment_pending_ ? L"方案尚未部署，请部署后使用" : L"部署完成",
                      deployment_pending_ ? StatusKind::Info : StatusKind::Success);
            const auto target = NormalEntryPage(w == 1);
            ChangePage(target, target == Page::Dictionaries
                ? std::optional<DictionaryView>(DictionaryView::UserWords) : std::nullopt);
          } else if (!wizard_ && w == 1 && ready_) {
            OpenDictionaryView(DictionaryView::UserWords);
          }
        }
        return 0;
      }
      case WM_SYSCOMMAND:
        if ((w & 0xfff0) == SC_MAXIMIZE) return 0;
        break;
      case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(l);
        MONITORINFO monitor = {sizeof(monitor)};
        const bool has_monitor = GetMonitorInfoW(
            MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &monitor) != FALSE;
        const LONG max_width = has_monitor
            ? (std::min)(static_cast<LONG>(Px(kMaxWidth)), monitor.rcWork.right - monitor.rcWork.left)
            : Px(kMaxWidth);
        const LONG max_height = has_monitor
            ? (std::min)(static_cast<LONG>(Px(kMaxHeight)), monitor.rcWork.bottom - monitor.rcWork.top)
            : Px(kMaxHeight);
        info->ptMinTrackSize.x = (std::min)(static_cast<LONG>(Px(kMinWidth)), max_width);
        info->ptMinTrackSize.y = (std::min)(static_cast<LONG>(Px(kMinHeight)), max_height);
        info->ptMaxTrackSize.x = max_width;
        info->ptMaxTrackSize.y = max_height;
        info->ptMaxSize = info->ptMaxTrackSize;
        return 0;
      }
      case WM_DPICHANGED: {
        dpi_ = HIWORD(w);
        Fonts();
        built_width_ = -1;
        const auto& r = *reinterpret_cast<RECT*>(l);
        MONITORINFO monitor = {sizeof(monitor)};
        const bool has_monitor = GetMonitorInfoW(
            MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &monitor) != FALSE;
        LONG width = (std::min)(r.right - r.left, static_cast<LONG>(Px(kMaxWidth)));
        LONG height = (std::min)(r.bottom - r.top, static_cast<LONG>(Px(kMaxHeight)));
        if (has_monitor) {
          width = (std::min)(width, monitor.rcWork.right - monitor.rcWork.left);
          height = (std::min)(height, monitor.rcWork.bottom - monitor.rcWork.top);
        }
        RECT target{r.left, r.top, r.left + width, r.top + height};
        if (has_monitor) target = FitToWorkArea(target, monitor.rcWork);
        SetWindowPos(hwnd_, nullptr, target.left, target.top, target.right - target.left,
                     target.bottom - target.top, SWP_NOZORDER | SWP_NOACTIVATE);
        if (tooltip_) SendMessageW(tooltip_, TTM_SETMAXTIPWIDTH, 0, Px(520));
        Layout();
        return 0;
      }
      case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd_, &paint);
        RECT client;
        GetClientRect(hwnd_, &client);
        Fill(dc, client, palette_.surface);
        RECT header{0, 0, client.right, Px(kHeader)};
        RECT sidebar{0, Px(kHeader), Px(kNav), client.bottom - Px(kFooter)};
        Fill(dc, header, palette_.header);
        Fill(dc, sidebar, palette_.sidebar);
        if (!high_contrast_) {
          // Keep the white header and subtle gray navigation visually distinct.
          Fill(dc, {header.left, header.bottom - 1, header.right, header.bottom},
               palette_.separator);
          Fill(dc, {sidebar.right - 1, sidebar.top, sidebar.right, sidebar.bottom},
               palette_.border);
        }
        if (!wizard_) {
          for (const auto& r : {theme_branch_, dictionary_branch_}) {
            if (IsRectEmpty(&r)) continue;
            RECT branch{Px(r.left), Px(r.top),
                        Px(r.left) + (std::max)(1, Px(1)), Px(r.bottom)};
            Fill(dc, branch, palette_.field_border);
          }
        }
        header_brand_.Draw(dc, Px(18), Px(12), Px(32), palette_.header);
        RECT brand{Px(62), 0, client.right - Px(150), Px(kHeader)};
        Text(dc, brand, L"万象拼音 · 设置", title_, high_contrast_ ? palette_.on_accent : palette_.heading);
        RECT right{client.right - Px(145), 0, client.right - Px(18), Px(kHeader)};
        const int step = page_ == Page::Prepare ? 1 : page_ == Page::Deploy ? 2 :
                         page_ == Page::Theme ? 3 : 4;
        Text(dc, right, wizard_ ? L"设置引导 " + std::to_wstring(step) + L" / 4" : L"设置中心",
             small_, high_contrast_ ? palette_.on_accent : palette_.heading,
             DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        RECT footer_line{0, client.bottom - Px(kFooter), client.right,
                         client.bottom - Px(kFooter) + 1};
        Fill(dc, footer_line, palette_.border);
        RECT status{Px(20), client.bottom - Px(kFooter) + 1,
                    client.right - Px(IsWindowVisible(cancel_) ? (wizard_ ? 422 : 344) : 320), client.bottom};
        const COLORREF status_color = status_kind_ == StatusKind::Error ? palette_.error :
            status_kind_ == StatusKind::Success ? palette_.heading : palette_.muted;
        const wchar_t* mark = status_kind_ == StatusKind::Success ? L"✓" :
            status_kind_ == StatusKind::Error ? L"!" :
            status_kind_ == StatusKind::Busy ? L"…" : L"·";
        RECT symbol{status.left, status.top, status.left + Px(20), status.bottom};
        Text(dc, symbol, mark, section_, status_color, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        status.left += Px(24);
        Text(dc, status, status_, small_, status_color);
        EndPaint(hwnd_, &paint);
        return 0;
      }
      case WM_ERASEBKGND: return 1;
      case WM_CTLCOLOREDIT:
      case WM_CTLCOLORSTATIC:
      case WM_CTLCOLORBTN:
      case WM_CTLCOLORLISTBOX: {
        HDC dc = reinterpret_cast<HDC>(w);
        HWND control = reinterpret_cast<HWND>(l);
        const bool canvas = message != WM_CTLCOLORLISTBOX &&
                            GetParent(control) == page_hwnd_ && !card_controls_.count(control);
        SetBkColor(dc, canvas ? palette_.canvas : palette_.surface);
        SetBkMode(dc, message == WM_CTLCOLOREDIT ? OPAQUE : TRANSPARENT);
        SetTextColor(dc, IsWindowEnabled(control) ? palette_.ink : palette_.muted);
        return reinterpret_cast<LRESULT>(canvas ? canvas_brush_ : surface_brush_);
      }
      case WM_MEASUREITEM: {
        auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(l);
        if (item && (item->CtlType == ODT_COMBOBOX || item->CtlType == ODT_LISTBOX)) {
          item->itemHeight = Px(30);
          return TRUE;
        }
        return FALSE;
      }
      case WM_DRAWITEM:
        if (l) return DrawItem(*reinterpret_cast<DRAWITEMSTRUCT*>(l));
        return FALSE;
      case kPageRebuildWake:
        // Let the outer settings message loop drain the pending rebuild.
        return 0;
      case WM_COMMAND: {
        HWND control = reinterpret_cast<HWND>(l);
        const WORD code = HIWORD(w);
        const bool combo = combo_controls_.count(control) != 0;
        if (combo && code == CBN_CLOSEUP && page_rebuild_pending_)
          PostMessageW(hwnd_, kPageRebuildWake, 0, 0);
        if (busy_ && control != cancel_ &&
            !(runtime_saving_ && runtime_controls_.count(control))) return 0;
        auto found = actions_.find(control);
        if (found != actions_.end()) {
          auto action = found->second;  // The callback may rebuild its controls.
          // Destroying a native combo from inside CBN_SELCHANGE can leave
          // Windows accessing a destroyed listbox/subclass on return.
          const bool selection = combo && code == CBN_SELCHANGE;
          if (selection) ++combo_change_depth_;
          action(code, control);
          if (selection) --combo_change_depth_;
        }
        return 0;
      }
      case WM_MOUSEWHEEL: {
        wheel_remainder_ += GET_WHEEL_DELTA_WPARAM(w);
        const int steps = wheel_remainder_ / WHEEL_DELTA;
        wheel_remainder_ %= WHEEL_DELTA;
        UINT lines = 3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        RECT view{};
        GetClientRect(page_hwnd_, &view);
        const int distance = lines == WHEEL_PAGESCROLL ? Logical(view.bottom) :
                             static_cast<int>((std::min)(lines, 100u)) * 24;
        if (steps && distance) ScrollTo(scroll_ - steps * distance);
        return 0;
      }
      case WM_VSCROLL: {
        SCROLLINFO info = {sizeof(info), SIF_ALL};
        GetScrollInfo(page_hwnd_, SB_VERT, &info);
        int position = scroll_;
        switch (LOWORD(w)) {
          case SB_LINEUP: position -= 32; break;
          case SB_LINEDOWN: position += 32; break;
          case SB_PAGEUP: position -= static_cast<int>(info.nPage); break;
          case SB_PAGEDOWN: position += static_cast<int>(info.nPage); break;
          case SB_THUMBTRACK: position = info.nTrackPos; break;
          case SB_TOP: position = 0; break;
          case SB_BOTTOM: position = content_height_; break;
        }
        ScrollTo(position);
        return 0;
      }
      case WM_TIMER:
        if (w == kModelInstallTimer) {
          TryInstallModel();
          return 0;
        }
        if (w == kUserDictionaryRefreshTimer) {
          if (IsWindowVisible(hwnd_) && !IsIconic(hwnd_)) RefreshUserDictionaryList();
          return 0;
        }
        break;
      case kDeployStage:
        stage_ = static_cast<DeploymentStage>(w);
        if (stage_label_) SetWindowTextW(stage_label_, StageLabel(stage_));
        return 0;
      case kModelProgress:
        if (model_phase_.load() != ModelPhase::Idle) {
          if (!model_total_ || static_cast<DWORD>(w) < model_written_) {
            model_started_ = GetTickCount64();
            model_start_written_ = static_cast<DWORD>(w);
          }
          model_written_ = static_cast<DWORD>(w);
          model_total_ = static_cast<DWORD>(l);
          UpdateDownloadUi();
        }
        return 0;
      case kModelDownloadDone:
        FinishModelDownload();
        return 0;
      case kJobDone:
        FinishJob(w == 0);
        return 0;
      case WM_CLOSE:
        if (model_phase_.load() != ModelPhase::Idle) {
          // Closing during download/queued installation minimizes; the task
          // remains visible in the taskbar and can be reopened or explicitly stopped.
          ShowWindow(hwnd_, SW_MINIMIZE);
          return 0;
        }
        if (busy_) {
          if (background_deploy_) {
            if (DiscardChanges()) {
              close_after_maintenance_ = true;
              ShowWindow(hwnd_, SW_HIDE);
            }
          }
          return 0;
        }
        if (!DiscardChanges()) return 0;
        result_ = ready_ ? 0 : 1;
        RememberPlacement();
        DestroyWindow(hwnd_);
        return 0;
      case WM_DESTROY:
        KillTimer(hwnd_, kUserDictionaryRefreshTimer);
        KillTimer(hwnd_, kModelInstallTimer);
        if (tooltip_) DestroyWindow(tooltip_);
        tooltip_ = nullptr;
        tips_.clear();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd_, message, w, l);
  }

  Configurator& configurator_;
  bool installing_, dictionary_page_, dark_theme_;
  bool ready_ = false, wizard_ = false, deployment_pending_ = false, busy_ = false;
  ULONGLONG install_generation_ = 0;
  bool deploy_save_selection_ = false;
  bool background_deploy_ = false, close_after_maintenance_ = false;
  std::optional<WPARAM> deferred_settings_action_;
  bool sizing_ = false, runtime_saving_ = false;
  bool high_contrast_ = false, dark_palette_ = false;
  SettingsPalette palette_;
  SettingsBrandMark header_brand_, about_brand_;
  int about_top_ = 0;
  HWND tooltip_ = nullptr;
  std::map<HWND, std::wstring> tips_;
  int wheel_remainder_ = 0;
  ModelPhase shown_model_phase_ = ModelPhase::Idle;
  int result_ = 1, dpi_ = 96, next_id_ = 3000, scroll_ = 0, content_height_ = 0;
  int built_width_ = -1;
  std::map<Page, int> scroll_positions_;
  Page page_ = Page::Prepare, deploy_target_ = Page::Theme;
  DeploymentStage stage_ = DeploymentStage::Preparing;
  std::wstring status_;
  StatusKind status_kind_ = StatusKind::Info;
  std::atomic<ModelPhase> model_phase_{ModelPhase::Idle};
  ModelResult model_result_ = ModelResult::File;  // UI reads only after joining.
  bool model_has_result_ = false, model_install_deferred_ = false, replace_model_ = false;
  std::thread model_worker_;
  std::unique_ptr<weasel::MaintenanceMutex> model_gate_;
  CComPtr<ITaskbarList3> model_taskbar_;
  fs::path model_root_, model_staged_;
  DWORD model_written_ = 0, model_total_ = 0, model_start_written_ = 0;
  ULONGLONG model_started_ = 0;
  HWND model_label_ = nullptr, model_progress_ = nullptr, cancel_ = nullptr;
  weasel::SyncResultNotice sync_result_;
  HWND hwnd_ = nullptr, page_hwnd_ = nullptr, deploy_ = nullptr,
       primary_ = nullptr, back_ = nullptr, progress_ = nullptr, stage_label_ = nullptr;
  std::array<HWND, 8> nav_{};
  std::array<HWND, 2> dictionary_nav_{}, theme_nav_{};
  bool dictionary_expanded_ = false, theme_expanded_ = true;
  RECT dictionary_branch_{}, theme_branch_{};
  HFONT font_ = nullptr, small_ = nullptr, title_ = nullptr, section_ = nullptr;
  HWND hot_ = nullptr;
  bool in_card_ = false;
  std::vector<RECT> cards_, rules_;
  std::vector<PageIcon> page_icons_;
  std::set<HWND> card_controls_;
  HBRUSH canvas_brush_ = nullptr, surface_brush_ = nullptr;
  std::vector<ChildLayout> children_;
  std::set<HWND> runtime_controls_;
  std::vector<HWND> suspended_controls_;
  std::map<HWND, ButtonInfo> buttons_;
  std::map<HWND, std::string> runtime_summary_buttons_;
  std::map<HWND, std::function<void(WORD, HWND)>> actions_;
  std::set<HWND> combo_controls_;
  unsigned combo_change_depth_ = 0;
  bool page_rebuild_pending_ = false;
  std::vector<SchemaChoice> schemas_, compiled_;
  std::vector<std::string> selected_, original_selection_;
  weasel::app_discovery::Catalog app_discovered_, app_manual_, app_choices_;
  weasel::app_options::Rules app_original_, app_draft_;
  std::wstring app_query_, app_selected_;
  std::vector<std::wstring> app_visible_;
  bool updating_apps_ = false, app_rules_loaded_ = false;
  HWND app_search_ = nullptr, app_list_ = nullptr, app_detail_ = nullptr,
       app_path_ = nullptr, app_custom_name_ = nullptr, app_custom_state_ = nullptr,
       app_custom_list_ = nullptr, app_custom_add_ = nullptr, app_custom_remove_ = nullptr;
  std::vector<std::string> app_custom_keys_;
  std::map<std::string, HWND> app_option_controls_;
  std::vector<ThemeChoice> themes_;
  weasel::font_settings::Values font_original_, font_draft_;
  weasel::UIStyle general_base_style_;
  std::array<std::wstring, 3> font_size_text_;
  std::vector<std::wstring> font_families_;
  std::map<std::wstring, std::wstring> font_english_names_;
  HWND font_preview_hwnd_ = nullptr;
  std::array<HWND, 3> font_summary_{};
  HWND font_available_ = nullptr, font_ordered_ = nullptr, font_repair_ = nullptr;
  size_t font_role_ = 0;
  bool font_picker_open_ = false;
  std::wstring font_query_;
  std::vector<std::wstring> font_visible_;
  weasel::font_preview::FontOrder font_order_;
  weasel::font_preview::FontListDrag font_drag_;
  weasel::general::Settings general_original_, general_draft_;
  weasel::general::RegistrySettings registry_original_, registry_draft_;
  std::map<std::string, std::wstring> notification_choices_;
  std::wstring general_duration_text_, general_length_text_;
  bool general_loaded_ = false, general_advanced_ = false;
  bool cleanup_personal_overrides_ = false;
  std::array<std::string, 2> themes_selected_, themes_original_;
  std::map<std::string, RuntimePage> runtime_;
  std::set<std::string> expanded_schemas_;
  DictionaryView dictionary_view_ = DictionaryView::Resources;
  std::map<DictionaryView, int> dictionary_scroll_;
  resource_imports::Catalog resources_;
  bool resource_loaded_ = false;
  std::string resource_scheme_;
  std::optional<ResourceRequest> attach_target_;
  std::vector<std::wstring> dictionaries_;
  std::wstring dictionary_;
  bool dictionary_scan_failed_ = false;
  bool webdav_open_ = false;
  std::optional<WebDavForm> webdav_draft_;
  HWND dictionary_combo_ = nullptr;
  std::vector<HWND> dictionary_buttons_;
  std::thread worker_;
  std::function<void(bool)> completion_;
};
}  // namespace

int RunSettingsCenter(Configurator& configurator, bool installing, bool dictionary_page,
                      bool download_model) {
  SettingsCenter center(configurator, installing, dictionary_page);
  return center.Run(download_model);
}
