#include "holdem/net/transport.h"

#include <deque>
#include <mutex>

namespace holdem::net {

struct MemoryTransport::Shared {
    mutable std::mutex mutex;
    std::deque<std::string> queues[2];
    bool closed[2] = {false, false};
};

MemoryTransport::MemoryTransport(std::shared_ptr<Shared> shared, int index)
    : shared_(std::move(shared)), index_(index) {}

std::pair<std::shared_ptr<MemoryTransport>, std::shared_ptr<MemoryTransport>>
MemoryTransport::createPair() {
    auto shared = std::make_shared<Shared>();
    const int first = 0;
    const int second = 1;
    return {
        std::shared_ptr<MemoryTransport>(
            new MemoryTransport(shared, first)),
        std::shared_ptr<MemoryTransport>(
            new MemoryTransport(std::move(shared), second)),
    };
}

bool MemoryTransport::send(std::string_view bytes) {
    std::lock_guard<std::mutex> lock(shared_->mutex);
    if (shared_->closed[index_] || shared_->closed[1 - index_]) {
        return false;
    }
    if (bytes.empty()) {
        return true;
    }
    shared_->queues[1 - index_].emplace_back(bytes);
    return true;
}

std::optional<std::string> MemoryTransport::receive() {
    std::lock_guard<std::mutex> lock(shared_->mutex);
    if (shared_->closed[index_]) {
        return std::nullopt;
    }
    std::deque<std::string>& queue = shared_->queues[index_];
    if (queue.empty()) {
        return std::nullopt;
    }
    std::string bytes = std::move(queue.front());
    queue.pop_front();
    return bytes;
}

void MemoryTransport::close() {
    std::lock_guard<std::mutex> lock(shared_->mutex);
    shared_->closed[index_] = true;
    shared_->queues[index_].clear();
}

bool MemoryTransport::closed() const {
    std::lock_guard<std::mutex> lock(shared_->mutex);
    return shared_->closed[index_];
}

std::size_t MemoryTransport::pending() const {
    std::lock_guard<std::mutex> lock(shared_->mutex);
    return shared_->queues[index_].size();
}

} // namespace holdem::net
