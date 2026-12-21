// SPDX-License-Identifier: GPL-3.0-only
#include "stdafx.h"
#include "WebDavClient.h"

#include <atlbase.h>
#include <shlwapi.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <xmllite.h>
#include <algorithm>
#include <utility>
#include <array>
#include <cwctype>
#include <limits>

#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "xmllite.lib")

namespace weasel::webdav::detail {
namespace {

constexpr auto kRequestBody =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
    "<d:propfind xmlns:d=\"DAV:\"><d:prop><d:resourcetype/>"
    "<d:getcontentlength/><d:getlastmodified/><d:getetag/>"
    "</d:prop></d:propfind>";
constexpr size_t kListingLimit = 4 * 1024 * 1024;
constexpr DWORD kChunkSize = 64 * 1024;

[[noreturn]] void NetworkError(std::wstring_view action) {
  const auto code = GetLastError();
  throw Error{std::wstring(action) + L"失败（Windows 错误 " +
              std::to_wstring(code) + L"）"};
}

void RequireHttp(std::wstring_view method, DWORD status) {
  if (status >= 200 && status < 300)
    return;
  if (status == 401 || status == 403)
    throw Error{L"WebDAV 拒绝访问，请检查账号、授权码和目录权限（HTTP " +
                std::to_wstring(status) + L"）"};
  if (status >= 300 && status < 400)
    throw Error{L"WebDAV 地址发生跳转，请填写最终的服务器地址"};
  if (status == 412)
    throw Error{L"远端文件刚刚发生变化，请重新同步"};
  throw Error{std::wstring(method) + L" 返回 HTTP " + std::to_wstring(status)};
}

using HttpHandle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;

HttpHandle Http(HINTERNET handle, std::wstring_view action) {
  if (!handle)
    NetworkError(action);
  return HttpHandle(handle, &WinHttpCloseHandle);
}

std::wstring Header(HINTERNET request, DWORD field) {
  wchar_t value[1024]{};
  DWORD bytes = sizeof(value);
  if (!WinHttpQueryHeaders(request, field, WINHTTP_HEADER_NAME_BY_INDEX, value,
                           &bytes, WINHTTP_NO_HEADER_INDEX))
    return {};
  return Trim(value);
}

DWORD Status(HINTERNET request) {
  DWORD code = 0, bytes = sizeof(code);
  if (!WinHttpQueryHeaders(
          request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
          WINHTTP_HEADER_NAME_BY_INDEX, &code, &bytes, WINHTTP_NO_HEADER_INDEX))
    NetworkError(L"读取 WebDAV 响应状态");
  return code;
}

std::int64_t ReadSize(std::wstring_view text) {
  if (text.empty())
    return -1;
  std::int64_t value = 0;
  for (wchar_t c : text) {
    if (c < L'0' || c > L'9' ||
        value > ((std::numeric_limits<std::int64_t>::max)() - (c - L'0')) / 10)
      return -1;
    value = value * 10 + c - L'0';
  }
  return value;
}

RemoteVersion Version(std::wstring etag,
                      std::wstring date,
                      std::wstring_view length) {
  RemoteVersion version;
  version.etag = Trim(etag);
  version.size = ReadSize(length);
  SYSTEMTIME utc{};
  FILETIME time{};
  date = Trim(date);
  if (!date.empty() && date.find_first_of(L"\r\n") == std::wstring::npos &&
      WinHttpTimeToSystemTime(date.c_str(), &utc) &&
      SystemTimeToFileTime(&utc, &time)) {
    version.modified = UnixTime(time);
    // Use WinHTTP's canonical RFC timestamp in later request headers.
    wchar_t normalized[WINHTTP_TIME_FORMAT_BUFSIZE / sizeof(wchar_t)]{};
    if (WinHttpTimeFromSystemTime(&utc, normalized))
      version.http_date = normalized;
  }
  return version;
}

std::wstring VersionHeaders(const RemoteVersion* version) {
  if (!version)
    return L"If-None-Match: *\r\n";
  if (StrongEtag(version->etag))
    return L"If-Match: " + version->etag + L"\r\n";
  if (!version->http_date.empty())
    return L"If-Unmodified-Since: " + version->http_date + L"\r\n";
  return {};
}

std::wstring Authorization(const Settings& settings) {
  const auto username = Trim(settings.username);
  if (username.empty())
    return {};
  auto input = Utf8(username + L":" + settings.password);
  DWORD length = 0;
  constexpr DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
  const auto data = reinterpret_cast<const BYTE*>(input.data());
  const auto bytes = static_cast<DWORD>(input.size());
  if (!CryptBinaryToStringW(data, bytes, flags, nullptr, &length)) {
    SecureZeroMemory(input.data(), input.size());
    NetworkError(L"准备 WebDAV 凭据");
  }
  std::wstring encoded(length, L'\0');
  const auto ok =
      CryptBinaryToStringW(data, bytes, flags, encoded.data(), &length);
  SecureZeroMemory(input.data(), input.size());
  if (!ok)
    NetworkError(L"准备 WebDAV 凭据");
  encoded.resize(length);
  return L"Authorization: Basic " + encoded + L"\r\n";
}

std::string DirectoryPath(const std::vector<std::string>& segments) {
  std::string result("/");
  for (const auto& segment : segments)
    result += EncodeSegment(segment) + "/";
  return result;
}

template <class Consume>
void ReadBody(HINTERNET request, const StopRequested& stop_requested,
              Consume consume) {
  std::array<char, kChunkSize> buffer;
  for (;;) {
    CheckSyncCancellation(stop_requested);
    DWORD read = 0;
    if (!WinHttpReadData(request, buffer.data(),
                         static_cast<DWORD>(buffer.size()), &read))
      NetworkError(L"读取 WebDAV 响应");
    if (!read)
      break;
    consume(buffer.data(), read);
  }
}

bool GoodPropertyStatus(std::wstring_view status) {
  const auto space = status.find(L' ');
  if (space == std::wstring_view::npos || status.substr(0, 5) != L"HTTP/")
    return false;
  status.remove_prefix(space + 1);
  return status.size() >= 3 && status[0] == L'2' && status[1] >= L'0' &&
         status[1] <= L'9' && status[2] >= L'0' && status[2] <= L'9' &&
         (status.size() == 3 || status[3] == L' ');
}

struct Props {
  std::wstring status, size, modified, etag;
  bool collection = false;
};

std::vector<Entry> ParseListing(const std::string& xml,
                                const std::vector<std::string>& root) {
  CComPtr<IStream> stream;
  stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(xml.data()),
                                  static_cast<UINT>(xml.size())));
  CComPtr<IXmlReader> reader;
  IXmlReader* instance = nullptr;
  if (!stream ||
      FAILED(CreateXmlReader(__uuidof(IXmlReader),
                             reinterpret_cast<void**>(&instance), nullptr)))
    throw Error{L"无法读取 WebDAV 目录响应"};
  reader.Attach(instance);
  if (FAILED(reader->SetProperty(XmlReaderProperty_DtdProcessing,
                                 DtdProcessing_Prohibit)) ||
      FAILED(reader->SetInput(stream)))
    throw Error{L"无法初始化 WebDAV 目录解析"};

