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
assert 'MUI_FINISHPAGE_SHOWREADME_TEXT "下载语法模型"' in installer
assert 'MUI_FINISHPAGE_SHOWREADME_FUNCTION LaunchModelOnly' in installer
assert 'MUI_FINISHPAGE_SHOWREADME_NOTCHECKED' not in installer
assert 'MUI_FINISHPAGE_RUN_NOTCHECKED' not in installer
only = installer.split("Function LaunchModelOnly\n", 1)[1].split("FunctionEnd", 1)[0]
assert '$mui.FinishPage.Run' in only and '!= ${BST_CHECKED}' in only and 'Call LaunchSettings' in only
assert launch.count("ExecWait") == 1 and '$mui.FinishPage.ShowReadme' in launch
assert all(cmd in launch for cmd in ('"/launch-settings"', '"/launch-model"', '"/launch-settings-model"'))
setup = (ROOT / "WeaselSetup/WeaselSetup.cpp").read_text(encoding="utf-8-sig")
assert "LaunchSettingsForDesktopUser" in setup and 'L"WanxiangDeployer.exe", L"/install"' in setup
success = installer.split("Function .onInstSuccess\n", 1)[1].split("FunctionEnd", 1)[0]
assert "/launch-service" in success
assert 'L"WanxiangServer.exe", L"/start"' in setup
center = (ROOT / "WeaselDeployer/SettingsCenter.cpp").read_text(encoding="utf-8-sig")
for command in ("/install-model", "/download-model"):
    assert command in setup and command in (ROOT / "WeaselDeployer/WeaselDeployer.cpp").read_text(encoding="utf-8-sig")
assert 'if (download_model) StartModelDownload(false);' in center
assert 'user == WanxiangDefaultUserDataPath()' in center
assert 'replace_model_ ? MOVEFILE_REPLACE_EXISTING : 0' in center
assert 'if (!replace && fs::exists(user / kEvoModelName, ec))' in center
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
assert "kUserDictionaryRefreshTimer" in center and "RefreshUserDictionaryList()" in center
assert "frontend-maintenance.log" in registry
assert 'L"WanxiangServer.exe", L"/start"' in configurator
maintenance = configurator.split("int Configurator::WithMaintenance(", 1)[1].split("\nnamespace {", 1)[0]
# Manual and scheduled jobs share the same admission and resumption order.
assert (
    maintenance.index("client.StartMaintenance(")
    < maintenance.index("result = work();")
    < maintenance.index("rime_gate.Release()")
    < maintenance.index("client.EndMaintenance()")
    < maintenance.index("lifecycle.Finish(")
)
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

# Fonts belong to CandidateStyle, not to the theme dialog.
assert theme_rc.count('IDC_THEME_PREVIEW,"Button",BS_AUTOCHECKBOX | WS_TABSTOP,7,283,72,16') == 3
assert "IDC_SELECT_FONT" not in theme_rc and "IDC_SELECT_FONT" not in theme_header
assert "OnSelectFont" not in theme_editor
assert "dis->CtlID == IDC_THEME_PREVIEW" not in theme_editor
assert "CheckDlgButton(IDC_THEME_PREVIEW, preview ? BST_CHECKED : BST_UNCHECKED)" in mode
toggle = theme_editor.split("UIStyleSettingsDialog::OnTogglePreview", 1)[1].split("UIStyleSettingsDialog::", 1)[0]
assert "CheckDlgButton(IDC_THEME_PREVIEW, preview_mode_ ? BST_CHECKED : BST_UNCHECKED)" in toggle

# The theme group owns separate color and candidate-style pages.
general_page = center.split("void BuildGeneral(", 1)[1].split("void SaveGeneral(", 1)[0]
candidate_page = center.split("void BuildCandidateStyle(", 1)[1].split("void BuildGeneral(", 1)[0]
general_save = center.split("void SaveGeneral(", 1)[1].split("void BuildThemes(", 1)[0]
assert "Page::General" in center and 'L"通用设置"' in center
assert "case Page::General: BuildGeneral(width, y);" in center
assert "case Page::CandidateStyle: BuildCandidateStyle(width, y);" in center
assert "case Page::General: SaveGeneral();" in center
assert "BuildFonts(width, y);" in candidate_page
assert "BuildFonts(" not in general_page and "BuildFonts(" not in theme_page
assert all(word in candidate_page for word in ("候选排列", "对齐方式", "竖排自动反转", "候选序号格式", "恢复候选样式默认"))
assert "统一自定义字体" not in center
assert "GeneralValid()" in general_save and "WithMaintenance(" in general_save
assert "StoreFontChanges(root, effective, fonts_before, fonts)" in general_save
assert "DeployVerified(" in general_save and "FontChangesMatch(" in general_save
assert "WriteRegistry(" in general_save and "WithCustomizationRollback(" in general_save
persistence = (ROOT / "include/WanxiangThemePersistence.h").read_text(encoding="utf-8-sig")
assert "SaveNativeCustomization(" in general_save
assert "PruneEmptyPersonalOverrides(root)" in general_save
assert "customize_item(settings.get(), key.c_str(), nullptr)" in persistence
assert "levers->save_settings(settings.get())" in persistence
assert "SameConfig(patch, saved)" in persistence
assert "SaveThemeFile(" not in center
assert "GetAppearanceStyleKeys()" in theme_editor
print("Verified independent candidate style, staged per-field changes and native persistence wiring.")

