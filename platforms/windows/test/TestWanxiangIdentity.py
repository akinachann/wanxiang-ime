#!/usr/bin/env python3
"""Verify product identity and forbid active upstream registration/download paths."""
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
source_dirs = ["RimeWithWeasel", "WeaselDeployer", "WeaselIPC", "WeaselIPCServer",
               "WeaselServer", "WeaselSetup", "WeaselTSF", "WeaselUI", "include"]
forbidden = re.compile(
    r'Software\\+(?:WOW6432Node\\+)?Rime\\+Weasel'
    r'|%AppData%\\+Rime\b|rime\.weasel\b'
    r'|rime-install\.bat'
    r'|WeaselNamedPipe|WeaselIPCWindow_1\.0|WeaselDeployer(?:Exclusive)?Mutex'
    r'|(?:WeaselServer|WeaselDeployer|WeaselSetup)\.exe'
    r'|(?:A3F4CDED-B1E9-41EE-9CA6-7B4D0DE6CB0A|3D02CAB6-2B8E-4781-BA20-1C9267529467)'
    r'|rime\.github\.io/(?:release|testing)/weasel'
    r'|win_sparkle_(?:init|check_update_with_ui|set_appcast_url)\s*\(', re.I
)
errors = []
for directory in source_dirs:
    for path in (ROOT / directory).glob("*"):
        if path.suffix.lower() not in {".cpp", ".h", ".rc", ".ps1", ".vcxproj"}:
            continue
        if path.name.startswith("winsparkle"):
            continue
        encoding = "utf-16" if path.suffix.lower() == ".rc" else "utf-8-sig"
        for no, line in enumerate(path.read_text(encoding=encoding).splitlines(), 1):
            if line.strip().startswith(("//", "/*", "*", "# ")):
                continue
            if forbidden.search(line):
                errors.append(f"{path.relative_to(ROOT)}:{no}: {line.strip()}")
if errors:
    raise SystemExit("\n".join(errors))
constants = (ROOT / "include/WeaselConstants.h").read_text(encoding="utf-8-sig")
for token in ("wanxiang-ime", "0xcb0b825b", "0xcdbc08d6",
              "WANXIANG_CLSID_TEXT_SERVICE", "WANXIANG_GUID_PROFILE"):
    assert token in constants, token
for name in ("WeaselTSF/Globals.cpp", "WeaselSetup/imesetup.cpp"):
    s = (ROOT / name).read_text(encoding="utf-8-sig")
    assert "c_clsidTextService = WANXIANG_CLSID_TEXT_SERVICE;" in s
    assert "c_guidProfile = WANXIANG_GUID_PROFILE;" in s
installer = (ROOT / "output/install.nsi").read_text(encoding="utf-8-sig")
assert 'File /r "data\\*.*"' in installer
assert "Software\\Wanxiang\\IME" in installer
assert "Uninstall\\WanxiangIME" in installer
assert 'InstallDir "$PROGRAMFILES64\\wanxiang-ime"' in installer
assert '!insertmacro MUI_PAGE_DIRECTORY' in installer
assert '!define MUI_FINISHPAGE_RUN_FUNCTION LaunchSettings' in installer
launch = installer.split("Function LaunchSettings\n", 1)[1].split("FunctionEnd", 1)[0]
assert '/launch-settings' in launch
setup = (ROOT / "WeaselSetup/WeaselSetup.cpp").read_text(encoding="utf-8-sig")
assert "LaunchSettingsForDesktopUser" in setup and 'L"WanxiangDeployer.exe", L"/install"' in setup
success = installer.split("Function .onInstSuccess\n", 1)[1].split("FunctionEnd", 1)[0]
assert "/launch-service" in success
assert 'L"WanxiangServer.exe", L"/start"' in setup
center = (ROOT / "WeaselDeployer/SettingsCenter.cpp").read_text(encoding="utf-8-sig")
model_download = center.split("ModelResult DownloadEvoModel(const", 1)[1].split("bool IsWithin(", 1)[0]
assert model_download.index('L"cnb.cool"') < model_download.index('L"github.com"')
assert "/amzxyz/rime-wanxiang/-/releases/download/model/wanxiang-lts-zh-hans.dlm" in model_download
assert "/amzxyz/rime-wanxiang-data/releases/download/LTS/wanxiang-lts-zh-hans.dlm" in model_download
assert 'const auto result = resume_mirror ? github() : cnb();' in model_download
assert 'if (cancelled()) return ModelResult::Cancelled;' in model_download
assert 'return resume_mirror ? cnb() : github();' in model_download
assert all("case ModelResult::" + reason + ":" in model_download for reason in ("Network", "Http", "Length", "Format"))
assert all("case ModelResult::" + reason + ":" not in model_download for reason in ("Success", "Cancelled", "Space", "File"))

