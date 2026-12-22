#include "app/tray_app.h"
#include "app/vitool_tray.h"

#include "app/resource.h"
#include "app/settings_dialog.h"
#include "app/theme.h"
#include "core/http.h"
#include "core/network.h"
#include "core/paths.h"

#include <commctrl.h>
#include <powrprof.h>
#include <shellscalingapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>

namespace vara {

namespace {

constexpr UINT WM_APP_TRAY = WM_APP + 10;
constexpr UINT WM_APP_SERVER = WM_APP + 11;
constexpr UINT WM_APP_ASK_NOT_SECURE = WM_APP + 13;

constexpr UINT_PTR kTickTimer = 1;
constexpr UINT kTickMs = 1000;
constexpr ULONGLONG kNetworkCheckMs = 10'000;

enum MenuId {
    kMenuOpen = 1,
    kMenuCopyLink,
    kMenuPauseResume,
    kMenuSettings,
    kMenuAutostart,
    kMenuExit,
};

std::wstring ComputerName() {
    wchar_t name[256]{};
    DWORD size = static_cast<DWORD>(std::size(name));
    if (!GetComputerNameExW(ComputerNameDnsHostname, name, &size)) return L"your PC";
    return name;
}

// The PNG embedded for the phone's home screen.
std::string LoadTouchIcon(HINSTANCE instance) {
    HRSRC resource = FindResourceW(instance, MAKEINTRESOURCEW(IDR_TOUCH_ICON), RT_RCDATA);
    if (!resource) return {};
    HGLOBAL loaded = LoadResource(instance, resource);
    const void* data = loaded ? LockResource(loaded) : nullptr;
    if (!data) return {};
    return std::string(static_cast<const char*>(data), SizeofResource(instance, resource));
}

// The app icon with a green dot in its lower right corner.
HICON CreateLiveIcon(HICON base, int size) {
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), size, -size, 1, 32, BI_RGB};
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    HBITMAP color = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!color) {
        DeleteDC(dc);
        return nullptr;
    }
    HGDIOBJ previous = SelectObject(dc, color);
    DrawIconEx(dc, 0, 0, base, size, size, 0, nullptr, DI_NORMAL);
    SelectObject(dc, previous);
    DeleteDC(dc);

    // Premultiplied BGRA; a white ring around the dot keeps it apart from the logo.
    auto* pixels = static_cast<uint32_t*>(bits);
    const float radius = size * 0.24f;
    const float ring = std::max(1.0f, size * 0.07f);
    const float cx = size - radius - 0.5f;
    const float cy = size - radius - 0.5f;
    const auto blend = [](uint32_t under, uint32_t r, uint32_t g, uint32_t b, float alpha) {
        const auto channel = [&](int shift, uint32_t value) {
            const float u = static_cast<float>((under >> shift) & 0xFF);
            return static_cast<uint32_t>(u * (1 - alpha) + value * alpha + 0.5f) << shift;
        };
        return channel(24, 255) | channel(16, r) | channel(8, g) | channel(0, b);
    };
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float distance = std::hypot(x + 0.5f - cx - 0.5f, y + 0.5f - cy - 0.5f);
            uint32_t& pixel = pixels[y * size + x];
            const float outer = std::clamp(radius + ring - distance + 0.5f, 0.0f, 1.0f);
            if (outer > 0) pixel = blend(pixel, 255, 255, 255, outer);
            const float inner = std::clamp(radius - distance + 0.5f, 0.0f, 1.0f);
            if (inner > 0) pixel = blend(pixel, 40, 180, 90, inner);
        }
    }
    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO icon{TRUE, 0, 0, mask, color};
    HICON result = CreateIconIndirect(&icon);
    DeleteObject(mask);
    DeleteObject(color);
    return result;
}

