#include "core/tls.h"

#include "core/text.h"

#include <bcrypt.h>
#include <ncrypt.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <vector>

namespace vara {

namespace {

// Apple's limit for server certificates; shorter is fine for browsers too.
constexpr ULONGLONG kValidDays = 800;
constexpr ULONGLONG kRenewDays = 30;
constexpr ULONGLONG kDay = 24ULL * 60 * 60 * 10'000'000;  // in FILETIME units
constexpr size_t kMaxHandshakeBytes = 64 * 1024;

ULONGLONG ToTicks(const FILETIME& time) { return (static_cast<ULONGLONG>(time.dwHighDateTime) << 32) | time.dwLowDateTime; }

SYSTEMTIME FromTicks(ULONGLONG ticks) {
    FILETIME time{static_cast<DWORD>(ticks), static_cast<DWORD>(ticks >> 32)};
    SYSTEMTIME system{};
    FileTimeToSystemTime(&time, &system);
    return system;
}

ULONGLONG Now() {
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    return ToTicks(now);
}

std::vector<BYTE> ReadFileBytes(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return {};
    std::vector<BYTE> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return bytes.size() > 64 * 1024 ? std::vector<BYTE>{} : bytes;
}

bool WriteFileBytes(const std::filesystem::path& path, const BYTE* data, size_t size) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    const std::filesystem::path temporary = path.wstring() + L".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file) return false;
        file.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
        file.close();  // the last bytes are written here: check after it
        if (!file) {
            std::filesystem::remove(temporary, error);
            return false;
        }
    }
    return MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
}

std::vector<BYTE> EncodeObject(LPCSTR type, const void* value) {
    DWORD size = 0;
    if (!CryptEncodeObjectEx(X509_ASN_ENCODING, type, value, 0, nullptr, nullptr, &size)) return {};
    std::vector<BYTE> encoded(size);
    if (!CryptEncodeObjectEx(X509_ASN_ENCODING, type, value, 0, nullptr, encoded.data(), &size)) return {};
    encoded.resize(size);
    return encoded;
}

// The key's public half, in the same form for a key and a certificate.
std::vector<BYTE> KeyPublicBlob(NCRYPT_KEY_HANDLE key) {
    DWORD size = 0;
    if (NCryptExportKey(key, 0, BCRYPT_RSAPUBLIC_BLOB, nullptr, nullptr, 0, &size, 0) != ERROR_SUCCESS) return {};
    std::vector<BYTE> blob(size);
    if (NCryptExportKey(key, 0, BCRYPT_RSAPUBLIC_BLOB, nullptr, blob.data(), size, &size, 0) != ERROR_SUCCESS) return {};
    blob.resize(size);
    return blob;
}

std::vector<BYTE> CertificatePublicBlob(PCCERT_CONTEXT certificate) {
    BCRYPT_KEY_HANDLE key = nullptr;
    if (!CryptImportPublicKeyInfoEx2(X509_ASN_ENCODING, &certificate->pCertInfo->SubjectPublicKeyInfo, 0, nullptr, &key)) return {};
    std::vector<BYTE> blob;
    ULONG size = 0;
    if (BCryptExportKey(key, nullptr, BCRYPT_RSAPUBLIC_BLOB, nullptr, 0, &size, 0) == 0) {
        blob.resize(size);
        if (BCryptExportKey(key, nullptr, BCRYPT_RSAPUBLIC_BLOB, blob.data(), size, &size, 0) == 0) {
            blob.resize(size);
        } else {
            blob.clear();
        }
    }
    BCryptDestroyKey(key);
    return blob;
}

bool SendAll(SOCKET socket, const char* data, size_t size) {
    while (size > 0) {
        const int sent = send(socket, data, static_cast<int>(std::min<size_t>(size, 1 << 20)), 0);
        if (sent <= 0) return false;
        data += sent;
        size -= static_cast<size_t>(sent);
    }
    return true;
}

}  // namespace

// --- Certificate -------------------------------------------------------------------