  std::vector<Entry> result;
  bool valid = false, in_response = false, in_propstat = false;
  bool in_prop = false, resource_type = false, have_props = false;
  std::wstring href;
  std::wstring* text_field = nullptr;
  UINT text_depth = 0, nesting = 0;
  Props props, merged;
  XmlNodeType node{};
  HRESULT hr;
  while ((hr = reader->Read(&node)) == S_OK) {
    if (node == XmlNodeType_Text || node == XmlNodeType_CDATA ||
        node == XmlNodeType_Whitespace) {
      if (text_field) {
        const wchar_t* value = nullptr;
        UINT count = 0;
        if (FAILED(reader->GetValue(&value, &count)))
          throw Error{L"WebDAV 目录内容无效"};
        if (value)
          text_field->append(value, count);
      }
      continue;
    }
    if (node != XmlNodeType_Element && node != XmlNodeType_EndElement)
      continue;
    const bool start = node == XmlNodeType_Element;
    const bool empty = start && reader->IsEmptyElement();
    // Use the same depth for both tags. XmlLite reports the nesting before
    // processing a tag, so its end tag can be a level deeper.
    const UINT depth = start ? nesting : --nesting;
    if (start && !empty)
      ++nesting;

    const wchar_t* raw_name = nullptr;
    const wchar_t* uri = nullptr;
    UINT name_length = 0, uri_length = 0;
    if (FAILED(reader->GetLocalName(&raw_name, &name_length)) ||
        FAILED(reader->GetNamespaceUri(&uri, &uri_length)))
      throw Error{L"WebDAV 目录内容无效"};
    const auto name = std::wstring_view(raw_name, name_length);
    const bool dav = uri && std::wstring_view(uri, uri_length) == L"DAV:";
    if (start) {
      if (depth == 0) {
        valid = dav && name == L"multistatus";
        if (!valid)
          throw Error{L"服务器未返回 WebDAV 目录"};
      }
      if (!dav)
        continue;
      if (depth == 1 && name == L"response" && !empty) {
        in_response = true;
        href.clear();
        merged = {};
        have_props = false;
        in_propstat = in_prop = resource_type = false;
      }
      if (!in_response)
        continue;
      std::wstring* field = nullptr;
      if (depth == 2 && name == L"href")
        field = &href;
      if (depth == 2 && name == L"propstat" && !empty) {
        in_propstat = true;
        props = {};
      }
      if (in_propstat && depth == 3) {
        if (name == L"status")
          field = &props.status;
        if (name == L"prop")
          in_prop = !empty;
      }
      if (in_prop && depth == 4) {
        if (name == L"getetag")
          field = &props.etag;
        if (name == L"getlastmodified")
          field = &props.modified;
        if (name == L"getcontentlength")
          field = &props.size;
        if (name == L"resourcetype")
          resource_type = !empty;
      }
      if (resource_type && depth == 5 && name == L"collection")
        props.collection = true;
      if (field && !empty) {
        text_field = field;
        text_depth = depth;
      }
    } else {
      if (text_field && text_depth == depth)
        text_field = nullptr;
      if (!dav || !in_response)
        continue;
      if (depth == 4 && name == L"resourcetype")
        resource_type = false;
      if (depth == 3 && name == L"prop")
        in_prop = false;
      if (depth == 2 && name == L"propstat") {
        in_propstat = false;
        if (GoodPropertyStatus(Trim(props.status))) {
          have_props = true;
          merged.collection = merged.collection || props.collection;
          if (!props.etag.empty())
            merged.etag = std::move(props.etag);
          if (!props.modified.empty())
            merged.modified = std::move(props.modified);
          if (!props.size.empty())
            merged.size = std::move(props.size);
        }
      }
      if (depth == 1 && name == L"response") {
        in_response = false;
        if (have_props && !href.empty()) {
          auto path = RelativePath(root, Utf8(Trim(href)));
          if (path)
            result.push_back(
                {std::move(*path), merged.collection,
                 Version(std::move(merged.etag), std::move(merged.modified),
                         Trim(merged.size))});
        }
      }
    }
  }
  if (FAILED(hr) || !valid)
    throw Error{L"WebDAV 目录格式无效"};
  return result;
}

}  // namespace