// Keeps what is on the clipboard now out of its history (Win+V), the copy
// synced to other devices, and clipboard managers that respect it.
void ExcludeFromClipboardHistory() {
    for (const wchar_t* name : {L"ExcludeClipboardContentFromMonitorProcessing", L"CanIncludeInClipboardHistory",
                                L"CanUploadToCloudClipboard"}) {
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DWORD));  // 0: no
        if (memory && !SetClipboardData(RegisterClipboardFormatW(name), memory)) GlobalFree(memory);
    }
}

// For the link: whoever has it can ask to control this PC.
bool CopySecretToClipboard(HWND owner, const std::wstring& text) {
    if (!OpenClipboard(owner)) return false;
    EmptyClipboard();
    ExcludeFromClipboardHistory();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    bool done = false;
    if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        memcpy(GlobalLock(memory), text.c_str(), bytes);
        GlobalUnlock(memory);
        done = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
        if (!done) GlobalFree(memory);
    }
    CloseClipboard();
    return done;
}

// The scale of the monitor at `point`: touchpad motion is in the phone's
// page pixels, which should feel the same on any screen.
double MonitorScale(POINT point) {
    UINT dpiX = 96, dpiY = 96;
    GetDpiForMonitor(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
    return dpiX / 96.0;
}

MouseButton ButtonFromName(const std::string& name) {
    if (name == "r") return MouseButton::Right;
    if (name == "m") return MouseButton::Middle;
    return MouseButton::Left;
}

// Asks whether to allow a phone. The question may show up while the user is
// typing: for a moment no button works, "Don't allow" is the default, and
// neither button has a letter that presses it.
bool AskToAllow(HWND owner, HINSTANCE instance, const std::wstring& question, const std::wstring& details) {
    constexpr int kAllow = 100;
    constexpr int kRefuse = 101;
    constexpr DWORD kDelayMs = 1500;
    const TASKDIALOG_BUTTON buttons[] = {{kAllow, L"Allow"}, {kRefuse, L"Don't allow"}};
    bool active = false;
    TASKDIALOGCONFIG dialog{sizeof(dialog)};
    dialog.hwndParent = owner;
    dialog.hInstance = instance;
    dialog.dwFlags = TDF_CALLBACK_TIMER | TDF_SIZE_TO_CONTENT;
    dialog.pszWindowTitle = L"Vara Phone Remote";
    dialog.pszMainIcon = MAKEINTRESOURCEW(IDI_VARA);
    dialog.pszMainInstruction = question.c_str();
    dialog.pszContent = details.c_str();
    dialog.cButtons = static_cast<UINT>(std::size(buttons));
    dialog.pButtons = buttons;
    dialog.nDefaultButton = kRefuse;
    dialog.lpCallbackData = reinterpret_cast<LONG_PTR>(&active);
    dialog.pfCallback = [](HWND window, UINT notification, WPARAM wParam, LPARAM, LONG_PTR data) -> HRESULT {
        bool& ready = *reinterpret_cast<bool*>(data);
        switch (notification) {
            case TDN_CREATED:
                SendMessageW(window, TDM_ENABLE_BUTTON, kAllow, FALSE);
                SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
                SetForegroundWindow(window);
                break;
            case TDN_TIMER:  // wParam: milliseconds since it opened
                if (!ready && wParam >= kDelayMs) {
                    ready = true;
                    SendMessageW(window, TDM_ENABLE_BUTTON, kAllow, TRUE);
                }
                break;
            case TDN_BUTTON_CLICKED:
                if (!ready) return S_FALSE;  // stays open
                break;
        }
        return S_OK;
    };
    int chosen = 0;
    return SUCCEEDED(TaskDialogIndirect(&dialog, &chosen, nullptr, nullptr)) && chosen == kAllow;
}

bool EnableShutdownPrivilege() {
    HANDLE token;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) return false;
    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    const bool ok = LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &privileges.Privileges[0].Luid) &&
                    AdjustTokenPrivileges(token, FALSE, &privileges, 0, nullptr, nullptr) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return ok;
}

}  // namespace

TrayApp::TrayApp() = default;

TrayApp::~TrayApp() { server_.Stop(); }

