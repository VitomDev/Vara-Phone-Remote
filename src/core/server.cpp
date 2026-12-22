#include "core/server.h"

#include "core/text.h"
#include "core/tls.h"
#include "core/web_page.h"
#include "core/websocket.h"

#include <ws2tcpip.h>

#include <algorithm>
#include <chrono>

namespace vara {

namespace {

constexpr size_t kMaxHeadBytes = 16 * 1024;
constexpr size_t kMaxBodyBytes = 16 * 1024;
constexpr size_t kMaxConnections = 32;
// One device can't take them all; a browser opens about six.
constexpr size_t kMaxConnectionsPerPeer = 12;
constexpr size_t kMaxClients = 8;
constexpr DWORD kHttpTimeoutMs = 30'000;
// A WebSocket that stays silent this long is gone: the page pings every 3 s.
constexpr ULONGLONG kWebSocketSilenceMs = 20'000;
// A phone that posts its commands polls at least every 3 s.
constexpr ULONGLONG kPostSilenceMs = 10'000;
constexpr int kPortsToTry = 10;
constexpr ULONGLONG kMaxRefusalMs = 10 * 60'000;
constexpr size_t kMaxIncomingFrame = kMaxCommandBytes;
// Commands waiting for the app; a phone can't pile up more than this.
constexpr size_t kMaxQueuedCommands = 2000;
// Pages whose last post is remembered, for each phone and for all of them.
constexpr size_t kMaxBatchesPerPhone = 32;
constexpr size_t kMaxBatches = 1024;
// How long the answer to a post waits to say what was typed.
constexpr auto kReportWait = std::chrono::seconds(2);

constexpr char kCommonHeaders[] =
    "Cache-Control: no-store\r\n"
    "X-Content-Type-Options: nosniff\r\n"
    // The token is in the URL; never pass it on to another site.
    "Referrer-Policy: no-referrer\r\n";

bool SendAll(SOCKET socket, const char* data, size_t size) {
    while (size > 0) {
        const int sent = send(socket, data, static_cast<int>(std::min<size_t>(size, 1 << 20)), 0);
        if (sent <= 0) return false;
        data += sent;
        size -= static_cast<size_t>(sent);
    }
    return true;
}

const char* StatusText(int status) {
    switch (status) {
        case 200: return "OK";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Content Too Large";
        case 503: return "Service Unavailable";
        default: return "Error";
    }
}

bool ValidDeviceId(std::string_view id) { return IsValidToken(id); }

}  // namespace

// --- Connection ----------------------------------------------------------------------

// A socket, through TLS or not.
class Server::Connection {
public:
    explicit Connection(SOCKET socket) : socket_(socket) {}

    bool Open(CredHandle* tls) {
        if (!tls) return true;
        tls_ = std::make_unique<TlsStream>(socket_);
        return tls_->Handshake(tls);
    }
    bool Secure() const { return tls_ != nullptr; }
    SOCKET Socket() const { return socket_; }

