#pragma once

// HTTPS for the phone's page. Browsers only let a page read the phone's
// motion sensors over a secure connection, so Vara serves its page with TLS
// (Windows' own Schannel) and a certificate it makes for itself, once: the
// key stays in the user's key store, the certificate in Vara's data folder.
// It is not signed by anyone the phone trusts, so the browser asks once
// whether to continue.

#include <winsock2.h>
#include <windows.h>
#define SECURITY_WIN32
#include <security.h>
#include <schannel.h>
#include <wincrypt.h>

#include <filesystem>
#include <string>

namespace vara {

inline constexpr wchar_t kTlsKeyName[] = L"Vara Phone Remote TLS";

// The server's certificate and its credentials for Schannel.
class TlsCertificate {
public:
    TlsCertificate() = default;
    ~TlsCertificate() { Reset(); }
    TlsCertificate(const TlsCertificate&) = delete;
    TlsCertificate& operator=(const TlsCertificate&) = delete;

    // Loads the certificate from `certFile` with the key `keyName`, or makes
    // new ones when they are missing, expire within a month or don't work.
    // `hostName` ("vara-pc.local") goes into a new certificate's names.
    bool Load(const std::filesystem::path& certFile, const wchar_t* keyName, const std::string& hostName);
    void Reset();

    bool IsLoaded() const { return hasCredentials_; }
    CredHandle* Credentials() { return hasCredentials_ ? &credentials_ : nullptr; }

    // Removes the key from the user's key store (uninstall).
    static void DeleteKey(const wchar_t* keyName);

private:
    bool Create(const std::filesystem::path& certFile, const wchar_t* keyName, const std::string& hostName);
    bool Acquire();

    PCCERT_CONTEXT certificate_ = nullptr;
    CredHandle credentials_{};
    bool hasCredentials_ = false;
};

// One TLS connection on a connected socket, server side. Not thread-safe:
// one thread reads and writes.
class TlsStream {
public:
    explicit TlsStream(SOCKET socket) : socket_(socket) {}
    ~TlsStream();
    TlsStream(const TlsStream&) = delete;
    TlsStream& operator=(const TlsStream&) = delete;

    bool Handshake(CredHandle* credentials);
    // Decrypted bytes; 0 when the peer closed, -1 on errors.
    int Read(char* buffer, int size);
    bool Write(const char* data, size_t size);
    bool Write(std::string_view data) { return Write(data.data(), data.size()); }
    // True when Read will not block: data is buffered, or the socket has
    // some within `timeoutMs`.
    bool WaitReadable(int timeoutMs);

private:
    // 1 got bytes, 0 the peer closed, -1 error.
    int ReceiveMore();
    // Decrypts every whole record already received. False on errors.
    bool DecryptBuffered();
    bool closed_ = false;

    SOCKET socket_;
    CtxtHandle context_{};
    bool hasContext_ = false;
    SecPkgContext_StreamSizes sizes_{};
    std::string encrypted_;  // received, not yet decrypted
    std::string plain_;      // decrypted, not yet read
};

}  // namespace vara