bool TrayApp::Initialize(HINSTANCE instance, bool startedInBackground) {
    instance_ = instance;
    settings_ = Settings::Load();
    if (settings_.token.empty()) {
        settings_.token = GenerateToken();
        settings_.Save();
    }
    touchIcon_ = LoadTouchIcon(instance);
    pcName_ = ComputerName();
    hostLabel_ = LinkHostLabel(pcName_);

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.lpszClassName = kTrayWindowClass;
    if (!RegisterClassExW(&wc)) return false;
    // A hidden top-level window rather than a message-only one: it must
    // receive the TaskbarCreated broadcast, and the installer finds it by class.
    window_ = CreateWindowExW(0, kTrayWindowClass, L"Vara Phone Remote", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    if (!window_) return false;
    server_.SetNotifyWindow(window_, WM_APP_SERVER);
    laser_.Create(instance);

    taskbarCreatedMessage_ = RegisterWindowMessageW(L"TaskbarCreated");
    AddTrayIcon();

    mainWindow_.view = [this] { return View(); };
    mainWindow_.onCopyLink = [this] { CopyLink(); };
    mainWindow_.onNewLink = [this] { NewLink(); };
    mainWindow_.onPauseResume = [this] {
        if (state_ == ServerState::Running) {
            PauseServer();
        } else {
            StartServer();
        }
    };
    mainWindow_.onSettings = [this] { OpenSettings(); };
    mainWindow_.onCloseRequested = [this] { OnCloseRequested(); };
    mainWindow_.onClosed = [this] { OnWindowClosed(); };
    if (!mainWindow_.Create(instance)) return false;

    StartServer();
    SetTimer(window_, kTickTimer, kTickMs, nullptr);
    if (!startedInBackground) mainWindow_.Show();
    return true;
}

bool TrayApp::PreTranslate(MSG& message) { return mainWindow_.PreTranslate(message); }

size_t TrayApp::ConnectedCount() const {
    return static_cast<size_t>(std::count_if(devices_.begin(), devices_.end(), [](const Device& device) { return device.approved; }));
}

// --- Tray icon ---------------------------------------------------------------

void TrayApp::AddTrayIcon() {
    icon_ = {sizeof(icon_)};
    icon_.hWnd = window_;
    icon_.uID = 1;
    icon_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    icon_.uCallbackMessage = WM_APP_TRAY;
    if (!idleIcon_) {
        LoadIconMetric(instance_, MAKEINTRESOURCEW(IDI_VARA), LIM_SMALL, &idleIcon_);
        liveIcon_ = CreateLiveIcon(idleIcon_, GetSystemMetrics(SM_CXSMICON));
    }
    showingLive_ = ConnectedCount() > 0 && liveIcon_;
    icon_.hIcon = showingLive_ ? liveIcon_ : idleIcon_;
    wcscpy_s(icon_.szTip, L"Vara Phone Remote");
    vitool_tray::NotifyIcon(NIM_ADD, &icon_);
    icon_.uVersion = NOTIFYICON_VERSION_4;
    vitool_tray::NotifyIcon(NIM_SETVERSION, &icon_);
    trayTip_.clear();
    UpdateTrayTip();
}

void TrayApp::UpdateTrayTip() {
    std::wstring tip = L"Vara Phone Remote · ";
    const size_t connected = ConnectedCount();
    switch (state_) {
        case ServerState::Running:
            tip += connected == 0   ? L"waiting for a phone"
                   : connected == 1 ? L"1 phone connected"
                                    : std::to_wstring(connected) + L" phones connected";
            break;
        case ServerState::Paused: tip += L"paused"; break;
        case ServerState::NoNetwork: tip += L"no local network"; break;
        case ServerState::PortBusy: tip += L"could not start"; break;
        case ServerState::NotSecure: tip += L"no secure connection"; break;
    }
    if (tip == trayTip_) return;
    trayTip_ = tip;
    wcsncpy_s(icon_.szTip, tip.c_str(), _TRUNCATE);
    NOTIFYICONDATAW data = icon_;
    data.uFlags = NIF_TIP | NIF_SHOWTIP;
    vitool_tray::NotifyIcon(NIM_MODIFY, &data);
}

void TrayApp::UpdateTrayIcon() {
    const bool live = ConnectedCount() > 0 && liveIcon_;
    if (live == showingLive_) return;
    showingLive_ = live;
    icon_.hIcon = live ? liveIcon_ : idleIcon_;
    NOTIFYICONDATAW data = icon_;
    data.uFlags = NIF_ICON;
    vitool_tray::NotifyIcon(NIM_MODIFY, &data);
}

void TrayApp::ShowTrayMenu(POINT point) {
    const bool running = state_ == ServerState::Running;
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kMenuOpen, L"Open Vara");
    AppendMenuW(menu, MF_STRING | (running ? 0 : MF_GRAYED), kMenuCopyLink, L"Copy link");
    AppendMenuW(menu, MF_STRING | (state_ == ServerState::NoNetwork ? MF_GRAYED : 0), kMenuPauseResume,
                running ? L"Pause" : L"Resume");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuSettings, L"Settings");
    AppendMenuW(menu, MF_STRING | (IsAutostartEnabled() ? MF_CHECKED : 0), kMenuAutostart, L"Start with Windows");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, L"Exit Vara");
    SetMenuDefaultItem(menu, kMenuOpen, FALSE);

    // Required so the menu closes when clicking elsewhere.
    SetForegroundWindow(window_);
    const UINT command = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, point.x, point.y, window_, nullptr);
    DestroyMenu(menu);
    switch (command) {
        case kMenuOpen: ShowWindow(); break;
        case kMenuCopyLink: CopyLink(); break;
        case kMenuPauseResume:
            if (running) {
                PauseServer();
            } else {
                StartServer();
            }
            break;
        case kMenuSettings: OpenSettings(); break;
        case kMenuAutostart: ToggleAutostart(); break;
        case kMenuExit: Exit(); break;
    }
    mainWindow_.Refresh();
}

