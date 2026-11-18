#pragma once

// Mouse and keyboard input sent to Windows as if it came from real devices
// (SendInput). Windows only lets it reach windows of the same or lower
// integrity: programs running as administrator, UAC prompts and the lock
// screen ignore it.

#include <windows.h>

#include <optional>
#include <set>
#include <string_view>
#include <vector>

namespace vara {

// A key combination such as "ctrl+shift+esc": modifiers first, then at most
// one other key. Names are lower case. Nothing for unknown names.
std::optional<std::vector<WORD>> ParseKeyCombo(std::string_view combo);

// Keeps a point (the cursor, or the on-screen laser) inside the monitors:
// it may cross to a monitor next to it but never get lost between them.
POINT ClampToMonitors(double& x, double& y);

// The point at `x`, `y` (-1 to 1 from the middle to the edges) of a
// monitor's rectangle.
POINT PointOnMonitor(const RECT& monitor, double x, double y);
// The rectangle of the monitor showing `point`, or the nearest one.
RECT MonitorRectAt(POINT point);

enum class MouseButton { Left, Right, Middle };

class InputInjector {
public:
    InputInjector() = default;
    ~InputInjector() { ReleaseAll(); }
    InputInjector(const InputInjector&) = delete;
    InputInjector& operator=(const InputInjector&) = delete;

    // Moves the cursor by physical pixels, keeping fractions for the next
    // move so slow motion stays smooth. Movement of the real mouse is
    // picked up rather than undone.
    void MoveBy(double dx, double dy);
    void MoveTo(int x, int y);
    // The middle of the monitor the cursor is on.
    void Center();
    POINT Cursor() const;

    void Button(MouseButton button, char state);  // 'd', 'u' or 'p'
    // In wheel notches; fractions add up across calls.
    void Wheel(double vertical, double horizontal);
    // A key combination, pressed ('p') or held down ('d') and released ('u').
    bool Key(std::string_view combo, char state);
    // Types text as Unicode characters; line breaks become Enter, tabs Tab.
    void Type(std::wstring_view text);

    // Lets go of everything still held down (buttons and keys), for a phone
    // that disconnects while holding something.
    void ReleaseAll();

private:
    void Send(std::vector<INPUT>& inputs);

    double x_ = 0;
    double y_ = 0;
    POINT last_{};
    bool hasLast_ = false;
    double wheelV_ = 0;
    double wheelH_ = 0;
    std::set<MouseButton> buttons_;
    std::multiset<WORD> keys_;
};

}  // namespace vara
