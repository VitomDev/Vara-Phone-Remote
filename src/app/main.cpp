#include "app/theme.h"
#include "app/tray_app.h"
#include "core/tls.h"

#include <commctrl.h>
#include <objbase.h>

#include <cwchar>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int) {
    // "--background" is used by the Start with Windows entry and by silent
    // upgrades: start in the notification area without opening the window.
    const bool startedInBackground = wcsstr(commandLine, L"--background") != nullptr;

    // The uninstaller removes the certificate's key from the key store.
    if (wcsstr(commandLine, L"--remove-certificate") != nullptr) {
        vara::TlsCertificate::DeleteKey(vara::kTlsKeyName);
        return 0;
    }

    // One instance per user session. A second launch opens the running one's
    // window.
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\VaraPhoneRemote.SingleInstance");
    // Access denied: the running one is elevated and its mutex can't be opened.
    if (const DWORD error = GetLastError(); error == ERROR_ALREADY_EXISTS || (!mutex && error == ERROR_ACCESS_DENIED)) {
        if (HWND running = FindWindowW(vara::kTrayWindowClass, nullptr); running && !startedInBackground) {
            AllowSetForegroundWindow(ASFW_ANY);
            PostMessageW(running, vara::WM_APP_SHOW_WINDOW, 0, 0);
        }
        return 0;
    }

    // The shell's known folders are COM.
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return 1;
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);
    vara::EnableDarkMenus();

    int exitCode = 0;
    {
        vara::TrayApp app;
        if (app.Initialize(instance, startedInBackground)) {
            MSG message;
            while (GetMessageW(&message, nullptr, 0, 0) > 0) {
                if (app.PreTranslate(message)) continue;
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        } else {
            exitCode = 1;
        }
    }
    CoUninitialize();
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    return exitCode;
}