    int Read(char* buffer, int size) { return tls_ ? tls_->Read(buffer, size) : recv(socket_, buffer, size, 0); }
    bool Write(std::string_view data) { return tls_ ? tls_->Write(data) : SendAll(socket_, data.data(), data.size()); }
    bool WaitReadable(int timeoutMs) {
        if (tls_) return tls_->WaitReadable(timeoutMs);
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(socket_, &readable);
        timeval timeout{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
        return select(0, &readable, nullptr, nullptr, &timeout) != 0;
    }

    bool Respond(int status, const char* contentType, std::string_view body, bool keepAlive, const std::string& extraHeaders = {}) {
        std::string response = "HTTP/1.1 " + std::to_string(status) + " " + StatusText(status) + "\r\n";
        if (status != 204) {
            response += "Content-Type: ";
            response += contentType;
            response += "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n";
        }
        response += kCommonHeaders;
        response += extraHeaders;
        response += keepAlive ? "Connection: keep-alive\r\n\r\n" : "Connection: close\r\n\r\n";
        response += body;
        return Write(response);
    }

    bool Error(int status) {
        // Errors close the connection: what is left of the request is unknown.
        Respond(status, "text/plain; charset=utf-8", StatusText(status), false);
        return false;
    }

private:
    SOCKET socket_;
    std::unique_ptr<TlsStream> tls_;
};

struct Server::Client {
    Device info;
    bool webSocket = false;
    bool denied = false;
    ULONGLONG lastSeen = 0;
    bool quiet = false;  // silent for so long that what it held was let go
    std::deque<std::string> outbox;  // JSON for the page, sent by its WebSocket
    int unreported = 0;  // commands from its WebSocket still to be reported
};

// The commands of one post. A browser sends a post again by itself when the
// connection drops before the answer: they must not run twice.
struct Server::Batch {
    uint64_t number = 0;
    ULONGLONG at = 0;
    int unreported = 1;  // commands, and one for the post while it is read
    std::vector<std::pair<uint32_t, size_t>> done;  // a command's number and how much was done
};

struct CommandReply {
    std::weak_ptr<Server::Client> client;
    std::shared_ptr<Server::Batch> batch;  // for posts
    uint32_t number = 0;
};

// --- Server ----------------------------------------------------------------------------

Server::Server(HWND notifyWindow, UINT notifyMessage) : notifyWindow_(notifyWindow), notifyMessage_(notifyMessage) {
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
}

Server::~Server() {
    Stop();
    WSACleanup();
}

bool Server::Start(const ServerOptions& options) {
    Stop();
    {
        std::lock_guard lock(mutex_);
        options_ = options;
        commands_.clear();
        batches_.clear();
        run_ = GenerateToken();
    }
    for (int offset = 0; offset < kPortsToTry; ++offset) {
        const int port = options.port + offset;
        if (port > 65535) break;
        SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener == INVALID_SOCKET) return false;
        // No other program may take over the port while Vara uses it.
        BOOL exclusive = TRUE;
        setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive));
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(static_cast<u_short>(port));
        address.sin_addr.s_addr = htonl(options.address);
        if (bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0 &&
            listen(listener, SOMAXCONN) == 0) {
            listener_ = listener;
            port_ = port;
            running_ = true;
            acceptThread_ = std::thread(&Server::AcceptLoop, this);
            return true;
        }
        closesocket(listener);
    }
    return false;
}

void Server::Stop() {
    if (!running_.exchange(false)) return;
    closesocket(listener_);
    listener_ = INVALID_SOCKET;
    if (acceptThread_.joinable()) acceptThread_.join();

    std::unique_lock lock(mutex_);
    reported_.notify_all();
    for (const auto& [connection, peer] : connections_) shutdown(connection, SD_BOTH);
    idle_.wait(lock, [this] { return connections_.empty(); });
    // Phones that posted have no connection to end; forget them too.
    for (const auto& client : clients_) {
        if (client->info.approved) commands_.push_back({client->info.id, {}, true});
    }
    clients_.clear();
}

std::wstring Server::Address() const {
    const std::wstring host = options_.hostName.empty() ? FormatIPv4(options_.address) : FromUtf8(options_.hostName);
    return std::wstring(IsSecure() ? L"https://" : L"http://") + host + L":" + std::to_wstring(port_);
}

std::wstring Server::Url() const { return Address() + L"/?t=" + FromUtf8(options_.token); }

std::vector<Device> Server::Devices() const {
    std::lock_guard lock(mutex_);
    std::vector<Device> devices;
    for (const auto& client : clients_) {
        if (!client->denied) devices.push_back(client->info);
    }
    return devices;
}

std::vector<DeviceCommand> Server::TakeCommands() {
    std::lock_guard lock(mutex_);
    std::vector<DeviceCommand> commands;
    commands.swap(commands_);
    return commands;
}

void Server::Report(const DeviceCommand& item, size_t done) {
    if (!item.reply) return;
    std::lock_guard lock(mutex_);
    SendReply(*item.reply, done);
}

void Server::SendReply(const CommandReply& reply, size_t done) {
    if (reply.batch) {
        reply.batch->done.emplace_back(reply.number, done);
        --reply.batch->unreported;
        reported_.notify_all();
    } else if (const auto client = reply.client.lock()) {
        --client->unreported;
        client->outbox.push_back("{\"t\":\"ack\",\"n\":" + std::to_string(reply.number) + ",\"c\":" + std::to_string(done) + "}");
    }
}

