; Wanxiang Pinyin installer. Derived frontend retains the original GPL license.
!include "LogicLib.nsh"
!include "nsDialogs.nsh"
Var UserFolder
Var UserFolderLabel
!include "MUI2.nsh"
!include "x64.nsh"
!include "WinVer.nsh"
Unicode true
RequestExecutionLevel admin
SetCompressor /SOLID lzma

!ifndef WEASEL_VERSION
!error "Build through build.bat using the repository version.txt"
!endif
!ifndef WEASEL_BUILD
!define WEASEL_BUILD "0"
!endif
!ifndef PRODUCT_VERSION
!define PRODUCT_VERSION "${WEASEL_VERSION}"
!endif
!define PRODUCT_KEY "Software\Wanxiang\IME"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\WanxiangIME"
!define RUN_KEY "Software\Microsoft\Windows\CurrentVersion\Run"
!define PRODUCT_TITLE "万象拼音"
!define START_MENU "万象拼音"
!define MARKER "wanxiang-install.marker"

Name "${PRODUCT_TITLE} ${WEASEL_VERSION}"
OutFile "archives\wanxiang-ime-windows-${PRODUCT_VERSION}-installer.exe"
InstallDir "$PROGRAMFILES64\wanxiang-ime"
Var RegisteredRoot
Var RootOK
Var RootFailure
Var FailureCode
Var DataFailureDetail
Var InstallMaintenanceMutex
VIProductVersion "${WEASEL_VERSION}.${WEASEL_BUILD}"
VIAddVersionKey /LANG=2052 "ProductName" "万象拼音"
VIAddVersionKey /LANG=2052 "CompanyName" "Wanxiang IME"
VIAddVersionKey /LANG=2052 "FileDescription" "万象拼音 Windows 安装程序"
VIAddVersionKey /LANG=2052 "FileVersion" "${PRODUCT_VERSION}"
VIAddVersionKey /LANG=2052 "LegalCopyright" "Based on GPL-3.0 Weasel, RIME Developers"
!define MUI_ICON "..\resource\wanxiang.ico"
!define MUI_UNICON "..\resource\wanxiang.ico"
!insertmacro MUI_PAGE_LICENSE "LICENSE.txt"
!define MUI_PAGE_CUSTOMFUNCTION_PRE DirectoryPagePre
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE DirectoryPageLeave
!insertmacro MUI_PAGE_DIRECTORY
Page custom UserFolderPage UserFolderLeave
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\WanxiangDeployer.exe"
!define MUI_FINISHPAGE_RUN_TEXT "打开万象拼音设置引导"
!define MUI_FINISHPAGE_RUN_FUNCTION LaunchSettings
; MUI's second native checkbox is checked by default. Its custom callback
; never opens a document. Launch only one desktop process for both options.
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\WanxiangDeployer.exe"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "下载语法模型"
!define MUI_FINISHPAGE_SHOWREADME_FUNCTION LaunchModelOnly
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "English"

; NSIS GetFullPathName rejects a path whose final component does not exist.
; Normalize with the Win32 API before checking existence/ownership separately.
; Accept only drive-qualified absolute paths, and never truncate the result.
!macro NormalizeAbsolutePath INPUT OUTPUT
  StrCpy $5 "${INPUT}"
  StrCpy ${OUTPUT} ""
  StrCpy $6 $5 2 1
  ${If} $6 == ":\"
    System::Call 'kernel32::GetFullPathNameW(w r5, i ${NSIS_MAX_STRLEN}, w .r6, p 0) i.r7'
    ${If} $7 > 0
    ${AndIf} $7 < ${NSIS_MAX_STRLEN}
      StrCpy ${OUTPUT} $6
      ; Expand an existing long name where possible, but a missing directory
      ; is not an error here (fresh /D installs intentionally use one).
      System::Call 'kernel32::GetLongPathNameW(w r6, w .r5, i ${NSIS_MAX_STRLEN}) i.r7'
      ${If} $7 > 0
      ${AndIf} $7 < ${NSIS_MAX_STRLEN}
        StrCpy ${OUTPUT} $5
      ${EndIf}
      ${Do}
        StrLen $7 ${OUTPUT}
        ${If} $7 <= 3
          ${ExitDo}
        ${EndIf}
        StrCpy $6 ${OUTPUT} 1 -1
        ${If} $6 != "\"
          ${ExitDo}
        ${EndIf}
        StrCpy ${OUTPUT} ${OUTPUT} -1
      ${Loop}
    ${EndIf}
  ${EndIf}
!macroend