void TrayApp::Notify(const std::wstring& message) {
    NOTIFYICONDATAW data = icon_;
    data.uFlags = NIF_INFO;
    data.dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
    wcscpy_s(data.szInfoTitle, L"Vara Phone Remote");
    wcsncpy_s(data.szInfo, message.c_str(), _TRUNCATE);
    vitool_tray::NotifyIcon(NIM_MODIFY, &data);
}

// --- Server ---------------------------------------------------------------------

void TrayApp::StartServer() {
    server_.Stop();
    mdns_.Stop();
    RunCommands();  // lets go of anything the phones held
    devices_.clear();
    const auto address = FindLocalAddress();
    lastNetworkCheck_ = GetTickCount64();
    if (!address) {
        state_ = ServerState::NoNetwork;
    } else {
        address_ = *address;
        const std::string host = hostLabel_ + ".local";
        // Made once and kept: a phone that accepted it isn't asked again.
        const auto certificateFile = DataDirectory() / L"certificate.cer";
        if (!certificate_.IsLoaded() && !certificate_.Load(certificateFile, kTlsKeyName, host)) {
            // A damaged key can be in the way of a new one.
            TlsCertificate::DeleteKey(kTlsKeyName);
            certificate_.Load(certificateFile, kTlsKeyName, host);
        }
        if (!certificate_.IsLoaded() && !allowNotSecure_) {
            // Never unencrypted without asking. Asked later: this may run
            // while Vara is starting.
            state_ = ServerState::NotSecure;
            PostMessageW(window_, WM_APP_ASK_NOT_SECURE, 0, 0);
            UpdateTrayTip();
            UpdateTrayIcon();
            mainWindow_.Refresh();
            return;
        }
        ServerOptions options;
        options.address = address_;
        options.port = settings_.port;
        const bool secure = certificate_.IsLoaded();
        if (secure) {
            notSecureToken_.clear();
            notSecureDevices_.clear();
        } else if (notSecureToken_.empty()) {
            notSecureToken_ = GenerateToken();
        }
        options.token = secure ? settings_.token : notSecureToken_;
        options.pcName = pcName_;
        options.touchIcon = touchIcon_;
        options.tls = certificate_.Credentials();
        options.requireApproval = settings_.approveNewDevices;
        options.allowPower = settings_.allowPower;
        if (secure) {
            for (const auto& device : settings_.devices) options.approvedDevices.insert(device.first);
        } else {
            options.approvedDevices = notSecureDevices_;
        }
        // The stable link: the PC answers its own .local name, so a saved
        // link survives a new IP. Without the responder, the IP it is.
        if (settings_.stableLink && mdns_.Start(host, address_)) options.hostName = host;
        state_ = server_.Start(options) ? ServerState::Running : ServerState::PortBusy;
        if (state_ != ServerState::Running) mdns_.Stop();
    }
    UpdateTrayTip();
    UpdateTrayIcon();
    mainWindow_.Refresh();
}