std::optional<Device> Server::PendingApproval() const {
    std::lock_guard lock(mutex_);
    for (const auto& client : clients_) {
        if (!client->info.approved && !client->denied) return client->info;
    }
    return std::nullopt;
}

void Server::AnswerApproval(const Device& device, bool allow) {
    {
        std::lock_guard lock(mutex_);
        const ULONGLONG now = GetTickCount64();
        // Old refusals are forgotten, and with them how many there were.
        const auto old = [&](const auto& item) { return now > item.second.until + kMaxRefusalMs; };
        std::erase_if(refusedDevices_, old);
        std::erase_if(refusedAddresses_, old);
        if (allow) {
            options_.approvedDevices.insert(device.deviceId);
            refusedDevices_.erase(device.deviceId);
            refusedAddresses_.erase(device.address);
        } else {
            const auto refuse = [&](Refusal& refusal) {
                const ULONGLONG wait = std::min(options_.refusalMs << std::min(refusal.count, 10), kMaxRefusalMs);
                ++refusal.count;
                refusal.until = now + wait;
            };
            refuse(refusedDevices_[device.deviceId]);
            refuse(refusedAddresses_[device.address]);
        }
        // Every connection of that phone (a reloaded page may have two), and
        // after a "No" the others waiting at its address: it could open many
        // and hope for one "Yes".
        for (const auto& client : clients_) {
            const bool same = client->info.deviceId == device.deviceId || (!allow && client->info.address == device.address);
            if (!same || client->info.approved || client->denied) continue;
            if (allow) {
                client->info.approved = true;
            } else {
                client->denied = true;
            }
            client->outbox.push_back(StateJson(*client));
        }
    }
    Notify(ServerEvent::DevicesChanged);
}

void Server::ForgetDevices() {
    std::lock_guard lock(mutex_);
    options_.approvedDevices.clear();
    refusedDevices_.clear();
    refusedAddresses_.clear();
}

void Server::SetRequireApproval(bool require) {
    std::lock_guard lock(mutex_);
    options_.requireApproval = require;
}

void Server::SetAllowPower(bool allow) {
    std::lock_guard lock(mutex_);
    if (options_.allowPower == allow) return;
    options_.allowPower = allow;
    // The page shows or hides its power buttons.
    for (const auto& client : clients_) {
        if (client->info.approved) client->outbox.push_back(StateJson(*client));
    }
}

void Server::Tick() {
    std::vector<std::shared_ptr<Client>> gone;
    bool released = false;
    {
        std::lock_guard lock(mutex_);
        const ULONGLONG now = GetTickCount64();
        // The timeouts on the socket start over with every byte; this one
        // doesn't. The connection's own thread closes it.
        for (const auto& [connection, peer] : connections_) {
            if (now > peer.deadline) shutdown(connection, SD_BOTH);
        }
        for (const auto& client : clients_) {
            const ULONGLONG silence = now - client->lastSeen;
            if (!client->webSocket && silence > kPostSilenceMs) gone.push_back(client);
            // The connection may still come back; a stuck button can't wait.
            if (client->info.approved && !client->quiet && silence > options_.heldSilenceMs) {
                client->quiet = true;
                commands_.push_back({client->info.id, {CommandType::Release}, false});
                released = true;
            }
        }
    }
    if (released) Notify(ServerEvent::Commands);
    for (const auto& client : gone) RemoveClient(client);
}

void Server::SetDeadline(SOCKET connection, ULONGLONG milliseconds) {
    std::lock_guard lock(mutex_);
    if (const auto it = connections_.find(connection); it != connections_.end()) {
        it->second.deadline = GetTickCount64() + milliseconds;
    }
}

void Server::Notify(ServerEvent event) {
    if (notifyWindow_) PostMessageW(notifyWindow_, notifyMessage_, static_cast<WPARAM>(event), 0);
}

