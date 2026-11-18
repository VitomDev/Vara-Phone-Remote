#include "core/input.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>

namespace vara {

namespace {

struct KeyName {
    const char* name;
    WORD key;
};

constexpr KeyName kKeyNames[] = {
    {"ctrl", VK_CONTROL}, {"alt", VK_MENU}, {"shift", VK_SHIFT}, {"win", VK_LWIN},
    {"enter", VK_RETURN}, {"esc", VK_ESCAPE}, {"back", VK_BACK}, {"tab", VK_TAB}, {"space", VK_SPACE},
    {"del", VK_DELETE}, {"ins", VK_INSERT}, {"home", VK_HOME}, {"end", VK_END}, {"pgup", VK_PRIOR}, {"pgdn", VK_NEXT},
    {"up", VK_UP}, {"down", VK_DOWN}, {"left", VK_LEFT}, {"right", VK_RIGHT}, {"menu", VK_APPS},
    {"prtsc", VK_SNAPSHOT},
    {"playpause", VK_MEDIA_PLAY_PAUSE}, {"next", VK_MEDIA_NEXT_TRACK}, {"prev", VK_MEDIA_PREV_TRACK},
    {"stop", VK_MEDIA_STOP}, {"volup", VK_VOLUME_UP}, {"voldown", VK_VOLUME_DOWN}, {"mute", VK_VOLUME_MUTE},
    {"browserback", VK_BROWSER_BACK}, {"browserforward", VK_BROWSER_FORWARD},
};

bool IsModifier(WORD key) { return key == VK_CONTROL || key == VK_MENU || key == VK_SHIFT || key == VK_LWIN; }

// Keys whose scan code needs the E0 prefix; without it, the arrows act like
// the numeric keypad's when Num Lock is off.
bool IsExtended(WORD key) {
    switch (key) {
        case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT:
        case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
        case VK_INSERT: case VK_DELETE: case VK_LWIN: case VK_APPS: case VK_SNAPSHOT:
            return true;
        default:
            return false;
    }
}

std::optional<WORD> KeyFromName(std::string_view name) {
    for (const KeyName& entry : kKeyNames) {
        if (name == entry.name) return entry.key;
    }
    if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z') return static_cast<WORD>('A' + (name[0] - 'a'));
    if (name.size() == 1 && name[0] >= '0' && name[0] <= '9') return static_cast<WORD>(name[0]);
    if (name.size() >= 2 && name.size() <= 3 && name[0] == 'f') {
        int number = 0;
        for (const char c : name.substr(1)) {
            if (c < '0' || c > '9') return std::nullopt;
            number = number * 10 + (c - '0');
        }
        if (number >= 1 && number <= 12) return static_cast<WORD>(VK_F1 + number - 1);
    }
    return std::nullopt;
}

INPUT KeyInput(WORD key, bool down) {
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = key;
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(key, MAPVK_VK_TO_VSC));
    input.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP) | (IsExtended(key) ? KEYEVENTF_EXTENDEDKEY : 0);
    return input;
}

INPUT MouseInput(DWORD flags, LONG dx = 0, LONG dy = 0, DWORD data = 0) {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dx = dx;
    input.mi.dy = dy;
    input.mi.mouseData = data;
    input.mi.dwFlags = flags;
    return input;
}

DWORD ButtonFlag(MouseButton button, bool down) {
    switch (button) {
        case MouseButton::Left: return down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
        case MouseButton::Right: return down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
        case MouseButton::Middle: return down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
    }
    return 0;
}

// The pixel nearest to `point` that lies on a monitor.
RECT MonitorRect(POINT point) {
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), &info)) {
        return {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    }
    return info.rcMonitor;
}

}  // namespace

std::optional<std::vector<WORD>> ParseKeyCombo(std::string_view combo) {
    std::vector<WORD> keys;
    bool hasMain = false;
    while (!combo.empty()) {
        const size_t plus = combo.find('+');
        const std::string_view part = combo.substr(0, plus);
        const auto key = KeyFromName(part);
        if (!key) return std::nullopt;
        if (IsModifier(*key)) {
            if (hasMain || std::find(keys.begin(), keys.end(), *key) != keys.end()) return std::nullopt;
        } else {
            if (hasMain) return std::nullopt;
            hasMain = true;
        }
        keys.push_back(*key);
        if (plus == std::string_view::npos) break;
        combo.remove_prefix(plus + 1);
        if (combo.empty()) return std::nullopt;  // "ctrl+"
    }
    if (keys.empty()) return std::nullopt;
    return keys;
}

POINT ClampToMonitors(double& x, double& y) {
    const RECT bounds = MonitorRect({static_cast<LONG>(std::lround(x)), static_cast<LONG>(std::lround(y))});
    x = std::clamp(x, static_cast<double>(bounds.left), static_cast<double>(bounds.right - 1));
    y = std::clamp(y, static_cast<double>(bounds.top), static_cast<double>(bounds.bottom - 1));
    return {static_cast<LONG>(std::lround(x)), static_cast<LONG>(std::lround(y))};
}

POINT PointOnMonitor(const RECT& monitor, double x, double y) {
    const double half = 0.5;
    x = std::clamp(x, -1.0, 1.0);
    y = std::clamp(y, -1.0, 1.0);
    const double width = monitor.right - monitor.left - 1;
    const double height = monitor.bottom - monitor.top - 1;
    return {monitor.left + static_cast<LONG>(std::lround(width * half * (1 + x))),
            monitor.top + static_cast<LONG>(std::lround(height * half * (1 + y)))};
}

