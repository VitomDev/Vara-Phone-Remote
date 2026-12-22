// Vara's automated tests: a minimal runner without dependencies.
//
//   VaraTests.exe [--no-devices]
//
// --no-devices leaves out the tests that move the mouse, type, use the real
// network or the Start with Windows key, to run them while using the PC.
//
// The server tests run a real server on 127.0.0.1 and talk to it over
// sockets, as a browser would; the TLS test makes a certificate in a
// scratch key and uses Windows' own HTTPS client. The input tests type into
// a window of their own and are skipped where no desktop is available.

#include "core/http.h"
#include "core/input.h"
#include "core/mdns.h"
#include "core/network.h"
#include "core/protocol.h"
#include "core/qr.h"
#include "core/server.h"
#include "core/settings.h"
#include "core/text.h"
#include "core/tls.h"
#include "core/web_page.h"
#include "core/websocket.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <objbase.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <set>
#include <thread>
#include <utility>
#include <vector>

using namespace vara;

namespace {

struct TestCase {
    const char* name;
    std::function<void()> run;
};

std::vector<TestCase>& Tests() {
    static std::vector<TestCase> tests;
    return tests;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> run) { Tests().push_back({name, std::move(run)}); }
};

struct Failure {
    std::string message;
};
struct Skip {
    std::string reason;
};

#define TEST(name)                                  \
    static void name();                             \
    static Registrar name##_registrar(#name, name); \
    static void name()

