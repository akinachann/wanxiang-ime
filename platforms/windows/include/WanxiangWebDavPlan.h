// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace weasel::webdav {

struct LocalVersion {
  std::string digest;
  std::int64_t modified = 0;
};

struct RemoteVersion {
  std::wstring etag;
  std::wstring http_date;
  std::int64_t size = -1;
  std::int64_t modified = 0;
};

struct SyncRecord {
  std::string local_digest;
  RemoteVersion remote;
};

enum class Transfer { None, Upload, Download };

struct Decision {
  Transfer transfer;
  bool conflict = false;
};

inline Decision ChooseTransfer(const LocalVersion* local,
                               const RemoteVersion* remote,
                               const SyncRecord* synced) {
  if (!local)
    return {remote ? Transfer::Download : Transfer::None};
  if (!remote)
    return {Transfer::Upload};
  const bool local_changed = !synced || local->digest != synced->local_digest;
  const bool remote_changed = !synced || remote->etag != synced->remote.etag ||
                              remote->modified != synced->remote.modified ||
                              remote->size != synced->remote.size;
  if (local_changed && remote_changed)
    return {local->modified >= remote->modified ? Transfer::Upload
                                                : Transfer::Download,
            true};
  if (local_changed)
    return {Transfer::Upload};
  return {remote_changed ? Transfer::Download : Transfer::None};
}

inline bool StrongEtag(std::wstring_view etag) {
  if (etag.size() < 2 || etag.front() != L'"' || etag.back() != L'"')
    return false;
  for (wchar_t c : etag.substr(1, etag.size() - 2))
    if (c <= L' ' || c == L'"' || c == 127)
      return false;
  return true;
}

inline bool SnapshotName(std::wstring_view name) {
  constexpr std::wstring_view suffix = L".userdb.tsv";
  if (name.size() <= suffix.size() || name.front() == L'.' ||
      name.substr(name.size() - suffix.size()) != suffix)
    return false;
  const auto dict = name.substr(0, name.size() - suffix.size());
  constexpr std::wstring_view pending = L".pending";
  return dict.size() < pending.size() ||
         dict.substr(dict.size() - pending.size()) != pending;
}

inline bool SnapshotHeader(std::string_view text) {
  bool userdb = false, count = false;
  constexpr std::string_view count_key = "#@/record_count\t";
  while (!text.empty()) {
    const auto newline = text.find('\n');
    if (newline == std::string_view::npos)
      break;
    auto line = text.substr(0, newline);
    text.remove_prefix(newline + 1);
    if (!line.empty() && line.back() == '\r')
      line.remove_suffix(1);
    if (!line.empty() && line.front() != '#')
      break;
    if (line == "#@/db_type\tuserdb")
      userdb = true;
    if (line.substr(0, count_key.size()) == count_key) {
      const auto digits = line.substr(count_key.size());
      count = !digits.empty() &&
              digits.find_first_not_of("0123456789") == std::string_view::npos;
    }
    if (userdb && count)
      return true;
  }
  return false;
}

inline std::string EncodeSegment(std::string_view segment) {
  std::string encoded;
  constexpr char hex[] = "0123456789ABCDEF";
  for (unsigned char c : segment) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
        c == '~') {
      encoded.push_back(c);
    } else {
      encoded.push_back('%');
      encoded.push_back(hex[c >> 4]);
      encoded.push_back(hex[c & 0x0f]);
    }
  }
  return encoded;
}

inline int HexDigit(char c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}

inline std::optional<std::string> DecodeSegment(std::string_view encoded) {
  std::string segment;
  for (size_t i = 0; i < encoded.size(); ++i) {
    char c = encoded[i];
    if (c == '%') {
      if (encoded.size() - i < 3)
        return std::nullopt;
      const int high = HexDigit(encoded[i + 1]);
      const int low = HexDigit(encoded[i + 2]);
      if (high < 0 || low < 0)
        return std::nullopt;
      c = static_cast<char>((high << 4) | low);
      i += 2;
    }
    if (c == '\0' || c == '/' || c == '\\')
      return std::nullopt;
    segment.push_back(c);
  }
  if (segment.empty() || segment == "." || segment == "..")
    return std::nullopt;
  return segment;
}

inline std::optional<std::vector<std::string>> DecodePath(
    std::string_view path) {
  if (path.empty() || path.front() != '/')
    return std::nullopt;
  path.remove_prefix(1);
  std::vector<std::string> segments;
  while (!path.empty()) {
    const auto slash = path.find('/');
    const auto segment = DecodeSegment(path.substr(0, slash));
    if (!segment)
      return std::nullopt;
    segments.push_back(*segment);
    if (slash == std::string_view::npos)
      break;
    path.remove_prefix(slash + 1);
  }
  return segments;
}

// Servers may return absolute URLs, or vary the case of percent escapes. Use
// the decoded segments only; HTTP requests still go to the configured host.
inline std::optional<std::vector<std::string>> RelativePath(
    const std::vector<std::string>& root,
    std::string_view href) {
  if (href.substr(0, 7) == "http://" || href.substr(0, 8) == "https://") {
    const auto start = href.find("://") + 3;
    const auto slash = href.find_first_of("/?#", start);
    if (slash == std::string_view::npos || href[slash] != '/')
      return std::nullopt;
    href.remove_prefix(slash);
  }
  auto path = DecodePath(href.substr(0, href.find_first_of("?#")));
  if (!path || path->size() < root.size())
    return std::nullopt;
  for (size_t i = 0; i < root.size(); ++i)
    if ((*path)[i] != root[i])
      return std::nullopt;
  return std::vector<std::string>(path->begin() + root.size(), path->end());
}

}  // namespace weasel::webdav