Function .onInit
  ; Native ARM64 requires its own TSF binaries and is not part of this package.
  ${If} ${IsNativeARM64}
    IfSilent +2
    MessageBox MB_OK|MB_ICONSTOP "This build supports Windows x86/x64 only."
    SetErrorLevel 1
    Abort
  ${EndIf}
  ${IfNot} ${AtLeastWin10}
    IfSilent +2
    MessageBox MB_OK|MB_ICONSTOP "Windows 10 or later is required."
    SetErrorLevel 1
    Abort
  ${EndIf}
  SetRegView 32
  ReadRegStr $RegisteredRoot HKLM "${PRODUCT_KEY}" "InstallDir"
  ; Keep a fresh /D override; upgrades retain their registered installation.
  StrCmp $RegisteredRoot "" init_done
  !insertmacro NormalizeAbsolutePath "$RegisteredRoot" $RegisteredRoot
  StrCpy $RootFailure 12
  StrCmp $RegisteredRoot "" invalid_registered_root
  StrCpy $INSTDIR $RegisteredRoot
  Call ValidateInstallRoot
  StrCmp $RootOK 1 init_done
invalid_registered_root:
  SetErrorLevel $RootFailure
  IfSilent +2
  MessageBox MB_OK|MB_ICONSTOP "无法安全验证原安装目录（错误 $RootFailure）：$\r$\n$RegisteredRoot$\r$\n请检查目录是否可访问、是否含有其他文件。用户数据未被删除。"
  Abort
init_done:
FunctionEnd

; Validate a dedicated absolute directory on a local fixed drive. Walk
; ancestors explicitly; do not follow junctions or overwrite system files.
!macro DefineSafeRoot PREFIX
Function ${PREFIX}CheckSafeRoot
  StrCpy $RootOK 0
  StrCpy $RootFailure 10
  !insertmacro NormalizeAbsolutePath "$INSTDIR" $INSTDIR
  StrLen $0 $INSTDIR
  IntCmp $0 3 safe_done safe_done
  StrCpy $0 $INSTDIR 2
  StrCpy $1 $INSTDIR 2 1
  StrCmp $1 ":\" 0 safe_done
  StrCpy $5 "$0\"
  System::Call 'kernel32::GetDriveTypeW(w r5) i.r1'
  StrCmp $1 3 0 safe_done
  StrCpy $RootFailure 11
  StrCpy $2 $INSTDIR
safe_trim:
  StrCpy $1 $2 1 -1
  StrCmp $1 "\" 0 safe_trimmed
  StrCpy $2 $2 -1
  Goto safe_trim
safe_trimmed:
  StrCmp $2 $0 safe_done
  StrCpy $INSTDIR $2
safe_loop:
  StrCmp $2 $WINDIR safe_done
  System::Call 'kernel32::GetFileAttributesW(w r2) i.r1 ?e'
  Pop $5
  StrCmp $1 "-1" 0 safe_existing
  ; Access-denied and other failures are not equivalent to a missing path.
  StrCmp $5 2 safe_parent
  StrCmp $5 3 safe_parent
  Goto safe_done
safe_existing:
  IntOp $3 $1 & 0x400
  IntCmp $3 0 0 safe_done safe_done
  IntOp $3 $1 & 0x10
  IntCmp $3 0 safe_done
safe_parent:
  StrLen $3 $2
safe_find_separator:
  IntOp $3 $3 - 1
  IntCmp $3 2 safe_good safe_done
  StrCpy $1 $2 1 $3
  StrCmp $1 "\" 0 safe_find_separator
  StrCpy $2 $2 $3
  Goto safe_loop
safe_good:
  StrCpy $RootOK 1
safe_done:
FunctionEnd
!macroend
!insertmacro DefineSafeRoot ""
!insertmacro DefineSafeRoot "un."

!macro CheckOwnedChild NAME
  System::Call 'kernel32::GetFileAttributesW(w "$INSTDIR\${NAME}") i.r1'
  IntCmp $1 -1 +3
  IntOp $3 $1 & 0x400
  IntCmp $3 0 0 owned_done owned_done
!macroend