std::string Server::StateJson(const Client& client) const {
    if (client.denied) return "{\"t\":\"denied\"}";
    const std::string pc = JsonEscape(ToUtf8(options_.pcName));
    if (!client.info.approved) return "{\"t\":\"wait\",\"pc\":\"" + pc + "\"}";
    return "{\"t\":\"hello\",\"pc\":\"" + pc + "\",\"power\":" + (options_.allowPower ? "true" : "false") +
           ",\"secure\":" + (options_.tls ? "true" : "false") + ",\"run\":\"" + run_ + "\"}";
}

bool Server::ValidOrigin(const RequestHead& request) const {
    // A browser always sends its Origin with these: only Vara's own page.
    return request.origin == std::string(options_.tls ? "https://" : "http://") + request.host;
}

std::shared_ptr<Server::Client> Server::AddClient(const RequestHead& request, const std::string& deviceId, uint32_t peer,
                                                  bool webSocket) {
    if (clients_.size() >= kMaxClients) return nullptr;
    auto client = std::make_shared<Client>();
    client->info.id = nextId_++;
    client->info.deviceId = deviceId;
    client->info.name = DeviceNameFromUserAgent(request.userAgent);
    client->info.address = peer;
    client->info.since = GetTickCount64();
    client->info.approved = !options_.requireApproval || options_.approvedDevices.contains(deviceId);
    if (!client->info.approved) {
        const auto device = refusedDevices_.find(deviceId);
        const auto address = refusedAddresses_.find(peer);
        client->denied = (device != refusedDevices_.end() && client->info.since < device->second.until) ||
                         (address != refusedAddresses_.end() && client->info.since < address->second.until);
    }
    client->webSocket = webSocket;
    client->lastSeen = client->info.since;
    clients_.push_back(client);
    return client;
}

void Server::RemoveClient(const std::shared_ptr<Client>& client) {
    bool commandsWereEmpty = false;
    {
        std::lock_guard lock(mutex_);
        const auto it = std::find(clients_.begin(), clients_.end(), client);
        if (it == clients_.end()) return;
        clients_.erase(it);
        if (client->info.approved) {
            commandsWereEmpty = commands_.empty();
            commands_.push_back({client->info.id, {}, true});
        }
    }
    if (commandsWereEmpty) Notify(ServerEvent::Commands);
    Notify(ServerEvent::DevicesChanged);
}

void Server::QueueRelease(const std::string& deviceId) {
    for (const auto& client : clients_) {
        if (client->info.deviceId != deviceId || !client->info.approved) continue;
        // Past the limit only releases get in, so one for each phone is enough.
        const auto isOurs = [&](const DeviceCommand& item) { return item.device == client->info.id; };
        if (commands_.size() > kMaxQueuedCommands &&
            std::any_of(commands_.begin() + static_cast<std::ptrdiff_t>(kMaxQueuedCommands), commands_.end(), isOurs)) {
            continue;
        }
        commands_.push_back({client->info.id, {CommandType::Release}, false});
    }
}

void Server::Receive(const std::shared_ptr<Client>& client, std::string_view json, const std::shared_ptr<Batch>& batch) {
    bool wasEmpty = false;
    {
        std::lock_guard lock(mutex_);
        client->lastSeen = GetTickCount64();
        client->quiet = false;
        if (!client->info.approved || client->denied) return;
        const auto command = ParseCommand(json);
        if (!command || command->type == CommandType::Ping) return;
        if (command->type == CommandType::Power && !options_.allowPower) return;
        const bool full = commands_.size() >= kMaxQueuedCommands;
        const bool lifts = (command->type == CommandType::Button || command->type == CommandType::Key) && command->state == 'u';
        std::shared_ptr<CommandReply> reply;
        if (command->number != 0) {
            reply = std::make_shared<CommandReply>(client, batch, command->number);
            ++(batch ? batch->unreported : client->unreported);
        }
        wasEmpty = commands_.empty();
        if (command->type == CommandType::Release || (full && lifts)) {
            // Never dropped: a button would stay down.
            QueueRelease(client->info.deviceId);
            if (reply) SendReply(*reply, 0);
        } else if (!full) {
            commands_.push_back({client->info.id, *command, false, reply});
        } else if (reply) {
            SendReply(*reply, 0);  // dropped: the page must not count on it
        }
    }
    if (wasEmpty) Notify(ServerEvent::Commands);
}

