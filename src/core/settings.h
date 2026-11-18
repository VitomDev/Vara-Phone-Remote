#pragma once

#include <windows.h>

#include <map>
#include <string>

namespace vara {

// Registry locations. The installer and the tests rely on these names.
inline constexpr wchar_t kSettingsKey[] = L"Software\\Vara Phone Remote";
inline constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
inline constexpr wchar_t kRunValue[] = L"Vara Phone Remote";
inline constexpr wchar_t kStartupApprovedKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";

inline constexpr int kDefaultPort = 8790;

struct Settings {
    int port = kDefaultPort;
    // The link uses the PC's name (vara-<pc>.local) instead of its IP, so a
    // saved link keeps working when the router gives the PC another IP.
    bool stableLink = true;
    // A phone the PC has never seen must be allowed on the PC first.
    bool approveNewDevices = true;
    // Phones may lock, sleep, restart and shut down the PC.
    bool allowPower = true;
    bool notifyConnections = true;
    // Closing the window asks whether to keep Vara running or exit it.
    // Without asking, `closeExits` is the remembered answer.
    bool askOnClose = true;
    bool closeExits = false;
    // The secret part of the phone's link. It stays the same so the page can
    // live on the phone's home screen; "New link" replaces it.
    std::string token;
    // Phones allowed on the PC: the random id each page keeps, and a name.
    std::map<std::string, std::wstring> devices;

    // `keyPath` is relative to HKEY_CURRENT_USER; tests use a scratch key.
    static Settings Load(const wchar_t* keyPath = kSettingsKey);
    bool Save(const wchar_t* keyPath = kSettingsKey) const;
};

bool IsValidPort(int port);

// "Start with Windows" is the presence of Vara's value in the per-user Run
// key, so the menu always shows the real state.
bool IsAutostartEnabled(const wchar_t* valueName = kRunValue);
bool SetAutostartEnabled(bool enabled, const std::wstring& exePath, const wchar_t* valueName = kRunValue);

std::wstring AutostartCommand(const std::wstring& exePath);

}  // namespace vara