!macro DefineOwnedRoot PREFIX
Function ${PREFIX}CheckOwnedRoot
  StrCpy $RootOK 0
  StrCpy $RootFailure 12
  StrCmp $RegisteredRoot "" owned_done
  StrCmp $INSTDIR $RegisteredRoot 0 owned_done
  System::Call 'kernel32::GetFileAttributesW(w "$INSTDIR\${MARKER}") i.r1'
  IntCmp $1 -1 owned_done
  IntOp $3 $1 & 0x410
  IntCmp $3 0 0 owned_done owned_done
  ClearErrors
  FileOpen $1 "$INSTDIR\${MARKER}" r
  IfErrors owned_done
  FileRead $1 $2
  FileClose $1
  StrCmp $2 "WanxiangIME$\r$\n" 0 owned_done
  !insertmacro CheckOwnedChild "data"
  !insertmacro CheckOwnedChild "data.next"
  !insertmacro CheckOwnedChild "data.previous"
  !insertmacro CheckOwnedChild "licenses"
  !insertmacro CheckOwnedChild "wanxiang-deployment.marker"
  !insertmacro CheckOwnedChild "WanxiangServer.exe"
  !insertmacro CheckOwnedChild "WanxiangDeployer.exe"
  !insertmacro CheckOwnedChild "WanxiangSetup.exe"
  !insertmacro CheckOwnedChild "rime.dll"
  !insertmacro CheckOwnedChild "wanxiang.dll"
  !insertmacro CheckOwnedChild "wanxiangx64.dll"
  StrCpy $RootOK 1
owned_done:
FunctionEnd
!macroend
!insertmacro DefineOwnedRoot ""
!insertmacro DefineOwnedRoot "un."

Function ValidateInstallRoot
  Call CheckSafeRoot
  StrCmp $RootOK 1 0 validate_done
  StrCmp $RegisteredRoot "" new_root
  Call CheckOwnedRoot
  StrCmp $RootOK 1 validate_done
  ; A manual removal can leave an entirely missing or empty registered
  ; directory. Repair in place, but apply every fresh-target safety check.
  ; Never adopt a populated directory without the ownership marker.
  StrCmp $INSTDIR $RegisteredRoot 0 validate_done
new_root:
  ; Never install program files into an existing or future user workspace.
  SetShellVarContext current
  StrCpy $RootFailure 13
  ReadRegStr $4 HKCU "${PRODUCT_KEY}" "UserDataDir"
  StrCmp $4 "" user_root_ready
  !insertmacro NormalizeAbsolutePath "$4" $4
  StrCmp $4 "" user_path_bad
user_root_ready:
  StrCpy $2 $INSTDIR
user_path_loop:
  StrCmp $2 "$APPDATA\wanxiang-ime" user_path_bad
  StrCmp $2 "$APPDATA\Wanxiang" user_path_bad
  StrCmp $4 "" +2
  StrCmp $2 $4 user_path_bad
  StrLen $3 $2
user_find_separator:
  IntOp $3 $3 - 1
  IntCmp $3 2 user_path_good user_path_good
  StrCpy $1 $2 1 $3
  StrCmp $1 "\" 0 user_find_separator
  StrCpy $2 $2 $3
  Goto user_path_loop
user_path_bad:
  StrCpy $RootOK 0
  Return
user_path_good:
  StrCpy $RootOK 0
  StrCpy $RootFailure 15
  StrCpy $5 $INSTDIR
  System::Call 'kernel32::GetFileAttributesW(w r5) i.r1 ?e'
  Pop $6
  StrCmp $1 "-1" 0 scan_existing
  StrCmp $6 2 empty_root
  StrCmp $6 3 empty_root
  Return
scan_existing:
  ClearErrors
  FindFirst $1 $2 "$INSTDIR\*"
  IfErrors validate_done
  StrCpy $RootFailure 14
  StrCmp $RegisteredRoot "" +2
  StrCpy $RootFailure 12
scan_root:
  StrCmp $2 "" scan_empty
  StrCmp $2 "." scan_next
  StrCmp $2 ".." scan_next
  FindClose $1
  Return
scan_next:
  ClearErrors
  FindNext $1 $2
  IfErrors scan_empty
  Goto scan_root
scan_empty:
  FindClose $1
empty_root:
  StrCpy $RootOK 1
validate_done:
FunctionEnd

Function DirectoryPagePre
  ; A registered installation must be upgraded in place.
  StrCmp $RegisteredRoot "" +2
  Abort
FunctionEnd

Function UserFolderPage
  StrCmp $RegisteredRoot "" +2
  Abort
  !insertmacro MUI_HEADER_TEXT "用户数据目录" "在首次部署前选择方案、用户词典和模型的存放位置。"
  nsDialogs::Create 1018
  Pop $0
  StrCmp $0 error 0 +2
  Abort
  ${NSD_CreateLabel} 0 0 100% 28u "默认沿用已有设置。新用户使用当前用户的 %APPDATA%\wanxiang-ime。选择其他目录不会迁移旧数据。"
  Pop $0
  ${NSD_CreateLabel} 0 36u 100% 44u ""
  Pop $UserFolderLabel
  ${NSD_CreateButton} 0 86u 88u 16u "选择文件夹…"
  Pop $0
  ${NSD_OnClick} $0 BrowseUserFolder
  ${NSD_CreateButton} 96u 86u 88u 16u "沿用默认设置"
  Pop $0
  ${NSD_OnClick} $0 ResetUserFolder
  Call ShowUserFolder
  nsDialogs::Show