std::wstring Trim(std::wstring_view value) {
  while (!value.empty() && std::iswspace(value.front()))
    value.remove_prefix(1);
  while (!value.empty() && std::iswspace(value.back()))
    value.remove_suffix(1);
  return std::wstring(value);
}

std::string Utf8(std::wstring_view value) {
  if (value.empty())
    return {};
  const auto length = static_cast<int>(value.size());
  const int bytes =
      WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), length,
                          nullptr, 0, nullptr, nullptr);
  if (!bytes)
    throw Error{L"WebDAV 配置或文件名包含无效字符"};
  std::string result(bytes, '\0');
  if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), length,
                           result.data(), bytes, nullptr, nullptr))
    throw Error{L"无法转换 WebDAV 配置或文件名"};
  return result;
}

std::wstring Wide(std::string_view value) {
  if (value.empty())
    return {};
  const auto length = static_cast<int>(value.size());
  const int chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                        value.data(), length, nullptr, 0);
  if (!chars)
    throw Error{L"WebDAV 文件名不是有效 UTF-8"};
  std::wstring result(chars, L'\0');
  if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), length,
                           result.data(), chars))
    throw Error{L"无法转换 WebDAV 文件名"};
  return result;
}

std::int64_t UnixTime(FILETIME time) {
  const auto ticks = (static_cast<std::uint64_t>(time.dwHighDateTime) << 32) |
                     time.dwLowDateTime;
  constexpr std::uint64_t epoch = 116444736000000000ULL;
  return ticks >= epoch ? static_cast<std::int64_t>((ticks - epoch) / 10000000)
                        : 0;
}