transfer = center.split("ModelResult DownloadEvoModelFrom(", 1)[1].split("ModelResult DownloadEvoModel(const", 1)[0]
assert 'L"Range: bytes="' in transfer and 'If-Range:' in transfer
assert "status == 416" in transfer and "model_resume::ValidTail" in transfer
assert "std::ios::app" in transfer and "files.Reset()" in transfer
assert "progress(static_cast<DWORD>(offset)" in transfer
start_model = center.split("void UpdateEvoModel()", 1)[1].split("static int SwitchUserDirectory", 1)[0]
assert "model_worker_ = std::thread" in start_model
assert "RunJob(" not in start_model and "WithMaintenance(" not in start_model
install_model = center.split("void TryInstallModel()", 1)[1].split("void UpdateEvoModel()", 1)[0]
assert "busy_ ||" in install_model and "MaintenanceOperationActive()" in install_model
assert "WithMaintenance(" in install_model and "MoveFileExW(staged.c_str()" in install_model
close = center.split("case WM_CLOSE:", 1)[1].split("case WM_DESTROY:", 1)[0]
assert "ShowWindow(hwnd_, SW_MINIMIZE)" in close and "RequestModelCancel()" not in close

assert 'wizard_ = installing_;' in center
assert 'OnboardingPending(' not in center
assert 'NormalEntryPage(dictionary_page_)' in center
assert center.count('wizard_ = true;') == 1  # Only installer activation (action 3).
assert 'if (w == 3 && !wizard_ && DiscardChanges())' in center
assert 'ChangePage(wizard_ ? Page::Prepare : Page::Schemas);' in center
assert 'const bool can_deploy = normal && (ready_ || page_ == Page::Schemas);' in center
finish = center.split("void FinishOnboarding()", 1)[1].split("bool ThemeDirty()", 1)[0]
assert "RecordOnboarding(install_generation_)" in finish
assert "DestroyWindow" not in finish
section = installer.split('Section "Wanxiang Pinyin"', 1)[1].split('SectionEnd', 1)[0]
assert 'WanxiangDeployer.exe" /install' not in section
assert 'ExecWait \'"$INSTDIR\\WanxiangDeployer.exe" /deploy' not in section
assert 'Call ValidateInstallRoot' in section
assert installer.index("Page custom UserFolderPage UserFolderLeave") < installer.index("!insertmacro MUI_PAGE_INSTFILES")
assert 'StrCmp $RegisteredRoot "" +2' in installer.split("Function UserFolderPage\n")[1].split("FunctionEnd")[0]
assert section.index('/desktop-userdir:') < section.index('WanxiangSetup.exe" $2')
assert 'GetShellWindow()' in setup and 'RegSetKeyValueW(HKEY_USERS' in setup
assert 'kernel32::GetFullPathNameW(w r5,' in installer
assert not re.search(r'(?m)^\s*GetFullPathName\s', installer), (
    'NSIS GetFullPathName rejects nonexistent custom installation destinations')
assert 'wanxiang-deployment.marker' in section
assert 'Call un.CheckOwnedRoot' in installer
assert '/prepare-update:' in section
assert section.index('/prepare-update:') < section.index('File "LICENSE.txt"')
preflight = (ROOT / "WeaselSetup/UpgradePreflight.h").read_text(encoding="utf-8-sig")
assert "WM_CLOSE" in preflight
assert "WaitForSingleObject" in preflight
assert "TerminateProcess(" not in preflight
assert "CanRemoveSchemeTree" in preflight and "FILE_ATTRIBUTE_REPARSE_POINT" in preflight
# Delete the owned tree before extracting the package directly into data.
# Old staging directories are cleanup-only, never activation/rollback sources.
assert "MoveSchemeDirectory" not in installer and "MoveFileExW" not in installer
assert section.index('StrCpy $0 "$INSTDIR\\data"\n  Call RemoveSchemeDirectory') < section.index('SetOutPath "$INSTDIR\\data"\n')
assert section.index('SetOutPath "$INSTDIR\\data"\n') < section.index('File /r "data\\*.*"')
assert section.index('File /r "data\\*.*"') < section.index('FileOpen $1 "$INSTDIR\\wanxiang-deployment.marker"')
assert 'SetOutPath "$INSTDIR\\data.next"' not in section
assert 'SetOutPath "$INSTDIR\\data.previous"' not in section
assert 'WanxiangMaintenanceOperationMutex' in section