FunctionEnd

Function ShowUserFolder
  StrCpy $0 $UserFolder
  StrCmp $0 "" 0 +2
  StrCpy $0 "沿用已有设置或使用默认目录"
  ${NSD_SetText} $UserFolderLabel "$0"
FunctionEnd

Function BrowseUserFolder
  Pop $0
  nsDialogs::SelectFolderDialog "选择用户数据目录" "$UserFolder"
  Pop $0
  StrCmp $0 error +3
  StrCpy $UserFolder $0
  Call ShowUserFolder
FunctionEnd

Function ResetUserFolder
  Pop $0
  StrCpy $UserFolder ""
  Call ShowUserFolder
FunctionEnd

Function UserFolderLeave
  StrCmp $UserFolder "" done
  !insertmacro NormalizeAbsolutePath "$UserFolder" $4
  StrLen $0 $4
  IntCmp $0 3 invalid invalid 0
  IntCmp $0 240 invalid 0 invalid
  IfFileExists "$4\*.*" 0 invalid
  ; Reject nesting in either direction, including a changed program path on Back.
  StrCpy $1 "$4\"
  StrCpy $2 "$INSTDIR\"
  StrLen $3 $1
  StrCpy $5 $2 $3
  StrCmp $5 $1 invalid
  StrLen $3 $2
  StrCpy $5 $1 $3
  StrCmp $5 $2 invalid
  StrCpy $UserFolder $4
  Return
invalid:
  MessageBox MB_OK|MB_ICONEXCLAMATION "请选择独立的用户文件夹，不可与安装目录重叠、使用磁盘根目录或过长路径。"
  Abort
done:
FunctionEnd

Function DirectoryPageLeave
  Call ValidateInstallRoot
  StrCmp $RootOK 1 +3
  MessageBox MB_OK|MB_ICONEXCLAMATION "请选择本机磁盘上的独立空目录，不要选择系统目录或其他软件目录。"
  Abort
FunctionEnd

; The finish-page choices are independent from the input service.
; This callback also runs for a successful silent install. Never compile
; while the elevated installer is still replacing program files.
Function .onInstSuccess
  ClearErrors
  ExecWait '"$INSTDIR\WanxiangSetup.exe" /launch-service' $0
  IfErrors launch_service_failed
  StrCmp $0 "0" launch_service_done
launch_service_failed:
  DetailPrint "Wanxiang: could not start the desktop input service; logon or selecting the input method will retry."
  IfSilent launch_service_done
  MessageBox MB_OK|MB_ICONINFORMATION "安装已完成。当前桌面的输入服务未能启动，请重新选择万象拼音或重新登录。"
launch_service_done:
FunctionEnd

Function LaunchModelOnly
  ${NSD_GetState} $mui.FinishPage.Run $0
  ${If} $0 != ${BST_CHECKED}
    Call LaunchSettings
  ${EndIf}
FunctionEnd

Function LaunchSettings
  ; Dispatch exactly once, via Explorer under the interactive user's account.
  ${NSD_GetState} $mui.FinishPage.Run $0
  ${NSD_GetState} $mui.FinishPage.ShowReadme $1
  ${If} $0 == ${BST_CHECKED}
    StrCpy $2 "/launch-settings"
    ${If} $1 == ${BST_CHECKED}
      StrCpy $2 "/launch-settings-model"
    ${EndIf}
  ${ElseIf} $1 == ${BST_CHECKED}
    StrCpy $2 "/launch-model"
  ${Else}
    Return
  ${EndIf}
  ClearErrors
  ExecWait '"$INSTDIR\WanxiangSetup.exe" $2' $0
  IfErrors launch_settings_failed
  StrCmp $0 "0" launch_settings_done
launch_settings_failed:
  MessageBox MB_OK|MB_ICONINFORMATION "安装已完成。请从开始菜单打开「输入法设置」继续设置或下载语法模型。"
launch_settings_done:
FunctionEnd

; Only installed, owned shared-scheme directories may be passed in $0.
; The old directory must be completely absent before opening the new one.
; Bounded retries allow transient scanner locks to clear.
Function RemoveSchemeDirectory
  StrCpy $4 0
