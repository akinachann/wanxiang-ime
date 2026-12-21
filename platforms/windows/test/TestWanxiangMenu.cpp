#include <WanxiangMenu.h>
#include <WanxiangRefresh.h>
#include <WanxiangMaintenance.h>
#include <WanxiangSyncIdentity.h>
#include <WanxiangModelResume.h>
#include <WanxiangUserDictionaries.h>
#include <fstream>
#include "../WeaselServer/MaintenanceNotice.h"
#include "../WeaselDeployer/SettingsIcons.h"
#include "TestSettingsIconRaster.h"
#include "../WeaselDeployer/SettingsRuntimeSummary.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <cmath>
#include <set>
#include <sstream>

static void TestPopupPointerPress() {
  using weasel::menu_detail::PopupPointerPress;
  using Button = PopupPointerPress::Button;
  using Action = PopupPointerPress::Action;
  PopupPointerPress press;
  // A button-up that opened the menu may be queued when capture starts.
  assert(press.Release(Button::Right, true) == Action::Ignore);
  assert(press.Release(Button::Left, false) == Action::Ignore);
  press.Press(Button::Left, false, true);
  assert(press.Release(Button::Right, true) == Action::Ignore);
  assert(press.Release(Button::Left, false) == Action::Activate);
  assert(press.Release(Button::Left, true) == Action::Ignore);
  press.Press(Button::Right, false, true);
  assert(press.Release(Button::Right, false) == Action::Activate);
  press.Press(Button::Left, true, false);
  assert(press.Release(Button::Left, true) == Action::Dismiss);
  press.Press(Button::Right, true, false);
  assert(press.Release(Button::Right, false) == Action::Dismiss);
  press.Press(Button::Left, false, true);
  assert(press.Release(Button::Left, true) == Action::Dismiss);
  press.Press(Button::Left, false, false);
  assert(press.Release(Button::Left, false) == Action::Ignore);
}