void Server::AcceptLoop() {
    for (;;) {
        sockaddr_in peer{};
        int peerSize = sizeof(peer);
        const SOCKET connection = accept(listener_, reinterpret_cast<sockaddr*>(&peer), &peerSize);
        if (connection == INVALID_SOCKET) {
            if (!running_) return;
            // Usually a phone that left before it was let in; anything
            // lasting (no memory, the network gone) must not spin.
            if (WSAGetLastError() != WSAECONNRESET) Sleep(100);
            continue;
        }
        const uint32_t peerAddress = ntohl(peer.sin_addr.s_addr);
        const bool loopback = (peerAddress >> 24) == 127;
        if (!(IsPrivateIPv4(peerAddress) || (loopback && options_.allowLoopback))) {
            closesocket(connection);
            continue;
        }
        {
            std::lock_guard lock(mutex_);
            const auto same = std::count_if(connections_.begin(), connections_.end(),
                                            [&](const auto& item) { return item.second.address == peerAddress; });
            if (!running_ || connections_.size() >= kMaxConnections || static_cast<size_t>(same) >= kMaxConnectionsPerPeer) {
                closesocket(connection);
                continue;
            }
            connections_[connection] = {peerAddress, GetTickCount64() + options_.firstRequestMs};
        }
        // A stalled phone cannot hold a connection forever.
        const DWORD timeout = kHttpTimeoutMs;
        setsockopt(connection, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
        setsockopt(connection, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));
        BOOL noDelay = TRUE;
        setsockopt(connection, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof(noDelay));
        std::thread([this, connection, peerAddress] {
            Serve(connection, peerAddress);
            std::lock_guard lock(mutex_);
            connections_.erase(connection);
            closesocket(connection);
            idle_.notify_all();
        }).detach();
    }
}

void Server::Serve(SOCKET socket, uint32_t peer) {
    Connection connection(socket);
    if (!connection.Open(options_.tls)) return;
    std::string buffer;
    while (running_) {
        size_t headEnd;
        while ((headEnd = buffer.find("\r\n\r\n")) == std::string::npos) {
            if (buffer.size() > kMaxHeadBytes) return;
            char chunk[4096];
            const int received = connection.Read(chunk, sizeof(chunk));
            if (received <= 0) return;
            buffer.append(chunk, static_cast<size_t>(received));
        }
        const auto request = ParseRequestHead(std::string_view(buffer).substr(0, headEnd));
        if (!request) {
            connection.Error(400);
            return;
        }
        if (request->contentLength > kMaxBodyBytes) {
            connection.Error(413);
            return;
        }
        buffer.erase(0, headEnd + 4);
        const size_t bodyLength = static_cast<size_t>(request->contentLength);
        while (buffer.size() < bodyLength) {
            char chunk[4096];
            const int received = connection.Read(chunk, sizeof(chunk));
            if (received <= 0) return;
            buffer.append(chunk, static_cast<size_t>(received));
        }
        std::string body = buffer.substr(0, bodyLength);
        buffer.erase(0, bodyLength);
        // For the answer and, on the same connection, the next request.
        SetDeadline(socket, kHttpTimeoutMs);
        if (request->path == "/ws") {
            ServeWebSocket(connection, *request, peer);
            return;
        }
        if (!Handle(connection, *request, body, peer) || !request->keepAlive) return;
    }
}