remove_scheme_retry:
  System::Call 'kernel32::GetFileAttributesW(w r0) i.r3 ?e'
  Pop $2
  StrCmp $3 "-1" remove_scheme_missing
  IntOp $3 $3 & 0x410
  StrCmp $3 16 0 remove_scheme_not_directory
  ClearErrors
  RMDir /r "$0"
  System::Call 'kernel32::GetFileAttributesW(w r0) i.r3 ?e'
  Pop $2
  StrCmp $3 "-1" remove_scheme_missing remove_scheme_wait
remove_scheme_missing:
  StrCmp $2 2 remove_scheme_ok
  StrCmp $2 3 remove_scheme_ok remove_scheme_wait
remove_scheme_wait:
  IntOp $4 $4 + 1
  IntCmp $4 20 remove_scheme_failed 0 remove_scheme_failed
  Sleep 250
  Goto remove_scheme_retry
remove_scheme_not_directory:
  StrCpy $DataFailureDetail "方案路径不是普通目录：$0"
  Goto remove_scheme_report
remove_scheme_failed:
  StrCpy $DataFailureDetail "无法完整删除方案目录：$0。请检查目录权限及文件占用后重试。"
remove_scheme_report:
  DetailPrint "$DataFailureDetail"
  Return
remove_scheme_ok:
  StrCpy $DataFailureDetail ""
FunctionEnd

Section "Wanxiang Pinyin"
  StrCpy $InstallMaintenanceMutex 0
  SetRegView 32
  ; Also validate silent /D installs before touching the destination.
  Call ValidateInstallRoot
  StrCmp $RootOK 1 root_verified
  SetErrorLevel $RootFailure
  IfSilent +2
  MessageBox MB_OK|MB_ICONSTOP "安装目录无效或包含其他文件（错误 $RootFailure）。"
  Abort
root_verified:
  StrCpy $FailureCode 20
  SetShellVarContext all
  ClearErrors
  SetOutPath "$INSTDIR"
  IfErrors install_failed
  ; Check only a previously verified installation. Run the NEW setup helper
  ; outside the install directory so older running versions are supported.
  StrCmp $RegisteredRoot "" service_stopped
  InitPluginsDir
  StrCpy $FailureCode 29
  ClearErrors
  File /oname=$PLUGINSDIR\WanxiangSetup.exe "WanxiangSetup.exe"
  IfErrors install_failed
prepare_update:
  StrCpy $FailureCode 29
  DetailPrint "正在关闭旧版万象设置与输入服务…"
  ClearErrors
  ExecWait '"$PLUGINSDIR\WanxiangSetup.exe" /prepare-update:"$INSTDIR"' $0
  IfErrors install_failed
  StrCmp $0 "0" service_stopped
  StrCmp $0 "28" update_busy
  Goto install_failed
update_busy:
  StrCpy $FailureCode 28
  IfSilent install_failed
  MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "万象拼音设置窗口、部署任务、程序文件或方案目录仍在使用。请关闭设置窗口并等待部署、同步等操作完成，然后重试。安装器不会强制结束进程。" IDRETRY prepare_update
  SetErrorLevel 28
  Abort