Endpoint ParseEndpoint(const Settings& settings) {
  const auto url = Trim(settings.server);
  const auto username = Trim(settings.username);
  if (url.empty() || url.find_first_of(L"?#\\") != std::wstring::npos ||
      std::any_of(url.begin(), url.end(),
                  [](wchar_t c) { return c <= L' '; }) ||
      username.find_first_of(L":\r\n") != std::wstring::npos ||
      username.find(L'\0') != std::wstring::npos)
    throw Error{L"请填写不含凭据、查询参数或片段的 HTTP 或 HTTPS 服务器地址"};

  URL_COMPONENTS parts{};
  parts.dwStructSize = sizeof(parts);
  parts.dwHostNameLength = parts.dwUrlPathLength = static_cast<DWORD>(-1);
  if (!WinHttpCrackUrl(url.c_str(), 0, ICU_REJECT_USERPWD, &parts) ||
      !parts.lpszHostName || !parts.dwHostNameLength ||
      (parts.nScheme != INTERNET_SCHEME_HTTP &&
       parts.nScheme != INTERNET_SCHEME_HTTPS))
    throw Error{L"WebDAV 服务器地址无效"};

  const auto path =
      parts.lpszUrlPath && parts.dwUrlPathLength
          ? Utf8(std::wstring_view(parts.lpszUrlPath, parts.dwUrlPathLength))
          : std::string("/");
  const auto base = DecodePath(path);
  if (!base)
    throw Error{L"WebDAV 服务器路径无效"};
  Endpoint endpoint;
  endpoint.host.assign(parts.lpszHostName, parts.dwHostNameLength);
  endpoint.port = parts.nPort;
  endpoint.secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
  endpoint.base = DirectoryPath(*base);
  const auto dir = Trim(settings.collection);
  for (size_t from = 0; from < dir.size();) {
    const auto slash = dir.find(L'/', from);
    const auto part = Trim(std::wstring_view(dir).substr(from, slash - from));
    if (!part.empty()) {
      const auto segment = Utf8(part);
      if (!DecodeSegment(EncodeSegment(segment)))
        throw Error{L"WebDAV 远端目录包含无效路径段"};
      endpoint.collection.push_back(segment);
    }
    if (slash == std::wstring::npos)
      break;
    from = slash + 1;
  }
  return endpoint;
}

std::wstring AddressFields::Origin() const {
  const auto authority =
      host.find(L':') == std::wstring::npos || host.front() == L'['
          ? host
          : L"[" + host + L"]";
  return (secure ? L"https://" : L"http://") + authority +
         (port.empty() ? L"" : L":" + port) + L"/";
}

std::optional<std::wstring> AddressFields::RelativeDirectory() const {
  const auto trimmed = Trim(directory);
  std::wstring_view path(trimmed);
  while (!path.empty() && path.back() == L'/')
    path.remove_suffix(1);
  if (path.empty() || path.front() == L'/') return std::nullopt;
  std::wstring relative;
  for (;;) {
    const auto slash = path.find(L'/');
    const auto part = Trim(path.substr(0, slash));
    if (part.empty() || part == L"." || part == L".." ||
        std::any_of(part.begin(), part.end(),
                    [](wchar_t c) { return c == L'\\' || std::iswcntrl(c); }))
      return std::nullopt;
    if (!relative.empty()) relative += L'/';
    relative += part;
    if (slash == std::wstring_view::npos) return relative;
    path.remove_prefix(slash + 1);
  }
}