void TrayApp::PauseServer() {
    server_.Stop();
    mdns_.Stop();
    RunCommands();
    devices_.clear();
    laser_.SetMode(LaserMode::Off);
    state_ = ServerState::Paused;
    UpdateTrayTip();
    UpdateTrayIcon();
    mainWindow_.Refresh();
}

void TrayApp::AskApprovals() {
    // One question at a time; phones that connect meanwhile are asked next.
    if (asking_) return;
    asking_ = true;
    while (const auto device = server_.PendingApproval()) {
        const std::wstring question = L"Allow " + device->name + L" (" + FormatIPv4(device->address) + L") to control this PC?";
        HWND owner = mainWindow_.IsVisible() ? mainWindow_.window() : nullptr;
        const bool secure = server_.IsSecure();
        const bool allow = AskToAllow(owner, instance_, question,
                                      std::wstring(L"It could move the mouse, type and press keys with Vara.\n\n") +
                                          (secure ? L"Allow it only if it's your phone. Vara remembers your answer."
                                                  : L"Allow it only if it's your phone. Vara remembers your answer until you exit it."));
        if (exiting_) break;
        // Asked over the other kind of connection, which ended meanwhile.
        if (server_.IsSecure() != secure) continue;
        if (allow && !secure) {
            notSecureDevices_.insert(device->deviceId);
        } else if (allow) {
            settings_.devices[device->deviceId] = device->name;
            settings_.Save();
        }
        server_.AnswerApproval(*device, allow);
    }
    asking_ = false;
}

void TrayApp::AskNotSecure() {
    if (asking_ || exiting_ || state_ != ServerState::NotSecure) return;
    asking_ = true;
    const int answer = MessageBoxW(
        mainWindow_.IsVisible() ? mainWindow_.window() : nullptr,
        L"Vara could not make its certificate, so the connection with the phone can't be encrypted.\n\n"
        L"If you go on, everything you type on the phone and the link itself travel unencrypted: anyone on this network "
        L"could read them and control this PC. The pointer won't work either, only the touchpad and the keys.\n\n"
        L"Phones need to scan the code again: this connection has a link of its own, which ends with it.\n\n"
        L"Go on without encryption, until you exit Vara?",
        L"Vara Phone Remote", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2 | MB_SETFOREGROUND | MB_TOPMOST);
    asking_ = false;
    if (exiting_ || answer != IDYES) return;
    allowNotSecure_ = true;
    if (state_ == ServerState::NotSecure) StartServer();
}

