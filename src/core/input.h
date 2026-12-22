#pragma once

// Mouse and keyboard input sent to Windows as if it came from real devices
// (SendInput). Windows only lets it reach windows of the same or lower
// integrity: programs running as administrator, UAC prompts and the lock
// screen ignore it.

#include <windows.h>

#include <cstdint>
#include <functional>
#include <map>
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

// Where the input goes and where the cursor is: Windows, or a stand-in for
// the tests. `send` returns how many of the events were taken, as SendInput.
struct InputBackend {
    std::function<UINT(const std::vector<INPUT>&)> send;
    std::function<POINT()> cursor;
};
InputBackend WindowsInput();

// Several phones may be connected: each holds its own buttons and keys
// (`phone` tells them apart), and one is only let go when nobody holds it.
class InputInjector {
public:
    explicit InputInjector(InputBackend backend = WindowsInput()) : backend_(std::move(backend)) {}
    ~InputInjector() { ReleaseAll(); }
    InputInjector(const InputInjector&) = delete;
    InputInjector& operator=(const InputInjector&) = delete;

    // Moves the cursor by physical pixels, keeping fractions for the next
    // move so slow motion stays smooth. Movement of the real mouse is
    // picked up rather than undone.
    void MoveBy(double dx, double dy);
    void MoveTo(int x, int y);
    // The same for a target that doesn't come from MoveBy, which then goes on
    // from there.
    void PointTo(int x, int y);
    // The middle of the monitor the cursor is on.
    void Center();
    POINT Cursor() const;

    void Button(MouseButton button, char state, uint32_t phone = 0);  // 'd', 'u' or 'p'
    // In wheel notches; fractions add up across calls.
    void Wheel(double vertical, double horizontal);
    // A key combination, pressed ('p') or held down ('d') and released ('u').
    // False for unknown names, and when Windows didn't take the press.
    bool Key(std::string_view combo, char state, uint32_t phone = 0);
    // Types text as Unicode characters; line breaks become Enter, tabs Tab.
    // Returns how much of it Windows took, in UTF-16 units.
    size_t Type(std::wstring_view text);

    // Lets go of everything a phone still holds down (buttons and keys), when
    // it disconnects or goes quiet while holding something.
    void ReleaseAll(uint32_t phone);
    // The same for every phone.
    void ReleaseAll();
    // Tries again the releases Windows didn't take (the lock screen or a UAC
    // prompt was up). Call about once a second.
    void RetryReleases();

private:
    // Returns how many of the inputs were taken. Releases of what isn't down
    // are left out: whatever is under the pointer would get them on their own.
    size_t Send(const std::vector<INPUT>& inputs);

    InputBackend backend_;
    double x_ = 0;
    double y_ = 0;
    POINT last_{};
    bool hasLast_ = false;
    double wheelV_ = 0;
    double wheelH_ = 0;
    std::map<MouseButton, std::set<uint32_t>> buttons_;    // the phones holding each
    std::map<WORD, std::multiset<uint32_t>> keys_;         // once per combination held
    // What Windows took as pressed and not yet as released. Without a holder,
    // it is still to be let go.
    std::set<MouseButton> downButtons_;
    std::set<WORD> downKeys_;
};

}  // namespace vara
