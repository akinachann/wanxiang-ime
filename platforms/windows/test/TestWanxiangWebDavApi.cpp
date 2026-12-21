// SPDX-License-Identifier: GPL-3.0-only
#include "WebDavClient.h"
#include "WebDavSync.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <system_error>

namespace fs = std::filesystem;
using namespace weasel::webdav;
constexpr char kHeader[] = "#@/db_type\tuserdb\n#@/record_count\t0\n#\n";

int wmain(int argc, wchar_t** argv) {
  assert(argc == 3);
  const fs::path workspace = argv[2];
  const auto root = workspace / L"sync";
  const auto windows = root / L"Windows+1" / L"wanxiang.userdb.tsv";
  const auto android = root / L"Android" / L"wanxiang.userdb.tsv";
  const auto state = workspace / L"state";
  fs::create_directories(windows.parent_path());
  {
    std::ofstream output(windows, std::ios::binary);
    output << kHeader << "# windows\n";
    assert(output.good());
  }

  Settings settings;
  const auto pasted = detail::ResolveAddress({true, argv[1], L"", L""});
  assert(pasted && !pasted->secure && pasted->directory == L"dav");
  auto address = *pasted;
  address.directory += L"/" + settings.collection;
  assert(address.RelativeDirectory() == address.directory);
  auto absolute = address;
  absolute.directory.insert(0, 1, L'/');
  assert(!absolute.RelativeDirectory());
  settings.server = address.Origin();
  settings.collection = address.directory;
  settings.username = L"tester";
  settings.password = L"fixture";
  std::wstring connection_error;
  if (!TestConnection(settings, connection_error)) {
    std::cerr << "Testing the WebDAV connection failed: "
              << detail::Utf8(connection_error) << '\n';
    return 1;
  }
  int imports = 0;
  const auto apply = [&](const std::function<void()>& publish) {
    ++imports;
    assert(!fs::exists(android));
    publish();
    assert(fs::is_regular_file(android));
    return true;
  };
  Outcome cancelled;
  assert(!SyncSnapshots(settings, root, state, L"Windows+1", apply, cancelled,
                        [] { return true; }));
  assert(!fs::exists(state) && imports == 0);

  // If the editor became active during the transfer, keep downloads staged
  // until the next successful admission. Completed uploads stay accounted for.
  Outcome deferred;
  int deferred_imports = 0;
  assert(!SyncSnapshots(settings, root, state, L"Windows+1",
                        [&](const std::function<void()>&) {
                          ++deferred_imports;
                          return false;
                        }, deferred));
  assert(deferred_imports == 1 && deferred.uploaded == 1 &&
         deferred.downloaded == 0 && deferred.failures.empty() &&
         !fs::exists(android) && fs::is_empty(android.parent_path()));
  auto sync = [&](size_t sent, size_t received) {
    Outcome result;
    if (!SyncSnapshots(settings, root, state, L"Windows+1", apply, result)) {
      std::cerr << "Synchronizing WebDAV snapshots failed: "
                << detail::Utf8(result.error) << '\n';
      for (const auto& failure : result.failures)
        std::cerr << detail::Utf8(failure) << '\n';
      return false;
    }
    if (result.uploaded != sent || result.downloaded != received ||
        result.conflicts != 0) {
      std::cerr << "Unexpected WebDAV transfer counts: uploaded "
                << result.uploaded << " (expected " << sent << "), downloaded "
                << result.downloaded << " (expected " << received
                << "), conflicts " << result.conflicts << '\n';
      return false;
    }
    return true;
  };
  if (!sync(0, 1))
    return 2;
  {
    std::ifstream input(android, std::ios::binary);
    const std::string bytes(std::istreambuf_iterator<char>{input},
                            std::istreambuf_iterator<char>{});
    if (bytes != std::string(kHeader) + "# android\n")
      return 3;
  }
  // Rime can change the write time without changing the user dictionary.
  fs::last_write_time(windows, fs::file_time_type::clock::now());
  if (!sync(0, 0))
    return 4;
  {
    std::ofstream output(windows, std::ios::binary | std::ios::app);
    output << "# changed\n";
    assert(output.good());
  }
  if (!sync(1, 0) || imports != 1)
    return 5;
  return 0;
}