#define CHECK(expression)                                                                                              \
    do {                                                                                                               \
        if (!(expression)) throw Failure{std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " + #expression}; \
    } while (false)

constexpr const char* kDeviceTests[] = {"InjectsInputIntoAWindow", "MovesTheCursor", "AnswersMdnsQueriesOnTheNetwork",
                                        "TogglesAutostart"};

constexpr wchar_t kTestSettingsKey[] = L"Software\\Vara Phone Remote Tests";
constexpr wchar_t kTestRunValue[] = L"Vara Phone Remote Tests";
constexpr wchar_t kTestKeyName[] = L"Vara Phone Remote Tests TLS";
constexpr uint32_t kLoopback = 0x7F000001;
constexpr char kToken[] = "0123456789abcdef0123456789abcdef";
constexpr char kDevice[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
constexpr char kOtherDevice[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
constexpr char kThirdDevice[] = "cccccccccccccccccccccccccccccccc";

SOCKET Connect(int port, int receiveBuffer = 0) {
    SOCKET connection = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (receiveBuffer) {
        setsockopt(connection, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&receiveBuffer), sizeof(receiveBuffer));
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<u_short>(port));
    address.sin_addr.s_addr = htonl(kLoopback);
    if (connect(connection, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        closesocket(connection);
        return INVALID_SOCKET;
    }
    const DWORD timeout = 3000;
    setsockopt(connection, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    return connection;
}

struct Response {
    int status = 0;
    std::string head;
    std::string body;
};

// One request on a fresh connection, read to the end.
Response Request(int port, const std::string& request) {
    Response response;
    SOCKET connection = Connect(port);
    if (connection == INVALID_SOCKET) return response;
    send(connection, request.data(), static_cast<int>(request.size()), 0);
    std::string data;
    char buffer[8192];
    int received;
    while ((received = recv(connection, buffer, sizeof(buffer), 0)) > 0) data.append(buffer, static_cast<size_t>(received));
    closesocket(connection);
    const size_t headEnd = data.find("\r\n\r\n");
    if (headEnd == std::string::npos) return response;
    response.head = data.substr(0, headEnd);
    response.body = data.substr(headEnd + 4);
    if (response.head.size() > 12) response.status = std::stoi(response.head.substr(9, 3));
    return response;
}

std::string Get(const std::string& target) { return "GET " + target + " HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n"; }

std::string UpgradeRequest(const std::string& target, int port, const std::string& origin = "") {
    std::string request = "GET " + target + " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) +
                          "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                          "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n"
                          "User-Agent: Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 like Mac OS X)\r\n";
    if (!origin.empty()) request += "Origin: " + origin + "\r\n";
    return request + "\r\n";
}

// A masked frame, as browsers send them.
std::string ClientFrame(uint8_t opcode, const std::string& payload) {
    std::string frame;
    frame += static_cast<char>(0x80 | opcode);
    if (payload.size() < 126) {
        frame += static_cast<char>(0x80 | payload.size());
    } else {
        frame += static_cast<char>(0x80 | 126);
        frame += static_cast<char>(payload.size() >> 8);
        frame += static_cast<char>(payload.size() & 0xFF);
    }
    const char mask[4] = {0x12, 0x34, 0x56, 0x78};
    frame.append(mask, 4);
    for (size_t i = 0; i < payload.size(); ++i) frame += static_cast<char>(payload[i] ^ mask[i & 3]);
    return frame;
}

// A WebSocket client just good enough for the tests.
struct WsClient {
    SOCKET socket = INVALID_SOCKET;
    std::string buffer;
    std::string handshake;

    ~WsClient() {
        if (socket != INVALID_SOCKET) closesocket(socket);
    }

    bool Open(int port, const std::string& target, const std::string& origin = "", int receiveBuffer = 0) {
        socket = Connect(port, receiveBuffer);
        if (socket == INVALID_SOCKET) return false;
        const std::string request = UpgradeRequest(target, port, origin);
        send(socket, request.data(), static_cast<int>(request.size()), 0);
        size_t end;
        while ((end = buffer.find("\r\n\r\n")) == std::string::npos) {
            if (!Receive()) return false;
        }
        handshake = buffer.substr(0, end);
        buffer.erase(0, end + 4);
        return handshake.starts_with("HTTP/1.1 101");
    }

    bool Receive() {
        char chunk[8192];
        const int received = recv(socket, chunk, sizeof(chunk), 0);
        if (received <= 0) return false;
        buffer.append(chunk, static_cast<size_t>(received));
        return true;
    }

    // The next server frame (unmasked), or opcode 0xFF on failure.
    websocket::Frame Next() {
        for (;;) {
            if (buffer.size() >= 2) {
                const auto byte = [&](size_t i) { return static_cast<uint8_t>(buffer[i]); };
                uint64_t length = byte(1) & 0x7F;
                size_t offset = 2;
                if (length == 126 && buffer.size() >= 4) {
                    length = (byte(2) << 8) | byte(3);
                    offset = 4;
                }
                if (length < 126 || offset == 4) {
                    if (buffer.size() >= offset + length) {
                        websocket::Frame frame;
                        frame.opcode = byte(0) & 0x0F;
                        frame.payload = buffer.substr(offset, static_cast<size_t>(length));
                        buffer.erase(0, offset + static_cast<size_t>(length));
                        return frame;
                    }
                }
            }
            if (!Receive()) return {true, 0xFF, {}};
        }
    }

    void SendFrame(uint8_t opcode, const std::string& payload) {
        const std::string frame = ClientFrame(opcode, payload);
        send(socket, frame.data(), static_cast<int>(frame.size()), 0);
    }
};

struct TestServer {
    Server server;

    explicit TestServer(int port = 18790, std::set<std::string> approved = {}, const std::string& hostName = "",
                        ServerOptions options = {}) {
        options.hostName = hostName;
        options.address = kLoopback;
        options.port = port;
        options.token = kToken;
        options.pcName = L"TEST-PC";
        options.touchIcon = "\x89PNG-test";
        options.allowLoopback = true;
        options.approvedDevices = std::move(approved);
        if (!server.Start(options)) throw Failure{"server did not start"};
    }
    int port() const { return server.Port(); }
    std::string ws(const char* device) const { return std::string("/ws?t=") + kToken + "&d=" + device; }
    std::string origin() const { return "http://127.0.0.1:" + std::to_string(port()); }
};

template <typename Predicate>
bool WaitFor(Predicate predicate, int milliseconds = 2000) {
    for (int waited = 0; waited < milliseconds; waited += 10) {
        if (predicate()) return true;
        Sleep(10);
    }
    return predicate();
}


// --- HTTP pieces ------------------------------------------------------------------

TEST(ParsesRequestHead) {
    const auto request = ParseRequestHead(
        "GET /ws?t=abc HTTP/1.1\r\nHost: 192.168.1.20:8765\r\nUpgrade: WebSocket\r\nConnection: keep-alive, Upgrade\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\nOrigin: http://192.168.1.20:8765\r\n"
        "User-Agent: Mozilla/5.0 (iPhone)\r\n");
    CHECK(request);
    CHECK(request->method == "GET");
    CHECK(request->path == "/ws");
    CHECK(request->query == "t=abc");
    CHECK(request->host == "192.168.1.20:8765");
    CHECK(request->origin == "http://192.168.1.20:8765");
    CHECK(request->upgradeWebSocket && request->connectionUpgrade);
    CHECK(request->keepAlive);
    CHECK(IsWebSocketUpgrade(*request));
    CHECK(!ParseRequestHead("GET /x HTTP/1.0\r\n")->keepAlive);
    CHECK(!ParseRequestHead("GET / HTTP/1.1\r\nConnection: close")->keepAlive);
}

TEST(RecognizesOnlyValidUpgrades) {
    const std::string base = "GET /ws HTTP/1.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n";
    CHECK(IsWebSocketUpgrade(*ParseRequestHead(base + "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13")));
    // Old protocol versions, missing keys and missing Connection: Upgrade.
    CHECK(!IsWebSocketUpgrade(*ParseRequestHead(base + "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 8")));
    CHECK(!IsWebSocketUpgrade(*ParseRequestHead(base + "Sec-WebSocket-Version: 13")));
    CHECK(!IsWebSocketUpgrade(*ParseRequestHead(
        "GET /ws HTTP/1.1\r\nUpgrade: websocket\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13")));
    CHECK(!IsWebSocketUpgrade(*ParseRequestHead(
        "POST /ws HTTP/1.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Sec-WebSocket-Version: 13")));
}

TEST(RejectsMalformedRequests) {
    CHECK(!ParseRequestHead("GARBAGE"));
    CHECK(!ParseRequestHead("GET nothing HTTP/1.1"));
    CHECK(!ParseRequestHead("GET / SPDY/3"));
    CHECK(!ParseRequestHead("GET / HTTP/1.1\r\nContent-Length: 12x"));
    CHECK(!ParseRequestHead("POST / HTTP/1.1\r\nTransfer-Encoding: chunked"));
}

TEST(DecodesQueries) {
    CHECK(QueryParam("t=abc&x=1", "t") == "abc");
    CHECK(QueryParam("a=1&t=a%20b", "t") == "a b");
    CHECK(QueryParam("flag&t=", "t") == "");
    CHECK(!QueryParam("a=1", "t"));
    CHECK(UrlDecode("%41%zz+") == "A%zz ");
}

TEST(EscapesJson) {
    CHECK(JsonEscape("a\"b\\c\n<") == "a\\\"b\\\\c\\n\\u003c");
    CHECK(JsonEscape(std::string("\x01", 1)) == "\\u0001");
}

TEST(GeneratesTokens) {
    const std::string a = GenerateToken();
    const std::string b = GenerateToken();
    CHECK(a.size() == 32 && IsValidToken(a));
    CHECK(a != b);
    CHECK(TokensEqual(a, a));
    CHECK(!TokensEqual(a, b));
    CHECK(!TokensEqual("", ""));
    CHECK(!IsValidToken("0123"));
    CHECK(!IsValidToken("0123456789abcdef0123456789abcdeg"));
}

TEST(RecognizesPrivateAddresses) {
    CHECK(IsPrivateIPv4(0x0A000001));   // 10.0.0.1
    CHECK(IsPrivateIPv4(0xAC100001));   // 172.16.0.1
    CHECK(IsPrivateIPv4(0xAC1FFFFF));   // 172.31.255.255
    CHECK(!IsPrivateIPv4(0xAC200001));  // 172.32.0.1
    CHECK(IsPrivateIPv4(0xC0A80114));   // 192.168.1.20
    CHECK(IsPrivateIPv4(0xA9FE0101));   // 169.254.1.1
    CHECK(!IsPrivateIPv4(0x08080808));  // 8.8.8.8
    CHECK(!IsPrivateIPv4(0x7F000001));  // 127.0.0.1: not a phone
    CHECK(!IsPrivateIPv4(0xC0A90001));  // 192.169.0.1
    CHECK(FormatIPv4(0xC0A80114) == L"192.168.1.20");
}

TEST(NamesDevicesFromUserAgents) {
    CHECK(DeviceNameFromUserAgent("Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 like Mac OS X) Safari") == L"iPhone");
    CHECK(DeviceNameFromUserAgent("Mozilla/5.0 (iPad; CPU OS 17_0 like Mac OS X)") == L"iPad");
    CHECK(DeviceNameFromUserAgent("Mozilla/5.0 (Linux; Android 14; K) Chrome/130 Mobile Safari") == L"Android phone");
    CHECK(DeviceNameFromUserAgent("Mozilla/5.0 (Linux; Android 14; K) Chrome/130 Safari") == L"Android tablet");
    CHECK(DeviceNameFromUserAgent("Mozilla/5.0 (Windows NT 10.0; Win64; x64)") == L"Windows PC");
    CHECK(DeviceNameFromUserAgent("") == L"Browser");
}

// --- WebSocket ----------------------------------------------------------------------

TEST(EncodesBase64) {
    CHECK(websocket::Base64Encode("", 0).empty());
    CHECK(websocket::Base64Encode("f", 1) == "Zg==");
    CHECK(websocket::Base64Encode("fo", 2) == "Zm8=");
    CHECK(websocket::Base64Encode("foo", 3) == "Zm9v");
    CHECK(websocket::Base64Encode("foobar", 6) == "Zm9vYmFy");
}

TEST(ComputesTheHandshakeAccept) {
    // The example from RFC 6455, section 1.3.
    CHECK(websocket::AcceptKey("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
    const std::string response = websocket::HandshakeResponse("dGhlIHNhbXBsZSBub25jZQ==");
    CHECK(response.starts_with("HTTP/1.1 101 Switching Protocols\r\n"));
    CHECK(response.find("Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n") != std::string::npos);
    CHECK(response.ends_with("\r\n\r\n"));
}

TEST(EncodesFrameLengths) {
    CHECK(websocket::FrameHeader(websocket::kBinary, 0) == std::string("\x82\x00", 2));
    CHECK(websocket::FrameHeader(websocket::kText, 125) == "\x81\x7D");
    CHECK(websocket::FrameHeader(websocket::kBinary, 126) == "\x82\x7E\x00\x7E" ||
          websocket::FrameHeader(websocket::kBinary, 126) == std::string("\x82\x7E\x00\x7E", 4));
    CHECK(websocket::FrameHeader(websocket::kBinary, 1920) == std::string("\x82\x7E\x07\x80", 4));
    CHECK(websocket::FrameHeader(websocket::kBinary, 65535) == std::string("\x82\x7E\xFF\xFF", 4));
    CHECK(websocket::FrameHeader(websocket::kBinary, 65536) == std::string("\x82\x7F\x00\x00\x00\x00\x00\x01\x00\x00", 10));
    const std::string frame = websocket::EncodeFrame(websocket::kText, "hi");
    CHECK(frame == "\x81\x02hi");
}

TEST(ParsesMaskedClientFrames) {
    std::string buffer = ClientFrame(websocket::kPing, "hello");
    // Arrives in two pieces.
    std::string first = buffer.substr(0, 4);
    std::string rest = buffer.substr(4);
    websocket::Frame frame;
    CHECK(websocket::ParseClientFrame(first, frame, 1024) == websocket::ParseResult::NeedMore);
    first += rest;
    CHECK(websocket::ParseClientFrame(first, frame, 1024) == websocket::ParseResult::Complete);
    CHECK(frame.opcode == websocket::kPing && frame.fin && frame.payload == "hello");
    CHECK(first.empty());

    // Two frames back to back.
    std::string two = ClientFrame(websocket::kText, "a") + ClientFrame(websocket::kClose, "");
    CHECK(websocket::ParseClientFrame(two, frame, 1024) == websocket::ParseResult::Complete && frame.payload == "a");
    CHECK(websocket::ParseClientFrame(two, frame, 1024) == websocket::ParseResult::Complete && frame.opcode == websocket::kClose);
}

TEST(RejectsBadClientFrames) {
    websocket::Frame frame;
    std::string unmasked = "\x81\x02hi";
    CHECK(websocket::ParseClientFrame(unmasked, frame, 1024) == websocket::ParseResult::Error);
    std::string tooBig = ClientFrame(websocket::kText, std::string(100, 'x'));
    CHECK(websocket::ParseClientFrame(tooBig, frame, 50) == websocket::ParseResult::Error);
    std::string reserved = ClientFrame(websocket::kText, "x");
    reserved[0] = static_cast<char>(reserved[0] | 0x40);
    CHECK(websocket::ParseClientFrame(reserved, frame, 1024) == websocket::ParseResult::Error);
    std::string fragmentedPing = ClientFrame(websocket::kPing, "x");
    fragmentedPing[0] = static_cast<char>(websocket::kPing);  // FIN clear
    CHECK(websocket::ParseClientFrame(fragmentedPing, frame, 1024) == websocket::ParseResult::Error);
}


// --- mDNS -------------------------------------------------------------------------------

std::vector<uint8_t> MdnsQuery(const std::string& name, uint16_t type, uint16_t id, bool unicast) {
    std::vector<uint8_t> packet = {static_cast<uint8_t>(id >> 8), static_cast<uint8_t>(id), 0, 0, 0, 1, 0, 0, 0, 0, 0, 0};
    size_t start = 0;
    while (start <= name.size()) {
        const size_t dot = std::min(name.find('.', start), name.size());
        packet.push_back(static_cast<uint8_t>(dot - start));
        packet.insert(packet.end(), name.begin() + static_cast<std::ptrdiff_t>(start), name.begin() + static_cast<std::ptrdiff_t>(dot));
        start = dot + 1;
    }
    packet.push_back(0);
    packet.push_back(static_cast<uint8_t>(type >> 8));
    packet.push_back(static_cast<uint8_t>(type));
    packet.push_back(unicast ? 0x80 : 0x00);
    packet.push_back(1);
    return packet;
}

TEST(NamesTheStableLink) {
    CHECK(LinkHostLabel(L"DESKTOP-RMJQ812") == "vara-desktop-rmjq812");
    CHECK(LinkHostLabel(L"Víctor's PC") == "vara-v-ctor-s-pc");
    CHECK(LinkHostLabel(L"") == "vara-pc");
    CHECK(LinkHostLabel(L"---") == "vara-pc");
    CHECK(LinkHostLabel(std::wstring(100, L'a')).size() == 63);
}

TEST(ParsesMdnsQueries) {
    const auto packet = MdnsQuery("vara-pc.local", 1, 0x1234, true);
    const auto query = mdns::ParseQuery(packet.data(), packet.size());
    CHECK(query && query->id == 0x1234 && query->questions.size() == 1);
    CHECK(query->questions[0].name == "vara-pc.local" && query->questions[0].type == 1 && query->questions[0].unicastResponse);
    CHECK(mdns::NameEquals("VARA-PC.local.", "vara-pc.local"));
    CHECK(!mdns::NameEquals("vara-pc.local", "vara-pc2.local"));

    // A compressed second question pointing back at the first name.
    std::vector<uint8_t> two = packet;
    two[5] = 2;
    two.insert(two.end(), {0xC0, 12, 0, 28, 0, 1});
    const auto both = mdns::ParseQuery(two.data(), two.size());
    CHECK(both && both->questions.size() == 2 && both->questions[1].name == "vara-pc.local" && both->questions[1].type == 28);

    // Responses, truncated packets and pointer loops are ignored.
    std::vector<uint8_t> response = packet;
    response[2] = 0x84;
    CHECK(!mdns::ParseQuery(response.data(), response.size()));
    CHECK(!mdns::ParseQuery(packet.data(), 15));
    std::vector<uint8_t> loop = {0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0xC0, 12, 0, 1, 0, 1};
    CHECK(!mdns::ParseQuery(loop.data(), loop.size()));
}

TEST(BuildsMdnsAnswers) {
    const auto answer = mdns::BuildAnswer("vara-pc.local", 0xC0A80114, 0, false);
    // Header: id 0, response + authoritative, no question, one answer.
    CHECK(answer.size() == 12 + 15 + 10 + 4);
    CHECK(answer[2] == 0x84 && answer[5] == 0 && answer[7] == 1);
    const size_t record = 12 + 15;
    CHECK(answer[record] == 0 && answer[record + 1] == 1);        // type A
    CHECK(answer[record + 2] == 0x80 && answer[record + 3] == 1);  // cache-flush, IN
    CHECK(answer[answer.size() - 4] == 192 && answer[answer.size() - 1] == 20);

    // Legacy unicast queries get their id and question back.
    const auto legacy = mdns::BuildAnswer("vara-pc.local", 0xC0A80114, 0xBEEF, true);
    CHECK(legacy[0] == 0xBE && legacy[1] == 0xEF && legacy[5] == 1 && legacy.size() == answer.size() + 15 + 4);
}

TEST(AnswersMdnsQueriesOnTheNetwork) {
    const auto address = FindLocalAddress();
    if (!address) throw Skip{"not on a private network"};
    MdnsResponder responder;
    if (!responder.Start("vara-test-responder.local", *address)) throw Skip{"cannot join the mDNS group here"};
    // A legacy query to the group, from an ordinary port, is answered
    // straight back to that port.
    SOCKET client = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    const DWORD timeout = 1500;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    in_addr interfaceAddress{};
    interfaceAddress.s_addr = htonl(*address);
    setsockopt(client, IPPROTO_IP, IP_MULTICAST_IF, reinterpret_cast<const char*>(&interfaceAddress), sizeof(interfaceAddress));
    sockaddr_in bound{};
    bound.sin_family = AF_INET;
    bound.sin_addr.s_addr = htonl(*address);
    bind(client, reinterpret_cast<const sockaddr*>(&bound), sizeof(bound));
    sockaddr_in target{};
    target.sin_family = AF_INET;
    target.sin_port = htons(5353);
    target.sin_addr.s_addr = htonl(0xE00000FB);
    const auto query = MdnsQuery("vara-test-responder.local", 1, 0x4242, false);
    sendto(client, reinterpret_cast<const char*>(query.data()), static_cast<int>(query.size()), 0,
           reinterpret_cast<const sockaddr*>(&target), sizeof(target));
    uint8_t reply[512];
    bool answered = false;
    for (int i = 0; i < 5 && !answered; ++i) {
        const int size = recv(client, reinterpret_cast<char*>(reply), sizeof(reply), 0);
        if (size <= 0) break;
        answered = size > 12 && reply[0] == 0x42 && reply[1] == 0x42 && (reply[2] & 0x80);
    }
    closesocket(client);
    responder.Stop();
    CHECK(answered);
}


// --- Page, QR and settings ----------------------------------------------------------

TEST(PageIsSelfContained) {
    const std::string& page = PageHtml();
    CHECK(page.starts_with("<!doctype html>"));
    CHECK(page.ends_with("</html>\n"));
    CHECK(page.find("http://") == std::string::npos && page.find("https://") == std::string::npos);
    // The pointer reads the gyroscope and asks iPhones for permission first.
    CHECK(page.find("addEventListener('devicemotion', onMotion)") != std::string::npos);
    CHECK(page.find("DeviceMotionEvent.requestPermission()") != std::string::npos);
    // Each phone is calibrated once, on five points: browsers disagree on
    // the rotation axes, and people on how far they turn.
    CHECK(page.find("startCalibration()") != std::string::npos && page.find("solveCalibration(calib.at)") != std::string::npos);
    // WebSocket first, posts when the browser refuses one.
    CHECK(page.find("'/ws?t='") != std::string::npos);
    CHECK(page.find("'/api/in?t='") != std::string::npos);
    // Every command the page sends is one the PC understands.
    for (const char* json : {"{\"t\":\"q\",\"x\":1,\"y\":-1}", "{\"t\":\"m\",\"x\":1,\"y\":2}", "{\"t\":\"w\",\"x\":0,\"y\":1}",
                             "{\"t\":\"c\",\"k\":\"l\",\"s\":\"d\"}", "{\"t\":\"r\"}", "{\"t\":\"l\",\"k\":\"spot\"}",
                             "{\"t\":\"p\",\"k\":\"screenoff\"}", "{\"t\":\"h\"}"}) {
        CHECK(ParseCommand(json));
    }
}

TEST(PageKeysAreAllKnown) {
    // Each data-key="..." on the page must be a combination the PC can press.
    const std::string& page = PageHtml();
    size_t at = 0;
    int found = 0;
    while ((at = page.find("data-key=\"", at)) != std::string::npos) {
        at += 10;
        const std::string key = page.substr(at, page.find('"', at) - at);
        if (!ParseKeyCombo(key)) throw Failure{"unknown key on the page: " + key};
        ++found;
    }
    CHECK(found > 20);
    for (const char* key : {"alt", "tab", "back", "left", "right"}) CHECK(ParseKeyCombo(key));
}

TEST(EncodesQrCodes) {
    const auto qr = EncodeQrCode(L"https://vara-desktop-rmjq812.local:8790/?t=0123456789abcdef0123456789abcdef");
    CHECK(qr && qr->size >= 21 && qr->dark.size() == static_cast<size_t>(qr->size * qr->size));
    CHECK(!EncodeQrCode(L""));
}

TEST(SavesSettings) {
    RegDeleteTreeW(HKEY_CURRENT_USER, kTestSettingsKey);
    Settings defaults = Settings::Load(kTestSettingsKey);
    CHECK(defaults.port == kDefaultPort && defaults.stableLink && defaults.approveNewDevices && defaults.allowPower &&
          defaults.notifyConnections && defaults.askOnClose && !defaults.closeExits && defaults.token.empty() &&
          defaults.devices.empty());

    Settings settings;
    settings.port = 9000;
    settings.stableLink = false;
    settings.approveNewDevices = false;
    settings.allowPower = false;
    settings.notifyConnections = false;
    settings.askOnClose = false;
    settings.closeExits = true;
    settings.token = kToken;
    settings.devices[kDevice] = L"iPhone";
    settings.devices[kOtherDevice] = L"Android phone";
    CHECK(settings.Save(kTestSettingsKey));
    const Settings loaded = Settings::Load(kTestSettingsKey);
    CHECK(loaded.port == 9000 && !loaded.stableLink && !loaded.approveNewDevices && !loaded.allowPower &&
          !loaded.notifyConnections && !loaded.askOnClose && loaded.closeExits && loaded.token == kToken &&
          loaded.devices == settings.devices);

    // A forgotten device is gone after saving.
    settings.devices.erase(kOtherDevice);
    CHECK(settings.Save(kTestSettingsKey));
    CHECK(Settings::Load(kTestSettingsKey).devices.size() == 1);

    // Values out of range fall back to the defaults.
    DWORD badPort = 80;
    RegSetKeyValueW(HKEY_CURRENT_USER, kTestSettingsKey, L"Port", REG_DWORD, &badPort, sizeof(badPort));
    RegSetKeyValueW(HKEY_CURRENT_USER, kTestSettingsKey, L"Token", REG_SZ, L"short", 12);
    RegSetKeyValueW(HKEY_CURRENT_USER, (std::wstring(kTestSettingsKey) + L"\\Devices").c_str(), L"not-an-id", REG_SZ, L"x", 4);
    const Settings fixed = Settings::Load(kTestSettingsKey);
    CHECK(fixed.port == kDefaultPort && fixed.token.empty() && fixed.devices.size() == 1);
    RegDeleteTreeW(HKEY_CURRENT_USER, kTestSettingsKey);
}

TEST(TogglesAutostart) {
    SetAutostartEnabled(false, L"", kTestRunValue);
    CHECK(!IsAutostartEnabled(kTestRunValue));
    CHECK(SetAutostartEnabled(true, L"C:\\Apps\\Vara.exe", kTestRunValue));
    CHECK(IsAutostartEnabled(kTestRunValue));
    wchar_t command[512]{};
    DWORD size = sizeof(command);
    RegGetValueW(HKEY_CURRENT_USER, kRunKey, kTestRunValue, RRF_RT_REG_SZ, nullptr, command, &size);
    CHECK(std::wstring(command) == L"\"C:\\Apps\\Vara.exe\" --background");
    CHECK(SetAutostartEnabled(false, L"", kTestRunValue));
    CHECK(!IsAutostartEnabled(kTestRunValue));
}

// --- Commands ------------------------------------------------------------------------

TEST(ParsesCommands) {
    auto point = ParseCommand("{\"t\":\"q\",\"x\":0.5,\"y\":-0.25}");
    CHECK(point && point->type == CommandType::Point && point->x == 0.5 && point->y == -0.25);
    CHECK(!ParseCommand("{\"t\":\"q\",\"x\":1.5,\"y\":0}"));  // past the edge
    auto move = ParseCommand(" { \"y\" : 3 , \"t\" : \"m\" } ");
    CHECK(move && move->type == CommandType::Move && move->x == 0 && move->y == 3);
    auto button = ParseCommand("{\"t\":\"c\",\"k\":\"r\",\"s\":\"d\"}");
    CHECK(button && button->type == CommandType::Button && button->name == "r" && button->state == 'd');
    auto click = ParseCommand("{\"t\":\"c\",\"k\":\"l\"}");
    CHECK(click && click->state == 'p');
    auto key = ParseCommand("{\"t\":\"k\",\"k\":\"ctrl+shift+esc\",\"s\":\"u\"}");
    CHECK(key && key->type == CommandType::Key && key->name == "ctrl+shift+esc" && key->state == 'u');
    auto wheel = ParseCommand("{\"t\":\"w\",\"x\":0,\"y\":-1.5}");
    CHECK(wheel && wheel->type == CommandType::Wheel && wheel->y == -1.5);
    auto power = ParseCommand("{\"t\":\"p\",\"k\":\"shutdown\"}");
    CHECK(power && power->type == CommandType::Power && power->name == "shutdown");
    auto laser = ParseCommand("{\"t\":\"l\",\"k\":\"dot\"}");
    CHECK(laser && laser->type == CommandType::Laser && laser->name == "dot");
    CHECK(ParseCommand("{\"t\":\"r\"}")->type == CommandType::Center);
    CHECK(ParseCommand("{\"t\":\"h\"}")->type == CommandType::Ping);
    CHECK(ParseCommand("{\"t\":\"k\",\"k\":\"back\",\"n\":12}")->number == 12);
    CHECK(ParseCommand("{\"t\":\"s\",\"s\":\"a\"}")->number == 0);
    CHECK(!ParseCommand("{\"t\":\"s\",\"s\":\"a\",\"n\":-1}"));
    CHECK(ParseCommand("{\"t\":\"x\"}")->type == CommandType::Release);
}

TEST(ParsesTypedText) {
    // Escapes, UTF-8 and emoji (a surrogate pair) all arrive as UTF-16.
    auto text = ParseCommand("{\"t\":\"s\",\"s\":\"Hola, \\\"se\\u00f1or\\\"\\n\xC3\xA1\xF0\x9F\x98\x80\\ud83d\\ude00\"}");
    CHECK(text && text->type == CommandType::Text);
    CHECK(text->text == L"Hola, \"se\u00f1or\"\n\u00e1\U0001F600\U0001F600");
    CHECK(!ParseCommand("{\"t\":\"s\",\"s\":\"\"}"));
    CHECK(!ParseCommand("{\"t\":\"s\",\"s\":\"" + std::string(kMaxTextLength + 1, 'a') + "\"}"));
    CHECK(ParseCommand("{\"t\":\"s\",\"s\":\"" + std::string(kMaxTextLength, 'a') + "\"}"));
}

TEST(RejectsBadCommands) {
    for (const char* json : {
             "", "[]", "{", "{\"t\":\"a\"", "{\"t\":\"z\"}", "{\"t\":5}", "{\"t\":\"\"}", "{}",
             "{\"t\":\"a\",\"x\":\"1\"}",            // a number as text
             "{\"t\":\"a\",\"x\":1e9}",              // far too large
             "{\"t\":\"a\",\"x\":nan}",              // not a number
             "{\"t\":\"m\",\"x\":1,}",               // trailing comma
             "{\"t\":\"m\",\"x\":{\"a\":1}}",        // nested
             "{\"t\":\"c\",\"k\":\"x\"}",            // unknown button
             "{\"t\":\"c\",\"k\":\"l\",\"s\":\"q\"}",  // unknown state
             "{\"t\":\"k\"}",                        // no key
             "{\"t\":\"p\",\"k\":\"format\"}",       // unknown power action
             "{\"t\":\"l\",\"k\":\"rainbow\"}",      // unknown laser mode
             "{\"t\":\"s\",\"s\":\"\\ud800\"}",      // lone surrogate
             "{\"t\":\"s\",\"s\":\"\xC3\"}",         // broken UTF-8
             "{\"t\":\"s\",\"s\":\"\xC0\xAF\"}",     // overlong UTF-8
             "{\"t\":\"m\"} x",                      // trailing garbage
         }) {
        if (ParseCommand(json)) throw Failure{std::string("accepted: ") + json};
    }
    CHECK(!ParseCommand("{\"t\":\"h\",\"pad\":\"" + std::string(kMaxCommandBytes, 'x') + "\"}"));
}

TEST(ParsesKeyCombos) {
    CHECK(ParseKeyCombo("enter") == std::vector<WORD>{VK_RETURN});
    CHECK(ParseKeyCombo("ctrl+shift+esc") == (std::vector<WORD>{VK_CONTROL, VK_SHIFT, VK_ESCAPE}));
    CHECK(ParseKeyCombo("alt+f4") == (std::vector<WORD>{VK_MENU, VK_F4}));
    CHECK(ParseKeyCombo("win+d") == (std::vector<WORD>{VK_LWIN, 'D'}));
    CHECK(ParseKeyCombo("f12") == std::vector<WORD>{VK_F12});
    CHECK(ParseKeyCombo("7") == std::vector<WORD>{'7'});
    CHECK(ParseKeyCombo("playpause") == std::vector<WORD>{VK_MEDIA_PLAY_PAUSE});
    CHECK(ParseKeyCombo("alt") == std::vector<WORD>{VK_MENU});
    for (const char* bad : {"", "+", "ctrl+", "f13", "f0", "A", "ctrl+ctrl+c", "a+b", "c+ctrl", "hyper", "ctrl++c"}) {
        if (ParseKeyCombo(bad)) throw Failure{std::string("accepted: ") + bad};
    }
}

TEST(PointsOnAMonitor) {
    // -1..1 from the middle to the edges, on a second monitor to the left.
    const RECT monitor{-1920, 0, 0, 1080};
    const POINT middle = PointOnMonitor(monitor, 0, 0);
    CHECK(std::abs(middle.x + 960) <= 1 && std::abs(middle.y - 540) <= 1);
    const POINT topLeft = PointOnMonitor(monitor, -1, -1);
    CHECK(topLeft.x == -1920 && topLeft.y == 0);
    const POINT bottomRight = PointOnMonitor(monitor, 1, 1);
    CHECK(bottomRight.x == -1 && bottomRight.y == 1079);
    const POINT clamped = PointOnMonitor(monitor, 5, -5);
    CHECK(clamped.x == -1 && clamped.y == 0);
}

TEST(KeepsPointsOnAMonitor) {
    double x = -1e6, y = -1e6;
    const POINT point = ClampToMonitors(x, y);
    CHECK(MonitorFromPoint(point, MONITOR_DEFAULTTONULL) != nullptr);
    double farX = 1e6, farY = 1e6;
    CHECK(MonitorFromPoint(ClampToMonitors(farX, farY), MONITOR_DEFAULTTONULL) != nullptr);
}

TEST(InjectsInputIntoAWindow) {
    // A real window of this test, focused, receiving Vara's typing and keys.
    static std::wstring typed;
    static int keyDowns = 0;
    typed.clear();
    keyDowns = 0;
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = [](HWND window, UINT message, WPARAM wParam, LPARAM lParam) -> LRESULT {
        if (message == WM_CHAR) typed += static_cast<wchar_t>(wParam);
        if (message == WM_KEYDOWN && wParam == VK_F7) ++keyDowns;
        return DefWindowProcW(window, message, wParam, lParam);
    };
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = L"VaraInputTest";
    RegisterClassW(&windowClass);
    HWND window = CreateWindowExW(WS_EX_TOPMOST, L"VaraInputTest", L"Vara input test", WS_POPUP | WS_VISIBLE, 0, 0, 200, 100,
                                  nullptr, nullptr, windowClass.hInstance, nullptr);
    CHECK(window);
    SetForegroundWindow(window);
    SetFocus(window);
    const auto pump = [] {
        MSG message;
        for (int i = 0; i < 30; ++i) {
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            Sleep(10);
        }
    };
    pump();
    if (GetForegroundWindow() != window) {
        DestroyWindow(window);
        throw Skip{"this session can't bring a test window to the front"};
    }
    InputInjector input;
    const std::wstring expected = L"Vara \u00f1\U0001F600";
    input.Type(expected);
    input.Key("f7", 'p');
    for (int i = 0; i < 10 && (typed.size() < expected.size() || keyDowns == 0); ++i) pump();
    const bool stillInFront = GetForegroundWindow() == window;
    DestroyWindow(window);
    // Someone clicked elsewhere meanwhile: the input went there instead.
    if (!stillInFront) throw Skip{"another window took the focus"};
    // Someone typing on the real keyboard meanwhile adds keys around Vara's,
    // never inside: one SendInput call is never interleaved.
    if (typed.find(expected) == std::wstring::npos) {
        std::string codes;
        for (const wchar_t c : typed) codes += std::to_string(static_cast<int>(c)) + " ";
        throw Failure{"typed: " + codes};
    }
    CHECK(keyDowns >= 1);
}

TEST(MovesTheCursor) {
    POINT before{};
    if (!GetCursorPos(&before)) throw Skip{"no cursor in this session"};
    InputInjector input;
    input.Center();
    POINT centered = input.Cursor();
    // Fractions add up: ten moves of 0.5 px are 5 px.
    for (int i = 0; i < 10; ++i) input.MoveBy(0.5, 0);
    const POINT moved = input.Cursor();
    SetCursorPos(before.x, before.y);
    if (centered.x == before.x && centered.y == before.y && moved.x == before.x) throw Skip{"the cursor can't be moved here"};
    CHECK(std::abs(moved.x - centered.x - 5) <= 1);
    CHECK(std::abs(moved.y - centered.y) <= 1);
}

// Takes the place of SendInput: it notes the events and moves its own cursor.
struct FakeInput {
    POINT cursor{};
    UINT accepts = 1000;  // events taken from each call
    std::string log;      // "L+" left down, "L-" left up, "17+" key 17 down...

    InputBackend Backend() {
        return {[this](const std::vector<INPUT>& inputs) {
                    UINT taken = 0;
                    for (const INPUT& input : inputs) {
                        if (taken == accepts) break;
                        ++taken;
                        if (input.type == INPUT_KEYBOARD) {
                            log += std::to_string(input.ki.wVk) + (input.ki.dwFlags & KEYEVENTF_KEYUP ? "- " : "+ ");
                        } else if (input.mi.dwFlags & MOUSEEVENTF_MOVE) {
                            const auto pixel = [](LONG value, int origin, int size) {
                                return origin + static_cast<LONG>(std::lround(value * (size - 1) / 65535.0));
                            };
                            cursor = {pixel(input.mi.dx, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_CXVIRTUALSCREEN)),
                                      pixel(input.mi.dy, GetSystemMetrics(SM_YVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN))};
                        } else {
                            log += input.mi.dwFlags == MOUSEEVENTF_LEFTDOWN ? "L+ " : input.mi.dwFlags == MOUSEEVENTF_LEFTUP ? "L- " : "? ";
                        }
                    }
                    return taken;
                },
                [this] { return cursor; }};
    }
    std::string Take() { return std::exchange(log, {}); }
};

TEST(TouchpadGoesOnFromWhereThePhonePointed) {
    FakeInput fake;
    fake.cursor = {100, 100};
    InputInjector input(fake.Backend());
    input.MoveBy(5, 5);
    CHECK(fake.cursor.x == 105 && fake.cursor.y == 105);
    input.PointTo(400, 300);
    input.MoveBy(1, 0);
    CHECK(fake.cursor.x == 401 && fake.cursor.y == 300);
    // And fractions still add up.
    for (int i = 0; i < 10; ++i) input.MoveBy(0.5, 0);
    CHECK(fake.cursor.x == 406 && fake.cursor.y == 300);
}

TEST(RetriesReleasesWindowsDidNotTake) {
    FakeInput fake;
    InputInjector input(fake.Backend());
    input.Button(MouseButton::Left, 'd');
    input.Key("alt", 'd');
    CHECK(fake.Take() == "L+ 18+ ");
    fake.accepts = 0;  // the lock screen is up
    input.ReleaseAll();
    input.RetryReleases();
    fake.accepts = 1000;
    input.RetryReleases();
    CHECK(fake.Take() == "L- 18- ");
    input.RetryReleases();
    CHECK(fake.Take().empty());

    // A key that never went down isn't let go later either.
    fake.accepts = 0;
    input.Key("win", 'p');
    input.Button(MouseButton::Left, 'p');
    fake.accepts = 1000;
    input.RetryReleases();
    CHECK(fake.Take().empty());

    // Only the first event of a click got through.
    fake.accepts = 1;
    input.Button(MouseButton::Left, 'p');
    CHECK(fake.Take() == "L+ ");
    input.RetryReleases();
    CHECK(fake.Take() == "L- ");
}

TEST(DropsTheReleaseOfAPressWindowsDidNotTake) {
    FakeInput fake;
    InputInjector input(fake.Backend());
    // Pressed with the lock screen up, let go there or once it is gone: the
    // release must not reach whatever is under the pointer.
    for (const UINT acceptsAtRelease : {0u, 1000u}) {
        fake.accepts = 0;
        input.Button(MouseButton::Right, 'd');
        CHECK(!input.Key("alt", 'd'));
        fake.accepts = acceptsAtRelease;
        input.Button(MouseButton::Right, 'u');
        input.Key("alt", 'u');
        fake.accepts = 1000;
        input.RetryReleases();
        CHECK(fake.Take().empty());
        input.ReleaseAll();
        CHECK(fake.Take().empty());
    }

    // Down before, and pressed again by another phone while it was up: it is
    // still down and has to be let go.
    CHECK(input.Key("ctrl", 'd', 1));
    fake.accepts = 0;
    CHECK(!input.Key("ctrl+c", 'd', 2));
    input.ReleaseAll(2);
    input.ReleaseAll(1);
    fake.accepts = 1000;
    fake.Take();
    input.RetryReleases();
    CHECK(fake.Take() == "17- ");

    // And the next press works as ever.
    input.Button(MouseButton::Left, 'p');
    CHECK(fake.Take() == "L+ L- ");
}

TEST(SaysHowMuchTextWindowsTook) {
    FakeInput fake;
    InputInjector input(fake.Backend());
    CHECK(input.Type(L"one\r\ntwo\x01") == 9);
    CHECK(input.Type(L"\x01") == 1);
    fake.accepts = 0;
    CHECK(input.Type(L"abc") == 0);
    CHECK(!input.Key("back", 'p'));
    fake.accepts = 3;  // the second one's press got through
    CHECK(input.Type(L"abc") == 2);
    fake.accepts = 2;
    CHECK(input.Type(L"\x01\nbc") == 2);
    fake.accepts = 1;  // Ctrl but not C
    CHECK(!input.Key("ctrl+c", 'p'));
    fake.accepts = 1000;
    CHECK(input.Key("back", 'p'));
    CHECK(!input.Key("nothing", 'p'));
}

TEST(APhoneOnlyLetsGoOfWhatItHolds) {
    FakeInput fake;
    InputInjector input(fake.Backend());
    input.Button(MouseButton::Left, 'd', 1);
    input.Key("ctrl", 'd', 1);
    input.Key("ctrl+shift", 'd', 2);
    fake.Take();
    input.Button(MouseButton::Left, 'p', 2);  // 1 is dragging
    input.Button(MouseButton::Left, 'u', 2);
    CHECK(fake.Take().empty());
    input.ReleaseAll(2);
    CHECK(fake.Take() == "16- ");
    input.ReleaseAll(1);
    CHECK(fake.Take() == "L- 17- ");
    input.ReleaseAll(1);
    CHECK(fake.Take().empty());
}

// --- Server -------------------------------------------------------------------------

TEST(ServerServesThePage) {
    TestServer test;
    const Response page = Request(test.port(), Get("/?t=old"));
    CHECK(page.status == 200 && page.body == PageHtml());
    CHECK(page.head.find("Content-Security-Policy: default-src 'none'") != std::string::npos);
    CHECK(page.head.find("connect-src 'self' ws://x") != std::string::npos);
    CHECK(page.head.find("Referrer-Policy: no-referrer") != std::string::npos);
    CHECK(Request(test.port(), Get("/apple-touch-icon.png")).body == "\x89PNG-test");
    CHECK(Request(test.port(), Get("/nothing")).status == 404);
    CHECK(Request(test.port(), Get(std::string("/api/ping?t=") + kToken)).status == 204);
    CHECK(Request(test.port(), Get("/api/ping?t=wrong")).status == 403);
    CHECK(Request(test.port(), "DELETE / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n").status == 405);
}

TEST(ServerRequiresTheTokenAndOrigin) {
    TestServer test;
    WsClient wrongToken;
    CHECK(!wrongToken.Open(test.port(), std::string("/ws?t=wrong&d=") + kDevice, test.origin()));
    CHECK(wrongToken.handshake.starts_with("HTTP/1.1 403"));
    WsClient noDevice;
    CHECK(!noDevice.Open(test.port(), std::string("/ws?t=") + kToken, test.origin()));
    WsClient otherSite;
    CHECK(!otherSite.Open(test.port(), test.ws(kDevice), "http://evil.example"));
    CHECK(otherSite.handshake.starts_with("HTTP/1.1 403"));
    WsClient good;
    CHECK(good.Open(test.port(), test.ws(kDevice), test.origin()));
}

TEST(ServerHoldsNewPhonesUntilAllowed) {
    TestServer test;
    WsClient phone;
    CHECK(phone.Open(test.port(), test.ws(kDevice), test.origin()));
    CHECK(phone.Next().payload == "{\"t\":\"wait\",\"pc\":\"TEST-PC\"}");
    CHECK(WaitFor([&] { return test.server.PendingApproval().has_value(); }));
    const Device pending = *test.server.PendingApproval();
    CHECK(pending.name == L"iPhone" && pending.deviceId == kDevice && !pending.approved);

    // Commands from a phone that isn't allowed are dropped.
    phone.SendFrame(websocket::kText, "{\"t\":\"k\",\"k\":\"enter\"}");
    Sleep(150);
    CHECK(test.server.TakeCommands().empty());

    test.server.AnswerApproval(pending, true);
    CHECK(phone.Next().payload.starts_with("{\"t\":\"hello\",\"pc\":\"TEST-PC\",\"power\":true,\"secure\":false,"));
    CHECK(!test.server.PendingApproval());
    phone.SendFrame(websocket::kText, "{\"t\":\"k\",\"k\":\"enter\"}");
    std::vector<DeviceCommand> commands;
    CHECK(WaitFor([&] {
        for (auto& command : test.server.TakeCommands()) commands.push_back(command);
        return !commands.empty();
    }));
    CHECK(commands[0].command.type == CommandType::Key && commands[0].command.name == "enter" && commands[0].device == pending.id);

    // The same phone, connecting again, is let straight in.
    WsClient again;
    CHECK(again.Open(test.port(), test.ws(kDevice), test.origin()));
    CHECK(again.Next().payload.starts_with("{\"t\":\"hello\""));
}

TEST(ServerRefusesDeniedPhones) {
    TestServer test;
    WsClient phone;
    CHECK(phone.Open(test.port(), test.ws(kDevice), test.origin()));
    phone.Next();
    CHECK(WaitFor([&] { return test.server.PendingApproval().has_value(); }));
    test.server.AnswerApproval(*test.server.PendingApproval(), false);
    CHECK(phone.Next().payload == "{\"t\":\"denied\"}");
    const auto close = phone.Next();
    CHECK(close.opcode == websocket::kClose);
    CHECK(WaitFor([&] { return test.server.Devices().empty(); }));
}

TEST(ServerKeepsTheAnswerAfterAReconnect) {
    TestServer test;
    Device asked;
    {
        WsClient phone;
        CHECK(phone.Open(test.port(), test.ws(kDevice), test.origin()));
        CHECK(WaitFor([&] { return test.server.PendingApproval().has_value(); }));
        asked = *test.server.PendingApproval();
    }
    CHECK(WaitFor([&] { return test.server.Devices().empty(); }));
    WsClient back;
    CHECK(back.Open(test.port(), test.ws(kDevice), test.origin()));
    CHECK(back.Next().payload.starts_with("{\"t\":\"wait\""));
    test.server.AnswerApproval(asked, true);
    CHECK(back.Next().payload.starts_with("{\"t\":\"hello\""));
    CHECK(!test.server.PendingApproval());
}

TEST(ServerStopsAskingAfterANo) {
    ServerOptions options;
    options.refusalMs = 300;
    TestServer test(18790, {kThirdDevice}, "", options);
    const auto firstWord = [&](const char* device) {
        WsClient phone;
        CHECK(phone.Open(test.port(), test.ws(device), test.origin()));
        return phone.Next().payload.substr(0, 11);
    };
    const Device device{0, kDevice, L"iPhone", kLoopback, 0, false};
    test.server.AnswerApproval(device, false);
    CHECK(firstWord(kDevice) == "{\"t\":\"denie");
    CHECK(firstWord(kOtherDevice) == "{\"t\":\"denie");  // the same phone with a new id
    CHECK(firstWord(kThirdDevice) == "{\"t\":\"hello");  // already allowed
    CHECK(!test.server.PendingApproval());
    Sleep(350);
    CHECK(firstWord(kDevice) == "{\"t\":\"wait\"");
    // The second time takes twice as long; allowing it ends it.
    test.server.AnswerApproval(device, false);
    Sleep(350);
    CHECK(firstWord(kDevice) == "{\"t\":\"denie");
    test.server.AnswerApproval(device, true);
    CHECK(firstWord(kDevice) == "{\"t\":\"hello");
}

TEST(ServerRefusesTheOthersWaitingAtTheSameAddress) {
    TestServer test(18790, {kThirdDevice});
    WsClient asked, waiting, known;
    CHECK(asked.Open(test.port(), test.ws(kDevice), test.origin()));
    CHECK(asked.Next().payload.starts_with("{\"t\":\"wait\""));
    CHECK(waiting.Open(test.port(), test.ws(kOtherDevice), test.origin()));
    CHECK(waiting.Next().payload.starts_with("{\"t\":\"wait\""));
    CHECK(known.Open(test.port(), test.ws(kThirdDevice), test.origin()));
    CHECK(known.Next().payload.starts_with("{\"t\":\"hello\""));
    test.server.AnswerApproval(*test.server.PendingApproval(), false);
    CHECK(asked.Next().payload == "{\"t\":\"denied\"}");
    CHECK(waiting.Next().payload == "{\"t\":\"denied\"}");
    CHECK(!test.server.PendingApproval());
    // One already allowed stays.
    known.SendFrame(websocket::kPing, "x");
    CHECK(known.Next().opcode == websocket::kPong);
}

TEST(ServerLetsKnownPhonesIn) {
    TestServer test(18790, {kDevice});
    WsClient known;
    CHECK(known.Open(test.port(), test.ws(kDevice), test.origin()));
    CHECK(known.Next().payload.starts_with("{\"t\":\"hello\""));
    WsClient stranger;
    CHECK(stranger.Open(test.port(), test.ws(kOtherDevice), test.origin()));
    CHECK(stranger.Next().payload.starts_with("{\"t\":\"wait\""));
    // Without approval, anyone with the link gets in.
    test.server.SetRequireApproval(false);
    WsClient open;
    CHECK(open.Open(test.port(), test.ws(kThirdDevice), test.origin()));
    CHECK(open.Next().payload.starts_with("{\"t\":\"hello\""));
    // Forgotten phones must be allowed again.
    test.server.SetRequireApproval(true);
    test.server.ForgetDevices();
    WsClient forgotten;
    CHECK(forgotten.Open(test.port(), test.ws(kDevice), test.origin()));
    CHECK(forgotten.Next().payload.starts_with("{\"t\":\"wait\""));
}

TEST(ServerReportsDisconnectsAndDropsPower) {
    TestServer test(18790, {kDevice});
    {
        WsClient phone;
        CHECK(phone.Open(test.port(), test.ws(kDevice), test.origin()));
        phone.Next();
        CHECK(WaitFor([&] { return test.server.Devices().size() == 1; }));
        test.server.SetAllowPower(false);
        CHECK(phone.Next().payload.find("\"power\":false") != std::string::npos);
        phone.SendFrame(websocket::kText, "{\"t\":\"p\",\"k\":\"shutdown\"}");
        phone.SendFrame(websocket::kText, "{\"t\":\"c\",\"k\":\"l\",\"s\":\"d\"}");
        phone.SendFrame(websocket::kText, "not json");
        phone.SendFrame(websocket::kPing, "x");
        CHECK(phone.Next().opcode == websocket::kPong);
    }
    std::vector<DeviceCommand> commands;
    CHECK(WaitFor([&] {
        for (auto& command : test.server.TakeCommands()) commands.push_back(command);
        return commands.size() >= 2;
    }));
    // The power command was dropped, the button kept, and the disconnect
    // comes last so the button can be let go.
    CHECK(commands.size() == 2);
    CHECK(commands[0].command.type == CommandType::Button && !commands[0].disconnected);
    CHECK(commands[1].disconnected);
    CHECK(WaitFor([&] { return test.server.Devices().empty(); }));
}

TEST(ServerTakesPostedCommands) {
    TestServer test(18790, {kDevice});
    const auto post = [&](const std::string& device, const std::string& body, const std::string& origin) {
        return Request(test.port(), "POST /api/in?t=" + std::string(kToken) + "&d=" + device + " HTTP/1.1\r\nHost: 127.0.0.1:" +
                                        std::to_string(test.port()) + "\r\nOrigin: " + origin +
                                        "\r\nConnection: close\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body);
    };
    const Response first = post(kDevice, "{\"t\":\"q\",\"x\":1,\"y\":0}\n{\"t\":\"k\",\"k\":\"tab\"}", test.origin());
    CHECK(first.status == 200 && first.body.starts_with("{\"t\":\"hello\""));
    const auto commands = test.server.TakeCommands();
    CHECK(commands.size() == 2 && commands[0].command.type == CommandType::Point && commands[1].command.name == "tab");
    CHECK(test.server.Devices().size() == 1);
    // Wrong origin, wrong token, bodies too large.
    CHECK(post(kDevice, "", "http://evil.example").status == 403);
    CHECK(Request(test.port(), "POST /api/in?t=wrong&d=" + std::string(kDevice) + " HTTP/1.1\r\nHost: x\r\nContent-Length: 0\r\n\r\n").status ==
          403);
    CHECK(Request(test.port(), "POST /api/in HTTP/1.1\r\nHost: x\r\nContent-Length: 20000\r\n\r\n").status == 413);
    // A stranger waits, like over a WebSocket.
    CHECK(post(kOtherDevice, "{\"t\":\"k\",\"k\":\"tab\"}", test.origin()).body.starts_with("{\"t\":\"wait\""));
    CHECK(test.server.TakeCommands().empty());
}

// What the app does with typed commands, on a thread of its own: takes
// `accepts` units of each.
struct FakeApp {
    explicit FakeApp(Server& server) : thread([this, &server] {
        while (!stop) {
            for (const DeviceCommand& item : server.TakeCommands()) {
                const size_t size = item.command.type == CommandType::Text ? item.command.text.size() : 1;
                if (item.command.type == CommandType::Text) typed += item.command.text;
                if (item.command.type == CommandType::Key) typed += L'<';
                Sleep(delay);
                server.Report(item, std::min<size_t>(size, accepts));
            }
            Sleep(1);
        }
    }) {}
    ~FakeApp() {
        stop = true;
        thread.join();
    }
    std::atomic<bool> stop{false};
    std::atomic<size_t> accepts{1000};
    std::atomic<DWORD> delay{0};
    std::wstring typed;  // read it once the answers are in
    std::thread thread;
};

constexpr char kPage[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
constexpr char kOtherPage[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

// A post from the page, its number and the run it knows.
std::string PostFrom(TestServer& test, const std::string& page, int number, const std::string& run, const std::string& body,
                     const char* device = kDevice) {
    return Request(test.port(), "POST /api/in?t=" + std::string(kToken) + "&d=" + device + "&p=" + page +
                                    "&n=" + std::to_string(number) + "&r=" + run + " HTTP/1.1\r\nHost: 127.0.0.1:" +
                                    std::to_string(test.port()) + "\r\nOrigin: " + test.origin() +
                                    "\r\nConnection: close\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body)
        .body;
}
std::string RunOf(const std::string& hello) {
    const size_t at = hello.find("\"run\":\"");
    return at == std::string::npos ? "" : hello.substr(at + 7, 32);
}

TEST(ServerRunsAPostOnlyOnce) {
    TestServer test(18790, {kDevice});
    FakeApp app(test.server);
    const std::string run = RunOf(PostFrom(test, kPage, 0, "", ""));
    CHECK(run.size() == 32);
    const std::string body = "{\"t\":\"k\",\"k\":\"back\",\"n\":1}\n{\"t\":\"s\",\"s\":\"abc\",\"n\":2}";
    const std::string first = PostFrom(test, kPage, 1, run, body);
    CHECK(first.find("\"done\":[[1,1],[2,3]]") != std::string::npos);
    // The browser didn't get the answer and sends it again: the same answer.
    CHECK(PostFrom(test, kPage, 1, run, body) == first);
    CHECK(app.typed == L"<abc");
    // The next one runs, and the first never again.
    CHECK(PostFrom(test, kPage, 2, run, "{\"t\":\"s\",\"s\":\"d\",\"n\":3}").find("\"done\":[[3,1]]") != std::string::npos);
    CHECK(PostFrom(test, kPage, 1, run, body).find("done") == std::string::npos);
    CHECK(app.typed == L"<abcd");
    // Another tab, or the page loaded again, counts on its own.
    CHECK(PostFrom(test, kOtherPage, 1, run, "{\"t\":\"s\",\"s\":\"e\",\"n\":1}").find("\"done\":[[1,1]]") != std::string::npos);
    CHECK(PostFrom(test, kPage, 3, run, "{\"t\":\"s\",\"s\":\"f\",\"n\":4}").find("\"done\":[[4,1]]") != std::string::npos);
    CHECK(app.typed == L"<abcdef");
}

TEST(ServerRemembersThePostsOfEachPhone) {
    TestServer test(18790, {kDevice, kOtherDevice});
    const std::string run = RunOf(PostFrom(test, kPage, 0, "", ""));
    const std::string body = "{\"t\":\"m\",\"x\":1,\"y\":1}";
    PostFrom(test, kPage, 1, run, body);
    // Another phone opens the page many times.
    for (int i = 0; i < 80; ++i) PostFrom(test, GenerateToken(), 1, run, body, kOtherDevice);
    CHECK(test.server.TakeCommands().size() == 81);
    PostFrom(test, kPage, 1, run, body);
    CHECK(test.server.TakeCommands().empty());
}

TEST(ServerRunsAPostOnceEvenWhileItIsBeingTyped) {
    TestServer test(18790, {kDevice});
    FakeApp app(test.server);
    app.delay = 150;
    const std::string run = RunOf(PostFrom(test, kPage, 0, "", ""));
    const std::string body = "{\"t\":\"s\",\"s\":\"abc\",\"n\":1}\n{\"t\":\"s\",\"s\":\"def\",\"n\":2}";
    std::string answers[3];
    {
        std::vector<std::jthread> posts;
        for (std::string& answer : answers) posts.emplace_back([&] { answer = PostFrom(test, kPage, 1, run, body); });
    }
    for (const std::string& answer : answers) CHECK(answer.find("\"done\":[[1,3],[2,3]]") != std::string::npos);
    CHECK(app.typed == L"abcdef");
}

TEST(ServerIgnoresAPostMadeForTheOneBefore) {
    TestServer test(18790, {kDevice});
    const std::string run = RunOf(PostFrom(test, kPage, 0, "", ""));
    ServerOptions options;
    options.address = kLoopback;
    options.port = 18790;
    options.token = kToken;
    options.allowLoopback = true;
    options.approvedDevices = {kDevice};
    CHECK(test.server.Start(options));
    // The one before may have run it.
    const std::string answer = PostFrom(test, kPage, 5, run, "{\"t\":\"s\",\"s\":\"abc\",\"n\":1}");
    CHECK(answer.starts_with("{\"t\":\"hello\"") && answer.find("done") == std::string::npos);
    CHECK(RunOf(answer).size() == 32 && RunOf(answer) != run);
    CHECK(test.server.TakeCommands().empty());
    PostFrom(test, kPage, 6, RunOf(answer), "{\"t\":\"m\",\"x\":1,\"y\":1}");
    CHECK(test.server.TakeCommands().size() == 1);
}

TEST(ServerSaysWhatWasTyped) {
    TestServer test(18790, {kDevice});
    WsClient phone;
    CHECK(phone.Open(test.port(), test.ws(kDevice), test.origin()));
    phone.Next();
    {
        FakeApp app(test.server);
        app.accepts = 2;  // Windows didn't take the rest
        phone.SendFrame(websocket::kText, "{\"t\":\"s\",\"s\":\"abc\",\"n\":7}");
        CHECK(phone.Next().payload == "{\"t\":\"ack\",\"n\":7,\"c\":2}");
        app.accepts = 0;
        phone.SendFrame(websocket::kText, "{\"t\":\"k\",\"k\":\"back\",\"n\":8}");
        CHECK(phone.Next().payload == "{\"t\":\"ack\",\"n\":8,\"c\":0}");
    }
    // Too many commands waiting: the text is dropped, and said so.
    for (int i = 0; i < 2000; ++i) phone.SendFrame(websocket::kText, "{\"t\":\"m\",\"x\":1,\"y\":0}");
    phone.SendFrame(websocket::kText, "{\"t\":\"s\",\"s\":\"abc\",\"n\":9}");
    CHECK(phone.Next().payload == "{\"t\":\"ack\",\"n\":9,\"c\":0}");
    CHECK(test.server.TakeCommands().size() == 2000);
}

TEST(ServerTakesTheLongestTextAPageSends) {
    TestServer test(18790, {kDevice});
    WsClient phone;
    CHECK(phone.Open(test.port(), test.ws(kDevice), test.origin()));
    phone.Next();
    // 500 characters of three bytes: one chunk of the page.
    std::string text;
    for (int i = 0; i < 500; ++i) text += "\xE6\x97\xA5";
    phone.SendFrame(websocket::kText, "{\"t\":\"s\",\"s\":\"" + text + "\"}");
    phone.SendFrame(websocket::kPing, "x");
    CHECK(phone.Next().opcode == websocket::kPong);
    const auto commands = test.server.TakeCommands();
    CHECK(commands.size() == 1 && commands[0].command.text.size() == 500);
}

TEST(ServerLetsGoForSilentPhones) {
    ServerOptions options;
    options.heldSilenceMs = 200;
    TestServer test(18790, {kDevice}, "", options);
    WsClient phone;
    CHECK(phone.Open(test.port(), test.ws(kDevice), test.origin()));
    phone.Next();
    phone.SendFrame(websocket::kText, "{\"t\":\"c\",\"k\":\"l\",\"s\":\"d\"}");
    phone.SendFrame(websocket::kPing, "x");
    phone.Next();
    test.server.Tick();
    CHECK(test.server.TakeCommands().size() == 1);
    Sleep(300);
    test.server.Tick();
    test.server.Tick();
    const auto commands = test.server.TakeCommands();
    CHECK(commands.size() == 1 && commands[0].command.type == CommandType::Release && !commands[0].disconnected);
    // The connection is still good, and silence counts again from here.
    phone.SendFrame(websocket::kPing, "x");
    CHECK(phone.Next().opcode == websocket::kPong);
    Sleep(300);
    test.server.Tick();
    CHECK(test.server.TakeCommands().size() == 1);
}

TEST(ServerNeverDropsReleases) {
    TestServer test(18790, {kDevice});
    WsClient phone;
    CHECK(phone.Open(test.port(), test.ws(kDevice), test.origin()));
    phone.Next();
    const uint32_t id = test.server.Devices()[0].id;
    for (int i = 0; i < 2100; ++i) phone.SendFrame(websocket::kText, "{\"t\":\"c\",\"k\":\"l\",\"s\":\"d\"}");
    for (int i = 0; i < 50; ++i) phone.SendFrame(websocket::kText, "{\"t\":\"c\",\"k\":\"l\",\"s\":\"u\"}");
    phone.SendFrame(websocket::kPing, "x");
    phone.Next();
    const auto commands = test.server.TakeCommands();
    CHECK(commands.size() == 2001);
    CHECK(commands.back().command.type == CommandType::Release && commands.back().device == id);
}

TEST(ServerLetsGoThroughANewConnection) {
    // The old connection of a phone may take a while to be given up.
    TestServer test(18790, {kDevice, kOtherDevice});
    WsClient before, after, other;
    CHECK(before.Open(test.port(), test.ws(kDevice), test.origin()));
    before.Next();
    CHECK(other.Open(test.port(), test.ws(kOtherDevice), test.origin()));
    other.Next();
    CHECK(after.Open(test.port(), test.ws(kDevice), test.origin()));
    after.Next();
    after.SendFrame(websocket::kText, "{\"t\":\"x\"}");
    after.SendFrame(websocket::kPing, "x");
    after.Next();
    std::set<uint32_t> released;
    for (const auto& item : test.server.TakeCommands()) released.insert(item.device);
    std::set<uint32_t> expected;
    for (const Device& device : test.server.Devices()) {
        if (device.deviceId == kDevice) expected.insert(device.id);
    }
    CHECK(expected.size() == 2 && released == expected);
}

TEST(ServerCutsSlowRequests) {
    ServerOptions options;
    options.firstRequestMs = 300;
    TestServer test(18790, {}, "", options);
    SOCKET slow = Connect(test.port());
    CHECK(slow != INVALID_SOCKET);
    // A byte now and then doesn't buy more time.
    for (const char c : std::string("GET / HT")) {
        send(slow, &c, 1, 0);
        Sleep(60);
        test.server.Tick();
    }
    char byte;
    const int received = recv(slow, &byte, 1, 0);
    const int error = WSAGetLastError();
    closesocket(slow);
    CHECK(received == 0 || (received < 0 && error != WSAETIMEDOUT));
    // An open page is not affected.
    WsClient phone;
    CHECK(phone.Open(test.port(), test.ws(kDevice), test.origin()));
    phone.Next();
    Sleep(400);
    test.server.Tick();
    phone.SendFrame(websocket::kPing, "x");
    CHECK(phone.Next().opcode == websocket::kPong);
}

TEST(ServerLimitsConnectionsPerPhone) {
    TestServer test;
    std::vector<SOCKET> open;
    for (int i = 0; i < 12; ++i) open.push_back(Connect(test.port()));
    Sleep(100);
    CHECK(Request(test.port(), Get("/api/ping")).status == 0);
    for (const SOCKET connection : open) closesocket(connection);
    CHECK(WaitFor([&] { return Request(test.port(), Get("/api/ping")).status == 403; }));
}

TEST(ServerRefusesTooManyPhones) {
    TestServer test;
    std::vector<std::unique_ptr<WsClient>> phones;
    for (int i = 0; i < 8; ++i) {
        phones.push_back(std::make_unique<WsClient>());
        CHECK(phones.back()->Open(test.port(), test.ws(kDevice), test.origin()));
    }
    CHECK(Request(test.port(), "POST /api/in?t=" + std::string(kToken) + "&d=" + kOtherDevice + " HTTP/1.1\r\nHost: 127.0.0.1:" +
                                   std::to_string(test.port()) + "\r\nOrigin: " + test.origin() + "\r\nContent-Length: 0\r\n\r\n")
              .status == 503);
    CHECK(test.server.Devices().size() == 8);
}

TEST(ServerStopsAndDisconnects) {
    TestServer test(18790, {kDevice});
    WsClient phone;
    CHECK(phone.Open(test.port(), test.ws(kDevice), test.origin()));
    phone.Next();
    test.server.Stop();
    CHECK(!test.server.IsRunning());
    CHECK(phone.Next().opcode == 0xFF);  // the connection is gone
    CHECK(Connect(test.port()) == INVALID_SOCKET);
}

TEST(ServerRejectsNonPrivatePeers) {
    Server server;
    ServerOptions options;
    options.address = kLoopback;
    options.port = 18790;
    options.token = kToken;
    CHECK(server.Start(options));  // loopback not allowed: like a public peer
    CHECK(Request(server.Port(), Get("/")).status == 0);
}

TEST(ServerMovesToTheNextFreePort) {
    TestServer first;
    TestServer second;
    CHECK(second.port() != first.port());
}

TEST(ServerLinksByNameOrAddress) {
    TestServer byIp;
    CHECK(byIp.server.Url() == L"http://127.0.0.1:" + std::to_wstring(byIp.port()) + L"/?t=" + std::wstring(kToken, kToken + 32));
    TestServer byName(18790, {}, "vara-test.local");
    CHECK(byName.server.Address() == L"http://vara-test.local:" + std::to_wstring(byName.port()));
}

// --- TLS ------------------------------------------------------------------------------

// The real thing: a certificate in a scratch key, a server with it, and
// Windows' own HTTPS and WebSocket client talking to it.
TEST(ServesTheSameOverTls) {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / L"VaraTests";
    std::filesystem::remove_all(folder);
    TlsCertificate::DeleteKey(kTestKeyName);
    TlsCertificate certificate;
    if (!certificate.Load(folder / L"certificate.cer", kTestKeyName, "vara-test.local")) {
        throw Skip{"this session can't create a key"};
    }
    CHECK(std::filesystem::exists(folder / L"certificate.cer"));
    // Loading again keeps the same certificate.
    const auto bytes = [&] {
        std::ifstream file(folder / L"certificate.cer", std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    };
    const std::string first = bytes();
    TlsCertificate again;
    CHECK(again.Load(folder / L"certificate.cer", kTestKeyName, "vara-test.local") && bytes() == first);

    Server server;
    ServerOptions options;
    options.address = kLoopback;
    options.port = 18790;
    options.token = kToken;
    options.pcName = L"TEST-PC";
    options.allowLoopback = true;
    options.tls = certificate.Credentials();
    options.approvedDevices = {kDevice};
    CHECK(server.Start(options));
    CHECK(server.Url().starts_with(L"https://127.0.0.1:"));

    HINTERNET session = WinHttpOpen(L"VaraTests", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
    HINTERNET connection = WinHttpConnect(session, L"127.0.0.1", static_cast<INTERNET_PORT>(server.Port()), 0);
    const auto open = [&](const wchar_t* path) {
        HINTERNET request = WinHttpOpenRequest(connection, L"GET", path, nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE);
        // Vara's certificate is its own: trusted by nobody, on purpose.
        DWORD flags = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                      SECURITY_FLAG_IGNORE_CERT_DATE_INVALID | SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
        WinHttpSetOption(request, WINHTTP_OPTION_SECURITY_FLAGS, &flags, sizeof(flags));
        return request;
    };

    // The page over HTTPS.
    HINTERNET request = open(L"/");
    CHECK(WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(request, nullptr));
    DWORD status = 0, size = sizeof(status);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr);
    std::string body;
    DWORD available = 0;
    while (WinHttpQueryDataAvailable(request, &available) && available > 0) {
        std::string chunk(available, '\0');
        DWORD read = 0;
        WinHttpReadData(request, chunk.data(), available, &read);
        body.append(chunk.data(), read);
    }
    WinHttpCloseHandle(request);
    CHECK(status == 200 && body == PageHtml());

    // A WebSocket over TLS, with the page's origin.
    request = open((L"/ws?t=" + std::wstring(kToken, kToken + 32) + L"&d=" + std::wstring(kDevice, kDevice + 32)).c_str());
    WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0);
    const std::wstring origin = L"Origin: https://127.0.0.1:" + std::to_wstring(server.Port());
    CHECK(WinHttpSendRequest(request, origin.c_str(), static_cast<DWORD>(-1), nullptr, 0, 0, 0) && WinHttpReceiveResponse(request, nullptr));
    HINTERNET socket = WinHttpWebSocketCompleteUpgrade(request, 0);
    WinHttpCloseHandle(request);
    CHECK(socket);
    char buffer[256];
    DWORD read = 0;
    WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
    CHECK(WinHttpWebSocketReceive(socket, buffer, sizeof(buffer), &read, &type) == NO_ERROR);
    CHECK(std::string(buffer, read).starts_with("{\"t\":\"hello\",\"pc\":\"TEST-PC\",\"power\":true,\"secure\":true,"));
    std::string command = "{\"t\":\"w\",\"x\":0,\"y\":-2}";
    CHECK(WinHttpWebSocketSend(socket, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, command.data(),
                               static_cast<DWORD>(command.size())) == NO_ERROR);
    std::vector<DeviceCommand> commands;
    CHECK(WaitFor([&] {
        for (auto& item : server.TakeCommands()) commands.push_back(item);
        return !commands.empty();
    }));
    CHECK(commands[0].command.type == CommandType::Wheel && commands[0].command.y == -2);
    WinHttpWebSocketClose(socket, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
    WinHttpCloseHandle(socket);
    WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    server.Stop();

    // A plain HTTP request to the HTTPS port gets nowhere.
    CHECK(server.Start(options));
    CHECK(Request(server.Port(), Get("/")).status == 0);
    server.Stop();

    certificate.Reset();
    again.Reset();
    TlsCertificate::DeleteKey(kTestKeyName);
    std::filesystem::remove_all(folder);
}

TEST(RenewsACertificateWithoutItsKey) {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / L"VaraTestsRenew";
    std::filesystem::remove_all(folder);
    TlsCertificate certificate;
    if (!certificate.Load(folder / L"certificate.cer", kTestKeyName, "vara-test.local")) throw Skip{"this session can't create a key"};
    certificate.Reset();
    const auto before = std::filesystem::last_write_time(folder / L"certificate.cer");
    // The key is gone (another PC, a restored backup): a new pair is made.
    TlsCertificate::DeleteKey(kTestKeyName);
    Sleep(20);
    CHECK(certificate.Load(folder / L"certificate.cer", kTestKeyName, "vara-test.local"));
    CHECK(std::filesystem::last_write_time(folder / L"certificate.cer") != before);
    certificate.Reset();
    TlsCertificate::DeleteKey(kTestKeyName);
    std::filesystem::remove_all(folder);
}

}  // namespace

// --- Runner -----------------------------------------------------------------------------

int wmain(int argc, wchar_t** argv) {
    const bool noDevices = argc > 1 && std::wstring_view(argv[1]) == L"--no-devices";
    SetConsoleOutputCP(CP_UTF8);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);

    int passed = 0, failed = 0, skipped = 0;
    for (const auto& test : Tests()) {
        try {
            if (noDevices && std::any_of(std::begin(kDeviceTests), std::end(kDeviceTests),
                                         [&](const char* name) { return std::strcmp(name, test.name) == 0; })) {
                throw Skip{"--no-devices"};
            }
            test.run();
            ++passed;
            std::cout << "PASS " << test.name << "\n";
        } catch (const Skip& skip) {
            ++skipped;
            std::cout << "SKIP " << test.name << ": " << skip.reason << "\n";
        } catch (const Failure& failure) {
            ++failed;
            std::cout << "FAIL " << test.name << ": " << failure.message << "\n";
        } catch (const std::exception& e) {
            ++failed;
            std::cout << "FAIL " << test.name << ": exception: " << e.what() << "\n";
        }
    }
    std::cout << "\n" << passed << " passed, " << failed << " failed, " << skipped << " skipped\n";
    WSACleanup();
    CoUninitialize();
    return failed == 0 ? 0 : 1;
}