void TrayApp::NewLink() {
    if (ConnectedCount() > 0 &&
        MessageBoxW(mainWindow_.IsVisible() ? mainWindow_.window() : window_,
                    L"Phones connected now will be disconnected and need to scan the new code. Make a new link?",
                    L"Vara Phone Remote", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
        return;
    }
    if (server_.IsSecure()) {
        settings_.token = GenerateToken();
        settings_.Save();
    } else {
        notSecureToken_.clear();  // StartServer makes another
    }
    StartServer();
}

void TrayApp::CheckNetwork() {
    const ULONGLONG now = GetTickCount64();
    if (now - lastNetworkCheck_ < kNetworkCheckMs) return;
    lastNetworkCheck_ = now;
    // Right after changing networks the new address may not take a server yet,
    // and a busy port may be free later: keep trying.
    if (state_ == ServerState::PortBusy) {
        StartServer();
        return;
    }
    if (state_ != ServerState::Running && state_ != ServerState::NoNetwork) return;
    const auto address = FindLocalAddress();
    // Joined a network, or moved to another one: listen on the new address.
    if ((state_ == ServerState::NoNetwork && address) || (state_ == ServerState::Running && (!address || *address != address_))) {
        StartServer();
    }
}

void TrayApp::OnDevicesChanged() {
    std::vector<Device> current = server_.IsRunning() ? server_.Devices() : std::vector<Device>{};
    const auto connected = [](const std::vector<Device>& list, uint32_t id) {
        return std::any_of(list.begin(), list.end(), [id](const Device& device) { return device.id == id && device.approved; });
    };
    if (settings_.notifyConnections) {
        for (const Device& device : current) {
            if (device.approved && !connected(devices_, device.id)) Notify(device.name + L" is connected.");
        }
        for (const Device& device : devices_) {
            if (device.approved && !connected(current, device.id)) Notify(device.name + L" disconnected.");
        }
    }
    devices_ = std::move(current);
    // Nobody left to move the laser: take it off the screen.
    if (ConnectedCount() == 0) laser_.SetMode(LaserMode::Off);
    UpdateTrayTip();
    UpdateTrayIcon();
    mainWindow_.Refresh();
}

void TrayApp::RunCommands() {
    for (const DeviceCommand& item : server_.TakeCommands()) {
        if (item.disconnected) {
            input_.ReleaseAll(item.device);
            continue;
        }
        const Command& command = item.command;
        const bool laserOn = laser_.Mode() != LaserMode::Off;
        size_t done = 0;
        switch (command.type) {
            case CommandType::Move: {
                const double scale = MonitorScale(input_.Cursor());
                input_.MoveBy(command.x * scale, command.y * scale);
                break;
            }
            case CommandType::Point: {
                // The page knows where on the screen the phone points; the
                // screen is the one the pointer was on when last centered.
                if (!hasPointMonitor_) {
                    pointMonitor_ = MonitorRectAt(laserOn ? laser_.Position() : input_.Cursor());
                    hasPointMonitor_ = true;
                }
                const POINT target = PointOnMonitor(pointMonitor_, command.x, command.y);
                if (laserOn) {
                    laser_.MoveTo(target);
                } else {
                    input_.PointTo(target.x, target.y);
                }
                break;
            }
            case CommandType::Center:
                pointMonitor_ = MonitorRectAt(laserOn ? laser_.Position() : input_.Cursor());
                hasPointMonitor_ = true;
                if (laserOn) {
                    laser_.Center();
                } else {
                    input_.Center();
                }
                break;
            case CommandType::Button: input_.Button(ButtonFromName(command.name), command.state, item.device); break;
            case CommandType::Wheel: input_.Wheel(command.y, command.x); break;
            case CommandType::Key: done = input_.Key(command.name, command.state, item.device) ? 1 : 0; break;
            case CommandType::Text: done = input_.Type(command.text); break;
            case CommandType::Laser:
                laser_.SetMode(command.name == "dot" ? LaserMode::Dot : command.name == "spot" ? LaserMode::Spot : LaserMode::Off);
                break;
            case CommandType::Power:
                if (settings_.allowPower) RunPower(command.name);
                break;
            case CommandType::Release: input_.ReleaseAll(item.device); break;
            case CommandType::Ping: break;
        }
        server_.Report(item, done);
    }
}

void TrayApp::RunPower(const std::string& action) {
    if (action == "lock") {
        LockWorkStation();
    } else if (action == "screenoff") {
        // Any mouse or key input turns the screens back on.
        PostMessageW(window_, WM_SYSCOMMAND, SC_MONITORPOWER, 2);
    } else if (action == "sleep") {
        SetSuspendState(FALSE, FALSE, FALSE);
    } else if (action == "restart" || action == "shutdown") {
        EnableShutdownPrivilege();
        const UINT how = action == "restart" ? EWX_REBOOT : EWX_SHUTDOWN | EWX_HYBRID_SHUTDOWN;
        if (!ExitWindowsEx(how, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_MINOR_OTHER | SHTDN_REASON_FLAG_PLANNED)) {
            Notify(L"Windows didn't let Vara turn off the PC.");
        }
    }
}

ViewState TrayApp::View() const {
    ViewState view;
    view.state = state_;
    if (state_ == ServerState::Running) {
        view.url = server_.Url();
        view.address = server_.Address();
        view.devices = devices_;
        view.secure = server_.IsSecure();
    }
    view.port = settings_.port;
    return view;
}

// --- Window and commands ---------------------------------------------------------

void TrayApp::ShowWindow() { mainWindow_.Show(); }

void TrayApp::OnWindowClosed() {
    if (closeHintShown_) return;
    closeHintShown_ = true;
    Notify(L"Vara stays ready in the notification area. Exit it from the icon's menu.");
}

void TrayApp::OnCloseRequested() {
    bool exit = settings_.closeExits;
    if (settings_.askOnClose) {
        constexpr int kKeepRunning = 100;
        constexpr int kExit = 101;
        const TASKDIALOG_BUTTON buttons[] = {
            {kKeepRunning, L"Keep running in the background\nPhones can still connect. Open Vara again from the notification area."},
            {kExit, L"Exit Vara\nPhones disconnect until you open Vara again."},
        };
        TASKDIALOGCONFIG dialog{sizeof(dialog)};
        dialog.hwndParent = mainWindow_.window();
        dialog.hInstance = instance_;
        dialog.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
        dialog.dwCommonButtons = TDCBF_CANCEL_BUTTON;
        dialog.pszWindowTitle = L"Vara Phone Remote";
        dialog.pszMainIcon = MAKEINTRESOURCEW(IDI_VARA);
        dialog.pszMainInstruction = L"Close the window or exit Vara?";
        dialog.cButtons = static_cast<UINT>(std::size(buttons));
        dialog.pButtons = buttons;
        dialog.nDefaultButton = kKeepRunning;
        dialog.pszVerificationText = L"Don't ask again (change it in Settings)";
        int chosen = 0;
        BOOL remember = FALSE;
        if (FAILED(TaskDialogIndirect(&dialog, &chosen, nullptr, &remember)) || (chosen != kKeepRunning && chosen != kExit)) {
            return;  // Cancel: the window stays open.
        }
        exit = chosen == kExit;
        if (remember) {
            settings_.askOnClose = false;
            settings_.closeExits = exit;
            settings_.Save();
        }
    }
    if (exit) {
        // Not from inside the window's own message: the tray window ends it all.
        PostMessageW(window_, WM_CLOSE, 0, 0);
        return;
    }
    mainWindow_.Hide();
    OnWindowClosed();
}

void TrayApp::CopyLink() {
    if (state_ != ServerState::Running) return;
    if (!CopySecretToClipboard(window_, server_.Url())) Notify(L"Couldn't access the clipboard. Try again.");
}

void TrayApp::OpenSettings() {
    ShowSettingsDialog(
        instance_, mainWindow_.IsVisible() ? mainWindow_.window() : nullptr, settings_,
        [this](const Settings& settings, bool autostart, std::wstring& error) { return ApplySettings(settings, autostart, error); },
        [this] { ForgetDevices(); });
    mainWindow_.Refresh();
}

bool TrayApp::ApplySettings(const Settings& settings, bool autostart, std::wstring& error) {
    if (!IsValidPort(settings.port)) {
        error = L"Choose a port from 1024 to 65535.";
        return false;
    }
    if (autostart != IsAutostartEnabled() && !SetAutostartEnabled(autostart, ExecutablePath().wstring())) {
        error = L"Could not change Start with Windows.";
        return false;
    }
    const bool restart = settings.port != settings_.port || settings.stableLink != settings_.stableLink;
    // Only the choices made in the dialog; the link and the devices stay.
    settings_.port = settings.port;
    settings_.stableLink = settings.stableLink;
    settings_.approveNewDevices = settings.approveNewDevices;
    settings_.allowPower = settings.allowPower;
    settings_.notifyConnections = settings.notifyConnections;
    settings_.askOnClose = settings.askOnClose;
    if (!settings_.Save()) {
        error = L"Could not save the settings.";
        return false;
    }
    server_.SetRequireApproval(settings_.approveNewDevices);
    server_.SetAllowPower(settings_.allowPower);
    if (restart && state_ != ServerState::Paused) StartServer();
    return true;
}

void TrayApp::ForgetDevices() {
    settings_.devices.clear();
    settings_.Save();
    notSecureDevices_.clear();
    server_.ForgetDevices();
}

void TrayApp::ToggleAutostart() {
    if (!SetAutostartEnabled(!IsAutostartEnabled(), ExecutablePath().wstring())) Notify(L"Could not change Start with Windows.");
}

void TrayApp::Exit() {
    if (exiting_) return;
    exiting_ = true;
    KillTimer(window_, kTickTimer);
    server_.Stop();
    mdns_.Stop();
    RunCommands();
    input_.ReleaseAll();
    laser_.SetMode(LaserMode::Off);
    mainWindow_.Destroy();
    vitool_tray::NotifyIcon(NIM_DELETE, &icon_);
    if (idleIcon_) DestroyIcon(idleIcon_);
    if (liveIcon_) DestroyIcon(liveIcon_);
    idleIcon_ = liveIcon_ = nullptr;
    DestroyWindow(window_);
}

// --- Window procedure ----------------------------------------------------------

LRESULT CALLBACK TrayApp::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        auto* app = static_cast<TrayApp*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        app->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    auto* app = reinterpret_cast<TrayApp*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    return app ? app->HandleMessage(message, wParam, lParam) : DefWindowProcW(window, message, wParam, lParam);
}