assert "wanxiang-ime-windows-" in installer
assert "Software\\Rime" not in installer
assert 'RMDir /r "$APPDATA' not in installer  # Read-only destination checks are allowed.
assert "rime-install" not in installer.lower() and "opencc" not in installer.lower()
for name in ("get-rime.ps1", "plum", "output/rime-install-config.bat"):
    assert not (ROOT / name).exists(), name
# Git stores UTF-8 text; rc.exe receives native UTF-16LE with a BOM.
for project in ("WeaselServer", "WeaselDeployer", "WeaselSetup", "WeaselTSF"):
    resource = ROOT / project / (project + ".rc")
    data = resource.read_bytes()
    assert data.startswith(b"\xff\xfe"), project + ": expected UTF-16LE BOM in working tree"
    rc = data.decode("utf-16")
    assert "#pragma code_page" not in rc, project
    assert 'VALUE "FileVersion", FILE_VERSION' not in rc, project
    assert 'VALUE "FileVersion", STRZ(FILE_VERSION)' in rc, project
registry = (ROOT / "include/WeaselUtility.h").read_text(encoding="utf-8-sig")
language_bar = (ROOT / "WeaselTSF/LanguageBar.cpp").read_text(encoding="utf-8-sig")
assert "RegOpenKeyExW(key, lpSubKey, 0, KEY_QUERY_VALUE | view" in registry
assert "RegGetValueW(subkey, nullptr" in registry
assert "KEY_WOW64_32KEY" in language_bar
assert "RRF_SUBKEY_WOW6432KEY" not in language_bar
langbar_info = language_bar.split("CLangBarItemButton::GetInfo(", 1)[1].split("CLangBarItemButton::GetStatus(", 1)[0]
assert "TF_LBI_STYLE_BTN_MENU" not in langbar_info
assert "HMENU2ITfMenu" not in language_bar
assert "HWND owner = _theme_window;" in language_bar
menu = (ROOT / "include/WanxiangMenu.h").read_text(encoding="utf-8-sig")
assert 'MenuOutlineRegion' in menu and 'PaintMenuFrame' in menu
assert 'WS_POPUP | WS_CLIPCHILDREN' in menu and 'SetWindowRgn(popup_, shape, FALSE)' in menu
assert 'LBS_OWNERDRAWVARIABLE' in menu and 'TrackPopupMenuEx' in menu
assert 'MFT_OWNERDRAW;' not in menu
resources = (ROOT / "WeaselDeployer/ResourceImports.cpp").read_text(encoding="utf-8-sig")
assert "resource_imports/manifest.json" in resources
assert '"originalLocal"' in resources and '"downloaded"' in resources
assert 'RestoreJournal' in resources and 'DeployWorkspaceInMaintenance' in resources
assert 'DictionaryView::Home' not in center
assert center.index('dictionary_nav_[0] = Button(hwnd_, L"词库导入"') < center.index(
    'dictionary_nav_[1] = Button(hwnd_, L"用户词管理"')
assert 'SettingsDictionaryExpanded' in center and 'dictionary_branch_' in center
assert 'ToggleDictionaryMenu()' in center
assert 'SettingsIcons.h' in center and 'IconButton(Glyph::FileIn' in center
# Build inputs must remain self-contained when the Windows subtree is moved.
subprocess.run([sys.executable, str(ROOT / "tools/generate-settings-icon-paths.py"), "--check"],
               check=True)
icons = (ROOT / "WeaselDeployer/SettingsIcons.h").read_text(encoding="utf-8-sig")
assert "AlphaBlend(" in icons and "IconCache" in icons and "ExtCreatePen(" not in icons
assert 'SettingsRuntimeSummary.h' in center and 'settings_summary::InputType(*runtime)' in center
assert 'ButtonKind::RuntimeSummary' in center and 'L"更多设置"' in center
assert 'UpdateRuntimeSummaryButtons();' in center
refresh = (ROOT / "include/WanxiangRefresh.h").read_text(encoding="utf-8-sig")
assert "RegisterWindowMessageW" in refresh and "EnumWindows" in refresh
assert "PostMessageW" in refresh and "HWND_BROADCAST" not in refresh
# Automatic icon updates after onboarding and maintenance stay supported.
assert "NotifyFrontendAppearance(WEASEL_IPC_WINDOW)" in center
assert "NotifyFrontendAppearance(WEASEL_IPC_WINDOW)" in (ROOT / "WeaselDeployer/Configurator.cpp").read_text(encoding="utf-8-sig")
for removed in ("ForceFrontendRefresh", "强制刷新输入法", "输入法界面刷新",
                "ReleaseInputProcessor", "DeactivateProfile", "ActivateProfile", "TF_IPPMF_FORSESSION"):
    assert removed not in center
