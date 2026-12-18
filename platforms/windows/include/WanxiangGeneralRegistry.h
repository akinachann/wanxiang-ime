#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <cstring>
#include <cwchar>
#include <utility>

namespace weasel::general {
struct RegistrySettings {
  std::string language = "auto";
  bool toggle_ime = false;
  bool log = false;
  bool operator==(const RegistrySettings& other) const {
    return language == other.language && toggle_ime == other.toggle_ime && log == other.log;
  }
  bool operator!=(const RegistrySettings& other) const { return !(*this == other); }
};
inline constexpr wchar_t kRegistryPath[] = L"Software\\Wanxiang\\IME";
inline RegistrySettings ReadRegistry(const wchar_t* path = kRegistryPath) {
  RegistrySettings value;
  wchar_t text[32]{};
  DWORD length = sizeof(text);
  if (RegGetValueW(HKEY_CURRENT_USER, path, L"Language", RRF_RT_REG_SZ,
                   nullptr, text, &length) == ERROR_SUCCESS) {
    if (!wcscmp(text, L"chs")) value.language = "chs";
    else if (!wcscmp(text, L"cht")) value.language = "cht";
    else if (!wcscmp(text, L"eng")) value.language = "eng";
  }
  length = sizeof(text);
  if (RegGetValueW(HKEY_CURRENT_USER, path, L"ToggleImeOnOpenClose",
                   RRF_RT_REG_SZ, nullptr, text, &length) == ERROR_SUCCESS)
    value.toggle_ime = !wcscmp(text, L"yes");
  DWORD level = 0;
  length = sizeof(level);
  if (RegGetValueW(HKEY_CURRENT_USER, path, L"LogLevel",
                   RRF_RT_REG_DWORD, nullptr, &level, &length) == ERROR_SUCCESS)
    value.log = level != 0;
  return value;
}
inline bool WriteRegistry(const RegistrySettings& before, const RegistrySettings& after,
                          const wchar_t* path = kRegistryPath) {
  if (before == after) return true;
  if (after.language != "auto" && after.language != "chs" &&
      after.language != "cht" && after.language != "eng") return false;
  HKEY raw = nullptr;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, nullptr, 0,
          KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &raw, nullptr) != ERROR_SUCCESS)
    return false;
  struct KeyGuard { HKEY key; ~KeyGuard() { RegCloseKey(key); } } guard{raw};
  struct Backup {
    const wchar_t* key;
    DWORD type = 0;
    bool exists = false;
    std::vector<BYTE> bytes;
  };
  std::vector<Backup> backups;
  const auto backup = [&](const wchar_t* key) {
    Backup value{key};
    DWORD length = 0;
    const auto result = RegQueryValueExW(raw, key, nullptr, &value.type, nullptr, &length);
    if (result == ERROR_FILE_NOT_FOUND) {
      backups.push_back(std::move(value)); return true;
    }
    if (result != ERROR_SUCCESS || length > 65536) return false;
    value.bytes.resize(length);
    if (RegQueryValueExW(raw, key, nullptr, &value.type,
                         value.bytes.data(), &length) != ERROR_SUCCESS) return false;
    value.bytes.resize(length);
    value.exists = true;
    backups.push_back(std::move(value));
    return true;
  };
  const auto restore = [&] {
    for (const auto& item : backups) {
      if (item.exists)
        RegSetValueExW(raw, item.key, 0, item.type, item.bytes.data(),
                      static_cast<DWORD>(item.bytes.size()));
      else RegDeleteValueW(raw, item.key);
    }
  };
  const auto string_value = [&](const wchar_t* key, const wchar_t* text) {
    return backup(key) && RegSetValueExW(raw, key, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(text),
        static_cast<DWORD>((wcslen(text) + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
  };
  bool ok = true;
  if (before.language != after.language) {
    if (after.language == "auto") {
      ok = backup(L"Language");
      if (ok) {
        const auto result = RegDeleteValueW(raw, L"Language");
        ok = result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND;
      }
    } else ok = string_value(L"Language", after.language == "chs" ? L"chs" :
                                           after.language == "cht" ? L"cht" : L"eng");
  }
  if (ok && before.toggle_ime != after.toggle_ime)
    ok = string_value(L"ToggleImeOnOpenClose", after.toggle_ime ? L"yes" : L"no");
  if (ok && before.log != after.log) {
    const DWORD value = after.log ? 1 : 0;
    ok = backup(L"LogLevel") && RegSetValueExW(raw, L"LogLevel", 0, REG_DWORD,
        reinterpret_cast<const BYTE*>(&value), sizeof(value)) == ERROR_SUCCESS;
  }
  const auto actual = ReadRegistry(path);
  if (ok && (before.language == after.language || actual.language == after.language) &&
      (before.toggle_ime == after.toggle_ime || actual.toggle_ime == after.toggle_ime) &&
      (before.log == after.log || actual.log == after.log)) return true;
  restore();
  return false;
}
}  // namespace weasel::general