int main() {
  TestPopupPointerPress();
  {
    using namespace weasel::model_resume;
    assert(StrongETag(L"\"model-v1\""));
    assert(!StrongETag(L"W/\"model-v1\""));
    assert(!StrongETag(L"\"invalid\r\nheader\""));
    assert(!StrongETag(L""));
    assert(ValidTail(L"bytes 128-1023/1024", 128, 1024, 896));
    assert(ValidTail(L"bytes 1023-1023/1024", 1023, 1024, 1));
    assert(!ValidTail(L"bytes 127-1023/1024", 128, 1024, 897));
    assert(!ValidTail(L"bytes 128-1024/1025", 128, 1024, 897));
    assert(!ValidTail(L"bytes 128-1022/1024", 128, 1024, 895));
    assert(!ValidTail(L"bytes 128-1023/1024", 128, 1024, 895));
    assert(!ValidTail(L"bytes 128-1023/*", 128, 1024, 896));
    assert(!ValidTail(L"bytes 0-1023/1024", 0, 1024, 1024));
    std::uint64_t bytes = 0;
    assert(Number(L"2147483648", bytes) && bytes == kMaxBytes);
    assert(!Number(L"2147483649", bytes));
    assert(!Number(L"9223372036854775807", bytes));
  }
  // All owned chrome colors are neutral in both modes. Test contrast and
  // the shared settings/menu tokens rather than a hard-coded green swatch.
  const auto gray = [](COLORREF color) {
    return GetRValue(color) == GetGValue(color) && GetGValue(color) == GetBValue(color);
  };
  const auto contrast_ratio = [](COLORREF a, COLORREF b) {
    const auto linear = [](COLORREF c) {
      const double value = GetRValue(c) / 255.0;
      return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    const double x = linear(a), y = linear(b);
    return ((std::max)(x, y) + 0.05) / ((std::min)(x, y) + 0.05);
  };
  for (bool dark : {false, true}) {
    const auto p = weasel::MonochromeSettingsPalette(dark);
    const auto menu_colors = weasel::MonochromeMenuPalette(dark);
    for (auto color : {p.accent, p.selection, p.header, p.sidebar, p.canvas, p.surface,
                       p.ink, p.muted, p.border, p.field_border, p.hover, p.pressed,
                       p.on_accent, p.selected_text, p.heading, p.accent_hover,
                       p.accent_pressed, p.error, p.menu_icon, p.menu_border, p.separator,
                       menu_colors.background, menu_colors.text, menu_colors.muted,
                       menu_colors.icon, menu_colors.border, menu_colors.selected,
                       menu_colors.separator}) {
      assert(gray(color));
    }
    assert(menu_colors.background == p.surface && menu_colors.selected == p.selection);
    assert(menu_colors.border == p.menu_border && menu_colors.text == p.ink);
    assert(contrast_ratio(p.ink, p.surface) >= 4.5);
    assert(contrast_ratio(p.muted, p.canvas) >= 4.5);
    assert(contrast_ratio(p.selected_text, p.selection) >= 4.5);
    assert(contrast_ratio(p.on_accent, p.accent) >= 4.5);
    assert(contrast_ratio(p.on_accent, p.accent_hover) >= 4.5);
    assert(contrast_ratio(p.on_accent, p.accent_pressed) >= 4.5);
    assert(contrast_ratio(p.heading, p.header) >= 4.5);
    assert(contrast_ratio(p.field_border, p.surface) >= 3.0);
    assert(contrast_ratio(menu_colors.text, menu_colors.selected) >= 4.5);
    assert(contrast_ratio(menu_colors.icon, menu_colors.background) >= 4.5);
    const auto summary = settings_summary::Colors("pinyin", dark, false);
    assert(summary.background == p.selection && summary.foreground == p.selected_text);
    assert(!menu_colors.high_contrast);
    // Selection and pointer focus must not acquire a second outline.
    for (bool selected : {false, true}) {
      const auto background = selected ? p.selection : p.sidebar;
      assert(weasel::NavigationBorder(p, background, 0, 0, selected, false) == background);
      assert(weasel::NavigationBorder(p, background, ODS_FOCUS, UISF_HIDEFOCUS,
                                     selected, false) == background);
      assert(weasel::NavigationBorder(p, background, ODS_FOCUS | ODS_NOFOCUSRECT, 0,
                                     selected, false) == background);
      assert(weasel::NavigationBorder(p, background, ODS_FOCUS | ODS_DISABLED, 0,
                                     selected, false) == background);
      // Keyboard navigation retains a single solid, contrasting border.
      assert(weasel::NavigationBorder(p, background, ODS_FOCUS, 0,
                                     selected, false) == p.muted);
      assert(contrast_ratio(p.muted, background) >= 3.0);
    }
  }
  const auto accessible = weasel::NativeSettingsPalette(false, true);
  assert(accessible.surface == GetSysColor(COLOR_WINDOW));
  assert(accessible.selection == GetSysColor(COLOR_HIGHLIGHT));
  assert(accessible.selected_text == GetSysColor(COLOR_HIGHLIGHTTEXT));
  assert(weasel::NavigationBorder(accessible, accessible.selection, ODS_FOCUS, 0, true, true)
         == GetSysColor(COLOR_HIGHLIGHTTEXT));
  assert(weasel::NavigationBorder(accessible, accessible.sidebar, ODS_FOCUS, 0, false, true)
         == GetSysColor(COLOR_WINDOWTEXT));
  assert(weasel::MonochromeSettingsPalette(false).header == RGB(255, 255, 255));
  assert(weasel::MonochromeMenuPalette(false).background == RGB(255, 255, 255));
  {
    struct Value { std::string value; std::wstring label; bool selected, original; };
    struct Group { std::string id; std::vector<Value> values; };
    struct Runtime { bool loaded; std::vector<Group> groups; };
    Runtime runtime{true, {{"aux_types", {{"aux", L"Auxiliary", true, true}}},
                           {"input_types", {{"pinyin", L"\u5168\u62fc", false, true},
                                            {"zrm", L"\u81ea\u7136\u7801", true, false}}}}};
    // A pending selection must not masquerade as the applied input type.
    auto summary = settings_summary::InputType(runtime);
    assert(summary.key == "pinyin" && summary.label == L"\u5168\u62fc");
    runtime.groups[1].values[0].original = false;
    runtime.groups[1].values[1].original = true;
    summary = settings_summary::InputType(runtime);
    assert(summary.key == "zrm" && summary.label == L"\u81ea\u7136\u7801");
    runtime.groups[1].values[0].original = true;
    assert(settings_summary::InputType(runtime).label == L"\u5168\u62fc +1");
    runtime.groups[1].values[0].original = false;
    runtime.groups[1].values[1].original = false;
    assert(settings_summary::InputType(runtime).label.empty());
    runtime.groups.pop_back();
    assert(settings_summary::InputType(runtime).label.empty());
    runtime.loaded = false;
    assert(settings_summary::InputType(runtime).label.empty());
    const auto pinyin = settings_summary::Colors("pinyin", false, false);
    const auto zrm = settings_summary::Colors("zrm", false, false);
    const auto dark = settings_summary::Colors("pinyin", true, false);
    const auto contrast = settings_summary::Colors("pinyin", false, true);
    assert(pinyin.background == zrm.background && pinyin.foreground == zrm.foreground);
    assert(pinyin.background != dark.background && pinyin.foreground != dark.foreground);
    assert(contrast.background == GetSysColor(COLOR_WINDOW));
    assert(contrast.foreground == GetSysColor(COLOR_WINDOWTEXT));
  }
  {
    using weasel::SyncDirectoryRename;
    using weasel::RenameSyncDeviceDirectory;
    using weasel::ValidSyncId;
    for (const auto* invalid : {L"", L".", L"..", L"a/b", L"a\\b", L"C:drive",
                                L"NUL.txt", L"COM1", L"LPT\u00b2", L"CONIN$",
                                L"trailing.", L"trailing ", L" leading"})
      assert(!ValidSyncId(invalid));
    assert(ValidSyncId(L"Desktop-01"));
    assert(ValidSyncId(L"\u5bb6\u91cc\u7535\u8111"));
    assert(!ValidSyncId(std::wstring(256, L'x')));
    wchar_t temp[MAX_PATH]{}, name[MAX_PATH]{};
    const auto n = GetTempPathW(_countof(temp), temp);
    assert(n && n < _countof(temp));
    assert(GetTempFileNameW(temp, L"wxi", 0, name));
    assert(DeleteFileW(name));
    namespace fs = std::filesystem;
    const fs::path root(name);
    assert(fs::create_directory(root));
    const auto old = root / L"old-device";
    const auto next = root / L"new-device";
    const auto conflict = root / L"another-device";
    assert(RenameSyncDeviceDirectory(old, next) == SyncDirectoryRename::Missing);
    assert(!fs::exists(old) && !fs::exists(next));
    assert(fs::create_directory(old));
    assert(fs::create_directory(conflict));
    { std::ofstream file(old / L"snapshot.txt"); file << "original"; }
    { std::ofstream file(conflict / L"snapshot.txt"); file << "other device"; }
    assert(RenameSyncDeviceDirectory(old, conflict) == SyncDirectoryRename::Conflict);
    assert(fs::is_regular_file(old / L"snapshot.txt"));
    assert(RenameSyncDeviceDirectory(old, root / L"OLD-device") == SyncDirectoryRename::CaseOnly);
    assert(RenameSyncDeviceDirectory(old, next) == SyncDirectoryRename::Moved);
    assert(!fs::exists(old) && fs::is_regular_file(next / L"snapshot.txt"));
    std::string contents;
    { std::ifstream file(next / L"snapshot.txt"); std::getline(file, contents); }
    assert(contents == "original");
    assert(RenameSyncDeviceDirectory(next, old) == SyncDirectoryRename::Moved);
    { std::ifstream file(conflict / L"snapshot.txt"); std::getline(file, contents); }
    assert(contents == "other device");

    // Only the exact TSV owner metadata changes, not record rows or line endings.
    const std::string original =
        "#@/db_type\tuserdb\r\n#@/user_id\told-device\r\n"
        "#@/record_count\t1\r\n#@/manual_clock\t123\r\n"
        "abc\told-device\tc=7 d=0 t=123 p=3 m=9\r\n";
    auto updated = original;
    updated.replace(updated.find("old-device"), std::string("old-device").size(), "new-id");
    {
      std::istringstream in(original);
      std::ostringstream out;
      assert(weasel::RewriteSyncSnapshotOwner(in, out, "new-id"));
      assert(out.str() == updated);
    }
    for (const auto* invalid : {"#@/db_type\tuserdb\n",
                                "#@/db_type\ttabledb\n#@/user_id\told\n",
                                "#@/db_type\tuserdb\n#@/user_id\ta\n#@/user_id\tb\n"}) {
      std::istringstream in(invalid);
      std::ostringstream out;
      assert(!weasel::RewriteSyncSnapshotOwner(in, out, "new-id"));
    }
    const auto snapshot = old / L"active.userdb.tsv";
    const auto orphan = old / L"orphan.userdb.tsv";
    const auto pending = old / L"stats.pending.userdb.tsv";
    const auto write = [](const fs::path& path, const std::string& bytes) {
      std::ofstream file(path, std::ios::binary);
      file << bytes;
      file.close();
      assert(file.good());
    };
    const auto read = [](const fs::path& path) {
      std::ifstream file(path, std::ios::binary);
      return std::string(std::istreambuf_iterator<char>(file), {});
    };
    write(snapshot, original);
    write(orphan, original);
    write(pending, "incomplete statistics snapshot");
    {
      weasel::SyncSnapshotOwnerChange transaction(old);
      assert(transaction.Prepare("new-id"));
      assert(transaction.Publish());
      assert(read(snapshot) == updated && read(orphan) == updated);
      assert(read(pending) == "incomplete statistics snapshot");
      // A later error must restore the exact original snapshots.
      assert(transaction.Restore());
      assert(transaction.Cleanup());
      assert(read(snapshot) == original && read(orphan) == original);
      assert(read(pending) == "incomplete statistics snapshot");
    }
    {
      write(old / L"bad.userdb.tsv", "not an EVO snapshot");
      weasel::SyncSnapshotOwnerChange transaction(old);
      assert(!transaction.Prepare("new-id"));
      assert(transaction.Restore());
      assert(transaction.Cleanup());
      assert(read(snapshot) == original && read(orphan) == original);
      fs::remove(old / L"bad.userdb.tsv");
    }
    // Discovery is a directory-name operation, independent of LevelDB
    // locks, metadata, enabled schemas and synchronization snapshots.
    const auto user_dir = root / L"userdata";
    assert(fs::create_directory(user_dir));
    assert(weasel::DiscoverLocalUserDictionaries(user_dir)->empty());
    assert(weasel::DiscoverLocalUserDictionaries(root / L"missing")->empty());
    using weasel::DictionaryFromSnapshot;
    assert(DictionaryFromSnapshot(user_dir / L"active.userdb.tsv") == L"active");
    assert(DictionaryFromSnapshot(L"\u8bcd\u5e93.v2.userdb.tsv") == L"\u8bcd\u5e93.v2");
    for (const auto* invalid : {L"active.userdb.txt", L"active.tsv", L"active.userdb.TSV",
                                L".userdb.tsv", L".hidden.userdb.tsv", L"active.userdb.tsv.bak"})
      assert(DictionaryFromSnapshot(invalid).empty());
    const auto first_db = user_dir / L"active.userdb";
    const auto second_db = user_dir / L"\u8bcd\u5e93.userdb";
    assert(fs::create_directory(first_db));
    assert(fs::create_directory(second_db));
    assert(fs::create_directory(user_dir / L".userdb_sync_staging.userdb"));
    assert(fs::create_directory(user_dir / L"other.userdb.tsv"));
    assert(fs::create_directory(user_dir / L"nested"));
    assert(fs::create_directory(user_dir / L"nested" / L"ignored.userdb"));
    { std::ofstream file(user_dir / L"ordinary.userdb"); file << "not a database directory"; }
    HANDLE lock = CreateFileW((first_db / L"LOCK").c_str(), GENERIC_READ | GENERIC_WRITE,
                              0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    assert(lock != INVALID_HANDLE_VALUE);
    const std::vector<std::wstring> expected{L"active", L"\u8bcd\u5e93"};
    const auto discovered = weasel::DiscoverLocalUserDictionaries(user_dir);
    assert(discovered && *discovered == expected);
    CloseHandle(lock);
    fs::remove_all(first_db);
    const auto remaining = weasel::DiscoverLocalUserDictionaries(user_dir);
    assert(remaining && remaining->size() == 1 && remaining->front() == L"\u8bcd\u5e93");
    fs::remove_all(root);
  }
  // The operation gate refuses a second owner immediately, without
  // waiting for the first operation's thread or queuing its task.
  using weasel::MaintenanceKind;
  using weasel::MaintenancePhase;
  constexpr wchar_t gate[] = L"WanxiangCITestMaintenanceGate";
  {
    weasel::MaintenanceMutex first(gate);
    assert(first && weasel::MaintenanceMutexExists(gate));
    weasel::MaintenanceMutex duplicate(gate);
    assert(!duplicate);
    first.Release();
    weasel::MaintenanceMutex next(gate);
    assert(next);
  }
  assert(!weasel::MaintenanceMutexExists(gate));
  for (auto kind : {MaintenanceKind::Deploy, MaintenanceKind::Sync}) {
    for (auto phase : {MaintenancePhase::Preparing, MaintenancePhase::Working,
                       MaintenancePhase::Frontend, MaintenancePhase::Resuming,
                       MaintenancePhase::Success, MaintenancePhase::Failure,
                       MaintenancePhase::Rejected, MaintenancePhase::Partial}) {
      MaintenanceKind decoded_kind;
      MaintenancePhase decoded_phase;
      assert(weasel::DecodeMaintenanceNotice(
          weasel::EncodeMaintenanceNotice(kind, phase), decoded_kind, decoded_phase));
      assert(decoded_kind == kind && decoded_phase == phase);
    }
  }
  MaintenanceKind invalid_kind;
  MaintenancePhase invalid_phase;
  assert(!weasel::DecodeMaintenanceNotice(0, invalid_kind, invalid_phase));
  assert(!weasel::DecodeMaintenanceNotice(MAKEWPARAM(1, 99), invalid_kind, invalid_phase));
  // Exercise the real nonactivating notification window and state machine.
  // No Rime instance or external application is launched by this test.
  {
    weasel::MaintenanceNotice notice;
    assert(notice.Create());
    const HWND window = FindWindowW(weasel::kMaintenanceNoticeClass, nullptr);
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    assert(window && process == GetCurrentProcessId());
    assert(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_NOACTIVATE);
    assert(!IsWindowVisible(window));
    notice.SetScheduledSyncPhase(MaintenancePhase::Working);
    assert(IsWindowVisible(window) && !notice.Busy());
    notice.SetScheduledSyncPhase(std::nullopt);
    assert(!IsWindowVisible(window) && !notice.Busy());
    notice.SetScheduledSyncPhase(MaintenancePhase::Working);
    notice.SetScheduledSyncPhase(MaintenancePhase::Success);
    assert(IsWindowVisible(window) && !notice.Busy());
    notice.Accept(MaintenanceKind::Deploy, MaintenancePhase::Preparing, process);
    assert(notice.Busy() && IsWindowVisible(window));
    notice.SetScheduledSyncPhase(MaintenancePhase::Working);
    notice.SetScheduledSyncPhase(std::nullopt);
    assert(notice.Busy() && IsWindowVisible(window));
    notice.Accept(MaintenanceKind::Deploy, MaintenancePhase::Working, process);
    assert(notice.Busy() && IsWindowVisible(window));
    assert(!notice.Launch(L"invalid-test-executable.exe", MaintenanceKind::Sync));
    notice.Accept(MaintenanceKind::Sync, MaintenancePhase::Rejected, process);
    assert(notice.Busy());
    notice.Accept(MaintenanceKind::Deploy, MaintenancePhase::Success, process + 1);
    assert(notice.Busy());  // A stale owner's result must not end this task.
    notice.Accept(MaintenanceKind::Deploy, MaintenancePhase::Resuming, process);
    assert(notice.Busy() && IsWindowVisible(window));
    notice.Accept(MaintenanceKind::Deploy, MaintenancePhase::Success, process);
    assert(IsWindowVisible(window));  // The completed notice remains briefly.
    RECT deploy_bounds{};
    assert(GetWindowRect(window, &deploy_bounds));
    notice.Accept(MaintenanceKind::Sync, MaintenancePhase::Preparing, process);
    notice.Accept(MaintenanceKind::Sync, MaintenancePhase::Working, process);
    notice.Accept(MaintenanceKind::Sync, MaintenancePhase::Failure, process);
    assert(IsWindowVisible(window));
    // A successful sync uses a separate, interactive result window, not
    // the click-through progress notice. It has no auto-dismiss timer.
    notice.Accept(MaintenanceKind::Sync, MaintenancePhase::Preparing, process);
    notice.Accept(MaintenanceKind::Sync, MaintenancePhase::Success, process);
    const std::wstring sync_path = L"C:\\Wanxiang CI\\\u540c\u6b65\\device";
    COPYDATASTRUCT data{weasel::kSyncResultCopyData,
        static_cast<DWORD>((sync_path.size() + 1) * sizeof(wchar_t)),
        const_cast<wchar_t*>(sync_path.c_str())};
    assert(SendMessageW(window, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data)));
    const HWND result = FindWindowW(weasel::kSyncResultNoticeClass, nullptr);
    assert(result && IsWindowVisible(result));
    assert(!IsWindowVisible(window));
    assert(!(GetWindowLongPtrW(result, GWL_EXSTYLE) & WS_EX_TRANSPARENT));
    assert(GetWindowLongPtrW(result, GWL_EXSTYLE) & WS_EX_NOACTIVATE);
    const auto decoded_path = weasel::DecodeSyncCompletion(&data);
    assert(decoded_path && *decoded_path == std::filesystem::path(sync_path));
    wchar_t displayed[256]{};
    GetWindowTextW(GetDlgItem(result, weasel::kSyncResultTitleId), displayed, _countof(displayed));
    assert(std::wstring(displayed) == L"\u5df2\u5b8c\u6210\u540c\u6b65");
    // The result has only a title and two buttons; the path is never displayed.
    int child_count = 0;
    for (HWND child = GetWindow(result, GW_CHILD); child;
         child = GetWindow(child, GW_HWNDNEXT)) {
      ++child_count;
      GetWindowTextW(child, displayed, _countof(displayed));
      assert(std::wstring(displayed).find(sync_path) == std::wstring::npos);
    }
    assert(child_count == 3);
    RECT sync_bounds{};
    assert(GetWindowRect(result, &sync_bounds));
    assert(sync_bounds.right - sync_bounds.left == deploy_bounds.right - deploy_bounds.left);
    assert(sync_bounds.bottom - sync_bounds.top == deploy_bounds.bottom - deploy_bounds.top);
    assert(IsWindowEnabled(GetDlgItem(result, weasel::kSyncResultOpenId)));
    const std::wstring long_path = sync_path + L"\\" + std::wstring(180, L'x');
    COPYDATASTRUCT long_data{weasel::kSyncResultCopyData,
        static_cast<DWORD>((long_path.size() + 1) * sizeof(wchar_t)),
        const_cast<wchar_t*>(long_path.c_str())};
    assert(SendMessageW(window, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&long_data)));
    RECT long_bounds{};
    assert(GetWindowRect(result, &long_bounds));
    assert(EqualRect(&sync_bounds, &long_bounds));
    Sleep(3100);
    SendMessageW(window, WM_TIMER, 1, 0);
    assert(IsWindowVisible(result));
    SendMessageW(result, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED),
                 reinterpret_cast<LPARAM>(GetDlgItem(result, IDOK)));
    assert(!IsWindowVisible(result));
    // Cross-thread sent data can overtake posted Preparing/Success messages.
    // A later progress edge must never discard the completed result.
    assert(SendMessageW(window, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data)));
    notice.Accept(MaintenanceKind::Sync, MaintenancePhase::Preparing, process);
    notice.Accept(MaintenanceKind::Sync, MaintenancePhase::Success, process);
    assert(IsWindowVisible(result) && !IsWindowVisible(window));
    notice.Destroy();
    assert(!IsWindow(window));
  }
  assert(weasel::AppearanceRefreshMessage() >= 0xC000);
  assert(weasel::IsAppearanceWindowClass(L"WanxiangLangBarTheme_test",
                                          L"WanxiangIPCWindow_1.0"));
  assert(weasel::IsAppearanceWindowClass(L"WanxiangIPCWindow_1.0",
                                          L"WanxiangIPCWindow_1.0"));
  assert(!weasel::IsAppearanceWindowClass(L"OtherInputMethod",
                                           L"WanxiangIPCWindow_1.0"));
  const std::array<UINT, 13> commands = {
      ID_WEASELTRAY_SETTINGS, ID_WEASELTRAY_DICT_MANAGEMENT,
      ID_WEASELTRAY_SYNC, ID_WEASELTRAY_USERCONFIG, ID_WEASELTRAY_INSTALLDIR,
      ID_WEASELTRAY_LOGDIR, ID_WEASELTRAY_WIKI, ID_WEASELTRAY_FORUM,
      ID_WEASELTRAY_CHECKUPDATE, ID_WEASELTRAY_DEPLOY,
      ID_WEASELTRAY_RERUN_SERVICE, ID_WEASELTRAY_QUIT, ID_WEASELTRAY_HOMEPAGE};
  const COLORREF icon_ink = weasel::MonochromeMenuPalette(false).icon;
  for (int size : {16, 20, 30, 40}) {
    std::set<std::uint64_t> hashes;
    for (UINT command : commands) {
      assert(!weasel::MenuIconStrokes(command).empty());
      HBITMAP icon = weasel::CreateMenuIcon(command, size, icon_ink);
      assert(icon);
      DIBSECTION dib{};
      assert(GetObjectW(icon, sizeof(dib), &dib) == sizeof(dib));
      assert(dib.dsBm.bmWidth == size && dib.dsBm.bmHeight == size);
      const auto* pixels = static_cast<const std::uint32_t*>(dib.dsBm.bmBits);
      assert(pixels);
      bool transparent = false, painted = false;
      std::uint64_t hash = 1469598103934665603ULL;
      for (int i = 0; i < size * size; ++i) {
        const auto p = pixels[i];
        const auto a = p >> 24;
        transparent |= a == 0;
        painted |= a > 0;
        assert(((p >> 16) & 255) <= a);
        assert(((p >> 8) & 255) <= a);
        assert((p & 255) <= a);
        hash = (hash ^ p) * 1099511628211ULL;
      }
      assert(transparent && painted);
      assert(hashes.insert(hash).second);
      DeleteObject(icon);
      HBITMAP mask = nullptr;
      icon = weasel::CreateMenuIcon(command, size, icon_ink, &mask);
      assert(icon && mask);
      BITMAP bitmap{};
      assert(GetObjectW(mask, sizeof(bitmap), &bitmap) == sizeof(bitmap));
      assert(bitmap.bmBitsPixel == 1 && bitmap.bmWidth == size);
      DeleteObject(mask);
      DeleteObject(icon);
    }
  }
  // Real DPI masks plus native HDC blending in both theme palettes.
  TestSettingsIconRaster();
  using settings_icons::Glyph;
  settings_icons::IconCache settings_cache;
  auto light_icon = settings_cache.Get(Glyph::Folder, 19, icon_ink);
  auto dark_icon = settings_cache.Get(Glyph::Folder, 19, weasel::MonochromeMenuPalette(true).icon);
  assert(light_icon && dark_icon && light_icon != dark_icon);
  assert(settings_cache.Get(Glyph::Folder, 19, icon_ink) == light_icon);
  assert(settings_cache.Get(Glyph::Folder, 24, icon_ink) != light_icon);
  DIBSECTION light_dib{}, dark_dib{};
  assert(GetObjectW(light_icon, sizeof(light_dib), &light_dib) == sizeof(light_dib));
  assert(GetObjectW(dark_icon, sizeof(dark_dib), &dark_dib) == sizeof(dark_dib));
  const auto* light_pixels = static_cast<const std::uint32_t*>(light_dib.dsBm.bmBits);
  const auto* dark_pixels = static_cast<const std::uint32_t*>(dark_dib.dsBm.bmBits);
  assert(light_pixels && dark_pixels);
  for (int i = 0; i < 19 * 19; ++i) {
    assert((light_pixels[i] >> 24) == (dark_pixels[i] >> 24));
    for (auto pixel : {light_pixels[i], dark_pixels[i]}) {
      const auto a = pixel >> 24;
      assert(((pixel >> 16) & 255) <= a && ((pixel >> 8) & 255) <= a &&
             (pixel & 255) <= a);
    }
  }
  for (int size : {14, 16, 19, 24, 32, 40, 48, 64}) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    assert(bitmap && bits);
    HDC dc = CreateCompatibleDC(nullptr);
    assert(dc);
    auto previous = SelectObject(dc, bitmap);
    auto* pixels = static_cast<std::uint32_t*>(bits);
    for (bool dark : {false, true}) {
      const auto shade = GetRValue(weasel::MonochromeSettingsPalette(dark).surface);
      const std::uint32_t bg = static_cast<std::uint32_t>(shade) * 0x010101u;
      const COLORREF color = dark ? weasel::MonochromeMenuPalette(true).icon : icon_ink;
      const std::uint32_t fg = (GetRValue(color) << 16) | (GetGValue(color) << 8) |
                              GetBValue(color);
      for (int i = static_cast<int>(Glyph::Palette); i <= static_cast<int>(Glyph::External); ++i) {
        std::fill_n(pixels, size * size, bg);
        settings_cache.Draw(dc, static_cast<Glyph>(i), 0, 0, size, color);
        GdiFlush();
        bool background = false, stroke = false, antialias = false;
        for (int j = 0; j < size * size; ++j) {
          const auto p = pixels[j] & 0x00ffffffu;
          background |= p == bg;
          stroke |= p != bg;
          antialias |= p != bg && p != fg;
        }
        assert(background && stroke && antialias);
        assert((pixels[0] & 0x00ffffffu) == bg);
      }
    }
    SelectObject(dc, previous);
    DeleteDC(dc);
    DeleteObject(bitmap);
  }
  // One physical pixel at 100% DPI; the rounded region is the actual
  // window outline. Verify the middle of each edge and the interior.
  {
    constexpr int width = 80, height = 60, diameter = 8;
    HRGN region = weasel::MenuOutlineRegion(width, height, diameter);
    assert(region);
    assert(!PtInRegion(region, 0, 0));
    assert(PtInRegion(region, width / 2, 0));
    assert(PtInRegion(region, 0, height / 2));
    assert(PtInRegion(region, width - 1, height / 2));
    assert(PtInRegion(region, width / 2, height - 1));
    assert(!PtInRegion(region, width, height / 2));
    assert(!PtInRegion(region, width / 2, height));
    assert(!PtInRegion(region, width - 1, 0));
    assert(!PtInRegion(region, 0, height - 1));
    assert(!PtInRegion(region, width - 1, height - 1));
    assert(PtInRegion(region, width / 2, height / 2));
    DeleteObject(region);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    assert(bitmap && bits);
    HDC dc = CreateCompatibleDC(nullptr);
    assert(dc);
    auto old = SelectObject(dc, bitmap);
    const auto menu_colors = weasel::MonochromeMenuPalette(false);
    const COLORREF background = menu_colors.background;
    const COLORREF edge = menu_colors.border;
    weasel::PaintMenuFrame(dc, width, height, diameter, 1, background, edge);
    GdiFlush();
    assert(GetPixel(dc, width / 2, 0) == edge);
    assert(GetPixel(dc, width / 2, 1) == background);
    assert(GetPixel(dc, 0, height / 2) == edge);
    assert(GetPixel(dc, 1, height / 2) == background);
    assert(GetPixel(dc, width - 1, height / 2) == edge);
    assert(GetPixel(dc, width - 2, height / 2) == background);
    assert(GetPixel(dc, width / 2, height - 1) == edge);
    assert(GetPixel(dc, width / 2, height - 2) == background);
    SelectObject(dc, old);
    DeleteDC(dc);
    DeleteObject(bitmap);
  }
  assert(!weasel::CreateMenuIcon(99999, 20, icon_ink));
  assert(!weasel::CreateMenuIcon(ID_WEASELTRAY_SETTINGS, 0, icon_ink));
  assert(weasel::MenuMnemonic(L"Settings (&S)") == L's');
  assert(weasel::MenuMnemonic(L"A && B (&J)") == L'j');
  assert(weasel::MenuMnemonic(L"No shortcut") == 0);
  HMENU menu = CreatePopupMenu();
  assert(menu);
  assert(AppendMenuW(menu, MF_STRING, ID_WEASELTRAY_SETTINGS, L"Settings (&S)"));
  assert(weasel::ReadMenuLabel(menu, 0) == L"Settings (&S)");
  DestroyMenu(menu);
  return 0;
}