std::optional<AddressFields> SplitAddress(std::wstring_view address) {
  const auto url = Trim(address);
  const auto scheme = url.find(L"://");
  if (scheme == std::wstring::npos) return std::nullopt;
  try {
    const auto endpoint = ParseEndpoint(Settings{url, L"", L"", L""});
    auto authority = std::wstring_view(url).substr(scheme + 3);
    authority = authority.substr(0, authority.find(L'/'));
    const auto bracket = authority.find(L']');
    const auto colon = authority.find(L':', bracket == std::wstring_view::npos ? 0 : bracket + 1);
    AddressFields fields;
    fields.secure = endpoint.secure;
    fields.host = endpoint.host;
    if (colon != std::wstring_view::npos) {
      const auto port = authority.substr(colon + 1);
      if (port.empty() || port.size() > 5 ||
          port.find_first_not_of(L"0123456789") != std::wstring_view::npos ||
          std::stoul(std::wstring(port)) != endpoint.port || !endpoint.port)
        return std::nullopt;
      fields.port = std::to_wstring(endpoint.port);
    }
    const auto path = DecodePath(endpoint.base);
    for (const auto& part : *path) {
      if (!fields.directory.empty()) fields.directory += L'/';
      fields.directory += Wide(part);
    }
    return fields;
  } catch (const Error&) {
    return std::nullopt;
  }
}

std::optional<AddressFields> ResolveAddress(const AddressFields& fields) {
  const auto input = Trim(fields.host);
  const bool has_scheme = input.find(L"://") != std::wstring::npos;
  auto address = SplitAddress(has_scheme ? input :
      (fields.secure ? L"https://" : L"http://") + input);
  if (!address) return std::nullopt;
  if (!has_scheme && address->port.empty()) {
    const auto port = Trim(fields.port);
    if (!port.empty()) {
      if (port.size() > 5 || port.find_first_not_of(L"0123456789") != std::wstring::npos)
        return std::nullopt;
      const auto number = std::stoul(port);
      if (!number || number > 65535) return std::nullopt;
      address->port = std::to_wstring(number);
    }
  }
  if (address->directory.empty()) address->directory = fields.directory;
  return address;
}

class Client::Impl {
 public:
  Impl(const Settings& settings, StopRequested stop)
      : endpoint(ParseEndpoint(settings)),
        stop_requested(std::move(stop)),
        authorization(Authorization(settings)),
        session(Http(WinHttpOpen(L"WanxiangIME/Windows",
                                 WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                 WINHTTP_NO_PROXY_NAME,
                                 WINHTTP_NO_PROXY_BYPASS,
                                 0),
                     L"初始化 WebDAV")),
        connection(nullptr, &WinHttpCloseHandle),
        root(endpoint.base) {
    if (!WinHttpSetTimeouts(session.get(), 10000, 10000, 30000, 30000))
      NetworkError(L"配置 WebDAV 超时");
    connection = Http(
        WinHttpConnect(session.get(), endpoint.host.c_str(), endpoint.port, 0),
        L"连接 WebDAV");
    for (const auto& segment : endpoint.collection)
      root += EncodeSegment(segment) + "/";
    root_segments = *DecodePath(root);
  }

  ~Impl() {
    if (!authorization.empty())
      SecureZeroMemory(authorization.data(),
                       authorization.size() * sizeof(wchar_t));
  }