service_stopped:
  ; Keep the existing frontend maintenance gate alive while replacing files.
  ; The old service must already have exited: /q respects this same gate.
  StrCpy $FailureCode 28
  System::Call 'kernel32::CreateMutexW(p 0, i 0, w "WanxiangMaintenanceOperationMutex") p.r0 ?e'
  Pop $1
  StrCpy $InstallMaintenanceMutex $0
  StrCmp $0 0 install_failed
  StrCmp $1 183 install_failed
  StrCpy $FailureCode 21
  ClearErrors
  FileOpen $1 "$INSTDIR\${MARKER}" w
  IfErrors install_failed
  FileWrite $1 "WanxiangIME$\r$\n"
  FileClose $1
  IfErrors install_failed

  ; Record the now-owned location before extracting the large payload, so a
  ; failed first installation can be retried without rejecting its own files.
  StrCpy $FailureCode 23
  ClearErrors
  WriteRegStr HKLM "${PRODUCT_KEY}" "InstallDir" "$INSTDIR"
  IfErrors install_failed

  StrCpy $FailureCode 21
  SetOverwrite on
  ClearErrors
  File "LICENSE.txt"
  File "README.txt"
  File "wanxiang-scheme-manifest.json"
  File "evo-sdk-receipt.json"
  File "evo-version-info.txt"
  File "start_service.bat"
  File "stop_service.bat"
  File "WanxiangSetup.exe"
  File "WanxiangLanguageProfile.ps1"
  File "wanxiang.dll"
  ${If} ${RunningX64}
    File "wanxiangx64.dll"
    File "WanxiangServer.exe"
    File "WanxiangDeployer.exe"
    File "rime.dll"
  ${Else}
    File "Win32\WanxiangServer.exe"
    File "Win32\WanxiangDeployer.exe"
    File "Win32\rime.dll"
  ${EndIf}
  IfErrors install_failed
  SetOutPath "$INSTDIR\licenses"
  File /r "licenses\*.*"
  IfErrors install_failed

  StrCpy $FailureCode 22
  ; Shared scheme resources are the installer payload, never user data.
  ; Do not rename, back up, merge or restore any previous scheme. Clear
  ; residue from older installers first, then remove the entire active tree.
  ; A deletion failure must stop installation before extracting any new data.
  StrCpy $DataFailureDetail "无法访问安装目录：$INSTDIR"
  ClearErrors
  SetOutPath "$INSTDIR"
  IfErrors install_failed
  StrCpy $0 "$INSTDIR\data.next"
  Call RemoveSchemeDirectory
  StrCmp $DataFailureDetail "" 0 install_failed
  StrCpy $0 "$INSTDIR\data.previous"
  Call RemoveSchemeDirectory
  StrCmp $DataFailureDetail "" 0 install_failed
  DetailPrint "正在完整清理旧版公共方案…"
  StrCpy $0 "$INSTDIR\data"
  Call RemoveSchemeDirectory
  StrCmp $DataFailureDetail "" 0 install_failed
  DetailPrint "正在释放新版公共方案…"
  ClearErrors
  SetOutPath "$INSTDIR\data"
  IfErrors data_extract_failed
  File /r "data\*.*"
  IfErrors data_extract_failed
  StrCpy $DataFailureDetail "无法切回安装目录：$INSTDIR"
  ClearErrors
  SetOutPath "$INSTDIR"
  IfErrors data_extract_failed
  Goto data_ready
data_extract_failed:
  ; Never leave an incomplete new tree intentionally. If cleanup is blocked,
  ; the next install must still remove the entire tree before extracting.
  ClearErrors
  SetOutPath "$INSTDIR"
  StrCpy $0 "$INSTDIR\data"
  Call RemoveSchemeDirectory
  StrCpy $DataFailureDetail "无法完整释放新方案到 $INSTDIR\data，请检查可用磁盘空间及目录权限。$\r$\n$DataFailureDetail"
  Goto install_failed
data_ready:
  StrCpy $FailureCode 23
  ClearErrors
  ; Gate per-user deployment before registering the new TSF binaries.
  FileOpen $1 "$INSTDIR\wanxiang-deployment.marker" w
  IfErrors install_failed
  FileWrite $1 "WanxiangIME$\r$\n${PRODUCT_VERSION}$\r$\n"
  FileClose $1
  IfErrors install_failed
  ; Leave a usable uninstaller even if registration fails.
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayName" "${PRODUCT_TITLE}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayVersion" "${PRODUCT_VERSION}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "Publisher" "Wanxiang IME"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\WanxiangServer.exe"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKLM "${UNINSTALL_KEY}" "URLInfoAbout" "https://github.com/amzxyz/wanxiang-ime"
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoRepair" 1
  WriteUninstaller "$INSTDIR\uninstall.exe"
  IfErrors install_failed

  ClearErrors
  ; Persist an explicit choice before TSF registration can start the service.
  ${If} $UserFolder != ""
    StrCpy $FailureCode 31
    ExecWait '"$INSTDIR\WanxiangSetup.exe" /desktop-userdir:$UserFolder' $0
    IfErrors install_failed
    StrCmp $0 "0" 0 install_failed
  ${EndIf}
  ReadRegStr $1 HKCU "${PRODUCT_KEY}" "Profile"
  StrCpy $2 "/s"
  ${If} $1 == "hant"
    StrCpy $2 "/t"
  ${ElseIf} $1 == "hongkong"
    StrCpy $2 "/hk"
  ${ElseIf} $1 == "macau"
    StrCpy $2 "/mc"
  ${ElseIf} $1 == "singapore"
    StrCpy $2 "/sg"
  ${EndIf}
  ClearErrors
  StrCpy $FailureCode 24
  ExecWait '"$INSTDIR\WanxiangSetup.exe" $2' $0
  IfErrors install_failed
  StrCmp $0 "0" 0 install_failed
  ; The Win32 setup and both TSF architectures use the 32-bit product key.
  ; Autostart uses the native machine registry view.
  ${If} ${RunningX64}
    SetRegView 64
  ${EndIf}
  StrCpy $FailureCode 25
  ClearErrors
  WriteRegStr HKLM "${RUN_KEY}" "WanxiangServer" '"$INSTDIR\WanxiangServer.exe" /start'
  IfErrors install_failed
  SetRegView 32
  StrCpy $FailureCode 26
  ClearErrors
  CreateDirectory "$SMPROGRAMS\${START_MENU}"
  IfErrors install_failed
  ; Explicit working directory and empty arguments for the unified GUI entry.
  SetOutPath "$INSTDIR"
  IfErrors install_failed
  IfFileExists "$INSTDIR\WanxiangDeployer.exe" 0 install_failed
  CreateShortCut "$SMPROGRAMS\${START_MENU}\输入法设置.lnk" "$INSTDIR\WanxiangDeployer.exe" "" "$INSTDIR\WanxiangDeployer.exe" 0 SW_SHOWNORMAL
  IfErrors install_failed
  ; Remove only previously installed shortcuts when upgrading.
  StrCpy $FailureCode 27
  Delete "$SMPROGRAMS\${START_MENU}\万象拼音.lnk"
  Delete "$SMPROGRAMS\${START_MENU}\重新部署.lnk"
  Delete "$SMPROGRAMS\${START_MENU}\用户词典管理.lnk"
  Delete "$SMPROGRAMS\${START_MENU}\同步用户数据.lnk"
  Delete "$SMPROGRAMS\${START_MENU}\用户文件夹.lnk"
  Delete "$SMPROGRAMS\${START_MENU}\检查新版本.lnk"
  Delete "$SMPROGRAMS\${START_MENU}\卸载万象拼音.lnk"
  IfErrors install_failed
  ; The success callback starts the service in the desktop user's session.
  ; Never run it or compile user resources during elevated file installation.
  Goto install_done