RECT MonitorRectAt(POINT point) { return MonitorRect(point); }

POINT InputInjector::Cursor() const {
    POINT cursor{};
    GetCursorPos(&cursor);
    return cursor;
}

void InputInjector::MoveBy(double dx, double dy) {
    const POINT cursor = Cursor();
    // The real mouse moved since: start from where it is now.
    if (!hasLast_ || std::abs(cursor.x - last_.x) > 2 || std::abs(cursor.y - last_.y) > 2) {
        x_ = cursor.x;
        y_ = cursor.y;
    }
    x_ += dx;
    y_ += dy;
    const POINT target = ClampToMonitors(x_, y_);
    if (target.x == cursor.x && target.y == cursor.y) {
        last_ = cursor;
        hasLast_ = true;
        return;
    }
    MoveTo(target.x, target.y);
}

void InputInjector::MoveTo(int x, int y) {
    // Absolute coordinates on the whole desktop, 0 to 65535. Relative moves
    // would go through Windows' pointer acceleration and drift.
    const int left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int width = std::max(2, GetSystemMetrics(SM_CXVIRTUALSCREEN));
    const int height = std::max(2, GetSystemMetrics(SM_CYVIRTUALSCREEN));
    const auto normalize = [](int value, int origin, int size) {
        return static_cast<LONG>((static_cast<double>(value - origin) * 65535.0 + (size - 1) / 2.0) / (size - 1));
    };
    std::vector<INPUT> inputs{MouseInput(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK,
                                         normalize(x, left, width), normalize(y, top, height))};
    Send(inputs);
    last_ = Cursor();
    hasLast_ = true;
    // Keep the fraction only when the cursor landed where it was sent.
    if (std::abs(last_.x - x) > 1 || std::abs(last_.y - y) > 1) {
        x_ = last_.x;
        y_ = last_.y;
    }
}

void InputInjector::Center() {
    const RECT bounds = MonitorRect(Cursor());
    x_ = (bounds.left + bounds.right) / 2;
    y_ = (bounds.top + bounds.bottom) / 2;
    MoveTo(static_cast<int>(x_), static_cast<int>(y_));
}

void InputInjector::Button(MouseButton button, char state) {
    std::vector<INPUT> inputs;
    if (state == 'd' || state == 'p') {
        // A second "down" without an "up" would confuse the target program.
        if (buttons_.contains(button)) inputs.push_back(MouseInput(ButtonFlag(button, false)));
        inputs.push_back(MouseInput(ButtonFlag(button, true)));
        buttons_.insert(button);
    }
    if (state == 'u' || state == 'p') {
        if (!buttons_.contains(button)) return;
        inputs.push_back(MouseInput(ButtonFlag(button, false)));
        buttons_.erase(button);
    }
    Send(inputs);
}

void InputInjector::Wheel(double vertical, double horizontal) {
    wheelV_ += vertical * WHEEL_DELTA;
    wheelH_ += horizontal * WHEEL_DELTA;
    std::vector<INPUT> inputs;
    // Whole units only; high-resolution wheels send small deltas too.
    const auto take = [](double& amount) {
        const double whole = std::trunc(amount);
        amount -= whole;
        return static_cast<int>(whole);
    };
    if (const int v = take(wheelV_)) inputs.push_back(MouseInput(MOUSEEVENTF_WHEEL, 0, 0, static_cast<DWORD>(v)));
    if (const int h = take(wheelH_)) inputs.push_back(MouseInput(MOUSEEVENTF_HWHEEL, 0, 0, static_cast<DWORD>(h)));
    Send(inputs);
}

bool InputInjector::Key(std::string_view combo, char state) {
    const auto keys = ParseKeyCombo(combo);
    if (!keys) return false;
    std::vector<INPUT> inputs;
    if (state == 'd' || state == 'p') {
        for (const WORD key : *keys) {
            inputs.push_back(KeyInput(key, true));
            keys_.insert(key);
        }
    }
    if (state == 'u' || state == 'p') {
        for (auto it = keys->rbegin(); it != keys->rend(); ++it) {
            const auto held = keys_.find(*it);
            if (held == keys_.end()) continue;
            keys_.erase(held);
            // Another held combination may still need this modifier.
            if (!keys_.contains(*it)) inputs.push_back(KeyInput(*it, false));
        }
    }
    Send(inputs);
    return true;
}

void InputInjector::Type(std::wstring_view text) {
    std::vector<INPUT> inputs;
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t c = text[i];
        if (c == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') continue;
        }
        if (c == L'\n' || c == L'\r' || c == L'\t') {
            const WORD key = c == L'\t' ? VK_TAB : VK_RETURN;
            inputs.push_back(KeyInput(key, true));
            inputs.push_back(KeyInput(key, false));
            continue;
        }
        if (c < 0x20) continue;
        INPUT input{};
        input.type = INPUT_KEYBOARD;
        input.ki.wScan = c;
        input.ki.dwFlags = KEYEVENTF_UNICODE;
        inputs.push_back(input);
        input.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        inputs.push_back(input);
    }
    Send(inputs);
}

void InputInjector::ReleaseAll() {
    std::vector<INPUT> inputs;
    for (const MouseButton button : buttons_) inputs.push_back(MouseInput(ButtonFlag(button, false)));
    buttons_.clear();
    std::set<WORD> keys(keys_.begin(), keys_.end());
    for (const WORD key : keys) inputs.push_back(KeyInput(key, false));
    keys_.clear();
    Send(inputs);
}

void InputInjector::Send(std::vector<INPUT>& inputs) {
    if (inputs.empty()) return;
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

}  // namespace vara
