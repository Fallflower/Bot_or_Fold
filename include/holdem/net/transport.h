#ifndef HOLDEM_NET_TRANSPORT_H
#define HOLDEM_NET_TRANSPORT_H

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace holdem::net {

// 字节流抽象。receive() 非阻塞：没有数据时返回 nullopt。
// 传输层不负责分帧；分帧由 FramedTransport 完成。
class ITransport {
public:
    virtual ~ITransport() = default;

    virtual bool send(std::string_view bytes) = 0;
    virtual std::optional<std::string> receive() = 0;
    virtual void close() = 0;
    virtual bool closed() const = 0;
};

// 双向内存传输，用于协议/帧层测试与本地回环。
// 两端共享同一份队列与关闭状态，避免交叉加锁。
class MemoryTransport final : public ITransport {
public:
    static std::pair<std::shared_ptr<MemoryTransport>,
                     std::shared_ptr<MemoryTransport>>
    createPair();

    bool send(std::string_view bytes) override;
    std::optional<std::string> receive() override;
    void close() override;
    bool closed() const override;

    std::size_t pending() const;

private:
    struct Shared;

    MemoryTransport(std::shared_ptr<Shared> shared, int index);

    std::shared_ptr<Shared> shared_;
    int index_;
};

} // namespace holdem::net

#endif
