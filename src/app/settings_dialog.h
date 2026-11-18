#pragma once

#include "core/settings.h"

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace vara {

// Applies confirmed settings (saves, restarts what changed, sets autostart).
// Returns false with a message when they cannot be used.
using ApplySettings = std::function<bool(const Settings& settings, bool autostart, std::wstring& error)>;

// The small Settings window. Modal; a second request focuses the open one.
// `forgetDevices` runs at once, from its own button.
void ShowSettingsDialog(HINSTANCE instance, HWND owner, const Settings& current, const ApplySettings& apply,
                        const std::function<void()>& forgetDevices);

}  // namespace vara