bool TlsCertificate::Load(const std::filesystem::path& certFile, const wchar_t* keyName, const std::string& hostName) {
    Reset();
    const std::vector<BYTE> bytes = ReadFileBytes(certFile);
    if (!bytes.empty()) {
        certificate_ = CertCreateCertificateContext(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, bytes.data(),
                                                    static_cast<DWORD>(bytes.size()));
    }
    bool usable = certificate_ && ToTicks(certificate_->pCertInfo->NotAfter) > Now() + kRenewDays * kDay;
    if (usable) {
        // The key must still be there, and be the certificate's.
        NCRYPT_PROV_HANDLE provider = 0;
        NCRYPT_KEY_HANDLE key = 0;
        usable = NCryptOpenStorageProvider(&provider, MS_KEY_STORAGE_PROVIDER, 0) == ERROR_SUCCESS &&
                 NCryptOpenKey(provider, &key, keyName, 0, 0) == ERROR_SUCCESS;
        if (usable) {
            const auto keyBlob = KeyPublicBlob(key);
            usable = !keyBlob.empty() && keyBlob == CertificatePublicBlob(certificate_);
        }
        if (key) NCryptFreeObject(key);
        if (provider) NCryptFreeObject(provider);
    }
    if (usable) {
        CRYPT_KEY_PROV_INFO provider{const_cast<LPWSTR>(keyName), const_cast<LPWSTR>(MS_KEY_STORAGE_PROVIDER), 0, 0, 0, nullptr, 0};
        usable = CertSetCertificateContextProperty(certificate_, CERT_KEY_PROV_INFO_PROP_ID, 0, &provider) && Acquire();
    }
    if (usable) return true;
    Reset();
    return Create(certFile, keyName, hostName) && Acquire();
}

bool TlsCertificate::Create(const std::filesystem::path& certFile, const wchar_t* keyName, const std::string& hostName) {
    NCRYPT_PROV_HANDLE provider = 0;
    if (NCryptOpenStorageProvider(&provider, MS_KEY_STORAGE_PROVIDER, 0) != ERROR_SUCCESS) return false;
    NCRYPT_KEY_HANDLE key = 0;
    bool ok = NCryptCreatePersistedKey(provider, &key, BCRYPT_RSA_ALGORITHM, keyName, 0, NCRYPT_OVERWRITE_KEY_FLAG) == ERROR_SUCCESS;
    if (ok) {
        DWORD length = 2048;
        DWORD usage = NCRYPT_ALLOW_ALL_USAGES;
        ok = NCryptSetProperty(key, NCRYPT_LENGTH_PROPERTY, reinterpret_cast<PBYTE>(&length), sizeof(length), 0) == ERROR_SUCCESS &&
             NCryptSetProperty(key, NCRYPT_KEY_USAGE_PROPERTY, reinterpret_cast<PBYTE>(&usage), sizeof(usage), 0) == ERROR_SUCCESS &&
             NCryptFinalizeKey(key, 0) == ERROR_SUCCESS;
    }

    // Subject, names and purpose.
    std::vector<BYTE> subject;
    if (ok) {
        const wchar_t* name = L"CN=Vara Phone Remote, O=VitomDev";
        DWORD size = 0;
        ok = CertStrToNameW(X509_ASN_ENCODING, name, CERT_X500_NAME_STR, nullptr, nullptr, &size, nullptr) != FALSE;
        subject.resize(size);
        ok = ok && CertStrToNameW(X509_ASN_ENCODING, name, CERT_X500_NAME_STR, nullptr, subject.data(), &size, nullptr) != FALSE;
    }
    std::wstring host = FromUtf8(hostName);
    std::wstring localhost = L"localhost";
    std::vector<CERT_ALT_NAME_ENTRY> names;
    for (std::wstring* dnsName : {&host, &localhost}) {
        if (dnsName->empty()) continue;
        CERT_ALT_NAME_ENTRY entry{};
        entry.dwAltNameChoice = CERT_ALT_NAME_DNS_NAME;
        entry.pwszDNSName = dnsName->data();
        names.push_back(entry);
    }
    CERT_ALT_NAME_INFO altNames{static_cast<DWORD>(names.size()), names.data()};
    std::vector<BYTE> altNamesEncoded = ok ? EncodeObject(X509_ALTERNATE_NAME, &altNames) : std::vector<BYTE>{};
    LPSTR serverAuth = const_cast<LPSTR>(szOID_PKIX_KP_SERVER_AUTH);
    CERT_ENHKEY_USAGE purposes{1, &serverAuth};
    std::vector<BYTE> purposesEncoded = ok ? EncodeObject(X509_ENHANCED_KEY_USAGE, &purposes) : std::vector<BYTE>{};
    ok = ok && !altNamesEncoded.empty() && !purposesEncoded.empty();

    if (ok) {
        CERT_EXTENSION extensions[] = {
            {const_cast<LPSTR>(szOID_SUBJECT_ALT_NAME2), FALSE, {static_cast<DWORD>(altNamesEncoded.size()), altNamesEncoded.data()}},
            {const_cast<LPSTR>(szOID_ENHANCED_KEY_USAGE), FALSE, {static_cast<DWORD>(purposesEncoded.size()), purposesEncoded.data()}},
        };
        CERT_EXTENSIONS extensionList{static_cast<DWORD>(std::size(extensions)), extensions};
        CERT_NAME_BLOB subjectBlob{static_cast<DWORD>(subject.size()), subject.data()};
        CRYPT_KEY_PROV_INFO keyInfo{const_cast<LPWSTR>(keyName), const_cast<LPWSTR>(MS_KEY_STORAGE_PROVIDER), 0, 0, 0, nullptr, 0};
        CRYPT_ALGORITHM_IDENTIFIER signature{const_cast<LPSTR>(szOID_RSA_SHA256RSA), {0, nullptr}};
        // A day early, for phones whose clock runs behind.
        const ULONGLONG now = Now();
        SYSTEMTIME start = FromTicks(now - kDay);
        SYSTEMTIME end = FromTicks(now + kValidDays * kDay);
        certificate_ = CertCreateSelfSignCertificate(key, &subjectBlob, 0, &keyInfo, &signature, &start, &end, &extensionList);
        ok = certificate_ != nullptr;
    }
    if (key) NCryptFreeObject(key);
    NCryptFreeObject(provider);
    if (!ok) {
        Reset();
        return false;
    }
    // Saving can fail (a read-only folder); this run still works.
    WriteFileBytes(certFile, certificate_->pbCertEncoded, certificate_->cbCertEncoded);
    return true;
}

