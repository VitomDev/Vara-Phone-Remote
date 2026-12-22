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

// The button an event presses or lets go of, if it does.
std::optional<MouseButton> ButtonIn(const INPUT& input, bool down) {
    if (input.type != INPUT_MOUSE) return std::nullopt;
    for (const MouseButton button : {MouseButton::Left, MouseButton::Right, MouseButton::Middle}) {
        if (input.mi.dwFlags == ButtonFlag(button, down)) return button;
    }
    return std::nullopt;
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

InputBackend WindowsInput() {
    return {[](const std::vector<INPUT>& inputs) {
                std::vector<INPUT> events = inputs;  // SendInput takes them as writable
                return SendInput(static_cast<UINT>(events.size()), events.data(), sizeof(INPUT));
            },
            [] {
                POINT cursor{};
                GetCursorPos(&cursor);
                return cursor;
            }};
}

POINT InputInjector::Cursor() const { return backend_.cursor(); }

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

void InputInjector::PointTo(int x, int y) {
    x_ = x;
    y_ = y;
    MoveTo(x, y);
}

void InputInjector::Center() {
    const RECT bounds = MonitorRect(Cursor());
    x_ = (bounds.left + bounds.right) / 2;
    y_ = (bounds.top + bounds.bottom) / 2;
    MoveTo(static_cast<int>(x_), static_cast<int>(y_));
}

void InputInjector::Button(MouseButton button, char state, uint32_t phone) {
    RetryReleases();
    std::set<uint32_t>& holders = buttons_[button];
    const bool mine = holders.contains(phone);
    if (holders.size() > (mine ? 1u : 0u)) {
        // Another phone holds it (dragging, say): pressing it again would end
        // that, so only note who holds it.
        if (state == 'd') holders.insert(phone);
        if (state == 'u') holders.erase(phone);
        return;
    }
    std::vector<INPUT> inputs;
    if (state == 'd' || state == 'p') {
        // A second "down" without an "up" would confuse the target program.
        if (mine) inputs.push_back(MouseInput(ButtonFlag(button, false)));
        inputs.push_back(MouseInput(ButtonFlag(button, true)));
        holders.insert(phone);
    }
    if (state == 'u' || state == 'p') {
        if (!holders.contains(phone)) return;
        inputs.push_back(MouseInput(ButtonFlag(button, false)));
        holders.erase(phone);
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

bool InputInjector::Key(std::string_view combo, char state, uint32_t phone) {
    const auto keys = ParseKeyCombo(combo);
    if (!keys) return false;
    RetryReleases();
    std::vector<INPUT> inputs;
    if (state == 'd' || state == 'p') {
        for (const WORD key : *keys) {
            inputs.push_back(KeyInput(key, true));
            keys_[key].insert(phone);
        }
    }
    if (state == 'u' || state == 'p') {
        for (auto it = keys->rbegin(); it != keys->rend(); ++it) {
            std::multiset<uint32_t>& holders = keys_[*it];
            const auto held = holders.find(phone);
            if (held == holders.end()) continue;
            holders.erase(held);
            // Another held combination may still need this modifier.
            if (holders.empty()) inputs.push_back(KeyInput(*it, false));
        }
    }
    // The presses go first.
    const size_t taken = Send(inputs);
    return state == 'u' || taken >= keys->size();
}

size_t InputInjector::Type(std::wstring_view text) {
    RetryReleases();
    std::vector<INPUT> inputs;
    std::vector<size_t> ends;  // where in the text each press and release ends
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t c = text[i];
        if (c == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') continue;
        }
        if (c == L'\n' || c == L'\r' || c == L'\t') {
            const WORD key = c == L'\t' ? VK_TAB : VK_RETURN;
            inputs.push_back(KeyInput(key, true));
            inputs.push_back(KeyInput(key, false));
            ends.push_back(i + 1);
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
        ends.push_back(i + 1);
    }
    const size_t taken = Send(inputs);
    if (taken == inputs.size()) return text.size();
    return taken == 0 ? 0 : ends[(taken - 1) / 2];
}

void InputInjector::ReleaseAll(uint32_t phone) {
    std::vector<INPUT> inputs;
    for (auto& [button, holders] : buttons_) {
        if (holders.erase(phone) > 0 && holders.empty()) inputs.push_back(MouseInput(ButtonFlag(button, false)));
    }
    for (auto& [key, holders] : keys_) {
        if (holders.erase(phone) > 0 && holders.empty()) inputs.push_back(KeyInput(key, false));
    }
    Send(inputs);
}

void InputInjector::ReleaseAll() {
    RetryReleases();
    std::vector<INPUT> inputs;
    for (const auto& [button, holders] : buttons_) {
        if (!holders.empty()) inputs.push_back(MouseInput(ButtonFlag(button, false)));
    }
    for (const auto& [key, holders] : keys_) {
        if (!holders.empty()) inputs.push_back(KeyInput(key, false));
    }
    buttons_.clear();
    keys_.clear();
    Send(inputs);
}

void InputInjector::RetryReleases() {
    std::vector<INPUT> inputs;
    for (const MouseButton button : downButtons_) {
        if (buttons_[button].empty()) inputs.push_back(MouseInput(ButtonFlag(button, false)));
    }
    for (const WORD key : downKeys_) {
        if (keys_[key].empty()) inputs.push_back(KeyInput(key, false));
    }
    Send(inputs);
}

size_t InputInjector::Send(const std::vector<INPUT>& inputs) {
    // Follows what is down through the inputs, the first `count` of them.
    // Returns those that make sense: no release without its press.
    const auto follow = [](const std::vector<INPUT>& events, size_t count, std::set<MouseButton>& buttons, std::set<WORD>& keys) {
        std::vector<INPUT> kept;
        for (size_t i = 0; i < count; ++i) {
            const INPUT& input = events[i];
            if (const auto released = ButtonIn(input, false)) {
                if (buttons.erase(*released) == 0) continue;
            } else if (const auto pressed = ButtonIn(input, true)) {
                buttons.insert(*pressed);
            } else if (input.type == INPUT_KEYBOARD && input.ki.wVk != 0) {
                if (!(input.ki.dwFlags & KEYEVENTF_KEYUP)) {
                    keys.insert(input.ki.wVk);
                } else if (keys.erase(input.ki.wVk) == 0) {
                    continue;
                }
            }
            kept.push_back(input);
        }
        return kept;
    };
    std::set<MouseButton> buttons = downButtons_;
    std::set<WORD> keys = downKeys_;
    const std::vector<INPUT> events = follow(inputs, inputs.size(), buttons, keys);
    if (events.empty()) return 0;
    // Windows takes none, or only the first ones, while the lock screen or a
    // UAC prompt is up.
    const size_t taken = std::min<size_t>(backend_.send(events), events.size());
    follow(events, taken, downButtons_, downKeys_);
    return taken;
}

}  // namespace vara