  HttpHandle Open(const wchar_t* method, std::string_view path) {
    CheckSyncCancellation(stop_requested);
    const auto wide = Wide(path);
    const DWORD flags = WINHTTP_FLAG_ESCAPE_DISABLE |
                        (endpoint.secure ? WINHTTP_FLAG_SECURE : 0);
    auto request =
        Http(WinHttpOpenRequest(connection.get(), method, wide.c_str(), nullptr,
                                WINHTTP_NO_REFERER,
                                WINHTTP_DEFAULT_ACCEPT_TYPES, flags),
             L"创建 WebDAV 请求");
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    DWORD logon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
    if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY,
                          &redirect, sizeof(redirect)) ||
        !WinHttpSetOption(request.get(), WINHTTP_OPTION_AUTOLOGON_POLICY,
                          &logon, sizeof(logon)))
      NetworkError(L"配置 WebDAV 请求");
    return request;
  }

  void Send(HINTERNET request,
            std::wstring_view extra,
            void* body = nullptr,
            DWORD bytes = 0,
            DWORD total = 0) {
    CheckSyncCancellation(stop_requested);
    auto headers = authorization + std::wstring(extra);
    const auto ok = WinHttpSendRequest(request, headers.c_str(),
                                       static_cast<DWORD>(headers.size()), body,
                                       bytes, total, 0);
    if (!headers.empty())
      SecureZeroMemory(headers.data(), headers.size() * sizeof(wchar_t));
    if (!ok)
      NetworkError(L"发送 WebDAV 请求");
  }

  DWORD Receive(HINTERNET request) {
    CheckSyncCancellation(stop_requested);
    if (!WinHttpReceiveResponse(request, nullptr))
      NetworkError(L"接收 WebDAV 响应");
    return Status(request);
  }

  std::optional<std::vector<Entry>> Propfind(
      std::string_view path,
      bool children,
      const std::vector<std::string>& base) {
    auto request = Open(L"PROPFIND", path);
    const auto data = std::string_view(kRequestBody);
    const auto bytes = static_cast<DWORD>(data.size());
    Send(request.get(),
         children
             ? L"Depth: 1\r\nContent-Type: application/xml; charset=utf-8\r\n"
             : L"Depth: 0\r\nContent-Type: application/xml; charset=utf-8\r\n",
         const_cast<char*>(data.data()), bytes, bytes);
    const auto status = Receive(request.get());
    if (status == 404)
      return std::nullopt;
    RequireHttp(L"PROPFIND", status);
    std::string xml;
    ReadBody(request.get(), stop_requested, [&](const char* data, DWORD size) {
      if (size > kListingLimit - xml.size())
        throw Error{L"WebDAV 目录响应过大"};
      xml.append(data, size);
    });
    return ParseListing(xml, base);
  }

  void Create(std::string_view path) {
    auto request = Open(L"MKCOL", path);
    Send(request.get(), {});
    const auto status = Receive(request.get());
    if (status != 405)
      RequireHttp(L"MKCOL", status);
  }

  std::string Device(std::string_view name) const {
    return root + EncodeSegment(name) + "/";
  }

  std::string File(std::string_view device, std::string_view filename) const {
    return Device(device) + EncodeSegment(filename);
  }

  const Endpoint endpoint;
  const StopRequested stop_requested;
  std::wstring authorization;
  HttpHandle session, connection;
  std::string root;
  std::vector<std::string> root_segments;
};

Client::Client(const Settings& settings, StopRequested stop_requested)
    : impl_(std::make_unique<Impl>(settings, std::move(stop_requested))) {}
Client::~Client() = default;

std::string Client::Target() const {
  return std::string(impl_->endpoint.secure ? "https://" : "http://") +
         Utf8(impl_->endpoint.host) + ":" +
         std::to_string(impl_->endpoint.port) + impl_->root;
}

void Client::CheckConnection() {
  auto entries = impl_->Propfind(impl_->root, false, impl_->root_segments);
  if (!entries ||
      !std::any_of(entries->begin(), entries->end(), [](const Entry& item) {
        return item.path.empty() && item.collection;
      }))
    throw Error{L"远端目录不存在或无法读取，请检查 WebDAV 路径"};
}

void Client::EnsureRoot() {
  auto directory = impl_->endpoint.base;
  for (const auto& segment : impl_->endpoint.collection) {
    directory += EncodeSegment(segment) + "/";
    impl_->Create(directory);
  }
}

void Client::EnsureDevice(std::string_view device) {
  impl_->Create(impl_->Device(device));
}

std::optional<std::vector<Entry>> Client::List(std::string_view device) {
  return impl_->Propfind(device.empty() ? impl_->root : impl_->Device(device),
                         true, impl_->root_segments);
}

