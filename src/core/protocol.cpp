#include "core/protocol.h"

#include <charconv>
#include <cmath>
#include <map>
#include <variant>

namespace vara {

namespace {

using Value = std::variant<double, std::wstring>;

void SkipSpaces(std::string_view& text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r' || text.front() == '\n')) {
        text.remove_prefix(1);
    }
}

int Hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool ReadHex4(std::string_view& text, uint32_t& value) {
    if (text.size() < 4) return false;
    value = 0;
    for (int i = 0; i < 4; ++i) {
        const int digit = Hex(text[i]);
        if (digit < 0) return false;
        value = value * 16 + static_cast<uint32_t>(digit);
    }
    text.remove_prefix(4);
    return true;
}

// A JSON string, decoded to UTF-16. UTF-8 in the input is checked as it is
// decoded; broken sequences and lone surrogates make the whole string invalid.
std::optional<std::wstring> ReadString(std::string_view& text) {
    if (text.empty() || text.front() != '"') return std::nullopt;
    text.remove_prefix(1);
    std::wstring result;
    while (!text.empty()) {
        const auto c = static_cast<unsigned char>(text.front());
        text.remove_prefix(1);
        if (c == '"') return result;
        if (c < 0x20) return std::nullopt;
        if (c == '\\') {
            if (text.empty()) return std::nullopt;
            const char escape = text.front();
            text.remove_prefix(1);
            switch (escape) {
                case '"': result += L'"'; break;
                case '\\': result += L'\\'; break;
                case '/': result += L'/'; break;
                case 'b': result += L'\b'; break;
                case 'f': result += L'\f'; break;
                case 'n': result += L'\n'; break;
                case 'r': result += L'\r'; break;
                case 't': result += L'\t'; break;
                case 'u': {
                    uint32_t unit;
                    if (!ReadHex4(text, unit)) return std::nullopt;
                    if (unit >= 0xD800 && unit <= 0xDBFF) {
                        uint32_t low;
                        if (text.size() < 2 || text[0] != '\\' || text[1] != 'u') return std::nullopt;
                        text.remove_prefix(2);
                        if (!ReadHex4(text, low) || low < 0xDC00 || low > 0xDFFF) return std::nullopt;
                        result += static_cast<wchar_t>(unit);
                        result += static_cast<wchar_t>(low);
                    } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
                        return std::nullopt;
                    } else {
                        result += static_cast<wchar_t>(unit);
                    }
                    break;
                }
                default: return std::nullopt;
            }
            continue;
        }
        if (c < 0x80) {
            result += static_cast<wchar_t>(c);
            continue;
        }
        // UTF-8 sequence.
        int extra;
        uint32_t code;
        if ((c & 0xE0) == 0xC0) {
            extra = 1;
            code = c & 0x1F;
        } else if ((c & 0xF0) == 0xE0) {
            extra = 2;
            code = c & 0x0F;
        } else if ((c & 0xF8) == 0xF0) {
            extra = 3;
            code = c & 0x07;
        } else {
            return std::nullopt;
        }
        if (text.size() < static_cast<size_t>(extra)) return std::nullopt;
        for (int i = 0; i < extra; ++i) {
            const auto next = static_cast<unsigned char>(text[i]);
            if ((next & 0xC0) != 0x80) return std::nullopt;
            code = (code << 6) | (next & 0x3F);
        }
        text.remove_prefix(extra);
        static constexpr uint32_t kMinimum[] = {0, 0x80, 0x800, 0x10000};
        if (code < kMinimum[extra] || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) return std::nullopt;
        if (code >= 0x10000) {
            code -= 0x10000;
            result += static_cast<wchar_t>(0xD800 + (code >> 10));
            result += static_cast<wchar_t>(0xDC00 + (code & 0x3FF));
        } else {
            result += static_cast<wchar_t>(code);
        }
    }
    return std::nullopt;
}

std::optional<double> ReadNumber(std::string_view& text) {
    size_t length = 0;
    while (length < text.size() && (text[length] == '-' || text[length] == '+' || text[length] == '.' || text[length] == 'e' ||
                                    text[length] == 'E' || (text[length] >= '0' && text[length] <= '9'))) {
        ++length;
    }
    double value = 0;
    const auto result = std::from_chars(text.data(), text.data() + length, value);
    if (length == 0 || result.ec != std::errc() || result.ptr != text.data() + length || !std::isfinite(value)) {
        return std::nullopt;
    }
    text.remove_prefix(length);
    return value;
}

