#include <WanxiangAppDiscovery.h>
#include <cassert>
#include <iostream>

int main() {
  namespace apps = weasel::app_discovery;
  apps::Catalog catalog, manual;
  apps::Add(catalog, L"Code.exe", L"Visual Studio Code", L"C:\\Apps\\Code.exe", true, true, false);
  apps::Add(catalog, L"code.exe", L"代码编辑器", L"D:\\Other\\code.exe", false, false, true);
  apps::Add(manual, L"CODE.EXE", L"VS Code", L"C:\\Apps\\Code.exe", false, false, false);
  apps::Merge(catalog, manual);
  assert(catalog.size() == 1);
  const auto& item = catalog.at(L"code.exe");
  assert(item.running && item.visible && item.installed && item.paths.size() == 2);
  assert(apps::Matches(item, L"studio") && apps::Matches(item, L"CODE.EXE"));
  assert(apps::Matches(item, L"代码编辑器") && apps::Matches(item, L"D:\\Other"));
  assert(!apps::Matches(item, L"not-found"));
  // Exercise the real, read-only local program enumeration on the CI runner.
  const auto actual = apps::Scan();
  for (const auto& pair : actual) assert(apps::IsExe(pair.second.exe));
  std::cout << "Verified application detection, search, case-insensitive deduplication and local scan\n";
}