bool Server::Handle(Connection& connection, const RequestHead& request, std::string& body, uint32_t peer) {
    if (request.path == "/api/in") {
        return request.method == "POST" ? HandlePost(connection, request, body, peer) : connection.Error(405);
    }
    if (request.method != "GET" || !body.empty()) return connection.Error(request.method != "GET" ? 405 : 400);

    // The home screen icon carries no token; it is only a picture.
    if (request.path == "/apple-touch-icon.png" || request.path == "/apple-touch-icon-precomposed.png" ||
        request.path == "/favicon.ico") {
        if (options_.touchIcon.empty()) return connection.Respond(404, "text/plain", "", request.keepAlive);
        return connection.Respond(200, "image/png", options_.touchIcon, request.keepAlive, "Cache-Control: max-age=86400\r\n");
    }
    if (request.path == "/") {
        // The page itself holds no secret: with an old link it opens all the
        // same and says so. Commands need the token.
        const std::string csp = std::string("Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; "
                                            "style-src 'unsafe-inline'; img-src 'self' data:; connect-src 'self' ") +
                                (connection.Secure() ? "wss://" : "ws://") + request.host +
                                "; form-action 'none'; frame-ancestors 'none'; base-uri 'none'\r\n";
        return connection.Respond(200, "text/html; charset=utf-8", PageHtml(), request.keepAlive, csp);
    }
    if (request.path == "/api/ping") {
        // Lets a page that cannot connect tell "link changed" from "PC away".
        const bool authorized = TokensEqual(QueryParam(request.query, "t").value_or(""), options_.token);
        return connection.Respond(authorized ? 204 : 403, "text/plain", "", request.keepAlive);
    }
    return connection.Error(404);
}

std::shared_ptr<Server::Batch> Server::TakeBatch(const std::string& deviceId, const RequestHead& request, bool& fresh) {
    fresh = true;
    auto batch = std::make_shared<Batch>();
    batch->at = GetTickCount64();
    const std::string page = QueryParam(request.query, "p").value_or("");
    const std::string text = QueryParam(request.query, "n").value_or("");
    if (!IsValidToken(page) || text.empty() || text.size() > 15 || text.find_first_not_of("0123456789") != std::string::npos) {
        return batch;
    }
    // The server that got it may have run it before it ended.
    if (QueryParam(request.query, "r").value_or("") != run_) return nullptr;
    batch->number = std::stoull(text);
    const std::string key = deviceId + page;
    if (const auto it = batches_.find(key); it != batches_.end()) {
        if (batch->number < it->second->number) return nullptr;
        if (batch->number == it->second->number) {
            fresh = false;
            return it->second;
        }
    }
    batches_[key] = batch;
    // One phone can't make Vara forget the posts of another. Keys start with
    // the phone's id, which has always the same length.
    const auto older = [](const auto& a, const auto& b) { return a.second->at < b.second->at; };
    const auto first = batches_.lower_bound(deviceId);
    auto last = first;
    size_t count = 0;
    for (; last != batches_.end() && last->first.starts_with(deviceId); ++last) ++count;
    if (count > kMaxBatchesPerPhone) batches_.erase(std::min_element(first, last, older));
    if (batches_.size() > kMaxBatches) batches_.erase(std::min_element(batches_.begin(), batches_.end(), older));
    return batch;
}

bool Server::HandlePost(Connection& connection, const RequestHead& request, const std::string& body, uint32_t peer) {
    const std::string deviceId = QueryParam(request.query, "d").value_or("");
    if (!TokensEqual(QueryParam(request.query, "t").value_or(""), options_.token) || !ValidDeviceId(deviceId)) {
        return connection.Error(403);
    }
    if (!ValidOrigin(request)) return connection.Error(403);

    std::shared_ptr<Client> client;
    std::shared_ptr<Batch> batch;
    bool added = false;
    bool fresh = false;
    {
        std::lock_guard lock(mutex_);
        for (const auto& existing : clients_) {
            if (!existing->webSocket && existing->info.deviceId == deviceId) client = existing;
        }
        if (!client) {
            client = AddClient(request, deviceId, peer, false);
            added = client != nullptr;
        }
        if (client) {
            client->lastSeen = GetTickCount64();
            client->quiet = false;
            client->outbox.clear();  // the answer below carries the state
            if (!body.empty() && client->info.approved) batch = TakeBatch(deviceId, request, fresh);
        }
    }
    // Answered without the lock: a slow phone must not hold up the others.
    if (!client) return connection.Error(503);
    if (added) Notify(client->info.approved ? ServerEvent::DevicesChanged : ServerEvent::ApprovalRequested);

    // One command per line.
    size_t start = 0;
    while (batch && fresh && start < body.size()) {
        size_t end = body.find('\n', start);
        if (end == std::string::npos) end = body.size();
        if (end > start) Receive(client, std::string_view(body).substr(start, end - start), batch);
        start = end + 1;
    }

    std::string state;
    bool denied;
    {
        std::unique_lock lock(mutex_);
        std::string done;
        if (batch) {
            if (fresh) --batch->unreported;
            reported_.notify_all();
            // The same answer for one that arrived again, maybe while the
            // first is still being typed.
            reported_.wait_for(lock, kReportWait, [&] { return batch->unreported == 0 || !running_; });
            for (const auto& [number, count] : batch->done) {
                done += (done.empty() ? "[" : ",[") + std::to_string(number) + "," + std::to_string(count) + "]";
            }
        }
        state = StateJson(*client);
        if (!done.empty()) state.insert(state.size() - 1, ",\"done\":[" + done + "]");
        denied = client->denied;
    }
    if (denied) RemoveClient(client);
    return connection.Respond(200, "application/json", state, request.keepAlive);
}

