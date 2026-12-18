#include <WanxiangGeneralRegistry.h>
#include <cassert>
#include <iostream>

int main() {
  using namespace weasel::general;
  const auto path = std::wstring(L"Software\\WanxiangGeneralRegistryTest_") +
      std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64());
  struct Cleanup {
    const std::wstring& key;
    ~Cleanup() { RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str()); }
  } cleanup{path};
  const auto defaults = ReadRegistry(path.c_str());
  assert(defaults.language == "auto" && !defaults.toggle_ime && !defaults.log);
  auto desired = defaults;
  desired.language = "cht";
  desired.toggle_ime = true;
  desired.log = true;
  assert(WriteRegistry(defaults, desired, path.c_str()));
  assert(ReadRegistry(path.c_str()) == desired);
  const DWORD unrelated = 42;
  assert(RegSetKeyValueW(HKEY_CURRENT_USER, path.c_str(), L"Unrelated",
      REG_DWORD, &unrelated, sizeof(unrelated)) == ERROR_SUCCESS);
  assert(WriteRegistry(desired, defaults, path.c_str()));
  assert(ReadRegistry(path.c_str()) == defaults);
  DWORD data = 0, size = sizeof(data);
  assert(RegGetValueW(HKEY_CURRENT_USER, path.c_str(), L"Unrelated",
      RRF_RT_REG_DWORD, nullptr, &data, &size) == ERROR_SUCCESS && data == 42);
  assert(RegGetValueW(HKEY_CURRENT_USER, path.c_str(), L"Language",
      RRF_RT_REG_SZ, nullptr, nullptr, &size) == ERROR_FILE_NOT_FOUND);
  desired.language = "invalid";
  assert(!WriteRegistry(defaults, desired, path.c_str()));
  assert(ReadRegistry(path.c_str()) == defaults);
  std::cout << "Verified isolated registry writes, resets and preservation\n";
}