RemoteVersion Client::Upload(std::string_view device,
                             std::string_view filename,
                             HANDLE input,
                             std::uint64_t length,
                             const RemoteVersion* observed) {
  if (length >= (std::numeric_limits<DWORD>::max)())
    throw Error{L"用户词库快照过大，超出 Windows 单次上传限制"};
  auto headers = VersionHeaders(observed);
  if (headers.empty())
    throw Error{L"远端无可用的文件版本，无法安全替换"};
  auto path = impl_->File(device, filename);
  auto request = impl_->Open(L"PUT", path);
  impl_->Send(request.get(),
              headers + L"Content-Type: application/octet-stream\r\n", nullptr,
              0, static_cast<DWORD>(length));
  std::array<BYTE, kChunkSize> buffer;
  std::uint64_t remaining = length;
  while (remaining) {
    CheckSyncCancellation(impl_->stop_requested);
    DWORD read = 0, written = 0;
    const auto want = static_cast<DWORD>(
        (std::min)(remaining, static_cast<std::uint64_t>(buffer.size())));
    if (!ReadFile(input, buffer.data(), want, &read, nullptr) || !read)
      throw Error{L"无法读取本地用户词库快照"};
    if (!WinHttpWriteData(request.get(), buffer.data(), read, &written) ||
        written != read)
      NetworkError(L"上传用户词库快照");
    remaining -= read;
  }
  RequireHttp(L"PUT", impl_->Receive(request.get()));
  const auto tag = Header(request.get(), WINHTTP_QUERY_ETAG);
  const auto entries = impl_->Propfind(path, false, impl_->root_segments);
  if (entries) {
    for (const auto& item : *entries) {
      if (item.collection || item.path.size() != 2 || item.path[0] != device ||
          item.path[1] != filename)
        continue;
      if ((!tag.empty() && item.version.etag != tag) ||
          (item.version.size >= 0 &&
           static_cast<std::uint64_t>(item.version.size) != length))
        throw Error{L"上传后远端文件版本已变化，请重新同步"};
      return item.version;
    }
  }
  throw Error{L"无法确认上传后的远端文件版本"};
}

void Client::Download(std::string_view device,
                      std::string_view filename,
                      HANDLE output,
                      const RemoteVersion& observed) {
  auto request = impl_->Open(L"GET", impl_->File(device, filename));
  impl_->Send(request.get(),
              VersionHeaders(&observed) + L"Accept-Encoding: identity\r\n");
  const auto status = impl_->Receive(request.get());
  RequireHttp(L"GET", status);
  if (status != 200)
    throw Error{L"WebDAV 没有返回完整快照"};
  const auto encoding = Header(request.get(), WINHTTP_QUERY_CONTENT_ENCODING);
  if (!encoding.empty() && encoding != L"identity")
    throw Error{L"WebDAV 返回了不支持的文件编码"};
  const auto received =
      Version(Header(request.get(), WINHTTP_QUERY_ETAG),
              Header(request.get(), WINHTTP_QUERY_LAST_MODIFIED),
              Header(request.get(), WINHTTP_QUERY_CONTENT_LENGTH));
  if ((!observed.etag.empty() && !received.etag.empty() &&
       observed.etag != received.etag) ||
      (observed.modified && received.modified &&
       observed.modified != received.modified))
    throw Error{L"下载时远端文件版本已变化，请重新同步"};
  const auto expected = observed.size >= 0 ? observed.size : received.size;
  std::int64_t total = 0;
  ReadBody(request.get(), impl_->stop_requested, [&](const char* data, DWORD size) {
    if (expected >= 0 && size > expected - total)
      throw Error{L"WebDAV 返回的文件大小与目录记录不一致"};
    DWORD written = 0;
    if (!WriteFile(output, data, size, &written, nullptr) || written != size)
      NetworkError(L"写入本地词库快照");
    total += size;
  });
  if (expected >= 0 && total != expected)
    throw Error{L"下载未完成，原快照已保留"};
}

}  // namespace weasel::webdav::detail
