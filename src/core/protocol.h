#pragma once

// What the phone's page sends: one small JSON object per command, such as
// {"t":"q","x":0.25,"y":-0.5}. Parsed here without a JSON library, and
// checked: anything unexpected is dropped, never half-applied.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace vara {

enum class CommandType {
    Move,    // "m": touchpad motion, x/y in the page's pixels
    Point,   // "q": where the phone points, x/y from -1 to 1 across the screen
    Center,  // "r": back to the middle of the screen
    Button,  // "c": mouse button; name l/r/m, state d (down), u (up) or p (click)
    Wheel,   // "w": scroll, x/y in wheel notches (fractions allowed)
    Key,     // "k": a key or combination ("ctrl+c"); state d, u or p
    Text,    // "s": text to type
    Power,   // "p": lock, sleep, screenoff, restart or shutdown
    Laser,   // "l": the on-screen pointer; name off, dot or spot
    Release, // "x": let go of every button and key this phone holds
    Ping,    // "h": keeps the connection alive
};

struct Command {
    CommandType type = CommandType::Ping;
    double x = 0;
    double y = 0;
    std::string name;
    char state = 'p';  // 'd' down, 'u' up, 'p' press (down and up)
    std::wstring text;
    uint32_t number = 0;  // "n": not 0 when the page wants to know what was typed
};

inline constexpr size_t kMaxCommandBytes = 4096;
inline constexpr size_t kMaxTextLength = 1000;  // UTF-16 units

std::optional<Command> ParseCommand(std::string_view json);

}  // namespace vara