bool TlsCertificate::Acquire() {
    if (!certificate_) return false;
    SCHANNEL_CRED credentials{};
    credentials.dwVersion = SCHANNEL_CRED_VERSION;
    credentials.cCreds = 1;
    credentials.paCred = &certificate_;
    credentials.dwFlags = SCH_USE_STRONG_CRYPTO;
    TimeStamp expiry;
    if (AcquireCredentialsHandleW(nullptr, const_cast<LPWSTR>(UNISP_NAME_W), SECPKG_CRED_INBOUND, nullptr, &credentials, nullptr,
                                  nullptr, &credentials_, &expiry) != SEC_E_OK) {
        return false;
    }
    hasCredentials_ = true;
    return true;
}

void TlsCertificate::Reset() {
    if (hasCredentials_) FreeCredentialsHandle(&credentials_);
    hasCredentials_ = false;
    if (certificate_) CertFreeCertificateContext(certificate_);
    certificate_ = nullptr;
}

void TlsCertificate::DeleteKey(const wchar_t* keyName) {
    NCRYPT_PROV_HANDLE provider = 0;
    if (NCryptOpenStorageProvider(&provider, MS_KEY_STORAGE_PROVIDER, 0) != ERROR_SUCCESS) return;
    NCRYPT_KEY_HANDLE key = 0;
    // NCryptDeleteKey frees the handle when it succeeds.
    if (NCryptOpenKey(provider, &key, keyName, 0, 0) == ERROR_SUCCESS && NCryptDeleteKey(key, 0) != ERROR_SUCCESS) {
        NCryptFreeObject(key);
    }
    NCryptFreeObject(provider);
}

// --- Connection ----------------------------------------------------------------------

TlsStream::~TlsStream() {
    if (hasContext_) DeleteSecurityContext(&context_);
}

int TlsStream::ReceiveMore() {
    char chunk[16 * 1024];
    const int received = recv(socket_, chunk, sizeof(chunk), 0);
    if (received <= 0) return received == 0 ? 0 : -1;
    encrypted_.append(chunk, static_cast<size_t>(received));
    return 1;
}

bool TlsStream::Handshake(CredHandle* credentials) {
    if (!credentials) return false;
    bool needMore = true;
    for (int round = 0; round < 32; ++round) {
        if (needMore) {
            if (encrypted_.size() > kMaxHandshakeBytes || ReceiveMore() <= 0) return false;
        }
        SecBuffer input[2]{{static_cast<ULONG>(encrypted_.size()), SECBUFFER_TOKEN, encrypted_.data()}, {0, SECBUFFER_EMPTY, nullptr}};
        SecBufferDesc inputDesc{SECBUFFER_VERSION, 2, input};
        SecBuffer output[2]{{0, SECBUFFER_TOKEN, nullptr}, {0, SECBUFFER_ALERT, nullptr}};
        SecBufferDesc outputDesc{SECBUFFER_VERSION, 2, output};
        ULONG attributes = 0;
        constexpr ULONG kFlags = ASC_REQ_SEQUENCE_DETECT | ASC_REQ_REPLAY_DETECT | ASC_REQ_CONFIDENTIALITY |
                                 ASC_REQ_EXTENDED_ERROR | ASC_REQ_ALLOCATE_MEMORY | ASC_REQ_STREAM;
        const SECURITY_STATUS status = AcceptSecurityContext(credentials, hasContext_ ? &context_ : nullptr, &inputDesc, kFlags, 0,
                                                             &context_, &outputDesc, &attributes, nullptr);
        if (status == SEC_E_INCOMPLETE_MESSAGE) {
            needMore = true;
            continue;
        }
        if (status == SEC_E_OK || status == SEC_I_CONTINUE_NEEDED) hasContext_ = true;
        bool sent = true;
        for (SecBuffer& buffer : output) {
            if (buffer.pvBuffer) {
                // A failure may still produce an alert for the browser.
                if (buffer.cbBuffer > 0 && buffer.BufferType == SECBUFFER_TOKEN) {
                    sent = SendAll(socket_, static_cast<const char*>(buffer.pvBuffer), buffer.cbBuffer) && sent;
                }
                FreeContextBuffer(buffer.pvBuffer);
            }
        }
        if (status != SEC_E_OK && status != SEC_I_CONTINUE_NEEDED) return false;
        if (!sent) return false;
        // Bytes past this handshake message belong to the next one (or to
        // the first record of data).
        if (input[1].BufferType == SECBUFFER_EXTRA && input[1].cbBuffer > 0 && input[1].cbBuffer <= encrypted_.size()) {
            encrypted_.erase(0, encrypted_.size() - input[1].cbBuffer);
        } else {
            encrypted_.clear();
        }
        if (status == SEC_E_OK) {
            return QueryContextAttributesW(&context_, SECPKG_ATTR_STREAM_SIZES, &sizes_) == SEC_E_OK;
        }
        needMore = encrypted_.empty();
    }
    return false;
}