tsf = (ROOT / "WeaselTSF/WeaselTSF.cpp").read_text(encoding="utf-8-sig")
deactivate = tsf.split("WeaselTSF::Deactivate()", 1)[1].split("WeaselTSF::ActivateEx(", 1)[0]
assert deactivate.count("_UninitThreadMgrEventSink();") == 1
assert "_UninitThreadFocusSink();" in deactivate
connect = tsf.split("bool WeaselTSF::_EnsureServerConnected()", 1)[1]
assert "WanxiangDeployerExclusiveMutex" not in connect
assert "MaintenanceOperationActive()" in connect
assert 'L"WanxiangServer.exe", L"/start"' in connect
deployer = (ROOT / "WeaselDeployer/WeaselDeployer.cpp").read_text(encoding="utf-8-sig")
project = (ROOT / "WeaselDeployer/WeaselDeployer.vcxproj").read_text(encoding="utf-8-sig")
assert project.count("<SubSystem>Windows</SubSystem>") == 4
assert "<SubSystem>Console</SubSystem>" not in project
assert "wWinMain(" in deployer and "DetachGuiConsole" not in deployer
assert "RunDeploymentPanel" not in deployer and "deploy_now_" not in center
assert "RequestExistingMaintenance(" in deployer
assert "case kRequestBackgroundMaintenance:" in center
switch_dir = center.split("static int SwitchUserDirectory(", 1)[1].split("void ChooseUserDirectory(", 1)[0]
assert switch_dir.index("ModelStage probe") < switch_dir.index("WEASEL_IPC_SHUTDOWN_SERVER")
assert switch_dir.index("WAIT_OBJECT_0") < switch_dir.index("RegSetKeyValueW")
assert "RegDeleteKeyValueW" in switch_dir and "IsWithin(program, folder)" in switch_dir
assert "ChooseUserDirectory(false)" in center and "ChooseUserDirectory(true)" in center
assert deployer.rindex("CloseHandle(hMutex)") < deployer.index("ret == kUserDirectoryChanged")
assert 'L"WanxiangDeployer.exe", L"/deploy-menu"' in deployer
tray = (ROOT / "WeaselServer/WeaselServerApp.cpp").read_text(encoding="utf-8-sig")
assert 'MaintenanceKind::Deploy' in tray and 'MaintenanceKind::Sync' in tray
assert 'L"/deploy-ui"' not in tray
assert "ScheduleStartupDeployment(" in tray
background = center.split("bool RequestBackgroundMaintenance(", 1)[1].split("void StartDeploy(", 1)[0]
assert "busy_ || wizard_" not in background
assert "close_after_maintenance_" in center
notice = (ROOT / "WeaselServer/MaintenanceNotice.h").read_text(encoding="utf-8-sig")
assert "WS_EX_NOACTIVATE" in notice and "SWP_NOACTIVATE" in notice
assert 'if (Busy()) return false;' in notice
assert "MaintenanceOperationActive()" in notice
assert 'WaitForSingleObject(launch_, 0)' in notice
assert "L\"/sync-menu\"" in notice
configurator = (ROOT / "WeaselDeployer/Configurator.cpp").read_text(encoding="utf-8-sig")
assert "MaintenanceMutex operation(kMaintenanceOperationMutex)" in configurator
assert "RecordMaintenanceEvent(" in configurator
assert "CreateFileIfNotExist(" not in configurator
assert "LoadOptionalCustomization(" in center
assert "if (selection == current_ids) return true;" in center
assert 'RenameSyncId(' in configurator and 'RenameSyncDeviceDirectory(source, destination)' in configurator
assert 'config_set_string(&config, "installation_id"' in configurator
assert 'ReadInstallationString("installation_id")' in configurator
assert 'L"修改同步 ID"' in center
# Opening /dict during an ordinary background UI job must retain its action;
# the owner replays navigation, never another maintenance task, after completion.
activation = center.split("case kActivateWanxiangSettings: {", 1)[1].split("case WM_SYSCOMMAND:", 1)[0]
assert "if (busy_ && (wizard_ || w == 1))" in activation
assert activation.index("deferred_settings_action_ = w;") < activation.index("if (!busy_ && top == hwnd_)")
finish_job = center.split("void FinishJob(bool ok)", 1)[1].split("void DrawTheme(", 1)[0]
assert finish_job.index("if (callback) callback(ok);") < finish_job.index("if (!busy_ && deferred_settings_action_)")
assert "PostMessageW(hwnd_, kActivateWanxiangSettings, action, 0)" in finish_job
discovery = center.split("bool LoadDictionaries()", 1)[1].split("void BuildUserWords(", 1)[0]
assert "DiscoverLocalUserDictionaries(WeaselUserDataPath())" in discovery
assert "user_dict_iterator_init" not in discovery and "WithMaintenance(" not in discovery
rename_id = configurator.split("int Configurator::RenameSyncId(", 1)[1].split("int Configurator::SyncUserData(", 1)[0]
assert "WithMaintenance(" in rename_id
for native_db_access in ("user_dict_iterator", "next_user_dict", "backup_user_dict",
                         "DiscoverLocalUserDictionaries", "GetLeversApi"):
    assert native_db_access not in rename_id