install_failed:
  SetErrorLevel $FailureCode
  IfSilent install_abort
  StrCmp $FailureCode 22 0 install_generic_error
  MessageBox MB_OK|MB_ICONSTOP "万象拼音安装失败（错误 22）。$\r$\n$DataFailureDetail$\r$\n请关闭占用程序后重试。用户数据不会被安装器删除。"
  Goto install_abort
install_generic_error:
  MessageBox MB_OK|MB_ICONSTOP "万象拼音安装失败（错误 $FailureCode）。请查看安装详情后重试。用户数据不会被安装器删除。"
install_abort:
  StrCmp $InstallMaintenanceMutex 0 +2
  System::Call 'kernel32::CloseHandle(p $InstallMaintenanceMutex)'
  Abort
install_done:
  StrCmp $InstallMaintenanceMutex 0 +2
  System::Call 'kernel32::CloseHandle(p $InstallMaintenanceMutex)'
SectionEnd

Function un.onInit
  SetRegView 32
  ReadRegStr $RegisteredRoot HKLM "${PRODUCT_KEY}" "InstallDir"
  StrCpy $RootFailure 12
  StrCmp $RegisteredRoot "" reject
  !insertmacro NormalizeAbsolutePath "$RegisteredRoot" $RegisteredRoot
  StrCmp $RegisteredRoot "" reject
  Call un.CheckSafeRoot
  StrCmp $RootOK 1 0 reject
  Call un.CheckOwnedRoot
  StrCmp $RootOK 1 accepted
reject:
  SetErrorLevel $RootFailure
  IfSilent +2
  MessageBox MB_OK|MB_ICONSTOP "无法安全验证卸载目录（错误 $RootFailure）。请使用安装包修复原安装后再卸载，不要手动删除用户数据。"
  Abort
accepted:
FunctionEnd

Section "Uninstall"
  StrCpy $InstallMaintenanceMutex 0
  SetShellVarContext all
  ClearErrors
  ; The installed helper can safely wait for settings and the server, but
  ; cannot probe its own running executable. Use a private temporary copy.
  StrCpy $FailureCode 29
  InitPluginsDir
  CopyFiles /SILENT "$INSTDIR\WanxiangSetup.exe" "$PLUGINSDIR"
  IfErrors uninstall_failed
un_prepare_update:
  ClearErrors
  ExecWait '"$PLUGINSDIR\WanxiangSetup.exe" /prepare-update:"$INSTDIR"' $0
  IfErrors uninstall_failed
  StrCmp $0 "0" un_prepared
  StrCmp $0 "28" 0 uninstall_failed
  IfSilent un_busy
  MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "万象拼音设置或部署任务仍在运行，或程序文件仍被占用。请关闭设置窗口并等待操作完成后重试。" IDRETRY un_prepare_update
un_busy:
  SetErrorLevel 28
  Abort