// A flat object of strings and numbers; nothing nested.
std::optional<std::map<std::string, Value>> ReadObject(std::string_view text) {
    std::map<std::string, Value> object;
    SkipSpaces(text);
    if (text.empty() || text.front() != '{') return std::nullopt;
    text.remove_prefix(1);
    SkipSpaces(text);
    if (!text.empty() && text.front() == '}') {
        text.remove_prefix(1);
    } else {
        for (;;) {
            SkipSpaces(text);
            const auto key = ReadString(text);
            if (!key || key->size() > 16) return std::nullopt;
            SkipSpaces(text);
            if (text.empty() || text.front() != ':') return std::nullopt;
            text.remove_prefix(1);
            SkipSpaces(text);
            if (text.empty()) return std::nullopt;
            std::string name;
            for (const wchar_t c : *key) {
                if (c > 0x7F) return std::nullopt;
                name += static_cast<char>(c);
            }
            if (text.front() == '"') {
                auto value = ReadString(text);
                if (!value) return std::nullopt;
                object[name] = std::move(*value);
            } else {
                const auto value = ReadNumber(text);
                if (!value) return std::nullopt;
                object[name] = *value;
            }
            SkipSpaces(text);
            if (text.empty()) return std::nullopt;
            if (text.front() == ',') {
                text.remove_prefix(1);
                continue;
            }
            if (text.front() != '}') return std::nullopt;
            text.remove_prefix(1);
            break;
        }
    }
    SkipSpaces(text);
    if (!text.empty()) return std::nullopt;
    return object;
}

std::optional<double> Number(const std::map<std::string, Value>& object, const char* key, double limit) {
    const auto it = object.find(key);
    if (it == object.end()) return 0.0;
    const double* value = std::get_if<double>(&it->second);
    if (!value || std::abs(*value) > limit) return std::nullopt;
    return *value;
}

std::optional<std::string> Ascii(const std::map<std::string, Value>& object, const char* key, size_t maxLength) {
    const auto it = object.find(key);
    if (it == object.end()) return std::string();
    const std::wstring* value = std::get_if<std::wstring>(&it->second);
    if (!value || value->size() > maxLength) return std::nullopt;
    std::string result;
    for (const wchar_t c : *value) {
        if (c < 0x20 || c > 0x7E) return std::nullopt;
        result += static_cast<char>(c);
    }
    return result;
}

}  // namespace

std::optional<Command> ParseCommand(std::string_view json) {
    if (json.size() > kMaxCommandBytes) return std::nullopt;
    const auto object = ReadObject(json);
    if (!object) return std::nullopt;
    const auto type = Ascii(*object, "t", 1);
    if (!type || type->empty()) return std::nullopt;

    Command command;
    const auto xy = [&](double limit) {
        const auto x = Number(*object, "x", limit);
        const auto y = Number(*object, "y", limit);
        if (!x || !y) return false;
        command.x = *x;
        command.y = *y;
        return true;
    };
    const auto nameAndState = [&](size_t maxLength) {
        const auto name = Ascii(*object, "k", maxLength);
        const auto state = Ascii(*object, "s", 1);
        if (!name || name->empty() || !state) return false;
        command.name = *name;
        command.state = state->empty() ? 'p' : (*state)[0];
        return command.state == 'p' || command.state == 'd' || command.state == 'u';
    };

    switch ((*type)[0]) {
        case 'm':
            command.type = CommandType::Move;
            if (!xy(5000)) return std::nullopt;
            break;
        case 'q':
            command.type = CommandType::Point;
            if (!xy(1)) return std::nullopt;
            break;
        case 'r': command.type = CommandType::Center; break;
        case 'c':
            command.type = CommandType::Button;
            if (!nameAndState(1) || (command.name != "l" && command.name != "r" && command.name != "m")) return std::nullopt;
            break;
        case 'w':
            command.type = CommandType::Wheel;
            if (!xy(100)) return std::nullopt;
            break;
        case 'k':
            command.type = CommandType::Key;
            if (!nameAndState(40)) return std::nullopt;
            break;
        case 's': {
            command.type = CommandType::Text;
            const auto it = object->find("s");
            if (it == object->end()) return std::nullopt;
            const std::wstring* text = std::get_if<std::wstring>(&it->second);
            if (!text || text->empty() || text->size() > kMaxTextLength) return std::nullopt;
            command.text = *text;
            break;
        }
        case 'p': {
            command.type = CommandType::Power;
            const auto action = Ascii(*object, "k", 16);
            if (!action) return std::nullopt;
            command.name = *action;
            if (command.name != "lock" && command.name != "sleep" && command.name != "screenoff" &&
                command.name != "restart" && command.name != "shutdown") {
                return std::nullopt;
            }
            break;
        }
        case 'l': {
            command.type = CommandType::Laser;
            const auto mode = Ascii(*object, "k", 8);
            if (!mode) return std::nullopt;
            command.name = *mode;
            if (command.name != "off" && command.name != "dot" && command.name != "spot") return std::nullopt;
            break;
        }
        case 'x': command.type = CommandType::Release; break;
        case 'h': command.type = CommandType::Ping; break;
        default: return std::nullopt;
    }
    const auto number = Number(*object, "n", 1e9);
    if (!number || *number < 0) return std::nullopt;
    command.number = static_cast<uint32_t>(*number);
    return command;
}

}  // namespace vara
