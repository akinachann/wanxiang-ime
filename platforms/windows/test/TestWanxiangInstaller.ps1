param(
    [Parameter(Mandatory=$true)][string]$Installer,
    [Parameter(Mandatory=$true)][string]$ShortcutVerifier,
    [Parameter(Mandatory=$true)][string]$CandidateVerifier
)
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'This integration test is for a disposable CI runner only.' }
$Installer = (Resolve-Path -LiteralPath $Installer).Path
$ShortcutVerifier = (Resolve-Path -LiteralPath $ShortcutVerifier).Path
$CandidateVerifier = (Resolve-Path -LiteralPath $CandidateVerifier).Path
$root = Join-Path $env:ProgramFiles 'Wanxiang CI Custom'
$build = Join-Path $env:APPDATA 'wanxiang-ime/build'
$reg = 'HKLM:\SOFTWARE\WOW6432Node\Wanxiang\IME'
if (Test-Path (Join-Path $build 'default.yaml')) {
    throw 'CI runner already contains a deployed workspace'
}
if (Test-Path $root) { throw 'CI runner already contains a Wanxiang installation' }
$oldReg = 'HKCU:\Software\Rime\Weasel'
$oldDir = Join-Path $env:APPDATA 'Rime'
$oldFile = Join-Path $oldDir 'wanxiang-ci-coexistence-sentinel.txt'
$ourFile = Join-Path $env:APPDATA 'wanxiang-ime/wanxiang-ci-preserve.txt'
$token = [guid]::NewGuid().ToString()
New-Item -ItemType Directory -Force -Path $oldDir | Out-Null
New-Item -Path $oldReg -Force | Out-Null
New-ItemProperty -Path $oldReg -Name 'WanxiangCISentinel' -Value $token -PropertyType String -Force | Out-Null
Set-Content -LiteralPath $oldFile -Value $token
$startMenu = Join-Path ([Environment]::GetFolderPath('CommonPrograms')) '万象拼音'
$settingsLink = Join-Path $startMenu '输入法设置.lnk'
$legacyLinks = @('万象拼音.lnk','重新部署.lnk','用户词典管理.lnk','同步用户数据.lnk','用户文件夹.lnk','检查新版本.lnk','卸载万象拼音.lnk')
# Compare actual existing paths, not the spelling returned by Shell COM.
# A shell link can expose an 8.3 name even when the installed path is long.
Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class WanxiangPathCheck {
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, EntryPoint = "CreateFileW", ExactSpelling = true, SetLastError = true)]
    public static extern Microsoft.Win32.SafeHandles.SafeFileHandle CreateFile(
        string path, uint access, uint share, IntPtr security, uint disposition, uint flags, IntPtr template);
    [DllImport("kernel32.dll", EntryPoint = "GetLongPathNameW", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    public static extern uint GetLongPathName(string path, StringBuilder output, uint size);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, EntryPoint = "FindWindowW", ExactSpelling = true)]
    private static extern IntPtr FindWindow(string className, string windowName);
    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool IsWindowVisible(IntPtr window);
    public static IntPtr FindServiceWindow() {
        return FindWindow("WanxiangIPCWindow_1.0", null);
    }
    public static IntPtr FindSettingsWindow() {
        IntPtr window = FindWindow("WanxiangSettingsCenter", null);
        return window != IntPtr.Zero && IsWindowVisible(window) ? window : IntPtr.Zero;
    }
    [DllImport("user32.dll")]
    public static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);
    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool ShowWindowAsync(IntPtr window, int command);
    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool IsIconic(IntPtr window);
    private delegate bool EnumChildProc(IntPtr window, IntPtr data);
    [DllImport("user32.dll")]
    private static extern bool EnumChildWindows(IntPtr parent, EnumChildProc callback, IntPtr data);
    [DllImport("user32.dll")]
    public static extern bool IsWindowEnabled(IntPtr window);
    [DllImport("user32.dll", EntryPoint = "GetClassNameW", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern int GetClassName(IntPtr window, StringBuilder name, int size);
    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern IntPtr ReadControlText(IntPtr window, uint message, UIntPtr size,
        StringBuilder value, uint flags, uint timeout, out UIntPtr result);
    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    private static extern IntPtr WriteControlText(IntPtr window, uint message, UIntPtr wParam,
        string value, uint flags, uint timeout, out UIntPtr result);
    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW", ExactSpelling = true, SetLastError = true)]
    private static extern IntPtr QueryControl(IntPtr window, uint message, UIntPtr wParam,
        IntPtr lParam, uint flags, uint timeout, out UIntPtr result);
    private const uint ControlMessageFlags = 0x0002 | 0x0020; // SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT
    private static int? FindComboItem(IntPtr combo, string text) {
        UIntPtr result;
        var start = UIntPtr.Size == 8 ? new UIntPtr(ulong.MaxValue) : new UIntPtr(uint.MaxValue);
        // CB_FINDSTRINGEXACT lets the native control search its strings in one call.
        if (combo == IntPtr.Zero ||
            WriteControlText(combo, 0x0158, start, text, ControlMessageFlags, 2000, out result) == IntPtr.Zero)
            return null;
        return result.ToUInt64() <= Int32.MaxValue ? (int)result.ToUInt64() : -1;
    }
    public static int ComboItemIndex(IntPtr combo, string text) {
        return FindComboItem(combo, text) ?? -1;
    }
    public static bool ComboContains(IntPtr combo, string text) {
        return ComboItemIndex(combo, text) >= 0;
    }
    [DllImport("user32.dll")]
    private static extern IntPtr GetParent(IntPtr window);
    [DllImport("user32.dll")]
    public static extern int GetDlgCtrlID(IntPtr window);
    public static IntPtr[] FindCombosWith(IntPtr parent, string family) {
        var matches = new System.Collections.Generic.List<IntPtr>();
        EnumChildWindows(parent, delegate(IntPtr window, IntPtr ignored) {
            if (!IsWindowVisible(window) || !IsWindowEnabled(window)) return true;
            var cls = new StringBuilder(64);
            GetClassName(window, cls, cls.Capacity);
            if (cls.ToString() == "ComboBox" && ComboContains(window, family))
                matches.Add(window);
            return true;
        }, IntPtr.Zero);
        matches.Sort((a, b) => GetDlgCtrlID(a).CompareTo(GetDlgCtrlID(b)));
        return matches.ToArray();
    }
    public static IntPtr FindComboWith(IntPtr parent, string item) {
        return FindComboWith(parent, item, true);
    }
    public static IntPtr FindComboWith(IntPtr parent, string item, bool enabledOnly) {
        IntPtr found = IntPtr.Zero;
        EnumChildWindows(parent, delegate(IntPtr window, IntPtr ignored) {
            if (!IsWindowVisible(window) || (enabledOnly && !IsWindowEnabled(window))) return true;
            var cls = new StringBuilder(64);
            GetClassName(window, cls, cls.Capacity);
            if (cls.ToString() != "ComboBox" || !ComboContains(window, item)) return true;
            found = window;
            return false;
        }, IntPtr.Zero);
        return found;
    }
    private static int ListValue(IntPtr list, uint message) {
        UIntPtr result;
        if (list == IntPtr.Zero ||
            QueryControl(list, message, UIntPtr.Zero, IntPtr.Zero, 0x0002, 2000, out result) == IntPtr.Zero ||
            result.ToUInt64() > Int32.MaxValue) return -1;
        return (int)result.ToUInt64();
    }
    public static int ListCount(IntPtr list) { return ListValue(list, 0x018B); } // LB_GETCOUNT
    public static int ListSelection(IntPtr list) { return ListValue(list, 0x0188); } // LB_GETCURSEL
    public static bool SelectListItem(IntPtr list, uint index) {
        UIntPtr result;
        // LB_SETCURSEL does not send LBN_SELCHANGE by itself; deliver the
        // same notification as an explicit click on a native list item.
        if (!IsWindowEnabled(list) ||
            QueryControl(list, 0x0186, (UIntPtr)index, IntPtr.Zero, 0x0002, 2000, out result) == IntPtr.Zero ||
            result.ToUInt64() != index) return false;
        uint command = ((uint)GetDlgCtrlID(list) & 0xFFFF) | (1u << 16);
        return PostMessage(GetParent(list), 0x0111, new UIntPtr(command), list);
    }
    public static int ListItemIndex(IntPtr list, string item, bool exact) {
        int count = ListCount(list);
        if (count < 0 || count > 10000) return -1;
        for (uint i = 0; i < (uint)count; ++i) {
            UIntPtr length;
            if (QueryControl(list, 0x018A, (UIntPtr)i, IntPtr.Zero, 0x0002, 100, out length) == IntPtr.Zero ||
                length.ToUInt64() > 4096) continue;
            var buffer = new StringBuilder((int)length.ToUInt64() + 1);
            UIntPtr result;
            if (ReadControlText(list, 0x0189, (UIntPtr)i, buffer, 0x0002, 100, out result) == IntPtr.Zero) continue;
            string value = buffer.ToString();
            if (exact ? value == item : value.IndexOf(item, StringComparison.OrdinalIgnoreCase) >= 0)
                return (int)i;
        }
        return -1;
    }
    public static bool ListContains(IntPtr parent, string item) {
        bool found = false;
        EnumChildWindows(parent, delegate(IntPtr window, IntPtr ignored) {
            if (!IsWindowVisible(window) || !IsWindowEnabled(window)) return true;
            var cls = new StringBuilder(64);
            GetClassName(window, cls, cls.Capacity);
            if (cls.ToString() != "ListBox") return true;
            if (ListItemIndex(window, item, true) >= 0) { found = true; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    public static bool SelectCombo(IntPtr combo, uint index) {
        return ChangeComboSelection(combo, index, false) == null;
    }
    private static string ChangeComboSelection(IntPtr combo, uint index, bool waitForNotification) {
        UIntPtr result;
        if (QueryControl(combo, 0x014E, (UIntPtr)index, IntPtr.Zero,
            ControlMessageFlags, 2000, out result) == IntPtr.Zero)
            return "CB_SETCURSEL failed (Win32 " + Marshal.GetLastWin32Error() + ")";
        if (result.ToUInt64() != index)
            return "CB_SETCURSEL rejected index " + index;
        // CB_SETCURSEL changes the native selection without notifying its parent.
        uint command = ((uint)GetDlgCtrlID(combo) & 0xFFFF) | (1u << 16);
        if (waitForNotification)
            return QueryControl(GetParent(combo), 0x0111, new UIntPtr(command), combo,
                ControlMessageFlags, 3000, out result) != IntPtr.Zero ? null :
                "CBN_SELCHANGE failed (Win32 " + Marshal.GetLastWin32Error() + ")";
        return PostMessage(GetParent(combo), 0x0111, new UIntPtr(command), combo) ? null :
            "posting CBN_SELCHANGE failed";
    }
    public static bool ToggleFont(IntPtr list, uint row) {
        UIntPtr result;
        return QueryControl(list, 0x0186, (UIntPtr)row, IntPtr.Zero, ControlMessageFlags, 2000, out result) != IntPtr.Zero
            && result.ToUInt64() == row
            && QueryControl(list, 0x0100, (UIntPtr)0x20u, IntPtr.Zero, ControlMessageFlags, 3000, out result) != IntPtr.Zero;
    }
    public static string ControlText(IntPtr window) {
        var buffer = new StringBuilder(2048);
        UIntPtr result;
        return ReadControlText(window, 0x000D, (UIntPtr)(uint)buffer.Capacity, buffer,
            0x0002, 2000, out result) == IntPtr.Zero ? null : buffer.ToString();
    }
    public static IntPtr[] FindEdits(IntPtr parent) { return FindFields(parent, "Edit"); }
    public static IntPtr[] FindFields(IntPtr parent, string type) {
        var matches = new System.Collections.Generic.List<IntPtr>();
        EnumChildWindows(parent, delegate(IntPtr window, IntPtr ignored) {
            if (!IsWindowVisible(window) || !IsWindowEnabled(window)) return true;
            var cls = new StringBuilder(64);
            GetClassName(window, cls, cls.Capacity);
            if (string.Equals(cls.ToString(), type, StringComparison.OrdinalIgnoreCase))
                matches.Add(window);
            return true;
        }, IntPtr.Zero);
        matches.Sort((a, b) => GetDlgCtrlID(a).CompareTo(GetDlgCtrlID(b)));
        return matches.ToArray();
    }
    public static bool SetControlText(IntPtr window, string text) {
        UIntPtr result;
        return WriteControlText(window, 0x000C, UIntPtr.Zero, text,
            0x0002, 2000, out result) != IntPtr.Zero && result != UIntPtr.Zero;
    }
    [DllImport("user32.dll", EntryPoint = "PostMessageW", ExactSpelling = true)]
    public static extern bool PostMessage(IntPtr window, uint message, UIntPtr wParam, IntPtr lParam);
    public static IntPtr FindControl(IntPtr parent, string type, string text) {
        return FindVisibleControl(parent, type, text, true);
    }
    public static IntPtr FindVisibleControl(IntPtr parent, string type, string text, bool enabledOnly) {
        IntPtr found = IntPtr.Zero;
        EnumChildWindows(parent, delegate(IntPtr window, IntPtr ignored) {
            if (!IsWindowVisible(window) || (enabledOnly && !IsWindowEnabled(window))) return true;
            var cls = new StringBuilder(64);
            GetClassName(window, cls, cls.Capacity);
            if (!string.Equals(cls.ToString(), type, StringComparison.OrdinalIgnoreCase)) return true;
            if (!string.IsNullOrEmpty(text)) {
                var value = new StringBuilder(256);
                UIntPtr result;
                if (ReadControlText(window, 0x000D, (UIntPtr)(uint)value.Capacity, value,
                    0x0002, 100, out result) == IntPtr.Zero || value.ToString() != text) return true;
            }
            found = window;
            return false;
        }, IntPtr.Zero);
        return found;
    }
}
'@
function Get-ExistingLongPath([string]$path, [string]$kind) {
    if ([string]::IsNullOrWhiteSpace($path)) { throw 'Empty filesystem path' }
    $path = [Environment]::ExpandEnvironmentVariables($path)
    if (-not (Test-Path -LiteralPath $path -PathType $kind)) {
        throw "Expected existing $kind path: [$path]"
    }
    $buffer = [System.Text.StringBuilder]::new(32768)
    $length = [WanxiangPathCheck]::GetLongPathName($path, $buffer, [uint32]$buffer.Capacity)
    if ($length -eq 0 -or $length -ge $buffer.Capacity) {
        throw "Cannot normalize filesystem path: [$path]"
    }
    return [System.IO.Path]::GetFullPath($buffer.ToString()).TrimEnd('\')
}
function Assert-SamePath([string]$actual, [string]$expected, [string]$kind, [string]$name) {
    $actualPath = Get-ExistingLongPath $actual $kind
    $expectedPath = Get-ExistingLongPath $expected $kind
    if (-not [StringComparer]::OrdinalIgnoreCase.Equals($actualPath, $expectedPath)) {
        throw "$name mismatch: actual=[$actual] ($actualPath); expected=[$expected] ($expectedPath)"
    }
}
function Check-InstallRoot {
    $registered = Get-ItemProperty -LiteralPath $reg
    Write-Host "Registered installation: InstallDir=[$($registered.InstallDir)]; WanxiangRoot=[$($registered.WanxiangRoot)]; expected=[$root]"
    Assert-SamePath $registered.InstallDir $root Container 'InstallDir'
    Assert-SamePath $registered.WanxiangRoot $root Container 'WanxiangRoot'
}
function Check-StartMenu {
    $links = @(Get-ChildItem -LiteralPath $startMenu -File -Filter '*.lnk')
    if ($links.Count -ne 1 -or $links[0].Name -ne '输入法设置.lnk') {
        throw "Unexpected Wanxiang Start menu shortcuts: $($links.Name -join ', ')"
    }
    # WScript.Shell returned empty properties for a valid Unicode .lnk on
    # the hosted runner. Load the file with IShellLinkW/IPersistFile instead.
    & $ShortcutVerifier $settingsLink $root
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Settings shortcut bytes (base64): $([Convert]::ToBase64String([IO.File]::ReadAllBytes($settingsLink)))"
        throw "Native settings shortcut verification failed: exit code $LASTEXITCODE"
    }
}
function Wait-SettingsWindow($process) {
    $deadline = [DateTime]::UtcNow.AddSeconds(45)
    while ([DateTime]::UtcNow -lt $deadline) {
        if ($process.HasExited) { throw 'Settings process exited before opening its window' }
        $candidate = [WanxiangPathCheck]::FindSettingsWindow()
        if ($candidate -ne [IntPtr]::Zero) {
            [uint32]$owner = 0
            [void][WanxiangPathCheck]::GetWindowThreadProcessId($candidate, [ref]$owner)
            if ($owner -eq $process.Id) { return $candidate }
        }
        Start-Sleep -Milliseconds 100
    }
    throw 'Settings window did not open'
}
function Wait-GuideControl($process, [IntPtr]$window, [string]$type, $text, [int]$seconds = 30) {
    $deadline = [DateTime]::UtcNow.AddSeconds($seconds)
    while ([DateTime]::UtcNow -lt $deadline) {
        if ($process.HasExited) { throw "Settings exited before showing [$text]" }
        $control = [WanxiangPathCheck]::FindControl($window, $type, $text)
        if ($control -ne [IntPtr]::Zero) { return $control }
        Start-Sleep -Milliseconds 100
    }
    throw "Settings control did not appear: [$type] [$text]"
}
function Click-GuideButton($process, [IntPtr]$window, [string]$name, [int]$seconds = 30) {
    $button = Wait-GuideControl $process $window 'Button' $name $seconds
    if (-not [WanxiangPathCheck]::PostMessage($button, 0x00F5, [UIntPtr]::Zero, [IntPtr]::Zero)) {
        throw "Cannot click settings button [$name]"
    }
    Write-Host "Clicked wizard button [$name]"
}
function Check-FirstRunWizard {
    $exe = Join-Path $root 'WanxiangDeployer.exe'
    $settingsReg = 'HKCU:\Software\Wanxiang\IME'
    $settings = Start-Process -FilePath $exe -ArgumentList '/install' -PassThru
    try {
        $window = Wait-SettingsWindow $settings
        [void](Wait-GuideControl $settings $window 'Static' '准备输入方案')
        [void](Wait-GuideControl $settings $window 'Button' '下一步' 300)
        [void](Wait-ServiceReady)
        Click-GuideButton $settings $window '下一步'
        [void](Wait-GuideControl $settings $window 'Static' '选择候选窗口主题' 300)
        if (-not (Test-Path (Join-Path $build '.wanxiang-deployed'))) {
            throw 'Guide entered theme selection before deployment completed'
        }
        # The completion value must be absent until the user clicks Finish.
        # Get-ItemPropertyValue throws if the named value does not exist,
        # even with SilentlyContinue. Inspect the key's value names instead.
        if ((Test-Path -LiteralPath $settingsReg) -and
            ((Get-Item -LiteralPath $settingsReg).GetValueNames() -contains 'SettingsOnboardingGeneration')) {
            throw 'Deployment alone incorrectly marked onboarding completed'
        }
        Click-GuideButton $settings $window '下一步'
        [void](Wait-GuideControl $settings $window 'Static' '设置输入方式')
        [void](Wait-GuideControl $settings $window 'Static' '候选数量')
        [void](Wait-GuideControl $settings $window 'ComboBox' $null)
        # The same card must retain an explicit affordance in both states.
        Click-GuideButton $settings $window '收起设置'
        [void](Wait-GuideControl $settings $window 'Button' '更多设置')
        Click-GuideButton $settings $window '更多设置'
        [void](Wait-GuideControl $settings $window 'Button' '收起设置')
        [void](Wait-GuideControl $settings $window 'ComboBox' $null)
        Click-GuideButton $settings $window '完成'
        [void](Wait-GuideControl $settings $window 'Button' '输入方案')
        [void](Wait-GuideControl $settings $window 'Static' '输入方案')
        if ($settings.HasExited -or $window -ne [WanxiangPathCheck]::FindSettingsWindow()) {
            throw 'Completing the wizard did not retain the same settings window'
        }
        $generation = Get-ItemPropertyValue -LiteralPath $settingsReg -Name 'SettingsOnboardingGeneration'
        if ($generation -ne (Get-Item -LiteralPath (Join-Path $root 'wanxiang-deployment.marker')).LastWriteTimeUtc.ToFileTimeUtc()) {
            throw 'Wizard did not record the completed installation generation'
        }
        if (-not [WanxiangPathCheck]::PostMessage($window, 0x0010, [UIntPtr]::Zero, [IntPtr]::Zero) -or
            -not $settings.WaitForExit(5000)) { throw 'Completed settings window did not close normally' }
        Write-Host 'Verified guide: deploy, theme, input type, completion in the same settings window.'
    } finally {
        if (-not $settings.HasExited) { Stop-Process -Id $settings.Id -Force -ErrorAction SilentlyContinue }
        $settings.Dispose()
    }
}
function Read-TestSyncId([string]$config) {
    $yaml = Get-Content -LiteralPath $config -Raw
    $match = [regex]::Match($yaml, '(?m)^installation_id:[ \t]*["'']?([A-Za-z0-9_-]+)["'']?[ \t]*\r?$')
    if (-not $match.Success) { throw 'Cannot read the CI installation ID' }
    return $match.Groups[1].Value
}
function Wait-TestSyncId([string]$config, [string]$id, [string]$markerPath) {
    $deadline = [DateTime]::UtcNow.AddSeconds(90)
    do {
        $active = $null
        $held = [Threading.Mutex]::TryOpenExisting('WanxiangMaintenanceOperationMutex', [ref]$active)
        if ($held) { $active.Dispose() }
        if (-not $held -and (Read-TestSyncId $config) -eq $id -and
            (Test-Path -LiteralPath $markerPath)) { return }
        Start-Sleep -Milliseconds 100
    } while ([DateTime]::UtcNow -lt $deadline)
    throw "Sync ID transaction did not complete: $id"
}
# Explicit regex escapes, not embedded control characters: Git for Windows
# can change literal line endings inside a quoted multiline PowerShell string.
# Parse exactly one owner field and preserve the original TSV line endings.
function Get-TestSnapshotOwner([string]$contents, [string]$name) {
    $headers = [regex]::Matches($contents, '(?m)^#@/user_id\t([^\r\n]*)\r?$')
    if ($headers.Count -ne 1 -or $headers[0].Groups[1].Value -cnotmatch '^[^\t\r\n]+$') {
        throw "Invalid snapshot owner header: [$name]; matching headers=$($headers.Count)"
    }
    return $headers[0].Groups[1]
}
function Assert-TestSnapshotOwner([string]$contents, [string]$expected, [string]$name) {
    $owner = Get-TestSnapshotOwner $contents $name
    if ($owner.Value -cne $expected) {
        throw "Snapshot owner mismatch: [$name]; expected=[$expected]; actual=[$($owner.Value)]"
    }
}
function Set-TestSnapshotOwner([string]$contents, [string]$owner, [string]$name) {
    $field = Get-TestSnapshotOwner $contents $name
    return $contents.Remove($field.Index, $field.Length).Insert($field.Index, $owner)
}
function Check-SnapshotOwnerAssertions {
    foreach ($eol in @("`n", "`r`n")) {
        $snapshot = @("#@/db_type`tuserdb", "#@/user_id`tci-old", "#@/record_count`t1",
                     "ce shi`t测试`t1`t0`t0`t0`t0", '') -join $eol
        Assert-TestSnapshotOwner $snapshot 'ci-old' 'fixture'
        $expected = $snapshot.Replace("#@/user_id`tci-old", "#@/user_id`tci-new")
        $actual = Set-TestSnapshotOwner $snapshot 'ci-new' 'fixture'
        if ($actual -cne $expected) { throw 'Snapshot owner assertion changed line endings or records' }
        Assert-TestSnapshotOwner $actual 'ci-new' 'fixture'
        foreach ($invalid in @($snapshot.Replace("#@/user_id`tci-old", '# missing'),
                               ($snapshot + "#@/user_id`tduplicate" + $eol))) {
            $rejected = $false
            try { [void](Get-TestSnapshotOwner $invalid 'invalid fixture') }
            catch { $rejected = $true }
            if (-not $rejected) { throw 'Missing or duplicate snapshot owner was accepted' }
        }
        $rejected = $false
        try { Assert-TestSnapshotOwner $snapshot 'wrong-id' 'invalid fixture' }
        catch { $rejected = $true }
        if (-not $rejected) { throw 'Incorrect snapshot owner was accepted' }
    }
    Write-Host 'Verified strict TSV owner assertions with LF and CRLF, preservation and invalid headers.'
}
function Check-SyncIdRename([ref]$settingsRef, [ref]$windowRef) {
    $settings = $settingsRef.Value
    $window = $windowRef.Value
    $config = Join-Path $env:APPDATA 'wanxiang-ime/installation.yaml'
    $syncRoot = Join-Path $env:APPDATA 'wanxiang-ime/sync'
    $old = Read-TestSyncId $config
    $new = 'ci-device-' + [guid]::NewGuid().ToString('N')
    $from = Join-Path $syncRoot $old
    $to = Join-Path $syncRoot $new
    $marker = 'wanxiang-ci-rename-sentinel.txt'
    $stats = Join-Path (Split-Path $config -Parent) 'stats.userdb'
    if (-not (Test-Path -LiteralPath $stats -PathType Container)) {
        throw 'Missing statistics database after real input'
    }
    if (Test-Path -LiteralPath (Join-Path $from 'stats.userdb.tsv')) {
        throw 'Statistics database unexpectedly included in native dictionary sync'
    }
    $snapshots = @{}
    foreach ($file in @(Get-ChildItem -LiteralPath $from -File -Filter '*.userdb.tsv')) {
        $contents = [IO.File]::ReadAllText($file.FullName)
        Assert-TestSnapshotOwner $contents $old $file.Name
        $snapshots[$file.Name] = $contents
    }
    if ($snapshots.Count -lt 1) { throw 'No real synced user dictionary to test owner migration' }
    $exportName = @($snapshots.Keys)[0]
    $dictName = $exportName.Substring(0, $exportName.Length - '.userdb.tsv'.Length)
    $scratch = Join-Path $env:RUNNER_TEMP ('sync-id-export-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $scratch | Out-Null
    $syncLine = [regex]::Match((Get-Content -LiteralPath $config -Raw), '(?m)^sync_dir:.*$').Value
    if (-not $syncLine) { throw 'Cannot read configured sync directory' }
    $token = [guid]::NewGuid().ToString('N')
    New-Item -ItemType Directory -Path $from -Force | Out-Null
    New-Item -ItemType Directory -Path $to | Out-Null
    Set-Content -LiteralPath (Join-Path $from $marker) -Value $token
    Set-Content -LiteralPath (Join-Path $to $marker) -Value 'other device'
    try {
        $edit = Wait-GuideControl $settings $window 'Edit' $old
        if (-not [WanxiangPathCheck]::SetControlText($edit, $new)) { throw 'Could not edit sync ID' }
        Click-GuideButton $settings $window '修改同步 ID'
        [void](Wait-GuideControl $settings $window 'Edit' $old)
        if ((Read-TestSyncId $config) -ne $old -or
            (Get-Content -LiteralPath (Join-Path $from $marker) -Raw).Trim() -ne $token -or
            (Get-Content -LiteralPath (Join-Path $to $marker) -Raw).Trim() -ne 'other device') {
            throw 'Sync ID collision modified existing data'
        }
        Remove-Item -LiteralPath (Join-Path $to $marker)
        Remove-Item -LiteralPath $to
        $edit = Wait-GuideControl $settings $window 'Edit' $old
        if (-not [WanxiangPathCheck]::SetControlText($edit, $new)) { throw 'Could not edit sync ID' }
        Click-GuideButton $settings $window '修改同步 ID'
        Wait-TestSyncId $config $new (Join-Path $to $marker)
        if ((Test-Path -LiteralPath $from) -or
            (Get-Content -LiteralPath (Join-Path $to $marker) -Raw).Trim() -ne $token) {
            throw 'Original device directory was not renamed with its contents'
        }
        if ([regex]::Match((Get-Content -LiteralPath $config -Raw), '(?m)^sync_dir:.*$').Value -ne $syncLine) {
            throw 'Renaming the device ID unexpectedly changed sync_dir'
        }
        foreach ($name in $snapshots.Keys) {
            $expected = Set-TestSnapshotOwner $snapshots[$name] $new $name
            if ([IO.File]::ReadAllText((Join-Path $to $name)) -cne $expected) {
                throw "Renamed snapshot changed more than its owner: $name"
            }
        }
        [void](Wait-ServiceReady)
        # Only ordinary native synchronization updates the local DB owner.
        # The rename itself must not try to back up the raw statistics DB.
        if (-not [WanxiangPathCheck]::PostMessage($window, 0x0010, [UIntPtr]::Zero, [IntPtr]::Zero) -or
            -not $settings.WaitForExit(5000)) { throw 'Settings did not close for native DB verification' }
        $exported = Join-Path $scratch $exportName
        $exe = Join-Path $root 'WanxiangDeployer.exe'
        Run-Silent $exe ('/dict export "' + $dictName + '" "' + $exported + '"')
        Assert-TestSnapshotOwner ([IO.File]::ReadAllText($exported)) $old "local export before sync: $exportName"
        Run-Silent $exe '/sync'
        Run-Silent $exe ('/dict export "' + $dictName + '" "' + $exported + '"')
        Assert-TestSnapshotOwner ([IO.File]::ReadAllText($exported)) $new "local export after sync: $exportName"
        if (-not (Test-Path -LiteralPath $stats -PathType Container) -or
            (Test-Path -LiteralPath (Join-Path $to 'stats.userdb.tsv'))) {
            throw 'Statistics database was removed or exported during ID change'
        }
        # Ordinary sync may refresh records. The reverse rename must preserve
        # these newly synchronized contents except for the owner.
        $syncedSnapshots = @{}
        foreach ($file in @(Get-ChildItem -LiteralPath $to -File -Filter '*.userdb.tsv')) {
            $contents = [IO.File]::ReadAllText($file.FullName)
            Assert-TestSnapshotOwner $contents $new $file.Name
            $syncedSnapshots[$file.Name] = Set-TestSnapshotOwner $contents $old $file.Name
        }
        $replacement = Start-Process -FilePath $exe -ArgumentList '/dict' -PassThru
        $settingsRef.Value = $replacement
        $settings.Dispose()
        $settings = $replacement
        $window = Wait-SettingsWindow $settings
        $windowRef.Value = $window
        $edit = Wait-GuideControl $settings $window 'Edit' $new
        if (-not [WanxiangPathCheck]::SetControlText($edit, $old)) { throw 'Could not restore test sync ID' }
        Click-GuideButton $settings $window '修改同步 ID'
        Wait-TestSyncId $config $old (Join-Path $from $marker)
        if ((Test-Path -LiteralPath $to) -or
            (Get-Content -LiteralPath (Join-Path $from $marker) -Raw).Trim() -ne $token) {
            throw 'Reverse sync ID rename did not retain the original contents'
        }
        [void](Wait-ServiceReady)
        [void](Wait-GuideControl $settings $window 'Edit' $old)
        foreach ($name in $syncedSnapshots.Keys) {
            if ([IO.File]::ReadAllText((Join-Path $from $name)) -cne $syncedSnapshots[$name]) {
                throw "Reversing the ID changed more than the synchronized snapshot owner: $name"
            }
        }
        Write-Host 'Verified sync ID, TSV headers, deferred native owner update, statistics isolation, collision refusal and input recovery.'
    } finally {
        Remove-Item -LiteralPath (Join-Path $from $marker),(Join-Path $to $marker) -Force -ErrorAction SilentlyContinue
        Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
    }
}
function Wait-UserDictionaryItem($settings, [IntPtr]$window, [string]$name, [bool]$present) {
    $deadline = [DateTime]::UtcNow.AddSeconds(15)
    do {
        if ($settings.HasExited) { throw 'Settings exited during UserDB discovery' }
        $combo = [WanxiangPathCheck]::FindControl($window, 'ComboBox', $null)
        if ([WanxiangPathCheck]::ComboContains($combo, $name) -eq $present) { return }
        Start-Sleep -Milliseconds 100
    } while ([DateTime]::UtcNow -lt $deadline)
    throw "Local UserDB discovery did not update: $name (expected present=$present)"
}
function Check-LiveUserDictionaryDiscovery($settings, [IntPtr]$window) {
    $user = Join-Path $env:APPDATA 'wanxiang-ime'
    $service = Wait-ServiceReady
    foreach ($db in @(Get-ChildItem -LiteralPath $user -Directory -Filter '*.userdb' |
            Where-Object { $_.Name -cmatch '^[^.].*\.userdb$' -and
                -not ($_.Attributes -band [IO.FileAttributes]::ReparsePoint) })) {
        Wait-UserDictionaryItem $settings $window ($db.Name.Substring(0, $db.Name.Length - 7)) $true
    }
    # A newly discovered directory must appear while this page stays open.
    # Its exclusive file handle proves the UI does not read DB contents.
    $name = '词典-ci-' + [guid]::NewGuid().ToString('N')
    $directory = Join-Path $user ($name + '.userdb')
    New-Item -ItemType Directory -Path $directory | Out-Null
    $lock = $null
    try {
        $lock = [IO.File]::Open((Join-Path $directory 'LOCK'), [IO.FileMode]::CreateNew,
            [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
        Wait-UserDictionaryItem $settings $window $name $true
        $listing = Join-Path $env:RUNNER_TEMP 'wanxiang-dictionaries.log'
        $cli = Start-Process -FilePath (Join-Path $root 'WanxiangDeployer.exe') -ArgumentList '/dict list' -RedirectStandardOutput $listing -PassThru -Wait
        if ($cli.ExitCode -ne 0 -or [IO.File]::ReadAllLines($listing) -cnotcontains $name) {
            throw 'CLI could not list the locked database while settings was open'
        }
        if ((Wait-ServiceReady) -ne $service) { throw 'Discovery restarted the input service' }
    } finally {
        if ($lock) { $lock.Dispose() }
        Remove-Item -LiteralPath $directory -Recurse -Force
    }
    Wait-UserDictionaryItem $settings $window $name $false
    Write-Host 'Verified live local UserDB discovery without synchronization or engine restart.'
}
function Check-UserDictionarySnapshots {
    $exe = Join-Path $root 'WanxiangDeployer.exe'
    $owner = Wait-ServiceReady
    $user = Split-Path $build -Parent
    $lastBuild = [regex]::Match((Get-Content -LiteralPath (Join-Path $user 'user.yaml') -Raw),
        '(?m)^[ \t]*last_build_time:[^\r\n]+').Value
    if (-not $lastBuild) { throw 'Missing native workspace build timestamp' }
    # Make the user directory newer than the last deployment. Sync must
    # resume the service without running the implicit modification check.
    Start-Sleep -Milliseconds 1200
    [IO.Directory]::SetLastWriteTimeUtc($user, [DateTime]::UtcNow)
    Run-Silent $exe '/sync'
    $device = Read-TestSyncId (Join-Path $user 'installation.yaml')
    $folder = Join-Path (Join-Path $user 'sync') $device
    # Use a real, schema-referenced DB chosen by the pinned engine.
    $snapshot = Get-ChildItem -LiteralPath $folder -File -Filter '*.userdb.tsv' | Select-Object -First 1
    if (-not $snapshot) { throw 'Sync produced no EVO UserDB snapshot after a live input session' }
    $name = $snapshot.Name.Substring(0, $snapshot.Name.Length - '.userdb.tsv'.Length)
    $scratch = Join-Path $env:RUNNER_TEMP ('用户词典 ' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $scratch | Out-Null
    try {
        $output = Join-Path $scratch 'backup.log'
        $backup = Start-Process -FilePath $exe -ArgumentList ('/dict backup "' + $name + '"') -RedirectStandardOutput $output -PassThru -Wait
        if ($backup.ExitCode -ne 0 -or [IO.File]::ReadAllText($output).Trim() -ne $snapshot.FullName) {
            throw 'Backup failed or reported the wrong TSV path'
        }
        $file = Join-Path $scratch $snapshot.Name
        Run-Silent $exe ('/dict export "' + $name + '" "' + $file + '"')
        if (-not (Select-String -LiteralPath $file -Pattern '^#@/record_count\t[0-9]+$' -Quiet)) {
            throw 'Export did not contain an EVO snapshot header'
        }
        Run-Silent $exe ('/dict import "' + $name + '" "' + $file + '"')
        Run-Silent $exe ('/dict restore "' + $snapshot.FullName + '"')
        if ((Wait-ServiceReady) -ne $owner) { throw 'UserDB operation replaced the service process' }
        # An export failure must leave the previous snapshot intact.
        $hash = (Get-FileHash -LiteralPath $file).Hash
        $locked = [IO.File]::Open($file, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::None)
        try {
            $failed = Start-Process -FilePath $exe -ArgumentList ('/dict export "' + $name + '" "' + $file + '"') -PassThru -Wait
            if ($failed.ExitCode -eq 0) { throw 'Export unexpectedly replaced a locked snapshot' }
        } finally { $locked.Dispose() }
        if ((Get-FileHash -LiteralPath $file).Hash -ne $hash -or (Wait-ServiceReady) -ne $owner) {
            throw 'Failed export damaged the old snapshot or stranded input'
        }
        # Same filename, invalid contents. Exercise recovery after native failure.
        [IO.File]::WriteAllText($file, 'invalid snapshot')
        $failed = Start-Process -FilePath $exe -ArgumentList ('/dict import "' + $name + '" "' + $file + '"') -PassThru -Wait
        if ($failed.ExitCode -eq 0 -or (Wait-ServiceReady) -ne $owner) {
            throw 'Invalid import succeeded or input service was not restored'
        }
        $afterBuild = [regex]::Match((Get-Content -LiteralPath (Join-Path $user 'user.yaml') -Raw),
            '(?m)^[ \t]*last_build_time:[^\r\n]+').Value
        if ($afterBuild -ne $lastBuild) { throw 'UserDB maintenance unexpectedly redeployed the workspace' }
        Write-Host 'Verified EVO UserDB sync, backup, export, import, restore and failure recovery without redeployment.'
    } finally {
        Remove-Item -LiteralPath $scratch -Recurse -Force
    }
}
# A full deployment invalidates its old success stamp BEFORE compilation.
# Absence is therefore normal while the engine is stopped or rebuilding.
# Wait for a new stamp AND the release of the operation gate (which covers
# native service resumption), rather than mistaking a transient absence for
# a test failure or successful compilation for completed activation.
function Test-DeploymentCompleteAfter([string]$stamp, [DateTime]$before) {
    # FileInfo.Exists loads and caches the file metadata in one snapshot.
    # Get-Item can raise a different provider exception when deployment
    # removes the stamp between the provider's lookup and metadata read.
    # A missing (or not yet readable) stamp means "still pending".
    $current = [IO.FileInfo]::new($stamp)
    if (-not $current.Exists -or $current.LastWriteTimeUtc -le $before) { return $false }
    $active = $null
    if ([Threading.Mutex]::TryOpenExisting('WanxiangMaintenanceOperationMutex', [ref]$active)) {
        $active.Dispose()
        return $false
    }
    return $true
}
function Check-DeploymentCompletionPolling {
    $fixture = Join-Path $env:RUNNER_TEMP ("wanxiang-stamp-" + [guid]::NewGuid().ToString("N"))
    $before = [DateTime]::UtcNow.AddSeconds(-10)
    try {
        if (Test-DeploymentCompleteAfter $fixture $before) {
            throw 'Missing deployment stamp was treated as completion'
        }
        Set-Content -LiteralPath $fixture -Value 'CI fixture'
        [IO.File]::SetLastWriteTimeUtc($fixture, $before)
        if (Test-DeploymentCompleteAfter $fixture $before) {
            throw 'Old deployment stamp was treated as completion'
        }
        $gate = [Threading.Mutex]::new($true, 'WanxiangMaintenanceOperationMutex')
        try {
            # Model an actual redeployment: the existing stamp is removed
            # during compilation, then replaced before the gate is released.
            Remove-Item -LiteralPath $fixture -Force
            if (Test-DeploymentCompleteAfter $fixture $before) {
                throw 'Invalidated deployment stamp was treated as completion'
            }
            Set-Content -LiteralPath $fixture -Value 'CI rebuilt fixture'
            [IO.File]::SetLastWriteTimeUtc($fixture, $before.AddSeconds(1))
            if (Test-DeploymentCompleteAfter $fixture $before) {
                throw 'Fresh stamp was treated as completion before service resumption'
            }
        } finally {
            $gate.ReleaseMutex()
            $gate.Dispose()
        }
        if (-not (Test-DeploymentCompleteAfter $fixture $before)) {
            throw 'Fresh deployment stamp was not recognized after maintenance'
        }
        # Subsequent invalidation must not reuse cached metadata.
        Remove-Item -LiteralPath $fixture -Force
        if (Test-DeploymentCompleteAfter $fixture $before) {
            throw 'Removed deployment stamp was treated as completion'
        }
        Write-Host 'Verified deployment polling: missing, old, invalidated, rebuilt and complete stamps.'
    } finally {
        Remove-Item -LiteralPath $fixture -Force -ErrorAction SilentlyContinue
    }
}
function Check-ResourceManagement {
    $exe = Join-Path $root 'WanxiangDeployer.exe'
    $settings = Start-Process -FilePath $exe -PassThru
    try {
        $window = Wait-SettingsWindow $settings
        Click-GuideButton $settings $window '词库管理'
        # Opening the group immediately opens resource imports, not a
        # second landing page. The children must be native sidebar buttons.
        [void](Wait-GuideControl $settings $window 'Static' '词库导入')
        [void](Wait-GuideControl $settings $window 'Button' '资源库')
        [void](Wait-GuideControl $settings $window 'ComboBox' $null)
        [void](Wait-GuideControl $settings $window 'Button' '导入文件')
        [void](Wait-GuideControl $settings $window 'Button' '词库导入')
        Click-GuideButton $settings $window '用户词管理'
        [void](Wait-GuideControl $settings $window 'Static' '用户词管理')
        [void](Wait-GuideControl $settings $window 'Button' '恢复')
        [void](Wait-GuideControl $settings $window 'Button' '同步')
        [void](Wait-GuideControl $settings $window 'Static' '同步目录')
        [void](Wait-GuideControl $settings $window 'Button' '更改路径')
        [void](Wait-GuideControl $settings $window 'Button' '打开同步目录')
        [void](Wait-GuideControl $settings $window 'Static' '同步 ID')
        [void](Wait-GuideControl $settings $window 'Button' '修改同步 ID')
        Check-LiveUserDictionaryDiscovery $settings $window
        Check-SyncIdRename ([ref]$settings) ([ref]$window)
        if ([WanxiangPathCheck]::FindControl($window, 'Button', '打开用户文件夹') -ne [IntPtr]::Zero) {
            throw 'Duplicate user folder action remains in user dictionary management'
        }
        Click-GuideButton $settings $window '词库管理'
        $deadline = [DateTime]::UtcNow.AddSeconds(10)
        while ([WanxiangPathCheck]::FindControl($window, 'Button', '词库导入') -ne [IntPtr]::Zero -and
               [DateTime]::UtcNow -lt $deadline) { Start-Sleep -Milliseconds 50 }
        if ([WanxiangPathCheck]::FindControl($window, 'Button', '词库导入') -ne [IntPtr]::Zero -or
            [WanxiangPathCheck]::FindControl($window, 'Button', '用户词管理') -ne [IntPtr]::Zero) {
            throw 'Dictionary navigation did not collapse'
        }
        [void](Wait-GuideControl $settings $window 'Static' '用户词管理')
        Click-GuideButton $settings $window '词库管理'
        [void](Wait-GuideControl $settings $window 'Button' '词库导入')
        [void](Wait-GuideControl $settings $window 'Static' '用户词管理')
        Click-GuideButton $settings $window '主题'
        [void](Wait-GuideControl $settings $window 'Static' '配色')
        [void](Wait-GuideControl $settings $window 'Button' '词库导入')
        Click-GuideButton $settings $window '词库导入'
        [void](Wait-GuideControl $settings $window 'Static' '词库导入')
        # This instance was reopened for the native DB check, so the first
        # resource catalog read is asynchronous. Do not wait for its controls
        # to become enabled or retry the shortcut: a single request must
        # navigate to user dictionaries even if it arrives during the read.
        Run-Silent $exe '/dict'
        [void](Wait-GuideControl $settings $window 'Static' '用户词管理')
        if ($settings.HasExited -or $window -ne [WanxiangPathCheck]::FindSettingsWindow()) {
            throw 'User dictionary shortcut did not activate the existing settings window'
        }
        # The actual Apply button stays in its native footer slot on pages
        # which use their own actions. No fake button or hidden spacer.
        $apply = [WanxiangPathCheck]::FindVisibleControl($window, 'Button', '应用', $false)
        if ($apply -eq [IntPtr]::Zero -or [WanxiangPathCheck]::IsWindowEnabled($apply)) {
            throw 'Dictionary page lacks a visible disabled Apply button'
        }
        foreach ($page in @('应用偏好', '万象更新', '关于', '数据管理')) {
            Click-GuideButton $settings $window $page
            $heading = if ($page -eq '关于') { '万象输入法' } else { $page }
            [void](Wait-GuideControl $settings $window 'Static' $heading)
            $current = [WanxiangPathCheck]::FindVisibleControl($window, 'Button', '应用', $false)
            if ($current -ne $apply -or [WanxiangPathCheck]::IsWindowEnabled($current)) {
                throw "Apply slot moved, disappeared or became enabled on [$page]"
            }
            [void](Wait-GuideControl $settings $window 'Button' '部署')
            if ($page -eq '应用偏好') {
                [void](Wait-GuideControl $settings $window 'Static' '1. 选择应用窗口')
                [void](Wait-GuideControl $settings $window 'Static' '2. 设置窗口内的输入行为')
                [void](Wait-GuideControl $settings $window 'Static' '请先选择应用')
                $list = Wait-GuideControl $settings $window 'ListBox' $null
                $deadline = [DateTime]::UtcNow.AddSeconds(30)
                # Saved rules can already populate the list before the
                # asynchronous scan finishes. Wait for a real running EXE.
                while ([WanxiangPathCheck]::ListItemIndex($list, 'WanxiangServer.exe', $false) -lt 0 -and
                       [DateTime]::UtcNow -lt $deadline) {
                    Start-Sleep -Milliseconds 100
                }
                if ([WanxiangPathCheck]::ListItemIndex($list, 'WanxiangServer.exe', $false) -lt 0) {
                    throw 'Application discovery did not find the running input service'
                }
                if ([WanxiangPathCheck]::ListSelection($list) -ne -1) {
                    throw 'Application discovery selected a program without user action'
                }
                $pairs = @(@('中文','英文'), @('中标','英标'), @('全角','半角'))
                foreach ($pair in $pairs) {
                    $combo = [WanxiangPathCheck]::FindComboWith($window, $pair[0], $false)
                    if ($combo -eq [IntPtr]::Zero -or [WanxiangPathCheck]::IsWindowEnabled($combo) -or
                        [WanxiangPathCheck]::ComboItemIndex($combo, '不单独设置') -ne 0 -or
                        [WanxiangPathCheck]::ComboItemIndex($combo, $pair[0]) -ne 1 -or
                        [WanxiangPathCheck]::ComboItemIndex($combo, $pair[1]) -ne 2) {
                        throw "Missing, enabled before selection or wrong preference option order: $($pair -join '/')"
                    }
                }
                $edits = @([WanxiangPathCheck]::FindEdits($window))
                if ($edits.Count -ne 1) { throw 'Only the application search may be enabled before selection' }
                $search = $edits[0]
                # The running input service is a known discovered EXE on this CI
                # runner. Searching alone must not choose it for the user.
                if (-not [WanxiangPathCheck]::SetControlText($search, 'WanxiangServer.exe')) {
                    throw 'Cannot search for a known running application'
                }
                if ([WanxiangPathCheck]::ListCount($list) -ne 1 -or
                    [WanxiangPathCheck]::ListItemIndex($list, 'WanxiangServer.exe', $false) -ne 0 -or
                    [WanxiangPathCheck]::ListSelection($list) -ne -1 -or
                    [WanxiangPathCheck]::FindComboWith($window, '中文') -ne [IntPtr]::Zero) {
                    throw 'Application search did not filter to the known EXE, or selected it automatically'
                }
                if (-not [WanxiangPathCheck]::SelectListItem($list, 0)) {
                    throw 'Cannot explicitly select the discovered application'
                }
                $deadline = [DateTime]::UtcNow.AddSeconds(10)
                while ([WanxiangPathCheck]::FindComboWith($window, '中文') -eq [IntPtr]::Zero -and
                       [DateTime]::UtcNow -lt $deadline) { Start-Sleep -Milliseconds 50 }
                foreach ($pair in $pairs) {
                    $combo = [WanxiangPathCheck]::FindComboWith($window, $pair[0])
                    if ($combo -eq [IntPtr]::Zero) {
                        throw "Preference editor did not enable after explicit selection: $($pair -join '/')"
                    }
                }
                if ([WanxiangPathCheck]::IsWindowEnabled($apply)) { throw 'Selecting an application dirtied the draft' }
                $edits = @([WanxiangPathCheck]::FindEdits($window))
                if ($edits.Count -ne 2) { throw 'Custom option editor not enabled after selecting an application' }
                $entry = $edits[1]
                foreach ($key in @('ci_preference_one', 'ci_preference_two')) {
                    if (-not [WanxiangPathCheck]::SetControlText($entry, $key)) { throw 'Cannot enter custom option' }
                    Click-GuideButton $settings $window '添加'
                    $deadline = [DateTime]::UtcNow.AddSeconds(10)
                    while (-not [WanxiangPathCheck]::ListContains($window, "$key  ·  开启") -and
                           [DateTime]::UtcNow -lt $deadline) { Start-Sleep -Milliseconds 50 }
                    if (-not [WanxiangPathCheck]::ListContains($window, "$key  ·  开启")) {
                        throw "Custom option not added: $key"
                    }
                }
                if (-not [WanxiangPathCheck]::ListContains($window, 'ci_preference_one  ·  开启')) {
                    throw 'Adding a second option overwrote the first'
                }
                [void](Wait-GuideControl $settings $window 'Button' '应用')
                # Reopen the first rule in the editor and explicitly update it.
                [void][WanxiangPathCheck]::SetControlText($entry, 'ci_preference_one')
                $state = @([WanxiangPathCheck]::FindCombosWith($window, '开启') | Where-Object {
                    [WanxiangPathCheck]::ComboItemIndex($_, '开启') -eq 0 -and
                    [WanxiangPathCheck]::ComboItemIndex($_, '关闭') -eq 1
                })
                if ($state.Count -ne 1 -or -not [WanxiangPathCheck]::SelectCombo($state[0], 1)) {
                    throw 'Custom state selector missing'
                }
                Click-GuideButton $settings $window '更新'
                $deadline = [DateTime]::UtcNow.AddSeconds(10)
                while (-not [WanxiangPathCheck]::ListContains($window, 'ci_preference_one  ·  关闭') -and
                       [DateTime]::UtcNow -lt $deadline) { Start-Sleep -Milliseconds 50 }
                if (-not [WanxiangPathCheck]::ListContains($window, 'ci_preference_one  ·  关闭') -or
                    -not [WanxiangPathCheck]::ListContains($window, 'ci_preference_two  ·  开启')) {
                    throw 'Updating one custom option changed another'
                }
                foreach ($key in @('ci_preference_one', 'ci_preference_two')) {
                    [void][WanxiangPathCheck]::SetControlText($entry, $key)
                    Click-GuideButton $settings $window '删除'
                    $deadline = [DateTime]::UtcNow.AddSeconds(10)
                    while ([WanxiangPathCheck]::ControlText($entry) -eq $key -and
                           [DateTime]::UtcNow -lt $deadline) { Start-Sleep -Milliseconds 50 }
                }
                if ([WanxiangPathCheck]::IsWindowEnabled($apply)) {
                    throw 'Removing both staged options did not restore the clean draft'
                }
                # A search that excludes the selected target clears selection;
                # clearing the search must not silently select the first result.
                if (-not [WanxiangPathCheck]::SetControlText($search, ('missing-app-' + [guid]::NewGuid().ToString('N'))) -or
                    [WanxiangPathCheck]::ListCount($list) -ne 0 -or
                    [WanxiangPathCheck]::ListSelection($list) -ne -1 -or
                    [WanxiangPathCheck]::FindComboWith($window, '中文') -ne [IntPtr]::Zero) {
                    throw 'Filtering out the selected application did not disable its editor'
                }
                [void](Wait-GuideControl $settings $window 'Static' '未找到匹配的应用')
                if (-not [WanxiangPathCheck]::SetControlText($search, '') -or
                    [WanxiangPathCheck]::ListCount($list) -le 0 -or
                    [WanxiangPathCheck]::ListSelection($list) -ne -1 -or
                    [WanxiangPathCheck]::FindComboWith($window, '中文') -ne [IntPtr]::Zero -or
                    [WanxiangPathCheck]::IsWindowEnabled($apply)) {
                    throw 'Clearing search silently selected another application or changed the draft'
                }
                Write-Host 'Verified two-step application selection, disabled unselected editor, search, friendly option order and independent custom option rows.'
            }
        }
        [void](Wait-GuideControl $settings $window 'Button' '更改目录')
        if ([WanxiangPathCheck]::FindControl($window, 'Button', '强制刷新输入法') -ne [IntPtr]::Zero) {
            throw 'Removed manual input method refresh action remains on Data page'
        }
        foreach ($name in @('立即同步','同步')) {
            if ([WanxiangPathCheck]::FindControl($window, 'Button', $name) -ne [IntPtr]::Zero) {
                throw "Unexpected synchronization action on Data page: $name"
            }
        }
        # The tray deployment command must neither restore this window nor
        # navigate away from the current page. It may reuse the idle owner.
        $stamp = Join-Path $build '.wanxiang-deployed'
        $before = (Get-Item -LiteralPath $stamp).LastWriteTimeUtc
        [void][WanxiangPathCheck]::ShowWindowAsync($window, 6)
        $deadline = [DateTime]::UtcNow.AddSeconds(10)
        while (-not [WanxiangPathCheck]::IsIconic($window) -and [DateTime]::UtcNow -lt $deadline) {
            Start-Sleep -Milliseconds 50
        }
        if (-not [WanxiangPathCheck]::IsIconic($window)) { throw 'Settings did not minimize' }
        $request = Start-Process -FilePath $exe -ArgumentList '/deploy-menu' -PassThru
        try {
            if (-not $request.WaitForExit(15000) -or $request.ExitCode -ne 0) {
                throw 'Background deployment request was not accepted'
            }
        } finally {
            if (-not $request.HasExited) { Stop-Process -Id $request.Id -Force }
            $request.Dispose()
        }
        $deadline = [DateTime]::UtcNow.AddSeconds(300)
        do {
            if ($settings.HasExited -or -not [WanxiangPathCheck]::IsIconic($window)) {
                throw 'Tray deployment restored or closed the settings window'
            }
            $complete = (Test-DeploymentCompleteAfter $stamp $before) -and
                ([WanxiangPathCheck]::FindControl($window, 'Button', '数据管理') -ne [IntPtr]::Zero)
            if ($complete) { break }
            Start-Sleep -Milliseconds 100
        } while ([DateTime]::UtcNow -lt $deadline)
        if (-not $complete) { throw 'Background deployment did not finish or settings did not recover' }
        [void](Wait-ServiceReady)
        if ($settings.HasExited -or -not [WanxiangPathCheck]::IsIconic($window)) {
            throw 'Tray deployment restored or closed the settings window after activation'
        }
        [void][WanxiangPathCheck]::ShowWindowAsync($window, 9)
        [void](Wait-GuideControl $settings $window 'Static' '数据管理')
        [void](Wait-GuideControl $settings $window 'Button' '更改目录')
        if ([WanxiangPathCheck]::FindControl($window, 'Button', '强制刷新输入法') -ne [IntPtr]::Zero) {
            throw 'Removed manual input method refresh action remains on Data page'
        }
        Write-Host 'Verified tray deployment retains minimized settings and the current page.'
        Write-Host 'Verified tree navigation, direct content, collapse, retained expansion, user dictionary activation and removal of manual refresh entry.'
        if (-not [WanxiangPathCheck]::PostMessage($window, 0x0010, [UIntPtr]::Zero, [IntPtr]::Zero) -or
            -not $settings.WaitForExit(5000)) { throw 'Resource manager did not close normally' }
    } finally {
        if (-not $settings.HasExited) { Stop-Process -Id $settings.Id -Force -ErrorAction SilentlyContinue }
        $settings.Dispose()
    }

    # Exercise the very same backend as the GUI. The English resource has
    # both an active and an inactive owner in the locked desktop scheme.
    $user = Join-Path $env:APPDATA 'wanxiang-ime'
    $manifest = Join-Path $user 'resource_imports/manifest.json'
    $file = 'wanxiang_ci_pack.dict.yaml'
    $asset = Join-Path $user "resource_imports/dictionary/$file"
    $input = Join-Path $env:RUNNER_TEMP $file
    $reference = 'resource_imports/dictionary/wanxiang_ci_pack'
    $data = (@('---','name: wanxiang_ci_pack','version: "1"','sort: original','...',
        (@('wanxiangcitest','wanxiangcitest','1') -join [char]9)) -join [char]10) + [char]10
    [IO.File]::WriteAllText($input, $data, [Text.UTF8Encoding]::new($false))
    function Check-SharedAttachment([bool]$expected) {
        foreach ($id in @('wanxiang','wanxiang_english')) {
            $compiled = Get-Content -LiteralPath (Join-Path $build "$id.schema.yaml") -Raw -Encoding utf8
            if ($compiled.Contains($reference) -ne $expected) { throw "Wrong shared attachment state in $id" }
        }
    }
    $secondFile = 'wanxiang_ci_second_pack.dict.yaml'
    $secondInput = Join-Path $env:RUNNER_TEMP $secondFile
    $secondAsset = Join-Path $user "resource_imports/dictionary/$secondFile"
    $secondReference = 'resource_imports/dictionary/wanxiang_ci_second_pack'
    [IO.File]::WriteAllText($secondInput, $data.Replace('wanxiang_ci_pack','wanxiang_ci_second_pack').Replace('wanxiangcitest','wanxiangcitesttwo'), [Text.UTF8Encoding]::new($false))
    # A nonexistent second selection must not publish the valid first file.
    $missing = Join-Path $env:RUNNER_TEMP ('missing-' + [guid]::NewGuid() + '.dict.yaml')
    $rejected = Start-Process -FilePath $exe -ArgumentList ('/resource import wanxiang dictionary $wanxiang_english "' + $input + '" "' + $missing + '"') -Wait -PassThru
    if ($rejected.ExitCode -eq 0 -or (Test-Path -LiteralPath $asset)) { throw 'Invalid batch partially imported a file' }
    Run-Silent $exe ('/resource import wanxiang dictionary $wanxiang_english "' + $input + '" "' + $secondInput + '"')
    if ((Get-FileHash -LiteralPath $secondInput).Hash -ne (Get-FileHash -LiteralPath $secondAsset).Hash) {
        throw 'Second imported dictionary bytes differ'
    }
    foreach ($id in @('wanxiang','wanxiang_english')) {
        $compiled = Get-Content -LiteralPath (Join-Path $build "$id.schema.yaml") -Raw -Encoding utf8
        if (-not $compiled.Contains($secondReference)) { throw "Second batch dictionary not attached in $id" }
    }
    if ((Get-FileHash -LiteralPath $input).Hash -ne (Get-FileHash -LiteralPath $asset).Hash) {
        throw 'Imported dictionary bytes differ'
    }
    $catalog = Get-Content -LiteralPath $manifest -Raw -Encoding utf8 | ConvertFrom-Json
    if (@($catalog.assets | Where-Object { $_.kind -eq 'DICTIONARY' -and $_.file -eq $file }).Count -ne 1 -or
        @($catalog.bindings | Where-Object { $_.file -eq $file -and $_.symbol -eq '$wanxiang_english' -and $_.enabled }).Count -ne 1) {
        throw 'Imported dictionary did not use the Android manifest format'
    }
    Check-SharedAttachment $true
    $batchBindings = @($catalog.bindings | Where-Object { $_.file -in @($file, $secondFile) })
    if ($batchBindings.Count -ne 2 -or @($batchBindings | Where-Object { $_.symbol -ne '$wanxiang_english' }).Count -ne 0) {
        throw 'Batch import attached a selected file to an unrelated resource'
    }
    $blocked = Start-Process -FilePath $exe -ArgumentList "/resource delete dictionary $file" -Wait -PassThru
    if ($blocked.ExitCode -eq 0 -or -not (Test-Path -LiteralPath $asset)) {
        throw 'A referenced asset was allowed to be deleted'
    }
    Run-Silent $exe ('/resource disable wanxiang dictionary $wanxiang_english ' + $file)
    Check-SharedAttachment $false
    Run-Silent $exe ('/resource enable wanxiang dictionary $wanxiang_english ' + $file)
    Check-SharedAttachment $true
    Run-Silent $exe ('/resource remove wanxiang dictionary $wanxiang_english ' + $file)
    Check-SharedAttachment $false
    if (-not (Test-Path -LiteralPath $asset)) { throw 'Removing a binding deleted the library asset' }
    Run-Silent $exe "/resource delete dictionary $file"
    if ((Test-Path -LiteralPath $asset) -or
        (Test-Path -LiteralPath (Join-Path $user 'resource_imports/.windows-transaction/journal.json'))) {
        throw 'Resource deletion did not finish'
    }
    Run-Silent $exe ('/resource disable wanxiang dictionary $wanxiang_english ' + $secondFile)
    $stamp = Join-Path $build '.wanxiang-deployed'
    $deploymentTime = (Get-Item -LiteralPath $stamp).LastWriteTimeUtc
    Run-Silent $exe ('/resource remove wanxiang dictionary $wanxiang_english ' + $secondFile)
    if ((Get-Item -LiteralPath $stamp).LastWriteTimeUtc -ne $deploymentTime) {
        throw 'Removing a disabled attachment redeployed the workspace'
    }
    if (-not (Test-Path -LiteralPath $secondAsset)) {
        throw 'Removing a disabled attachment deleted the library asset'
    }
    Run-Silent $exe "/resource delete dictionary $secondFile"
    if (Test-Path -LiteralPath $secondAsset) { throw 'Second batch dictionary was not removed' }
    Write-Host 'Verified atomic multi-file resource import, shared dictionary attachment, disable, enable, remove and delete.'
}
function Check-Original {
    if ((Get-ItemPropertyValue $oldReg 'WanxiangCISentinel') -ne $token -or
        (Get-Content -LiteralPath $oldFile -Raw).Trim() -ne $token) {
        throw 'The original input method namespace was modified.'
    }
}
function Check-Payload {
    # The installed data must match every byte of the locked scheme, not just
    # a few sentinel files. Keep generated build files in the user directory.
    $manifestPath = Join-Path $root 'wanxiang-scheme-manifest.json'
    $expectedManifest = Join-Path $PSScriptRoot '../output/wanxiang-scheme-manifest.json'
    if ((Get-FileHash -LiteralPath $manifestPath).Hash -ne (Get-FileHash -LiteralPath $expectedManifest).Hash) {
        throw 'Installed scheme manifest differs from staged manifest'
    }
    $manifest = Get-Content -LiteralPath $manifestPath -Encoding utf8 -Raw | ConvertFrom-Json
    $dataRoot = Join-Path $root 'data'
    $expected = @($manifest.file_hashes.PSObject.Properties.Name)
    $actual = @(Get-ChildItem -LiteralPath $dataRoot -Recurse -File | ForEach-Object {
        $_.FullName.Substring($dataRoot.Length + 1).Replace('\','/')
    })
    if (Compare-Object $expected $actual) { throw 'Installed shared scheme file list differs from manifest' }
    foreach ($keys in @(9,14,17,18)) {
        $name = "wanxiang_${keys}key.schema.yaml"
        if ($name -in $actual) { throw "Mobile-only schema shipped on Windows: $name" }
    }
    foreach ($name in @('wanxiang.schema.yaml','wanxiang_english.schema.yaml')) {
        if ($name -notin $actual) { throw "Desktop schema missing: $name" }
    }
    foreach ($file in $manifest.file_hashes.PSObject.Properties) {
        $p = Join-Path $dataRoot $file.Name
        if ((Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash -ne $file.Value.sha256) {
            throw "Installed scheme hash mismatch: $($file.Name)"
        }
    }
    $receipt = Get-Content -LiteralPath (Join-Path $root 'evo-sdk-receipt.json') -Raw | ConvertFrom-Json
    $expectedReceipt = Join-Path $PSScriptRoot '../output/evo-sdk-receipt.json'
    if ((Get-FileHash -LiteralPath (Join-Path $root 'evo-sdk-receipt.json')).Hash -ne (Get-FileHash -LiteralPath $expectedReceipt).Hash) {
        throw 'Installed SDK receipt differs from staged receipt'
    }
    if ((Get-FileHash -LiteralPath (Join-Path $root 'rime.dll') -Algorithm SHA256).Hash -ne $receipt.dlls.x64) {
        throw 'Installed engine does not match locked x64 SDK'
    }
    Write-Host "Verified all $($expected.Count) installed scheme files and engine SHA-256."
}
$installErrors = @{
    1 = 'Installer aborted (platform or unexpected error)'
    10 = 'Invalid absolute path or non-fixed drive'
    11 = 'Protected path, reparse point, non-directory, or inaccessible ancestor'
    12 = 'Registered installation or ownership marker is invalid'
    13 = 'User data directory overlaps the install target or is invalid'
    14 = 'Fresh installation target is not empty'
    15 = 'Cannot inspect the installation target'
    20 = 'Cannot create the destination or stop the existing service'
    21 = 'Cannot write the ownership marker, binaries, or licenses'
    22 = 'Cannot fully remove or extract shared scheme resources'
    23 = 'Cannot write deployment marker, registration, or uninstaller'
    24 = 'TSF setup/registration failed'
    25 = 'Cannot register service autostart'
    26 = 'Cannot create the settings shortcut'
    27 = 'Cannot remove obsolete shortcuts'
    28 = 'Settings, deployment, or another program still holds an installed file'
    29 = 'Upgrade/uninstall preflight could not verify or inspect the installed programs'
    30 = 'Uninstall helper could not run'
    31 = 'TSF registration could not be removed'
    32 = 'System TSF DLL could not be removed'
}
function Check-GuiSubsystemAndHeadlessDeployment {
    $exe = Join-Path $root 'WanxiangDeployer.exe'
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($exe))
    try {
        $reader.BaseStream.Position = 0x3c
        $pe = $reader.ReadInt32()
        $reader.BaseStream.Position = $pe
        if ($reader.ReadUInt32() -ne 0x4550) { throw 'Invalid PE signature' }
        $reader.BaseStream.Position = $pe + 24 + 68
        if ($reader.ReadUInt16() -ne 2) { throw 'Settings executable is not a Windows GUI subsystem executable' }
    } finally { $reader.Dispose() }
    $log = Join-Path $env:RUNNER_TEMP 'wanxiang-cli-help.txt'
    $p = Start-Process -FilePath $exe -ArgumentList '/dict help' -RedirectStandardError $log -Wait -PassThru
    if ($p.ExitCode -ne 0 -or -not (Get-Content -LiteralPath $log -Raw).Contains('Usage:')) {
        throw 'Dictionary CLI lost redirected error output'
    }
    $stamp = Join-Path $build '.wanxiang-deployed'
    $before = (Get-Item -LiteralPath $stamp).LastWriteTimeUtc
    # Also cover callers from an old still-loaded TSF/server binary.
    $p = Start-Process -FilePath $exe -ArgumentList '/deploy-ui' -PassThru
    try {
        $deadline = [DateTime]::UtcNow.AddSeconds(300)
        while (-not $p.HasExited -and [DateTime]::UtcNow -lt $deadline) {
            if ([WanxiangPathCheck]::FindSettingsWindow() -ne [IntPtr]::Zero) {
                throw 'Background deployment opened the settings center'
            }
            Start-Sleep -Milliseconds 100
        }
        if (-not $p.HasExited -or $p.ExitCode -ne 0 -or
            (Get-Item -LiteralPath $stamp).LastWriteTimeUtc -le $before) {
            throw 'Headless deployment did not finish successfully'
        }
    } finally {
        if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
        $p.Dispose()
    }
    # Exercise the cross-process maintenance gate independently of how
    # quickly Rime finishes on a particular runner. Repeated requests must
    # exit rather than queue or start a second engine operation.
    $mutex = [Threading.Mutex]::new($true, 'WanxiangMaintenanceOperationMutex')
    try {
        $stampBefore = (Get-Item -LiteralPath $stamp).LastWriteTimeUtc
        foreach ($command in @('/deploy-menu', '/sync-menu')) {
            $blocked = Start-Process -FilePath $exe -ArgumentList $command -PassThru
            try {
                if (-not $blocked.WaitForExit(5000) -or $blocked.ExitCode -eq 0) {
                    throw "Duplicate maintenance was not immediately refused: $command"
                }
            } finally {
                if (-not $blocked.HasExited) { Stop-Process -Id $blocked.Id -Force }
                $blocked.Dispose()
            }
        }
        if ((Get-Item -LiteralPath $stamp).LastWriteTimeUtc -ne $stampBefore -or
            [WanxiangPathCheck]::FindSettingsWindow() -ne [IntPtr]::Zero) {
            throw 'Refused maintenance changed deployment or opened settings'
        }
    } finally {
        $mutex.ReleaseMutex()
        $mutex.Dispose()
    }
    Write-Host 'Verified GUI PE subsystem, CLI output redirection, independent deployment and nonblocking shared maintenance gate.'
}

# Keep the relative pipe name identical to GetPipeName() in include/WeaselIPC.h.
# NamedPipeClientStream supplies the \\.\pipe\ prefix itself.
$servicePipeName = [Environment]::UserName + '\WanxiangNamedPipe'

# A connected pipe is not evidence that Rime is initialized. Use the real
# session and key-event protocol and read the UTF-16 status response.
function Invoke-InputRequest($pipe, [uint32]$command, [uint32]$parameter = 0,
                             [uint32]$session = 0, [byte[]]$body = @()) {
    $message = [byte[]]::new(12 + $body.Length)
    [Array]::Copy([BitConverter]::GetBytes($command), 0, $message, 0, 4)
    [Array]::Copy([BitConverter]::GetBytes($parameter), 0, $message, 4, 4)
    [Array]::Copy([BitConverter]::GetBytes($session), 0, $message, 8, 4)
    [Array]::Copy($body, 0, $message, 12, $body.Length)
    $write = $pipe.WriteAsync($message, 0, $message.Length)
    if (-not $write.Wait(5000)) { throw 'Input IPC write timed out' }
    $buffer = [byte[]]::new(65536)
    $read = $pipe.ReadAsync($buffer, 0, $buffer.Length)
    if (-not $read.Wait(5000) -or $read.Result -lt 4 -or -not $pipe.IsMessageComplete) {
        throw 'Input IPC response was incomplete or timed out'
    }
    [pscustomobject]@{
        Value = [BitConverter]::ToUInt32($buffer, 0)
        Body = [Text.Encoding]::Unicode.GetString($buffer, 4, $read.Result - 4)
    }
}
function Test-InputSession([switch]$CommitWord, [switch]$ReportId) {
    $pipe = [IO.Pipes.NamedPipeClientStream]::new('.', $servicePipeName,
        [IO.Pipes.PipeDirection]::InOut, [IO.Pipes.PipeOptions]::Asynchronous)
    try {
        $pipe.Connect(1000)
        $pipe.ReadMode = [IO.Pipes.PipeTransmissionMode]::Message
        $text = [string]::Join([string][char]10, @('action=session',
            'session.client_app=wanxiang-ci.exe', 'session.client_type=tsf',
            'session.caps_lock=0', '.', '')) + [char]0
        $body = [Text.Encoding]::Unicode.GetBytes($text)
        $started = Invoke-InputRequest $pipe 0x8002 0 0 $body
        if ($started.Value -eq 0 -or $started.Body -notmatch '(?m)^status\.disabled=0\r?$' -or
            $started.Body -notmatch '(?m)^status\.schema_id=[^\r\n]+') {
            throw "Rime session was not enabled: $($started.Value)"
        }
        $session = $started.Value
        try {
            $echo = Invoke-InputRequest $pipe 0x8001 0 $session
            if ($echo.Value -ne $session) { throw 'Rime did not acknowledge the session' }
            $key = Invoke-InputRequest $pipe 0x8004 110 $session
            if ($key.Body -notmatch '(?m)^status\.disabled=0\r?$') {
                throw 'Rime did not process the key with an enabled session'
            }
            if ($CommitWord) {
                [void](Invoke-InputRequest $pipe 0x8004 105 $session)
                $commit = Invoke-InputRequest $pipe 0x8004 32 $session
                if ($commit.Body -notmatch '(?m)^commit=.+') {
                    throw 'Rime did not commit a candidate for the statistics regression'
                }
                Write-Host 'Committed a real candidate for the statistics regression.'
            }
            if ($ReportId) { return $session }
        } finally {
            [void](Invoke-InputRequest $pipe 0x8003 0 $session)
        }
    } finally { $pipe.Dispose() }
}
function Assert-LiveCandidatePage($response, [int]$size, [int]$page) {
    if ($response.Body -notmatch '(?m)^status\.composing=1\r?$') {
        throw 'Runtime page size change lost the active composition'
    }
    $archive = [regex]::Match($response.Body, '(?m)^ctx\.cand=([^\r\n]+)')
    if (-not $archive.Success) { throw 'Missing native candidate archive' }
    $temp = Join-Path $env:RUNNER_TEMP 'wanxiang-live-candidates.bin'
    [IO.File]::WriteAllBytes($temp, [Text.Encoding]::Unicode.GetBytes($archive.Groups[1].Value))
    & $CandidateVerifier $temp $size $page
    if ($LASTEXITCODE -ne 0) { throw "Incorrect live candidate page: expected $size candidates, page $page" }
}
function Set-LiveCandidatePageSize($pipe, [int]$size) {
    $text = [string]::Join([string][char]0, @('wanxiang', 'page_size', [string]$size, ''))
    $result = Invoke-InputRequest $pipe 0x8011 $text.Length 1 ([Text.Encoding]::Unicode.GetBytes($text))
    if ($result.Value -ne 1) { throw "Native runtime page size selection rejected: $size" }
}
function Check-LiveCandidatePageSize {
    $owner = Wait-ServiceReady
    $stamp = (Get-Item -LiteralPath (Join-Path $build '.wanxiang-deployed')).LastWriteTimeUtc
    $user = Split-Path $build -Parent
    $customBefore = @(Get-ChildItem -LiteralPath $user -File -Filter '*.custom.yaml' |
        Sort-Object Name | ForEach-Object { "$($_.Name):$((Get-FileHash -LiteralPath $_.FullName).Hash)" }) -join ','
    $pipe = [IO.Pipes.NamedPipeClientStream]::new('.', $servicePipeName,
        [IO.Pipes.PipeDirection]::InOut, [IO.Pipes.PipeOptions]::Asynchronous)
    try {
        $pipe.Connect(1000)
        $pipe.ReadMode = [IO.Pipes.PipeTransmissionMode]::Message
        $text = [string]::Join([string][char]10, @('action=session',
            'session.client_app=wanxiang-page-size-ci.exe', 'session.client_type=tsf',
            'session.caps_lock=0', '.', '')) + [char]0
        $started = Invoke-InputRequest $pipe 0x8002 0 0 ([Text.Encoding]::Unicode.GetBytes($text))
        if ($started.Value -eq 0 -or $started.Body -notmatch '(?m)^status\.schema_id=wanxiang\r?$') {
            throw 'Could not create Wanxiang input session for page-size test'
        }
        $session = $started.Value
        try {
            Set-LiveCandidatePageSize $pipe 6
            [void](Invoke-InputRequest $pipe 0x8004 110 $session)
            $initial = Invoke-InputRequest $pipe 0x8004 105 $session
            Assert-LiveCandidatePage $initial 6 0
            # No new input, session recreation, or deployment: read the same
            # composition from the native candidate response after each change.
            Set-LiveCandidatePageSize $pipe 10
            Assert-LiveCandidatePage (Invoke-InputRequest $pipe 0x800f 0 $session) 10 0
            Set-LiveCandidatePageSize $pipe 1
            Assert-LiveCandidatePage (Invoke-InputRequest $pipe 0x800f 0 $session) 1 0
            Assert-LiveCandidatePage (Invoke-InputRequest $pipe 0x8010 0 $session) 1 1
            Set-LiveCandidatePageSize $pipe 6
            Assert-LiveCandidatePage (Invoke-InputRequest $pipe 0x800f 0 $session) 6 0
            if ((Invoke-InputRequest $pipe 0x8001 0 $session).Value -ne $session) {
                throw 'Runtime page size change replaced the input session'
            }
        } finally {
            try { Set-LiveCandidatePageSize $pipe 6 } finally {
                [void](Invoke-InputRequest $pipe 0x8003 0 $session)
            }
        }
    } finally { $pipe.Dispose() }
    if ((Wait-ServiceReady) -ne $owner -or
        (Get-Item -LiteralPath (Join-Path $build '.wanxiang-deployed')).LastWriteTimeUtc -ne $stamp) {
        throw 'Runtime candidate page size triggered redeployment or service restart'
    }
    $customAfter = @(Get-ChildItem -LiteralPath $user -File -Filter '*.custom.yaml' |
        Sort-Object Name | ForEach-Object { "$($_.Name):$((Get-FileHash -LiteralPath $_.FullName).Hash)" }) -join ','
    if ($customBefore -cne $customAfter) { throw 'Runtime candidate page size modified custom.yaml' }
    Write-Host 'Verified live native candidate pages 6 -> 10 -> 1 -> 6 and pagination, without a restart or custom patch.'
}

function Wait-ServiceReady([uint32]$differentFrom = 0, [int]$seconds = 90) {
    $deadline = [DateTime]::UtcNow.AddSeconds($seconds)
    $lastState = 'Service window not found'
    while ([DateTime]::UtcNow -lt $deadline) {
        $window = [WanxiangPathCheck]::FindServiceWindow()
        if ($window -ne [IntPtr]::Zero) {
            [uint32]$owner = 0
            [void][WanxiangPathCheck]::GetWindowThreadProcessId($window, [ref]$owner)
            $lastState = "Service window found: PID=$owner; previous PID=$differentFrom"
            if ($owner -ne 0 -and $owner -ne $differentFrom) {
                try {
                    $stamp = Join-Path $build '.wanxiang-deployed'
                    $marker = Join-Path $root 'wanxiang-deployment.marker'
                    if (-not (Test-Path -LiteralPath $stamp) -or
                        (Get-Item -LiteralPath $stamp).LastWriteTimeUtc -lt
                            (Get-Item -LiteralPath $marker).LastWriteTimeUtc) {
                        throw 'Installation deployment is still pending'
                    }
                    $active = $null
                    if ([Threading.Mutex]::TryOpenExisting('WanxiangMaintenanceOperationMutex', [ref]$active)) {
                        $active.Dispose()
                        throw 'Maintenance is still active'
                    }
                    Test-InputSession
                    Write-Host "Input service ready: PID=$owner; real Rime session and key verified"
                    return $owner
                } catch {
                    $lastState += "; $($_.Exception.Message)"
                }
            }
        } else {
            $lastState = 'Service window not found'
        }
        Start-Sleep -Milliseconds 200
    }
    $processIds = @(Get-Process -Name WanxiangServer -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Id) -join ', '
    throw "Wanxiang input service did not become ready: $lastState; pipe=$servicePipeName; running server PIDs=[$processIds]"
}
function Check-RegularSettings([uint32]$service) {
    # Ordinary settings must not infer a wizard from incomplete onboarding.
    $exe = Join-Path $root 'WanxiangDeployer.exe'
    $settings = Start-Process -FilePath $exe -PassThru
    try {
        $window = Wait-SettingsWindow $settings
        [void](Wait-GuideControl $settings $window 'Static' '配色')
        [void](Wait-GuideControl $settings $window 'Button' '输入方案')
        if ([WanxiangPathCheck]::FindControl($window, 'Static', '准备输入方案') -ne [IntPtr]::Zero) {
            throw 'Ordinary settings unexpectedly entered onboarding'
        }
        Run-Silent $exe '/dict'
        [void](Wait-GuideControl $settings $window 'Static' '用户词管理')
        if ((Wait-ServiceReady) -ne $service) { throw 'Settings restarted the service' }
        if (-not [WanxiangPathCheck]::PostMessage($window, 0x0010, [UIntPtr]::Zero, [IntPtr]::Zero) -or
            -not $settings.WaitForExit(5000)) { throw 'Ordinary settings did not close normally' }
    } finally {
        if (-not $settings.HasExited) { Stop-Process -Id $settings.Id -Force -ErrorAction SilentlyContinue }
        $settings.Dispose()
    }
}

function Check-InstallerModelChoices {
    # Use an existing local model as a guard. The CI smoke test must never
    # download a model or overwrite a user's file on an upgrade.
    $exe = Join-Path $root 'WanxiangDeployer.exe'
    $model = Join-Path (Split-Path -Parent $build) 'wanxiang-lts-zh-hans.dlm'
    $sentinel = [guid]::NewGuid().ToString()
    if (Test-Path -LiteralPath $model) { throw 'Fresh runner already contains a user model' }
    [IO.File]::WriteAllText($model, $sentinel)
    try {
        foreach ($choice in @('/download-model', '/install-model')) {
            $settings = Start-Process -FilePath $exe -ArgumentList $choice -PassThru
            try {
                $window = Wait-SettingsWindow $settings
                if ($choice -eq '/download-model') {
                    [void](Wait-GuideControl $settings $window 'Static' '万象更新')
                    [void](Wait-GuideControl $settings $window 'Button' '更新语法模型')
                    Run-Silent $exe '/install-model'
                } else {
                    [void](Wait-GuideControl $settings $window 'Static' '准备输入方案')
                    Run-Silent $exe '/download-model'
                }
                [void](Wait-GuideControl $settings $window 'Static' '准备输入方案')
                if (-not [WanxiangPathCheck]::PostMessage($window, 0x0010, [UIntPtr]::Zero, [IntPtr]::Zero) -or
                    -not $settings.WaitForExit(5000)) { throw "Unexpected background download for $choice" }
                if ([IO.File]::ReadAllText($model) -ne $sentinel) { throw 'Installer replaced the user model' }
            } finally {
                if (-not $settings.HasExited) { Stop-Process -Id $settings.Id -Force -ErrorAction SilentlyContinue }
                $settings.Dispose()
            }
        }
    } finally {
        if ([IO.File]::ReadAllText($model) -eq $sentinel) { Remove-Item -LiteralPath $model }
    }
    Write-Host 'Verified independent guide and model actions, single window activation and existing model preservation.'
}

function Check-IncompleteGuide([uint32]$service) {
    Check-RegularSettings $service
    $exe = Join-Path $root 'WanxiangDeployer.exe'
    $settings = Start-Process -FilePath $exe -ArgumentList '/install' -PassThru
    try {
        $window = Wait-SettingsWindow $settings
        [void](Wait-GuideControl $settings $window 'Static' '准备输入方案')
        [void](Wait-GuideControl $settings $window 'Button' '下一步')
        if ((Wait-ServiceReady) -ne $service) {
            throw 'Opening an incomplete wizard restarted the input service'
        }
        if (-not [WanxiangPathCheck]::PostMessage($window, 0x0010, [UIntPtr]::Zero, [IntPtr]::Zero) -or
            -not $settings.WaitForExit(5000)) {
            throw 'Incomplete wizard did not close normally'
        }
        if ((Wait-ServiceReady) -ne $service) {
            throw 'Closing an incomplete wizard stopped or restarted the input service'
        }
        $key = Get-Item -LiteralPath 'HKCU:\Software\Wanxiang\IME'
        $generation = (Get-Item -LiteralPath (Join-Path $root 'wanxiang-deployment.marker')).LastWriteTimeUtc.ToFileTimeUtc()
        if ($key.GetValue('SettingsOnboardingGeneration', 0) -eq $generation) {
            throw 'Closing an incomplete wizard incorrectly marked onboarding complete'
        }
        Write-Host 'Verified live input before, during and after an incomplete wizard.'
    } finally {
        if (-not $settings.HasExited) { Stop-Process -Id $settings.Id -Force -ErrorAction SilentlyContinue }
        $settings.Dispose()
    }
    Check-RegularSettings $service
    # If the installer guide is still open, an explicit normal settings
    # request must switch the existing window to ordinary settings.
    $settings = Start-Process -FilePath $exe -ArgumentList '/install' -PassThru
    try {
        $window = Wait-SettingsWindow $settings
        [void](Wait-GuideControl $settings $window 'Static' '准备输入方案')
        $regular = Start-Process -FilePath $exe -Wait -PassThru
        if ($regular.ExitCode -ne 0) { throw 'Normal settings activation was refused' }
        $regular.Dispose()
        [void](Wait-GuideControl $settings $window 'Static' '配色')
        [void](Wait-GuideControl $settings $window 'Button' '输入方案')
        if ($key.GetValue('SettingsOnboardingGeneration', 0) -eq $generation) {
            throw 'Leaving the wizard through normal settings marked onboarding complete'
        }
        if (-not [WanxiangPathCheck]::PostMessage($window, 0x0010, [UIntPtr]::Zero, [IntPtr]::Zero) -or
            -not $settings.WaitForExit(5000)) { throw 'Switched settings did not close normally' }
    } finally {
        if (-not $settings.HasExited) { Stop-Process -Id $settings.Id -Force -ErrorAction SilentlyContinue }
        $settings.Dispose()
    }
    Write-Host 'Verified only explicit installer launch opens onboarding.'
}
function Check-ServiceRestartAndMenuDeploy {
    $exe = Join-Path $root 'WanxiangServer.exe'
    $start = Start-Process -FilePath $exe -ArgumentList '/start' -PassThru
    $start.Dispose()
    $first = Wait-ServiceReady
    $old = Get-Process -Id $first
    $restart = Start-Process -FilePath $exe -ArgumentList '/restart' -PassThru
    try {
        if (-not $old.WaitForExit(25000)) { throw 'Restart did not stop the old service process' }
        $current = Wait-ServiceReady $first
        if ($current -ne $restart.Id) { throw 'Restart did not activate the new service process' }
        $retiredSession = Test-InputSession -ReportId
        $stamp = Join-Path $build '.wanxiang-deployed'
        $before = (Get-Item -LiteralPath $stamp).LastWriteTimeUtc
        # Send the real TSF menu command over the existing IPC wire protocol.
        # WEASEL_IPC_TRAY_COMMAND=WM_APP+13, ID_WEASELTRAY_DEPLOY=40002.
        $pipe = [IO.Pipes.NamedPipeClientStream]::new('.', $servicePipeName, [IO.Pipes.PipeDirection]::InOut, [IO.Pipes.PipeOptions]::Asynchronous)
        try {
            $pipe.Connect(5000)
            $pipe.ReadMode = [IO.Pipes.PipeTransmissionMode]::Message
            $message = [byte[]]::new(12)
            [Array]::Copy([BitConverter]::GetBytes([uint32]0x800d),0,$message,0,4)
            [Array]::Copy([BitConverter]::GetBytes([uint32]40002),0,$message,4,4)
            $pipe.Write($message,0,$message.Length)
            $response = [byte[]]::new(4)
            $read = $pipe.ReadAsync($response,0,4)
            if (-not $read.Wait(10000) -or $read.Result -ne 4 -or
                [BitConverter]::ToUInt32($response,0) -ne 1) {
                throw 'Service did not acknowledge the TSF deploy menu command'
            }
        } finally { $pipe.Dispose() }
        $deadline = [DateTime]::UtcNow.AddSeconds(300)
        do {
            if ([WanxiangPathCheck]::FindSettingsWindow() -ne [IntPtr]::Zero) {
                throw 'TSF deployment unexpectedly opened settings'
            }
            $complete = Test-DeploymentCompleteAfter $stamp $before
            if ($complete) { break }
            Start-Sleep -Milliseconds 100
        } while ([DateTime]::UtcNow -lt $deadline)
        if (-not $complete) {
            throw 'TSF menu command did not complete deployment'
        }
        if ((Wait-ServiceReady) -ne $current) {
            throw 'TSF menu deployment unexpectedly restarted the input service'
        }
        if ((Test-InputSession -ReportId) -eq $retiredSession) {
            throw 'Deployment reissued a retired IPC session ID'
        }
        Write-Host 'Verified service restart, IPC menu deployment and fresh session IDs.'
    } finally {
        $old.Dispose()
        $restart.Dispose()
    }
}

function Run-Silent([string]$exe, [string]$arguments = '/S') {
    Write-Host "Running: $exe $arguments"
    $process = Start-Process -FilePath $exe -ArgumentList $arguments -Wait -PassThru
    if ($process.ExitCode -ne 0) {
        $reason = if ($exe -eq $Installer) { $installErrors[$process.ExitCode] } else { 'Operation failed' }
        throw "Process exit code $($process.ExitCode) ($reason): $exe $arguments"
    }
    Write-Host "Completed: $exe $arguments"
}
try {
    Check-DeploymentCompletionPolling
    Check-SnapshotOwnerAssertions
    $blocked = Join-Path $env:RUNNER_TEMP 'Wanxiang unsafe destination'
    New-Item -ItemType Directory -Force -Path $blocked | Out-Null
    $sentinel = Join-Path $blocked 'other-product.txt'
    Set-Content -LiteralPath $sentinel -Value $token
    $rejected = Start-Process -FilePath $Installer -ArgumentList "/S /D=$blocked" -Wait -PassThru
    if ($rejected.ExitCode -ne 14 -or
        (Get-Content -LiteralPath $sentinel -Raw).Trim() -ne $token -or
        (Test-Path (Join-Path $blocked 'wanxiang-install.marker'))) {
        throw "Nonempty destination was not correctly rejected: exit code $($rejected.ExitCode)"
    }
    Write-Host 'Verified unrelated nonempty directory rejected (14).'
    # A stale registration must never authorize taking over another directory.
    New-Item -Path $reg -Force | Out-Null
    try {
        New-ItemProperty -Path $reg -Name InstallDir -Value $blocked -PropertyType String -Force | Out-Null
        $rejected = Start-Process -FilePath $Installer -ArgumentList '/S' -Wait -PassThru
        if ($rejected.ExitCode -ne 12 -or
            (Get-Content -LiteralPath $sentinel -Raw).Trim() -ne $token -or
            (Test-Path (Join-Path $blocked 'wanxiang-install.marker'))) {
            throw "Unowned registered destination was not correctly rejected: $($rejected.ExitCode)"
        }
        Write-Host 'Verified registered but unowned nonempty directory rejected (12).'
    } finally {
        Remove-Item -LiteralPath $reg -Recurse -Force
    }
    Remove-Item -LiteralPath $sentinel -Force
    Remove-Item -LiteralPath $blocked
    # This directory deliberately does not exist: normalization must not
    # require an existing final component. /D must be last and unquoted.
    Write-Host "Fresh install into a nonexistent custom path: $root"
    if (Test-Path -LiteralPath $root) { throw 'Fresh custom path unexpectedly exists' }
    Run-Silent $Installer "/S /D=$root"
    Check-Original
    Check-InstallRoot
    Check-StartMenu
    if (-not (Test-Path (Join-Path $root 'wanxiang-deployment.marker'))) {
        throw 'Missing installation-deployment marker'
    }
    # Silent installation skips the optional wizard: do not manually start
    # the server or deploy. The installer must bootstrap its own service.
    $initialService = Wait-ServiceReady 0 300
    if ([WanxiangPathCheck]::FindSettingsWindow() -ne [IntPtr]::Zero) {
        throw 'Automatic input service startup unexpectedly opened the wizard'
    }
    Write-Host 'Verified fresh installation starts the input service without onboarding.'
    Check-IncompleteGuide $initialService
    Check-InstallerModelChoices
    Check-FirstRunWizard
    $fontSettings = Start-Process -FilePath (Join-Path $root 'WanxiangDeployer.exe') -PassThru
    try {
        $fontWindow = Wait-SettingsWindow $fontSettings
        Click-GuideButton $fontSettings $fontWindow '通用设置'
        [void](Wait-GuideControl $fontSettings $fontWindow 'Static' '通用设置')
        if ([WanxiangPathCheck]::FindControl($fontWindow, 'Static', '字体与字号') -ne [IntPtr]::Zero) {
            throw 'Font editor remained on the general page'
        }
        Click-GuideButton $fontSettings $fontWindow '主题'
        [void](Wait-GuideControl $fontSettings $fontWindow 'Static' '配色')
        Click-GuideButton $fontSettings $fontWindow '候选样式'
        [void](Wait-GuideControl $fontSettings $fontWindow 'Static' '候选排列')
        [void](Wait-GuideControl $fontSettings $fontWindow 'Static' '字体与字号')
        $previewSample = '聪明的输入法懂我心意  Hello world  ' +
            [char]::ConvertFromUtf32(0x1F389) + ' ' + [char]::ConvertFromUtf32(0x1F60A)
        [void](Wait-GuideControl $fontSettings $fontWindow 'Static' $previewSample)
        foreach ($role in @('候选文字', '候选序号', '注释文字')) {
            Click-GuideButton $fontSettings $fontWindow $role
            [void](Wait-GuideControl $fontSettings $fontWindow 'Static' "$role · 使用顺序")
            $lists = @([WanxiangPathCheck]::FindFields($fontWindow, 'ListBox'))
            $edits = @([WanxiangPathCheck]::FindEdits($fontWindow))
            if ($lists.Count -ne 2 -or $edits.Count -lt 4) { throw "Missing font picker for $role" }
            $available, $ordered = $lists
            $search = $edits[3]
            $initial = [WanxiangPathCheck]::ListCount($ordered)
            if ($initial -lt 1 -or [WanxiangPathCheck]::ListItemIndex($ordered, 'Microsoft YaHei', $true) -ne 0) {
                throw "A restricted mapping occupied the first ordinary font slot for $role"
            }
            # Choose an installed font absent from the default chain. A space
            # toggles the same checkbox as a click, without depending on focus.
            $added = $null
            foreach ($name in @('Tahoma', 'Verdana', 'Consolas', 'Calibri', 'Courier New')) {
                if (-not [WanxiangPathCheck]::SetControlText($search, $name)) { throw 'Font search failed' }
                $row = [WanxiangPathCheck]::ListItemIndex($available, $name, $true)
                if ($row -ge 0 -and [WanxiangPathCheck]::ListItemIndex($ordered, $name, $true) -lt 0) {
                    $added = $name
                    break
                }
            }
            if (-not $added) { throw "No unused test font for $role" }
            if (-not [WanxiangPathCheck]::ToggleFont($available, $row) -or
                [WanxiangPathCheck]::ListItemIndex($ordered, $added, $true) -ne $initial) {
                throw "Checking [$added] did not append it for $role"
            }
            foreach ($move in @(@('置顶', 0), @('下移', 1), @('上移', 0), @('移除', -1))) {
                Click-GuideButton $fontSettings $fontWindow $move[0]
                $deadline = [DateTime]::UtcNow.AddSeconds(5)
                do {
                    Start-Sleep -Milliseconds 50
                    $index = [WanxiangPathCheck]::ListItemIndex($ordered, $added, $true)
                } while ($index -ne $move[1] -and [DateTime]::UtcNow -lt $deadline)
                if ($index -ne $move[1]) { throw "Unexpected [$added] index $index after $($move[0]) for $role" }
            }
            if ([WanxiangPathCheck]::ListCount($ordered) -ne $initial -or
                [WanxiangPathCheck]::ListItemIndex($ordered, 'Microsoft YaHei', $true) -ne 0 -or
                $fontSettings.HasExited) { throw "Font controls or order lost for $role" }
        }
        Click-GuideButton $fontSettings $fontWindow '注释文字'
        $deadline = [DateTime]::UtcNow.AddSeconds(5)
        while (@([WanxiangPathCheck]::FindFields($fontWindow, 'ListBox')).Count -gt 0) {
            if ([DateTime]::UtcNow -ge $deadline) { throw 'Font picker did not close' }
            Start-Sleep -Milliseconds 50
        }
        $size = Wait-GuideControl $fontSettings $fontWindow 'Edit' $null
        if (-not [WanxiangPathCheck]::SetControlText($size, '201')) {
            throw 'Embedded font size editor was not editable'
        }
        Start-Sleep -Milliseconds 150
        if ([WanxiangPathCheck]::FindControl($fontWindow, 'Button', '应用') -ne [IntPtr]::Zero) {
            throw 'Invalid embedded font size was accepted'
        }
        Click-GuideButton $fontSettings $fontWindow '恢复候选样式默认'
        [void](Wait-GuideControl $fontSettings $fontWindow 'Button' '候选文字')
        if ([WanxiangPathCheck]::FindControl($fontWindow, 'Button', '应用') -ne [IntPtr]::Zero) {
            throw 'Reset should restore an unchanged draft on a clean installation'
        }
        if ([WanxiangPathCheck]::FindControl($fontWindow, 'Button', '设置字体与字号') -ne [IntPtr]::Zero) {
            throw 'Legacy font popup button survived'
        }
        if (-not [WanxiangPathCheck]::PostMessage($fontWindow, 0x0010, [UIntPtr]::Zero, [IntPtr]::Zero) -or
            -not $fontSettings.WaitForExit(5000)) { throw 'General settings did not close normally' }
        Write-Host 'Verified all three font lists, search, check, reorder, remove, draft validation and reset.'
    } finally {
        if (-not $fontSettings.HasExited) { Stop-Process -Id $fontSettings.Id -Force -ErrorAction SilentlyContinue }
        $fontSettings.Dispose()
    }
    foreach ($name in @('default.custom.yaml', 'weasel.custom.yaml', 'wanxiang.custom.yaml')) {
        if (Test-Path -LiteralPath (Join-Path (Split-Path $build -Parent) $name)) {
            throw "Unmodified installation unnecessarily created $name"
        }
    }
    Check-LiveCandidatePageSize
    Test-InputSession -CommitWord
    Check-UserDictionarySnapshots
    Check-ServiceRestartAndMenuDeploy
    Check-GuiSubsystemAndHeadlessDeployment
    Check-ResourceManagement
    if (-not (Test-Path (Join-Path $build '.wanxiang-deployed'))) {
        throw 'Successful deployment did not record completion'
    }
    foreach ($name in @('WanxiangServer.exe','WanxiangDeployer.exe','WanxiangSetup.exe',
                         'wanxiang.dll','wanxiangx64.dll','rime.dll','data/wanxiang.schema.yaml',
                         'data/dicts/jichu.dict.yaml','data/data/charset.txt','data/lua/wanxiang/user_predict.lua',
                         'uninstall.exe')) {
        if (-not (Test-Path (Join-Path $root $name) -PathType Leaf)) { throw "Installed resource missing: $name" }
    }
    if (-not (Test-Path "$env:APPDATA/wanxiang-ime/build/wanxiang.schema.yaml")) { throw 'EVO scheme was not deployed' }
    Check-Payload
    & (Join-Path $PSScriptRoot 'TestEvoModules.ps1') -Dll (Join-Path $root 'rime.dll') -ExpectedBits 64
    Set-Content -LiteralPath $ourFile -Value $token
    # Upgrade retains its custom directory and refreshes the workspace after
    # file installation without requiring the settings wizard.
    $stamp = Join-Path $build '.wanxiang-deployed'
    $before = (Get-Item -LiteralPath $stamp -Force).LastWriteTimeUtc
    # Simulate shortcuts left by a previous installer; upgrade must remove them.
    foreach ($name in $legacyLinks) {
        New-Item -ItemType File -Path (Join-Path $startMenu $name) -Force | Out-Null
    }
    # An incompatible file lock must be reported before any payload is
    # changed. Do not let a silent install continue with mixed binaries.
    $settingsExe = Join-Path $root 'WanxiangDeployer.exe'
    $deploymentMarker = Join-Path $root 'wanxiang-deployment.marker'
    $markerBefore = (Get-Item -LiteralPath $deploymentMarker).LastWriteTimeUtc
    $exeHashBefore = (Get-FileHash -LiteralPath $settingsExe).Hash
    $lock = [IO.File]::Open($settingsExe, [IO.FileMode]::Open,
        [IO.FileAccess]::Read, [IO.FileShare]::Read)
    try {
        $blockedUpgrade = Start-Process -FilePath $Installer -ArgumentList '/S' -Wait -PassThru
        if ($blockedUpgrade.ExitCode -ne 28) {
            throw "Upgrade with a locked executable must return 28, got $($blockedUpgrade.ExitCode)"
        }
        if ((Get-Item -LiteralPath $deploymentMarker).LastWriteTimeUtc -ne $markerBefore) {
            throw 'Blocked upgrade modified installation state'
        }
        if ((Get-FileHash -LiteralPath $settingsExe).Hash -ne $exeHashBefore) {
            throw 'Blocked upgrade modified the settings executable'
        }
    } finally {
        $lock.Dispose()
    }
    Write-Host 'Verified locked executable blocks upgrade without changing the deployment marker.'

    # A directory held without FILE_SHARE_DELETE prevents complete removal.
    # An upgrade must detect it before replacing program binaries or scheme files.
    $schemeDir = Join-Path $root 'data'
    $scheme = Join-Path $schemeDir 'wanxiang.schema.yaml'
    $schemeHash = (Get-FileHash -LiteralPath $scheme).Hash
    # FILE_LIST_DIRECTORY (0x0001), not FILE_READ_ATTRIBUTES: metadata-only
    # handles do not enforce the read/write/delete sharing restrictions.
    $dirLock = [WanxiangPathCheck]::CreateFile($schemeDir, 0x0001, 3, [IntPtr]::Zero,
        3, 0x02000000, [IntPtr]::Zero)
    if ($dirLock.IsInvalid) { $dirLock.Dispose(); throw 'Cannot open scheme directory lock fixture' }
    try {
        # Self-check the fixture using the same DELETE access as UpgradePreflight.
        # A successful probe here would mean the fixture does not actually lock
        # the directory against deletion; never mistake that for an installer bug.
        $probe = [WanxiangPathCheck]::CreateFile($schemeDir, 0x10000, 7, [IntPtr]::Zero,
            3, 0x02200000, [IntPtr]::Zero)
        $canDelete = -not $probe.IsInvalid
        $probe.Dispose()
        if ($canDelete) { throw 'Scheme directory lock fixture does not block DELETE access' }
        $blockedUpgrade = Start-Process -FilePath $Installer -ArgumentList '/S' -Wait -PassThru
        if ($blockedUpgrade.ExitCode -ne 28) {
            throw "Upgrade with locked scheme directory must return 28, got $($blockedUpgrade.ExitCode)"
        }
        if ((Get-Item -LiteralPath $deploymentMarker).LastWriteTimeUtc -ne $markerBefore -or
            (Get-FileHash -LiteralPath $settingsExe).Hash -ne $exeHashBefore -or
            (Get-FileHash -LiteralPath $scheme).Hash -ne $schemeHash) {
            throw 'Blocked scheme upgrade modified the installation'
        }
    } finally {
        $dirLock.Dispose()
    }
    Write-Host 'Verified scheme directory lock blocks upgrade before replacement.'

    # A locked descendant must fail before any part of the active scheme is
    # deleted, not merely when trying to remove its now nonempty root.
    $obsoleteDir = Join-Path $schemeDir 'wanxiang-ci-obsolete'
    New-Item -ItemType Directory -Path $obsoleteDir -Force | Out-Null
    $obsoleteFile = Join-Path $obsoleteDir 'old-only.lua'
    Set-Content -LiteralPath $obsoleteFile -Value $token
    $childLock = [IO.File]::Open($obsoleteFile, [IO.FileMode]::Open,
        [IO.FileAccess]::Read, [IO.FileShare]::Read)
    try {
        $blockedUpgrade = Start-Process -FilePath $Installer -ArgumentList '/S' -Wait -PassThru
        if ($blockedUpgrade.ExitCode -ne 28) {
            throw "Upgrade with locked scheme descendant must return 28, got $($blockedUpgrade.ExitCode)"
        }
        if ((Get-Item -LiteralPath $deploymentMarker).LastWriteTimeUtc -ne $markerBefore -or
            (Get-FileHash -LiteralPath $settingsExe).Hash -ne $exeHashBefore -or
            (Get-FileHash -LiteralPath $scheme).Hash -ne $schemeHash) {
            throw 'Blocked descendant changed the active installation'
        }
    } finally {
        $childLock.Dispose()
    }
    Write-Host 'Verified locked scheme descendant prevents destructive upgrade.'

    # Old failed installers can leave data.next / data.previous. Neither is
    # ever restored or merged. A busy legacy residue must also block cleanup.
    $stagedDir = Join-Path $root 'data.next'
    New-Item -ItemType Directory -Path $stagedDir -Force | Out-Null
    $stagedFile = Join-Path $stagedDir 'wanxiang-ci-stale.txt'
    Set-Content -LiteralPath $stagedFile -Value $token
    $stageLock = [IO.File]::Open($stagedFile, [IO.FileMode]::Open,
        [IO.FileAccess]::Read, [IO.FileShare]::Read)
    try {
        $blockedUpgrade = Start-Process -FilePath $Installer -ArgumentList '/S' -Wait -PassThru
        if ($blockedUpgrade.ExitCode -ne 28) {
            throw "Upgrade with locked legacy scheme residue must return 28, got $($blockedUpgrade.ExitCode)"
        }
        if ((Get-Item -LiteralPath $deploymentMarker).LastWriteTimeUtc -ne $markerBefore -or
            (Get-FileHash -LiteralPath $scheme).Hash -ne $schemeHash) {
            throw 'Busy legacy residue changed active scheme or deployment marker'
        }
    } finally {
        $stageLock.Dispose()
    }
    $previousDir = Join-Path $root 'data.previous'
    New-Item -ItemType Directory -Path $previousDir -Force | Out-Null
    Set-Content -LiteralPath (Join-Path $previousDir 'wanxiang-ci-stale.txt') -Value $token
    Write-Host 'Verified locked legacy residue blocks upgrade and can be retried.'

    # Preflight may have stopped the service during the deliberately failed upgrade.
    # Recover it before exercising a successful upgrade with a live service.
    $start = Start-Process -FilePath (Join-Path $root 'WanxiangServer.exe') -ArgumentList '/start' -PassThru
    $start.Dispose()
    $oldService = Wait-ServiceReady

    # Reproduce upgrading while the actual, idle unified settings center
    # remains open. The installer must close it gracefully and wait for exit.
    $settings = Start-Process -FilePath $settingsExe -PassThru
    try {
        $window = [IntPtr]::Zero
        $deadline = [DateTime]::UtcNow.AddSeconds(45)
        while ([DateTime]::UtcNow -lt $deadline) {
            if ($settings.HasExited) { throw 'Settings process exited before its window opened' }
            $candidate = [WanxiangPathCheck]::FindSettingsWindow()
            if ($candidate -ne [IntPtr]::Zero) {
                [uint32]$windowProcess = 0
                [void][WanxiangPathCheck]::GetWindowThreadProcessId($candidate, [ref]$windowProcess)
                if ($windowProcess -eq $settings.Id) { $window = $candidate; break }
            }
            Start-Sleep -Milliseconds 100
        }
        if ($window -eq [IntPtr]::Zero) { throw 'Settings window did not open' }
        [void](Wait-GuideControl $settings $window 'Static' '配色')
        [void](Wait-GuideControl $settings $window 'Button' '输入方案')
        Write-Host 'Upgrade using the registered custom install root with settings window open'
        Run-Silent $Installer
        if (-not $settings.WaitForExit(5000)) { throw 'Upgrade left the settings process running' }
    } finally {
        # Disposable CI cleanup only, never a production installer action.
        if (-not $settings.HasExited) { Stop-Process -Id $settings.Id -Force -ErrorAction SilentlyContinue }
        $settings.Dispose()
    }
    Check-Original
    Check-InstallRoot
    Check-StartMenu
    Check-Payload
    if ((Test-Path -LiteralPath $stagedDir) -or (Test-Path -LiteralPath $previousDir) -or
        (Test-Path -LiteralPath $obsoleteDir)) {
        throw 'Successful upgrade did not completely remove old shared scheme directories'
    }
    Write-Host 'Verified clean data replacement: no old files or backup directories; manifest matches all new files.'
    $updatedService = Wait-ServiceReady $oldService 300
    if ((Get-Item -LiteralPath $stamp -Force).LastWriteTimeUtc -le $before) {
        throw 'Upgrade did not automatically refresh the workspace'
    }
    if ([WanxiangPathCheck]::FindSettingsWindow() -ne [IntPtr]::Zero) {
        throw 'Upgrade unexpectedly opened the optional wizard'
    }
    Check-IncompleteGuide $updatedService
    if ((Get-Content -LiteralPath $ourFile -Raw).Trim() -ne $token) { throw 'Upgrade removed user data' }
    # The old error 30 was reproduced by a missing or failing optional
    # language-list helper. Also simulate incomplete system / installed DLLs.
    # A repair installation must restore them without first requiring uninstall.
    $languageScript = Join-Path $root 'WanxiangLanguageProfile.ps1'
    $installedDll = Join-Path $root 'wanxiang.dll'
    $missingDll = Join-Path $env:WINDIR 'SysWOW64/wanxiang.dll'
    $savedDll = "$missingDll.ci-$token"
    Remove-Item -LiteralPath $languageScript, $installedDll -Force
    Move-Item -LiteralPath $missingDll -Destination $savedDll
    try {
        Run-Silent $Installer
        Check-InstallRoot
        [void](Wait-ServiceReady 0 300)
        foreach ($file in @($languageScript, $installedDll, $missingDll)) {
            if (-not (Test-Path -LiteralPath $file)) { throw "Repair did not restore $file" }
        }
        if ((Get-Content -LiteralPath $ourFile -Raw).Trim() -ne $token) {
            throw 'Repair removed user data'
        }
        Write-Host 'Verified repair over missing script and TSF DLLs without uninstall.'
        # Reproduce the same fault again, this time require successful
        # uninstallation even though neither x86 DLL is available to regsvr32.
        Remove-Item -LiteralPath $languageScript, $installedDll -Force
        Remove-Item -LiteralPath $savedDll -Force -ErrorAction SilentlyContinue
        $savedDll = "$missingDll.ci-uninstall-$token"
        Move-Item -LiteralPath $missingDll -Destination $savedDll
        Run-Silent (Join-Path $root 'uninstall.exe')
        if (Test-Path $reg) { throw 'Optional language helper blocked uninstall' }
        $clsid = '{CB0B825B-73F3-5BA8-8BDD-16542F398D0D}'
        foreach ($view in @([Microsoft.Win32.RegistryView]::Registry32,
                            [Microsoft.Win32.RegistryView]::Registry64)) {
            foreach ($hive in @([Microsoft.Win32.RegistryHive]::LocalMachine,
                                [Microsoft.Win32.RegistryHive]::CurrentUser)) {
                $key = [Microsoft.Win32.RegistryKey]::OpenBaseKey($hive, $view)
                try {
                    foreach ($path in @("Software\Classes\CLSID\$clsid",
                                        "Software\Microsoft\CTF\TIP\$clsid")) {
                        $leftover = $key.OpenSubKey($path)
                        if ($null -ne $leftover) {
                            $leftover.Dispose()
                            throw "TSF registration survived uninstall: $hive $view $path"
                        }
                    }
                } finally { $key.Dispose() }
            }
        }
        Write-Host 'Verified missing script and DLLs do not block native TSF unregistration.'
    } finally {
        if (Test-Path -LiteralPath $savedDll) {
            if ((Test-Path $reg) -and -not (Test-Path -LiteralPath $missingDll)) {
                Move-Item -LiteralPath $savedDll -Destination $missingDll
            } else {
                Remove-Item -LiteralPath $savedDll -Force -ErrorAction SilentlyContinue
            }
        }
    }
    Check-Original
    if (Test-Path $reg) { throw 'Product registration remains after uninstall' }
    if (Test-Path -LiteralPath $startMenu) { throw 'Start menu folder remains after uninstall' }
    if ((Get-Content -LiteralPath $ourFile -Raw).Trim() -ne $token) { throw 'Uninstall removed user data' }
    # Recreate the residual registry state of a manually deleted install.
    # Use a new nonexistent custom path so this also verifies that a stale
    # registration is repaired in place rather than falling back to Program Files.
    $root = Join-Path $env:ProgramFiles "Wanxiang CI Recovery $token"
    if (Test-Path -LiteralPath $root) { throw 'Recovery directory unexpectedly exists' }
    New-Item -Path $reg -Force | Out-Null
    New-ItemProperty -Path $reg -Name InstallDir -Value $root -PropertyType String -Force | Out-Null
    New-ItemProperty -Path $reg -Name WanxiangRoot -Value $root -PropertyType String -Force | Out-Null
    Run-Silent $Installer
    Check-InstallRoot
    Check-StartMenu
    [void](Wait-ServiceReady 0 300)
    if ((Get-Content -LiteralPath $ourFile -Raw).Trim() -ne $token) {
        throw 'Recovery installation removed user data'
    }
    Run-Silent (Join-Path $root 'uninstall.exe')
    if (Test-Path $reg) { throw 'Product registration remains after recovery uninstall' }
    Check-Original
    if ((Get-Content -LiteralPath $ourFile -Raw).Trim() -ne $token) {
        throw 'Recovery uninstall removed user data'
    }
    Write-Host 'Verified reinstall over missing registered directory, live input and preservation of user data.'
    Write-Host 'Install, redeploy, reinstall, uninstall and original namespace isolation passed.'
} finally {
    # Remove just the test sentinels, not existing input-method data.
    Remove-ItemProperty -Path $oldReg -Name 'WanxiangCISentinel' -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $oldFile,$ourFile -Force -ErrorAction SilentlyContinue
}
