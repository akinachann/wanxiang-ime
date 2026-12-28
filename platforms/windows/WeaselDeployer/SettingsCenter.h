#pragma once
#include <windows.h>

class Configurator;
inline constexpr int kUserDirectoryChanged = 0x5744;

// Shared by the interactive entry points and the existing window.
inline constexpr wchar_t kWanxiangSettingsWindowClass[] = L"WanxiangSettingsCenter";
inline constexpr UINT kActivateWanxiangSettings = WM_APP + 54;
inline constexpr WPARAM kDownloadModel = 4;
inline constexpr WPARAM kInstallWithModel = 5;
// Accepted only by an idle existing settings owner; never activate its UI.
inline constexpr UINT kRequestBackgroundMaintenance = WM_APP + 57;

// The first-run wizard and ordinary settings share the same window.
int RunSettingsCenter(Configurator& configurator, bool installing,
                      bool dictionary_page = false, bool download_model = false);