LRESULT TrayApp::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    if (vitool_tray::HandleMessage(message, wParam)) return 0;
    if (message == taskbarCreatedMessage_ && taskbarCreatedMessage_ != 0) {
        AddTrayIcon();  // Explorer restarted.
        return 0;
    }
    switch (message) {
        case WM_APP_TRAY:
            switch (LOWORD(lParam)) {
                case NIN_SELECT:
                case NIN_KEYSELECT:
                case NIN_BALLOONUSERCLICK:
                    ShowWindow();
                    break;
                case WM_CONTEXTMENU:
                    ShowTrayMenu({GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)});
                    break;
            }
            return 0;
        case WM_APP_SERVER:
            if (exiting_) return 0;
            switch (static_cast<ServerEvent>(wParam)) {
                case ServerEvent::Commands: RunCommands(); break;
                case ServerEvent::ApprovalRequested:
                    OnDevicesChanged();
                    AskApprovals();
                    OnDevicesChanged();
                    break;
                case ServerEvent::DevicesChanged: OnDevicesChanged(); break;
            }
            return 0;
        case WM_APP_ASK_NOT_SECURE:
            AskNotSecure();
            return 0;
        case WM_APP_SHOW_WINDOW:
            ShowWindow();
            return 0;
        case WM_TIMER:
            if (wParam == kTickTimer && !exiting_) {
                CheckNetwork();
                server_.Tick();
                input_.RetryReleases();
                laser_.KeepOnTop();
                UpdateTrayTip();
            }
            return 0;
        case WM_CLOSE:  // Sent by the installer before upgrading or uninstalling.
        case WM_ENDSESSION:
            if (message == WM_CLOSE || wParam) Exit();
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(window_, message, wParam, lParam);
}

}  // namespace vara