assert 'snapshots.Prepare(new_owner)' in rename_id
assert 'snapshots.Publish()' in rename_id and 'snapshots.Restore()' in rename_id
listing = configurator.split("int Configurator::ListDictionaries()", 1)[1].split("int Configurator::DictManagement(", 1)[0]
assert "DiscoverLocalUserDictionaries" in listing and "WithMaintenance" not in listing
assert '".userdb.txt"' not in configurator and 'L"*.userdb.tsv"' in center
assert "client.StartMaintenance()" in configurator and "result = work();" in configurator
assert configurator.index("client.StartMaintenance()") < configurator.index("result = work();")
assert "kUserDictionaryRefreshTimer" in center and "RefreshUserDictionaryList()" in center
assert "frontend-maintenance.log" in registry
assert 'L"WanxiangServer.exe", L"/start"' in configurator
assert configurator.index("rime_gate.Release()") < configurator.index("client.EndMaintenance()") < configurator.index("lifecycle.Finish(")
ipc = (ROOT / "WeaselIPCServer/WeaselServerImpl.cpp").read_text(encoding="utf-8-sig")
assert ipc.index("resp(::PostMessageW(m_hWnd, WM_COMMAND, msg.wParam, 0)") < ipc.index("std::lock_guard guard(g_api_mutex)")
tray_icon = (ROOT / "WeaselServer/WeaselTrayIcon.cpp").read_text(encoding="utf-8-sig")
assert "ShowBalloon(" not in tray_icon
server = (ROOT / "WeaselServer/WeaselServer.cpp").read_text(encoding="utf-8-sig")
assert "IsWindowsBlueOrLaterEx()" not in server
assert "while (client.Connect()" not in server
assert "WaitForSingleObject(process, 15000)" in server
assert "SendServiceControl(WEASEL_IPC_SHUTDOWN_SERVER" in server
control = (ROOT / "include/WanxiangServiceControl.h").read_text(encoding="utf-8-sig")
assert "FILE_FLAG_OVERLAPPED" in control and "CancelIoEx" in control
assert "SendServiceControl(WEASEL_IPC_TRAY_COMMAND" in language_bar
assert "PostMessageW(server, WM_COMMAND" not in language_bar
assert 'L"\\\\start_service.bat"' not in language_bar
assert "FreeLibraryAndExitThread(module, 0)" in language_bar
assert "MaintenanceMutexExists(weasel::kRimeMaintenanceMutex)" in (ROOT / "RimeWithWeasel/RimeWithWeasel.cpp").read_text(encoding="utf-8-sig")
handler = (ROOT / "RimeWithWeasel/RimeWithWeasel.cpp").read_text(encoding="utf-8-sig")
resume = handler.split("bool RimeWithWeaselHandler::EndMaintenance()", 1)[1].split("bool RimeWithWeaselHandler::SelectRuntimeSetting(", 1)[0]
assert "InitializeRuntime(false)" in resume and "Initialize();" not in resume
deploy = configurator.split("int Configurator::DeployWorkspaceInMaintenance(", 1)[1].split("int Configurator::DictManagement()", 1)[0]
assert deploy.index("std::filesystem::remove(stamp, ec)") < deploy.index("rime->start_maintenance(True)")
assert deploy.index("rime->join_maintenance_thread()") < deploy.index("rime->get_deployment_result")
schema_view = center.split("void BuildSchemas(", 1)[1].split("void Import()", 1)[0]
assert "runtime_.find" in schema_view and "&Runtime(schema.id)" not in schema_view
refresh = center.split("void RefreshAfterResourceOperation(", 1)[1].split("void ReloadResourceCatalog(", 1)[0]
assert refresh.index("configurator_.WorkspaceRevision()") < refresh.index("RefreshRuntime()")
print("Windows product identity, resource encoding and installer isolation verified.")