# Runtime order matters: the very first IPC reply after a schema change must
# contain the resolved app options and style, and focus must use session style.
runtime = (ROOT / "RimeWithWeasel/RimeWithWeasel.cpp").read_text(encoding="utf-8-sig")
prepare = runtime.split("bool RimeWithWeaselHandler::_PrepareSessionStatus(", 1)[1].split("void RimeWithWeaselHandler::_GetStatus", 1)[0]
respond = runtime.split("bool RimeWithWeaselHandler::_Respond(", 1)[1].split("// Blend foreground", 1)[0]
update = runtime.split("void RimeWithWeaselHandler::_UpdateUI(", 1)[1].split("void RimeWithWeaselHandler::_LoadSchemaSpecificSettings", 1)[0]
add = runtime.split("DWORD RimeWithWeaselHandler::AddSession(", 1)[1].split("DWORD RimeWithWeaselHandler::RemoveSession", 1)[0]
publish = runtime.split("void RimeWithWeaselHandler::_PublishGlobalAscii(", 1)[1].split("bool RimeWithWeaselHandler::_PrepareSessionStatus", 1)[0]
assert "_ApplyAppOptions(ipc_id)" in prepare and "_LoadAppInlinePreeditSet(ipc_id)" in prepare
assert respond.index("_PrepareSessionStatus(ipc_id, status)") < respond.index("status.ascii_mode=") < respond.index("config.inline_preedit=")
assert "_HasAppOption(session_status.app_name, \"ascii_mode\")" in add
assert add.index("_ReadClientInfo(ipc_id, buffer)") < add.index("m_global_ascii.Inherit")
assert "m_global_ascii.Observe(app_override, value)" in publish and 'if (pair.first != ipc_id' in publish
assert "m_ui->style() = session_status.style" in update and "if (!session_id)" in update
assert "pair.second.status" not in runtime and "session_status.status" not in runtime
print("Verified global ASCII isolation, live session style and schema-before-response wiring.")


# The font section owns three editable roles, an in-page owner-drawn preview
# and an inline ordered family picker. Legacy dialogs are no longer built.
font_block = center.split("void FilterFonts(", 1)[1].split("void ResetGeneralDraft(", 1)[0]
assert "OpenFontEditor" not in center and "FontSettingDialog" not in center
assert "IDD_DIALOG_FONT" not in theme_rc
assert not (ROOT / "WeaselDeployer/FontSettingDialog.cpp").exists()
assert not (ROOT / "WeaselDeployer/FontSettingDialog.h").exists()
assert all(word in font_block for word in ("候选文字", "候选序号", "注释文字", "设为首选",
                                            "weasel::font_preview::kCandidateSample",
                                            "字形", "字重", "置顶", "上移", "下移", "移除"))
preview = (ROOT / "WeaselDeployer/InlineFontPreview.h").read_text(encoding="utf-8-sig")
assert re.search(r'kCandidateSample\[\] =\s*L"聪明的输入法懂我心意  Hello world  \\U0001F389 \\U0001F60A"', preview)
assert "draw(kCandidateSample, fonts.font_face" in preview
assert "D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT" in preview
assert all(word not in font_block for word in ("追加回退", "回退目标", "font_fallback_", "ReplacePrimary"))
assert "FontDraftValid()" in center and "weasel::font_preview::Draw" in center
assert "SS_OWNERDRAW" in font_block and "LBS_OWNERDRAWFIXED" in font_block
assert "font_drag_.Attach(font_available_, font_ordered_" in font_block
assert "SetFontFace(font_role_, face)" in font_block and "RunJob(" not in font_block
# A drop updates the draft and the preview without destroying captured controls.
family_change = font_block.split("void CommitFontOrder(", 1)[1].split("void DrawFontRow(", 1)[0]
assert "FontChanged()" in family_change and "BuildPage()" not in family_change
assert "ShowFontOrder(selected)" in family_change
# The style and weight combos still require deferred structural rebuilds.
build_page = center.split("void BuildPage()", 1)[1].split("void Heading(", 1)[0]
assert build_page.index("if (combo_change_depth_)") < build_page.index("ClearPage()")
assert "DeferPageRebuild()" in build_page
flush_page = center.split("void FlushDeferredPageRebuild()", 1)[1].split("void BuildPage()", 1)[0]
assert "CB_GETDROPPEDSTATE" in flush_page and "RebuildLayout()" in flush_page
assert center.index("DispatchMessageW(&message)") < center.index("FlushDeferredPageRebuild();")
assert "++combo_change_depth_" in center and "--combo_change_depth_" in center
assert "kPageRebuildWake = WM_APP + 58" in center
assert "kRequestBackgroundMaintenance = WM_APP + 57" in (ROOT / "WeaselDeployer/SettingsCenter.h").read_text(encoding="utf-8-sig")

