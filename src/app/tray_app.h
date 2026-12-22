#pragma once

#include "app/laser_overlay.h"
#include "app/main_window.h"
#include "core/input.h"
#include "core/mdns.h"
#include "core/server.h"
#include "core/settings.h"
#include "core/tls.h"

#include <windows.h>
#include <shellapi.h>

#include <set>
#include <string>
#include <vector>

namespace vara {

inline constexpr wchar_t kTrayWindowClass[] = L"VaraPhoneRemoteTray";
inline constexpr UINT WM_APP_SHOW_WINDOW = WM_APP + 12;

// The application: the server, the input it sends to Windows, the tray icon
// and the main window. Closing the window keeps Vara ready in the
// notification area; Exit in the tray menu ends it.
class TrayApp {
public:
    TrayApp();
    ~TrayApp();
    bool Initialize(HINSTANCE instance, bool startedInBackground);
    bool PreTranslate(MSG& message);

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

    void AddTrayIcon();
    void UpdateTrayTip();
    // The icon shows a green dot while a phone is connected.
    void UpdateTrayIcon();
    void ShowTrayMenu(POINT point);
    void Notify(const std::wstring& message);

    void StartServer();
    void PauseServer();
    // Without a certificate: whether to go on unencrypted, until Vara exits.
    void AskNotSecure();
    void NewLink();
    void CheckNetwork();
    void OnDevicesChanged();
    // Asks the PC's user about each phone that isn't allowed yet.
    void AskApprovals();
    void RunCommands();
    void RunPower(const std::string& action);

    void ShowWindow();
    void OnWindowClosed();
    // The window's close button: keep running in the background, or exit.
    void OnCloseRequested();
    void CopyLink();
    void OpenSettings();
    bool ApplySettings(const Settings& settings, bool autostart, std::wstring& error);
    void ForgetDevices();
    void ToggleAutostart();
    void Exit();

    ViewState View() const;
    size_t ConnectedCount() const;

    HINSTANCE instance_ = nullptr;
    HWND window_ = nullptr;
    UINT taskbarCreatedMessage_ = 0;
    NOTIFYICONDATAW icon_{};
    bool exiting_ = false;
    bool closeHintShown_ = false;
    bool asking_ = false;
    bool allowNotSecure_ = false;
    // Without encryption anyone on the network may read the link and the
    // phones' ids: these are used then, instead of the ones in the settings,
    // and are gone once the connection is secure or Vara exits.
    std::string notSecureToken_;
    std::set<std::string> notSecureDevices_;

    Settings settings_;
    Server server_;
    MdnsResponder mdns_;
    TlsCertificate certificate_;
    InputInjector input_;
    LaserOverlay laser_;
    std::string hostLabel_;  // vara-<pc>, the stable link's name
    HICON idleIcon_ = nullptr;
    HICON liveIcon_ = nullptr;
    bool showingLive_ = false;
    MainWindow mainWindow_;
    std::string touchIcon_;
    std::wstring pcName_;

    ServerState state_ = ServerState::NoNetwork;
    uint32_t address_ = 0;
    ULONGLONG lastNetworkCheck_ = 0;
    // The monitor the phone points at: where the pointer was when it was
    // last centered.
    RECT pointMonitor_{};
    bool hasPointMonitor_ = false;
    std::vector<Device> devices_;
    std::wstring trayTip_;
};

}  // namespace vara