void Server::ServeWebSocket(Connection& connection, const RequestHead& request, uint32_t peer) {
    const std::string token = QueryParam(request.query, "t").value_or("");
    const std::string deviceId = QueryParam(request.query, "d").value_or("");
    if (!IsWebSocketUpgrade(request) || !TokensEqual(token, options_.token) || !ValidDeviceId(deviceId)) {
        connection.Error(IsWebSocketUpgrade(request) ? 403 : 400);
        return;
    }
    if (!ValidOrigin(request)) {
        connection.Error(403);
        return;
    }

    std::shared_ptr<Client> client;
    {
        std::lock_guard lock(mutex_);
        client = AddClient(request, deviceId, peer, true);
        if (client) client->outbox.push_back(StateJson(*client));
    }
    if (!client) {
        connection.Error(503);
        return;
    }
    Notify(client->info.approved ? ServerEvent::DevicesChanged : ServerEvent::ApprovalRequested);

    bool open = connection.Write(websocket::HandshakeResponse(request.webSocketKey));
    std::string incoming;
    std::vector<std::string> outgoing;
    while (open && running_) {
        bool closeAfterSending = false;
        bool waiting = false;
        {
            std::lock_guard lock(mutex_);
            outgoing.assign(client->outbox.begin(), client->outbox.end());
            client->outbox.clear();
            closeAfterSending = client->denied;
            waiting = client->unreported > 0;
            if (GetTickCount64() - client->lastSeen > kWebSocketSilenceMs) open = false;
            if (const auto it = connections_.find(connection.Socket()); it != connections_.end()) {
                it->second.deadline = GetTickCount64() + kHttpTimeoutMs;
            }
        }
        for (const std::string& message : outgoing) {
            if (!connection.Write(websocket::EncodeFrame(websocket::kText, message))) open = false;
        }
        if (closeAfterSending) {
            connection.Write(websocket::EncodeFrame(websocket::kClose, std::string("\x03\xE8", 2)));
            break;
        }
        if (!open || !connection.WaitReadable(waiting ? 5 : 100)) continue;

        char chunk[4096];
        const int received = connection.Read(chunk, sizeof(chunk));
        if (received <= 0) break;
        incoming.append(chunk, static_cast<size_t>(received));
        websocket::Frame frame;
        websocket::ParseResult result;
        while ((result = websocket::ParseClientFrame(incoming, frame, kMaxIncomingFrame)) == websocket::ParseResult::Complete) {
            if (frame.opcode == websocket::kClose) {
                connection.Write(websocket::EncodeFrame(websocket::kClose, frame.payload.substr(0, 2)));
                open = false;
                break;
            }
            if (frame.opcode == websocket::kText && frame.fin) Receive(client, frame.payload);
            if (frame.opcode == websocket::kPing) {
                {
                    std::lock_guard lock(mutex_);
                    client->lastSeen = GetTickCount64();
                    client->quiet = false;
                }
                if (!connection.Write(websocket::EncodeFrame(websocket::kPong, frame.payload))) open = false;
            }
        }
        if (result == websocket::ParseResult::Error) break;
    }
    RemoveClient(client);
}

}  // namespace vara
