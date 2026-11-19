#include "holdem/net/tcp.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstring>
#include <limits>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace holdem::net {

namespace {

#if defined(_WIN32)
using SocketLength = int;
#else
using SocketLength = socklen_t;
#endif

#if defined(MSG_NOSIGNAL)
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif

#if defined(_WIN32)
void ensureWinsock() {
    static const bool initialized = [] {
        WSADATA data{};
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    (void)initialized;
}

std::string socketErrorMessage() {
    const int code = WSAGetLastError();
    char* buffer = nullptr;
    const DWORD length = FormatMessageA(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM
            | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, static_cast<DWORD>(code), 0,
        reinterpret_cast<char*>(&buffer), 0, nullptr);
    std::string message = length > 0 && buffer != nullptr
        ? std::string(buffer, length)
        : "winsock error " + std::to_string(code);
    if (buffer != nullptr) LocalFree(buffer);
    return message;
}

bool wouldInterrupt() {
    return WSAGetLastError() == WSAEINTR;
}
#else
std::string socketErrorMessage() {
    return std::string(std::strerror(errno));
}

bool wouldInterrupt() {
    return errno == EINTR;
}
#endif

void configureSocket(std::uintptr_t socket) {
#if defined(SO_NOSIGPIPE)
    int enabled = 1;
    setsockopt(static_cast<int>(socket), SOL_SOCKET, SO_NOSIGPIPE,
               &enabled, sizeof(enabled));
#else
    (void)socket;
#endif
}

std::uint16_t socketPort(std::uintptr_t socket) {
    sockaddr_storage address{};
    SocketLength length = sizeof(address);
#if defined(_WIN32)
    if (getsockname(static_cast<SOCKET>(socket),
                    reinterpret_cast<sockaddr*>(&address), &length) != 0) {
#else
    if (getsockname(static_cast<int>(socket),
                    reinterpret_cast<sockaddr*>(&address), &length) != 0) {
#endif
        return 0;
    }
    if (address.ss_family == AF_INET) {
        return ntohs(reinterpret_cast<sockaddr_in*>(&address)->sin_port);
    }
    if (address.ss_family == AF_INET6) {
        return ntohs(reinterpret_cast<sockaddr_in6*>(&address)->sin6_port);
    }
    return 0;
}

} // namespace

TcpSocket::~TcpSocket() {
    close();
}

TcpSocket::TcpSocket(TcpSocket&& other) noexcept : socket_(other.socket_) {
    other.socket_ = kInvalidNative;
}

TcpSocket& TcpSocket::operator=(TcpSocket&& other) noexcept {
    if (this != &other) {
        close();
        socket_ = other.socket_;
        other.socket_ = kInvalidNative;
    }
    return *this;
}

std::optional<TcpSocket> TcpSocket::connect(const std::string& host,
                                            std::uint16_t port,
                                            std::string* error) {
#if defined(_WIN32)
    ensureWinsock();
#endif
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    const std::string portText = std::to_string(port);

    addrinfo* results = nullptr;
    const int status = getaddrinfo(host.c_str(), portText.c_str(), &hints,
                                   &results);
    if (status != 0 || results == nullptr) {
        if (error != nullptr) {
            *error = "failed to resolve host";
        }
        return std::nullopt;
    }

    Native connected = kInvalidNative;
    for (addrinfo* entry = results; entry != nullptr; entry = entry->ai_next) {
#if defined(_WIN32)
        Native socket = ::socket(entry->ai_family, entry->ai_socktype,
                                 entry->ai_protocol);
        if (socket == INVALID_SOCKET) continue;
        if (::connect(socket, entry->ai_addr,
                      static_cast<int>(entry->ai_addrlen)) == 0) {
            connected = socket;
        } else {
            closesocket(socket);
        }
#else
        Native socket = ::socket(entry->ai_family, entry->ai_socktype,
                                 entry->ai_protocol);
        if (socket < 0) continue;
        if (::connect(socket, entry->ai_addr, entry->ai_addrlen) == 0) {
            connected = socket;
        } else {
            ::close(socket);
        }
#endif
        if (connected != kInvalidNative) break;
    }
    freeaddrinfo(results);

    if (connected == kInvalidNative) {
        if (error != nullptr) {
            *error = socketErrorMessage();
        }
        return std::nullopt;
    }
    configureSocket(static_cast<std::uintptr_t>(connected));
    return TcpSocket(connected);
}

bool TcpSocket::valid() const {
    return socket_ != kInvalidNative;
}

void TcpSocket::close() {
    if (socket_ == kInvalidNative) return;
#if defined(_WIN32)
    closesocket(static_cast<SOCKET>(socket_));
#else
    ::close(socket_);
#endif
    socket_ = kInvalidNative;
}

void TcpSocket::shutdown() {
    if (socket_ == kInvalidNative) return;
#if defined(_WIN32)
    ::shutdown(static_cast<SOCKET>(socket_), SD_BOTH);
#else
    ::shutdown(socket_, SHUT_RDWR);
#endif
}

bool TcpSocket::sendAll(std::string_view data) {
    if (socket_ == kInvalidNative) return false;
    std::size_t sent = 0;
    while (sent < data.size()) {
        const std::size_t remaining = data.size() - sent;
#if defined(_WIN32)
        const int chunk = static_cast<int>(
            std::min<std::size_t>(remaining, INT_MAX));
        const int written = ::send(static_cast<SOCKET>(socket_),
                                   data.data() + sent, chunk, 0);
        if (written == SOCKET_ERROR) {
            if (wouldInterrupt()) continue;
            return false;
        }
#else
        const ssize_t written =
            ::send(socket_, data.data() + sent, remaining, kSendFlags);
        if (written < 0) {
            if (wouldInterrupt()) continue;
            return false;
        }
#endif
        if (written == 0) return false;
        sent += static_cast<std::size_t>(written);
    }
    return true;
}

std::ptrdiff_t TcpSocket::receiveSome(char* buffer, std::size_t size) {
    if (socket_ == kInvalidNative || size == 0) return -1;
#if defined(_WIN32)
    const int chunk =
        static_cast<int>(std::min<std::size_t>(size, INT_MAX));
    const int received = ::recv(static_cast<SOCKET>(socket_), buffer, chunk, 0);
    if (received == SOCKET_ERROR) {
        if (wouldInterrupt()) return -2;
        return -1;
    }
    return received;
#else
    const ssize_t received = ::recv(socket_, buffer, size, 0);
    if (received < 0) {
        if (wouldInterrupt()) return -2;
        return -1;
    }
    return received;
#endif
}

bool TcpSocket::setReceiveTimeout(std::chrono::milliseconds timeout) {
    if (socket_ == kInvalidNative) return false;
#if defined(_WIN32)
    const DWORD value = static_cast<DWORD>(timeout.count());
    return setsockopt(static_cast<SOCKET>(socket_), SOL_SOCKET, SO_RCVTIMEO,
                      reinterpret_cast<const char*>(&value),
                      sizeof(value)) == 0;
#else
    timeval value{};
    value.tv_sec = static_cast<time_t>(timeout.count() / 1000);
    value.tv_usec =
        static_cast<suseconds_t>((timeout.count() % 1000) * 1000);
    return setsockopt(socket_, SOL_SOCKET, SO_RCVTIMEO, &value,
                      sizeof(value)) == 0;
#endif
}

TcpListener::~TcpListener() {
    close();
}

TcpListener::TcpListener(TcpListener&& other) noexcept
    : socket_(other.socket_), port_(other.port_) {
    other.socket_ = kInvalidNative;
    other.port_ = 0;
}

TcpListener& TcpListener::operator=(TcpListener&& other) noexcept {
    if (this != &other) {
        close();
        socket_ = other.socket_;
        port_ = other.port_;
        other.socket_ = kInvalidNative;
        other.port_ = 0;
    }
    return *this;
}

std::optional<TcpListener> TcpListener::bindAndListen(
    const std::string& address, std::uint16_t port, std::string* error) {
#if defined(_WIN32)
    ensureWinsock();
#endif
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    const std::string portText = std::to_string(port);
    const bool wildcard = address.empty() || address == "0.0.0.0"
        || address == "*";
    const char* node = wildcard ? nullptr : address.c_str();

    addrinfo* results = nullptr;
    const int status = getaddrinfo(node, portText.c_str(), &hints, &results);
    if (status != 0 || results == nullptr) {
        if (error != nullptr) {
            *error = "failed to resolve bind address";
        }
        return std::nullopt;
    }

    Native listening = kInvalidNative;
    std::uint16_t actualPort = 0;
    std::string lastError = "no usable address";
    for (addrinfo* entry = results; entry != nullptr; entry = entry->ai_next) {
#if defined(_WIN32)
        Native socket = ::socket(entry->ai_family, entry->ai_socktype,
                                 entry->ai_protocol);
        if (socket == INVALID_SOCKET) {
            lastError = socketErrorMessage();
            continue;
        }
        int enabled = 1;
        setsockopt(socket, SOL_SOCKET, SO_REUSEADDR,
                   reinterpret_cast<const char*>(&enabled), sizeof(enabled));
        if (::bind(socket, entry->ai_addr,
                   static_cast<int>(entry->ai_addrlen)) != 0) {
            lastError = socketErrorMessage();
            closesocket(socket);
            continue;
        }
        if (::listen(socket, SOMAXCONN) != 0) {
            lastError = socketErrorMessage();
            closesocket(socket);
            continue;
        }
#else
        Native socket = ::socket(entry->ai_family, entry->ai_socktype,
                                 entry->ai_protocol);
        if (socket < 0) {
            lastError = socketErrorMessage();
            continue;
        }
        int enabled = 1;
        setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, &enabled,
                   sizeof(enabled));
        if (::bind(socket, entry->ai_addr, entry->ai_addrlen) != 0) {
            lastError = socketErrorMessage();
            ::close(socket);
            continue;
        }
        if (::listen(socket, SOMAXCONN) != 0) {
            lastError = socketErrorMessage();
            ::close(socket);
            continue;
        }
        if (socket >= FD_SETSIZE) {
            lastError = "listener fd exceeds FD_SETSIZE";
            ::close(socket);
            continue;
        }
#endif
        configureSocket(static_cast<std::uintptr_t>(socket));
        actualPort = socketPort(static_cast<std::uintptr_t>(socket));
        listening = socket;
        break;
    }
    freeaddrinfo(results);

    if (listening == kInvalidNative) {
        if (error != nullptr) *error = lastError;
        return std::nullopt;
    }
    return TcpListener(listening, actualPort);
}

std::optional<TcpSocket> TcpListener::accept(std::string* error) {
    if (socket_ == kInvalidNative) {
        if (error != nullptr) *error = "listener is closed";
        return std::nullopt;
    }

    // 带超时的 select，避免服务器关闭时 accept 永久阻塞。
    fd_set readSet;
    FD_ZERO(&readSet);
    timeval timeout{};
    timeout.tv_sec = 0;
    timeout.tv_usec = 200000;
#if defined(_WIN32)
    FD_SET(static_cast<SOCKET>(socket_), &readSet);
    const int ready =
        ::select(0, &readSet, nullptr, nullptr, &timeout);
#else
    FD_SET(socket_, &readSet);
    const int ready =
        ::select(socket_ + 1, &readSet, nullptr, nullptr, &timeout);
#endif
    if (ready == 0) {
        if (error != nullptr) *error = "accept timeout";
        return std::nullopt;
    }
    if (ready < 0) {
        if (error != nullptr) *error = socketErrorMessage();
        return std::nullopt;
    }

    sockaddr_storage address{};
    SocketLength length = sizeof(address);
#if defined(_WIN32)
    Native accepted = ::accept(
        static_cast<SOCKET>(socket_),
        reinterpret_cast<sockaddr*>(&address), &length);
    if (accepted == INVALID_SOCKET) {
        if (error != nullptr) *error = socketErrorMessage();
        return std::nullopt;
    }
#else
    Native accepted = ::accept(
        socket_, reinterpret_cast<sockaddr*>(&address), &length);
    if (accepted < 0) {
        if (error != nullptr) *error = socketErrorMessage();
        return std::nullopt;
    }
#endif
    configureSocket(static_cast<std::uintptr_t>(accepted));
    return TcpSocket(accepted);
}

std::uint16_t TcpListener::port() const {
    return port_;
}

bool TcpListener::valid() const {
    return socket_ != kInvalidNative;
}

void TcpListener::close() {
    if (socket_ == kInvalidNative) return;
#if defined(_WIN32)
    closesocket(static_cast<SOCKET>(socket_));
#else
    ::close(socket_);
#endif
    socket_ = kInvalidNative;
    port_ = 0;
}

} // namespace holdem::net