un_prepared:
  StrCpy $FailureCode 28
  System::Call 'kernel32::CreateMutexW(p 0, i 0, w "WanxiangMaintenanceOperationMutex") p.r0 ?e'
  Pop $1
  StrCpy $InstallMaintenanceMutex $0
  StrCmp $0 0 uninstall_failed
  StrCmp $1 183 uninstall_failed
  StrCpy $FailureCode 30
  ClearErrors
  ExecWait '"$INSTDIR\WanxiangSetup.exe" /u' $0
  IfErrors uninstall_failed
  StrCmp $0 "0" un_registered
  StrCmp $0 "34" un_language_warning
  StrCmp $0 "31" un_registry_error
  StrCmp $0 "32" un_dll_error
  DetailPrint "WanxiangSetup /u returned $0"
  Goto uninstall_failed
un_language_warning:
  DetailPrint "系统输入法已注销；当前账户的语言列表未能自动刷新，可在 Windows 语言设置中删除残留的万象拼音条目。"
  Goto un_registered
un_registry_error:
  StrCpy $FailureCode 31
  Goto uninstall_failed
un_dll_error:
  StrCpy $FailureCode 32
  Goto uninstall_failed
un_registered:
  DeleteRegKey HKLM "${PRODUCT_KEY}"
  DeleteRegKey HKLM "${UNINSTALL_KEY}"
  ${If} ${RunningX64}
    SetRegView 64
  ${EndIf}
  DeleteRegValue HKLM "${RUN_KEY}" "WanxiangServer"
  SetRegView 32
  SetOutPath "$TEMP"
  Delete /REBOOTOK "$INSTDIR\WanxiangServer.exe"
  Delete /REBOOTOK "$INSTDIR\WanxiangDeployer.exe"
  Delete /REBOOTOK "$INSTDIR\WanxiangSetup.exe"
  Delete /REBOOTOK "$INSTDIR\wanxiang.dll"
  Delete /REBOOTOK "$INSTDIR\wanxiangx64.dll"
  Delete /REBOOTOK "$INSTDIR\rime.dll"
  Delete "$INSTDIR\WanxiangLanguageProfile.ps1"
  Delete "$INSTDIR\start_service.bat"
  Delete "$INSTDIR\stop_service.bat"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\README.txt"
  Delete "$INSTDIR\wanxiang-scheme-manifest.json"
  Delete "$INSTDIR\evo-sdk-receipt.json"
  Delete "$INSTDIR\evo-version-info.txt"
  RMDir /r "$INSTDIR\data"
  RMDir /r "$INSTDIR\data.next"
  RMDir /r "$INSTDIR\data.previous"
  RMDir /r "$INSTDIR\licenses"
  Delete "$INSTDIR\wanxiang-deployment.marker"
  Delete "$INSTDIR\${MARKER}"
  Delete /REBOOTOK "$INSTDIR\uninstall.exe"
  RMDir /REBOOTOK "$INSTDIR"
  RMDir /r "$SMPROGRAMS\${START_MENU}"
  ; Retain HKCU settings and the entire user data directory.
  Goto uninstall_done
uninstall_failed:
  SetErrorLevel $FailureCode
  IfSilent uninstall_abort
  StrCmp $FailureCode 28 0 +3
  MessageBox MB_OK|MB_ICONEXCLAMATION "万象拼音正在运行维护任务（错误 28）。请等待任务完成后重试。"
  Goto uninstall_abort
  StrCmp $FailureCode 29 0 unregister_failed
  MessageBox MB_OK|MB_ICONSTOP "无法准备卸载（错误 29）。请确认程序文件完整，必要时先使用安装包修复，再重新卸载。用户数据未被删除。"
  Goto uninstall_abort
unregister_failed:
  StrCmp $FailureCode 31 0 +3
  MessageBox MB_OK|MB_ICONSTOP "无法清除万象拼音的系统注册表项（错误 31）。请确认管理员权限，重启或修复安装后重试。用户数据未被删除。"
  Goto uninstall_abort
  StrCmp $FailureCode 32 0 +3
  MessageBox MB_OK|MB_ICONSTOP "无法移除系统输入法 DLL（错误 32）。请关闭占用输入法的应用并重启后重试。用户数据未被删除，可使用安装包修复。"
  Goto uninstall_abort
  MessageBox MB_OK|MB_ICONSTOP "系统卸载助手运行失败（错误 30）。请先使用新版安装包修复后重试。用户数据未被删除。"
uninstall_abort:
  StrCmp $InstallMaintenanceMutex 0 +2
  System::Call 'kernel32::CloseHandle(p $InstallMaintenanceMutex)'
  Abort
uninstall_done:
  StrCmp $InstallMaintenanceMutex 0 +2
  System::Call 'kernel32::CloseHandle(p $InstallMaintenanceMutex)'
SectionEnd