# Error 30 must no longer conflate language-list failure with machine cleanup.
ime_setup = (ROOT / "WeaselSetup/imesetup.cpp").read_text(encoding="utf-8-sig")
uninstall_setup = ime_setup.split("int uninstall(bool silent)", 1)[1].split("bool has_installed()", 1)[0]
assert "language_clean" in uninstall_setup and "return language_clean ? 0 : 34" in uninstall_setup
assert uninstall_setup.index("unregister_owned_text_service()") < uninstall_setup.index("remove_owned_system_dlls()")
assert "return 31" in uninstall_setup and "return 32" in uninstall_setup
assert "uninstall_ime_file(" not in ime_setup
assert "RegDeleteTreeW(key, nullptr)" in ime_setup and "remove_view(KEY_WOW64_64KEY)" in ime_setup
unsection = installer.split('Section "Uninstall"', 1)[1].split('SectionEnd', 1)[0]
assert 'StrCmp $0 "34" un_language_warning' in unsection
assert 'WanxiangMaintenanceOperationMutex' in unsection
assert 'StrCmp $0 "31" un_registry_error' in unsection and 'StrCmp $0 "32" un_dll_error' in unsection
print("Verified embedded font controls and dependency-independent TSF removal.")

# Keep footer geometry stable on action-only pages and preserve a distinct
# model cancellation slot. Disabled Apply must never perform a write.
chrome = center.split("void UpdateChrome()", 1)[1].split("void RememberPageScroll()", 1)[0]
assert "ShowWindow(primary_, SW_SHOW)" in chrome
assert "CanApplyCurrentPage() && CurrentDirty()" in chrome
assert "Place(cancel_, w - 332" in chrome and "Place(deploy_, w - 216" in chrome
assert 'L"应用偏好"' in center and 'L"应用设置"' not in center
app_save = center.split("void SaveAppRules()", 1)[1].split("void LoadThemes()", 1)[0]
assert "WithCustomizationRollback(" in app_save and "DeployVerified(" in app_save
assert "style = m_theme_base_style;" in runtime
assert runtime.count("m_theme_base_style = m_ui->style();") == 2
for method, next_method in (("SaveThemes", "RestoreThemeDraft"), ("OpenThemeEditor", "RemoveTheme")):
    body = center.split("void " + method + "(", 1)[1].split("void " + next_method + "(", 1)[0]
    assert "WithCustomizationRollback(" in body
print("Verified stable disabled Apply slot, independent cancel slot, preference naming and rollback wiring.")

# Friendly display order must not invert native ASCII boolean semantics.
assert '{"ascii_mode", L"初始输入", L"中文", L"英文", false}' in center
assert '{"ascii_punct", L"中标/英标", L"中标", L"英标", false}' in center
assert '{"full_shape", L"全角/半角", L"全角", L"半角", true}' in center
assert "*value == FirstAppOptionValue(key)" in center
assert "index == 1 ? FirstAppOptionValue(key) : !FirstAppOptionValue(key)" in center
custom_editor = center.split("void UpdateCustomAppOption()", 1)[1].split("void SaveAppRules()", 1)[0]
assert all(item in custom_editor for item in ("RefreshCustomAppOptions()", "app_custom_keys_", 'L"添加"', 'L"更新"', 'L"删除"', "CommitCustomAppOption(false)", "CommitCustomAppOption(true)"))
assert "RunJob(" not in custom_editor and "SaveThemeFile(" not in custom_editor
print("Verified native boolean order and explicit multi-option draft controls.")

# App preferences read top-to-bottom: explicit target selection precedes
# the editor, and filtering must not silently select another executable.
app_filter = center.split("void FilterApplications()", 1)[1].split("void UpdateCustomAppOption()", 1)[0]
app_details = center.split("void UpdateAppDetails(bool changed)", 1)[1].split("void ChangeAppOption(", 1)[0]
app_page = center.split("void BuildApplications(", 1)[1].split("void SaveAppRules()", 1)[0]
assert app_page.index('L"1. 选择应用窗口"') < app_page.index("app_list_ = Control(")
assert app_page.index("app_list_ = Control(") < app_page.index('L"2. 设置窗口内的输入行为"')
assert app_page.index('L"2. 设置窗口内的输入行为"') < app_page.index("app_detail_ = Control(") < app_page.index("app_option_controls_[key] = Combo(")
assert 'L"当前应用："' in app_details and 'L"请先选择应用"' in app_details
assert "selected = 0" not in app_filter and "selected < 0 ? std::wstring() : app_visible_[selected]" in app_filter
assert "EnableWindow(item.second, enabled)" in app_details and "EnableWindow(app_custom_name_, enabled)" in app_details
assert 'Combo({L"不单独设置", field.first, field.second}' in app_page
assert "SaveNativeCustomization(" not in app_page and "SaveNativeCustomization(" in app_save
print("Verified guided application selection, explicit target and disabled unselected controls.")