theme_editor = (ROOT / "WeaselDeployer/UIStyleSettingsDialog.cpp").read_text(encoding="utf-8-sig")
theme_store = (ROOT / "WeaselDeployer/UIStyleSettings.cpp").read_text(encoding="utf-8-sig")
assert 'L"新建主题"' in center and 'L"自定义主题"' in center
assert "Glyph::Edit" in center and "RemoveTheme(id)" in center
assert "Finish(true)" in theme_editor and "Finish(false)" in theme_editor
assert "ChooseColorW" in theme_editor
assert "weasel::theme::Store(root, id, value)" in theme_store
assert "weasel::theme::RemoveOwnPatch(root, id)" in theme_store

# Custom themes precede bundled themes; code is an alternate editable view.
theme_page = center.split("void BuildThemes(", 1)[1].split("void SaveThemes(", 1)[0]
assert "for (bool custom : {true, false})" in theme_page
theme_header = (ROOT / "WeaselDeployer/UIStyleSettingsDialog.h").read_text(encoding="utf-8-sig")
assert "bool preview_mode_ = true" in theme_header
assert "IDC_THEME_PREVIEW, OnTogglePreview" in theme_header
assert "IDC_THEME_PASTE" not in theme_header and "IDC_THEME_COPY" not in theme_header
assert "ImportTheme(wtou8(code), rgb_" in theme_editor
code_load = theme_editor.split("UIStyleSettingsDialog::LoadCodeDraft", 1)[1].split("UIStyleSettingsDialog::", 1)[0]
assert "code == code_snapshot_" in code_load
assert "PopulateColorSettings()" in code_load and "PopulateStyleKeys()" in code_load
assert "WriteTheme(" not in code_load and "EndDialog(" not in code_load
mode = theme_editor.split("UIStyleSettingsDialog::SetPreviewMode", 1)[1].split("UIStyleSettingsDialog::", 1)[0]
assert "code_edit_.ShowWindow(preview ? SW_HIDE : SW_SHOW)" in mode
assert "preview_ui_->Hide()" in mode and "UpdatePreview()" in mode
save = theme_editor.split("UIStyleSettingsDialog::Finish", 1)[1].split("UIStyleSettingsDialog::", 1)[0]
assert "!LoadCodeDraft()" in save and save.index("!LoadCodeDraft()") < save.index("ThemeCode(")
theme_rc = (ROOT / "WeaselDeployer/WeaselDeployer.rc").read_text(encoding="utf-16")
assert theme_rc.count("IDC_THEME_CODE_TEXT") == 3 and theme_rc.count("IDC_THEME_PREVIEW") == 3
assert "IDC_THEME_PASTE" not in theme_rc and "IDC_THEME_COPY" not in theme_rc

assert theme_rc.count('IDC_THEME_PREVIEW,"Button",BS_AUTOCHECKBOX | WS_TABSTOP,107,283,72,16') == 3
assert '"字体设置",IDC_SELECT_FONT,7,283,90,16' in theme_rc
assert "dis->CtlID == IDC_THEME_PREVIEW" not in theme_editor
assert "CheckDlgButton(IDC_THEME_PREVIEW, preview ? BST_CHECKED : BST_UNCHECKED)" in mode
assert "::EnableWindow(GetDlgItem(IDC_SELECT_FONT), preview)" in mode
toggle = theme_editor.split("UIStyleSettingsDialog::OnTogglePreview", 1)[1].split("UIStyleSettingsDialog::", 1)[0]
assert "CheckDlgButton(IDC_THEME_PREVIEW, preview_mode_ ? BST_CHECKED : BST_UNCHECKED)" in toggle