bool TlsStream::DecryptBuffered() {
    while (!encrypted_.empty() && !closed_) {
        SecBuffer buffers[4]{{static_cast<ULONG>(encrypted_.size()), SECBUFFER_DATA, encrypted_.data()},
                             {0, SECBUFFER_EMPTY, nullptr},
                             {0, SECBUFFER_EMPTY, nullptr},
                             {0, SECBUFFER_EMPTY, nullptr}};
        SecBufferDesc desc{SECBUFFER_VERSION, 4, buffers};
        const SECURITY_STATUS status = DecryptMessage(&context_, &desc, 0, nullptr);
        if (status == SEC_E_INCOMPLETE_MESSAGE) return true;
        if (status == SEC_I_CONTEXT_EXPIRED) {
            closed_ = true;  // the browser's close_notify
            encrypted_.clear();
            return true;
        }
        if (status != SEC_E_OK) return false;
        std::string extra;
        for (const SecBuffer& buffer : buffers) {
            if (buffer.BufferType == SECBUFFER_DATA && buffer.cbBuffer > 0) {
                plain_.append(static_cast<const char*>(buffer.pvBuffer), buffer.cbBuffer);
            } else if (buffer.BufferType == SECBUFFER_EXTRA && buffer.cbBuffer > 0) {
                extra.assign(static_cast<const char*>(buffer.pvBuffer), buffer.cbBuffer);
            }
        }
        encrypted_ = std::move(extra);
    }
    return true;
}

int TlsStream::Read(char* buffer, int size) {
    while (plain_.empty()) {
        if (!DecryptBuffered()) return -1;
        if (!plain_.empty()) break;
        if (closed_) return 0;
        if (encrypted_.size() > 64 * 1024) return -1;
        const int received = ReceiveMore();
        if (received <= 0) return received;
    }
    const size_t count = std::min(static_cast<size_t>(size), plain_.size());
    memcpy(buffer, plain_.data(), count);
    plain_.erase(0, count);
    return static_cast<int>(count);
}

bool TlsStream::WaitReadable(int timeoutMs) {
    if (!DecryptBuffered()) return true;  // let Read report the error
    if (!plain_.empty() || closed_) return true;
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(socket_, &readable);
    timeval timeout{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    return select(0, &readable, nullptr, nullptr, &timeout) != 0;
}

bool TlsStream::Write(const char* data, size_t size) {
    if (!hasContext_ || sizes_.cbMaximumMessage == 0) return false;
    std::string record;
    while (size > 0) {
        const size_t chunk = std::min<size_t>(size, sizes_.cbMaximumMessage);
        record.assign(sizes_.cbHeader + chunk + sizes_.cbTrailer, '\0');
        memcpy(record.data() + sizes_.cbHeader, data, chunk);
        SecBuffer buffers[4]{{sizes_.cbHeader, SECBUFFER_STREAM_HEADER, record.data()},
                             {static_cast<ULONG>(chunk), SECBUFFER_DATA, record.data() + sizes_.cbHeader},
                             {sizes_.cbTrailer, SECBUFFER_STREAM_TRAILER, record.data() + sizes_.cbHeader + chunk},
                             {0, SECBUFFER_EMPTY, nullptr}};
        SecBufferDesc desc{SECBUFFER_VERSION, 4, buffers};
        if (EncryptMessage(&context_, 0, &desc, 0) != SEC_E_OK) return false;
        if (!SendAll(socket_, record.data(), buffers[0].cbBuffer + buffers[1].cbBuffer + buffers[2].cbBuffer)) return false;
        data += chunk;
        size -= chunk;
    }
    return true;
}

}  // namespace vara
