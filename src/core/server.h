#pragma once

#include "core/http.h"
#include "core/protocol.h"

#include <winsock2.h>
#include <windows.h>
#define SECURITY_WIN32
#include <security.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace vara {

// Posted to the notify window as wParam of its message, from server threads.
enum class ServerEvent : WPARAM { DevicesChanged = 1, ApprovalRequested = 2, Commands = 3 };

// A phone with the page open.
struct Device {
    uint32_t id = 0;
    std::string deviceId;  // the page's own random id, kept on the phone
    std::wstring name;     // "iPhone"
    uint32_t address = 0;  // host byte order
    ULONGLONG since = 0;   // GetTickCount64
    bool approved = false;
};

struct CommandReply;

// A command from a phone, in the order they arrived. `disconnected` comes
// last for a phone that went away, so anything it held can be let go.
struct DeviceCommand {
    uint32_t device = 0;
    Command command;
    bool disconnected = false;
    std::shared_ptr<CommandReply> reply;  // for Server::Report
};

struct ServerOptions {
    uint32_t address = 0;  // host byte order; the server listens on this address only
    int port = 0;          // the first of ten ports tried
    std::string token;
    // The host the link names: "vara-pc.local" (answered by MdnsResponder),
    // or empty for the IP address.
    std::string hostName;
    std::wstring pcName;
    std::string touchIcon;  // PNG for the phone's home screen, may be empty
    // TLS credentials (TlsCertificate); without them the server speaks plain
    // HTTP, where phones can't use their motion sensors.
    CredHandle* tls = nullptr;
    bool requireApproval = true;
    bool allowPower = true;
    std::set<std::string> approvedDevices;
    bool allowLoopback = false;  // tests talk to 127.0.0.1
    // A phone silent this long lets go of what it holds; the page is heard
    // at least every 6 s.
    ULONGLONG heldSilenceMs = 8'000;
    // From connecting to the end of the first request, TLS included.
    ULONGLONG firstRequestMs = 15'000;
    ULONGLONG refusalMs = 30'000;  // the first time; see AnswerApproval
};

// The small HTTPS and WebSocket server the phone talks to: it serves the
// page and receives the phone's commands. Every connection must carry the
// token, and a phone the PC hasn't allowed yet is held until the user
// allows it. Only peers on a private network are accepted. Windows sockets
// and Schannel only, no HTTP library.
//
// Pages that cannot open a WebSocket (some browsers refuse one to a
// certificate they had to be told to accept) post their commands instead.
class Server {
public:
    Server(HWND notifyWindow = nullptr, UINT notifyMessage = 0);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    void SetNotifyWindow(HWND window, UINT message) {
        notifyWindow_ = window;
        notifyMessage_ = message;
    }

    bool Start(const ServerOptions& options);
    // Disconnects every phone.
    void Stop();

    bool IsRunning() const { return running_; }
    bool IsSecure() const { return options_.tls != nullptr; }
    int Port() const { return port_; }
    // https://vara-pc.local:8790/?t=<token> (or the IP), what the QR code holds.
    std::wstring Url() const;
    // The same without the token, to show on screen.
    std::wstring Address() const;

    std::vector<Device> Devices() const;
    // Commands received since the last call. A Commands event is posted when
    // the first one arrives after a call.
    std::vector<DeviceCommand> TakeCommands();
    // Tells the page how much of a command with a number was done: the UTF-16
    // units typed, or 1 for a key. It must know what is really on the PC to
    // delete no more than that. Call for each one taken.
    void Report(const DeviceCommand& item, size_t done);

    // A phone waiting to be allowed, if any.
    std::optional<Device> PendingApproval() const;
    // The answer is for the phone, not for its connection: it counts even if
    // the phone reconnected, or left, meanwhile. Allowed phones are remembered
    // (by their page's id) until ForgetDevices. A refused one, or another page
    // from its address, even one already waiting, is refused without asking
    // for a while: 30 s, then twice as long each time.
    void AnswerApproval(const Device& device, bool allow);
    void ForgetDevices();
    void SetRequireApproval(bool require);
    void SetAllowPower(bool allow);

    // Lets go of what silent phones hold, drops those using posts that went
    // quiet and cuts connections past their deadline. Call about once a second.
    void Tick();

private:
    struct Client;
    struct Batch;
    class Connection;
    friend struct CommandReply;

    void AcceptLoop();
    void Serve(SOCKET socket, uint32_t peer);
    bool Handle(Connection& connection, const RequestHead& request, std::string& body, uint32_t peer);
    bool HandlePost(Connection& connection, const RequestHead& request, const std::string& body, uint32_t peer);
    void ServeWebSocket(Connection& connection, const RequestHead& request, uint32_t peer);

    // Needs mutex_. Adds a phone; nullptr when there are too many.
    std::shared_ptr<Client> AddClient(const RequestHead& request, const std::string& deviceId, uint32_t peer, bool webSocket);
    void RemoveClient(const std::shared_ptr<Client>& client);
    void Receive(const std::shared_ptr<Client>& client, std::string_view json, const std::shared_ptr<Batch>& batch = nullptr);
    // Needs mutex_. Whether to run a post: nullptr when it was made for a
    // server that is gone, or before the last one. `fresh` is false for the
    // last one again, which only gets its answer.
    std::shared_ptr<Batch> TakeBatch(const std::string& deviceId, const RequestHead& request, bool& fresh);
    void SendReply(const CommandReply& reply, size_t done);  // needs mutex_
    // Needs mutex_. Queues letting go of everything the phone holds, through
    // any of its connections.
    void QueueRelease(const std::string& deviceId);
    std::string StateJson(const Client& client) const;  // needs mutex_
    // Gives a connection this long from now for its next step.
    void SetDeadline(SOCKET connection, ULONGLONG milliseconds);
    bool ValidOrigin(const RequestHead& request) const;
    void Notify(ServerEvent event);

    HWND notifyWindow_;
    UINT notifyMessage_;

    std::atomic<bool> running_{false};
    SOCKET listener_ = INVALID_SOCKET;
    std::thread acceptThread_;
    ServerOptions options_;
    int port_ = 0;

    mutable std::mutex mutex_;
    std::condition_variable idle_;
    std::condition_variable reported_;
    struct Peer {
        uint32_t address = 0;
        ULONGLONG deadline = 0;  // GetTickCount64
    };
    std::map<SOCKET, Peer> connections_;
    std::vector<std::shared_ptr<Client>> clients_;
    std::vector<DeviceCommand> commands_;
    // The last post of each open page, by its phone's and its own id.
    std::map<std::string, std::shared_ptr<Batch>> batches_;
    std::string run_;  // tells this start of the server from any other
    struct Refusal {
        int count = 0;
        ULONGLONG until = 0;  // GetTickCount64
    };
    std::map<std::string, Refusal> refusedDevices_;
    std::map<uint32_t, Refusal> refusedAddresses_;
    uint32_t nextId_ = 1;
};

}  // namespace vara
