#include "holdem/net/tcp.h"
#include "holdem/server/connection.h"

#include <cassert>
#include <chrono>
#include <condition_variable>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace {

using namespace holdem;
using namespace holdem::server;
using namespace std::chrono_literals;

} // namespace

int main() {
    std::string error;
    auto listener = net::TcpListener::bindAndListen("127.0.0.1", 0, &error);
    assert(listener.has_value());
    auto client = net::TcpSocket::connect("127.0.0.1", listener->port(), &error);
    assert(client.has_value());
    auto accepted = listener->accept(&error);
    assert(accepted.has_value());

    std::mutex mutex;
    std::condition_variable cv;
    bool callbackEntered = false;
    bool callbackRelease = false;
    bool callbackFinished = false;

    auto connection = std::make_shared<Connection>(
        1, std::move(*accepted),
        Connection::MessageFn{},
        [&] {
            std::unique_lock<std::mutex> lock(mutex);
            callbackEntered = true;
            cv.notify_all();
            cv.wait(lock, [&] { return callbackRelease; });
            callbackFinished = true;
            cv.notify_all();
        });
    assert(connection->start());
    connection->stop();

    {
        std::unique_lock<std::mutex> lock(mutex);
        assert(cv.wait_for(lock, 2s, [&] { return callbackEntered; }));
    }

    auto waiter = std::async(std::launch::async,
                             [&] { connection->waitClosed(); });
    // 关闭回调尚未完成，waitClosed 不能提前返回。
    assert(waiter.wait_for(200ms) == std::future_status::timeout);

    {
        std::lock_guard<std::mutex> lock(mutex);
        callbackRelease = true;
    }
    cv.notify_all();
    waiter.get();

    {
        std::lock_guard<std::mutex> lock(mutex);
        assert(callbackFinished);
    }

    client->close();
    listener->close();
    return 0;
}
