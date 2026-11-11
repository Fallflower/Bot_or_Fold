#ifndef HOLDEM_NET_TCP_H
#define HOLDEM_NET_TCP_H

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace holdem::net {

class TcpListener;

// 阻塞式 TCP 套接字。读写由调用方放在独立线程中执行。
class TcpSocket {
public:
    TcpSocket() = default;
    ~TcpSocket();

    TcpSocket(TcpSocket&& other) noexcept;
    TcpSocket& operator=(TcpSocket&& other) noexcept;
    TcpSocket(const TcpSocket&) = delete;
    TcpSocket& operator=(const TcpSocket&) = delete;

    static std::optional<TcpSocket> connect(
        const std::string& host, std::uint16_t port,
        std::string* error = nullptr);

    bool valid() const;
    void close();
    void shutdown();

    bool sendAll(std::string_view data);
    // >0 读取字节数；0 对端关闭；<0 错误。
    std::ptrdiff_t receiveSome(char* buffer, std::size_t size);
    bool setReceiveTimeout(std::chrono::milliseconds timeout);

private:
    friend class TcpListener;

#if defined(_WIN32)
    using Native = std::uintptr_t;
    static constexpr Native kInvalidNative = ~Native(0);
#else
    using Native = int;
    static constexpr Native kInvalidNative = -1;
#endif

    explicit TcpSocket(Native socket) : socket_(socket) {}

    Native socket_ = kInvalidNative;
};

class TcpListener {
public:
    TcpListener() = default;
    ~TcpListener();

    TcpListener(TcpListener&& other) noexcept;
    TcpListener& operator=(TcpListener&& other) noexcept;
    TcpListener(const TcpListener&) = delete;
    TcpListener& operator=(const TcpListener&) = delete;

    // address 为空或 "0.0.0.0" 时监听所有 IPv4 地址。
    static std::optional<TcpListener> bindAndListen(
        const std::string& address, std::uint16_t port,
        std::string* error = nullptr);

    std::optional<TcpSocket> accept(std::string* error = nullptr);
    std::uint16_t port() const;
    bool valid() const;
    void close();

private:
#if defined(_WIN32)
    using Native = std::uintptr_t;
    static constexpr Native kInvalidNative = ~Native(0);
#else
    using Native = int;
    static constexpr Native kInvalidNative = -1;
#endif

    explicit TcpListener(Native socket, std::uint16_t port)
        : socket_(socket), port_(port) {}

    Native socket_ = kInvalidNative;
    std::uint16_t port_ = 0;
};

} // namespace holdem::net

#endif
