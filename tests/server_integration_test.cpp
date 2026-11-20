#include "holdem/net/frame.h"
#include "holdem/net/tcp.h"
#include "holdem/protocol/messages.h"
#include "holdem/server/server.h"

#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace holdem;
using namespace holdem::protocol;
using namespace holdem::server;
using namespace std::chrono_literals;

class TestClient {
public:
    explicit TestClient(std::uint16_t port) {
        std::string error;
        auto socket = net::TcpSocket::connect("127.0.0.1", port, &error);
        if (!socket.has_value()) {
            throw std::runtime_error("connect failed: " + error);
        }
        socket_ = std::move(*socket);
        reader_ = std::thread([this] { readLoop(); });
    }

    ~TestClient() {
        stop();
    }

    TestClient(const TestClient&) = delete;
    TestClient& operator=(const TestClient&) = delete;

    bool send(const Envelope& envelope) {
        if (closed_) return false;
        std::string frame;
        try {
            frame = net::encodeFrame(serializeEnvelope(envelope));
        } catch (const std::exception&) {
            return false;
        }
        return socket_.sendAll(frame);
    }

    std::optional<Envelope> take(std::string_view type,
                                 std::chrono::milliseconds timeout) {
        std::unique_lock<std::mutex> lock(mutex_);
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        for (;;) {
            for (auto it = queue_.begin(); it != queue_.end(); ++it) {
                if (std::string_view(it->type) == type) {
                    Envelope envelope = std::move(*it);
                    queue_.erase(it);
                    return envelope;
                }
            }
            if (closed_ && queue_.empty()) return std::nullopt;
            if (cv_.wait_until(lock, deadline)
                == std::cv_status::timeout) {
                return std::nullopt;
            }
        }
    }

    std::optional<Envelope> takeAny() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) return std::nullopt;
        Envelope envelope = std::move(queue_.front());
        queue_.pop_front();
        return envelope;
    }

    void stop() {
        const bool wasClosed = closed_.exchange(true);
        if (!wasClosed) {
            socket_.shutdown();
        }
        if (reader_.joinable()) reader_.join();
    }

private:
    void readLoop() {
        net::FrameDecoder decoder;
        std::array<char, 8192> buffer{};
        for (;;) {
            const std::ptrdiff_t received =
                socket_.receiveSome(buffer.data(), buffer.size());
            if (received == -2) continue;
            if (received <= 0) break;

            std::vector<std::string> payloads;
            try {
                decoder.feed(
                    std::string_view(buffer.data(),
                                     static_cast<std::size_t>(received)),
                    payloads);
            } catch (const net::FrameError&) {
                break;
            }

            {
                std::lock_guard<std::mutex> lock(mutex_);
                for (const std::string& payload : payloads) {
                    try {
                        queue_.push_back(parseEnvelope(payload));
                    } catch (const ProtocolError&) {
                        // 服务端不应发送不可解析的消息；直接视为连接结束。
                        closed_ = true;
                        break;
                    }
                }
            }
            cv_.notify_all();
            if (closed_) break;
        }
        closed_ = true;
        cv_.notify_all();
    }

    net::TcpSocket socket_;
    std::thread reader_;
    std::atomic<bool> closed_{false};
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Envelope> queue_;
};

template<typename T>
void sendPayload(TestClient& client, const char* type, const T& payload,
                 const std::string& id) {
    assert(client.send(makeMessage(type, payload, id)));
}

protocol::HelloOk takeHelloOk(TestClient& client) {
    const auto envelope = client.take(message_type::helloOk, 2s);
    assert(envelope.has_value());
    return parsePayload<HelloOk>(*envelope, message_type::helloOk);
}

protocol::RoomState takeRoomState(TestClient& client,
                                  std::string_view type,
                                  std::string* error = nullptr) {
    const auto envelope = client.take(type, 2s);
    assert(envelope.has_value());
    try {
        return parsePayload<RoomState>(*envelope, type);
    } catch (const std::exception& exception) {
        if (error != nullptr) *error = exception.what();
        throw;
    }
}

protocol::TableView takeTableView(TestClient& client) {
    const auto envelope = client.take(message_type::tableView, 2s);
    assert(envelope.has_value());
    return parsePayload<TableView>(*envelope, message_type::tableView);
}

bool waitForRoomState(
    TestClient& client,
    const std::function<bool(const RoomState&)>& predicate,
    std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        const auto envelope =
            client.take(message_type::roomState, 200ms);
        if (!envelope.has_value()) continue;
        const RoomState state =
            parsePayload<RoomState>(*envelope, message_type::roomState);
        if (predicate(state)) return true;
    }
    return false;
}

bool waitForDisconnected(TestClient& client, PlayerId playerId,
                         std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        const auto envelope =
            client.take(message_type::roomState, 200ms);
        if (!envelope.has_value()) continue;
        const RoomState state =
            parsePayload<RoomState>(*envelope, message_type::roomState);
        for (const RoomSeat& seat : state.seats) {
            if (seat.playerId == playerId) {
                if (!seat.connected) return true;
            }
        }
    }
    return false;
}

struct ClientState {
    TestClient* client = nullptr;
    PlayerId playerId = 0;
    std::optional<TableView> latest;
    std::uint64_t lastActedHand = 0;
    std::uint64_t lastActedSeq = 0;
    std::uint64_t actionCounter = 0;
};

void drain(ClientState& state, std::set<std::uint64_t>& finishedHands) {
    while (const auto envelope = state.client->takeAny()) {
        if (envelope->type == message_type::tableView) {
            state.latest = parsePayload<TableView>(
                *envelope, message_type::tableView);
        } else if (envelope->type == message_type::handResult) {
            const HandResult result = parsePayload<HandResult>(
                *envelope, message_type::handResult);
            finishedHands.insert(result.handId);
        } else if (envelope->type == message_type::error) {
            const ErrorResponse error = parsePayload<ErrorResponse>(
                *envelope, message_type::error);
            throw std::runtime_error(
                "unexpected server error " + std::to_string(static_cast<int>(error.code))
                + ": " + error.message);
        }
    }
}

} // namespace

int main() {
    ServerOptions options;
    options.bindAddress = "127.0.0.1";
    options.port = 0;
    options.lobby.maxRooms = 10;
    options.lobby.roomOptions.actionTimeout = 30s;
    options.lobby.roomOptions.nextHandDelay = 30s;
    options.lobby.roomOptions.reconnectGrace = 30s;

    Server server(std::move(options));
    std::string startError;
    assert(server.start(&startError));
    const std::uint16_t port = server.port();
    assert(port != 0);

    TestClient client1(port);
    TestClient client2(port);
    TestClient client3(port);

    sendPayload(client1, message_type::hello,
                Hello{"integration", "Alice"}, "h1");
    const HelloOk alice = takeHelloOk(client1);
    sendPayload(client2, message_type::hello,
                Hello{"integration", "Bob"}, "h2");
    const HelloOk bob = takeHelloOk(client2);
    sendPayload(client3, message_type::hello,
                Hello{"integration", "Carol"}, "h3");
    const HelloOk carol = takeHelloOk(client3);
    assert(alice.playerId != 0 && bob.playerId != 0 && carol.playerId != 0);

    RoomConfig config;
    config.mode = GameMode::Standard;
    config.maxSeats = 3;
    config.startingChips = 200;
    config.fillWithBots = false;
    sendPayload(client1, message_type::createRoom, CreateRoom{config},
                "create");
    const RoomState created =
        takeRoomState(client1, message_type::roomState);
    const std::string roomCode = created.roomCode;
    assert(roomCode.size() == 4);

    const ServerStats stats = server.stats();
    assert(stats.connections >= 3);
    assert(stats.sessions >= 3);
    assert(stats.rooms >= 1);
#if defined(__linux__)
    assert(stats.residentBytes > 0);
#endif

    sendPayload(client2, message_type::joinRoom, JoinRoom{roomCode}, "join2");
    sendPayload(client3, message_type::joinRoom, JoinRoom{roomCode}, "join3");
    sendPayload(client1, message_type::sit, Sit{0}, "sit1");
    sendPayload(client2, message_type::sit, Sit{1}, "sit2");
    sendPayload(client3, message_type::sit, Sit{2}, "sit3");
    assert(waitForRoomState(
        client1,
        [](const RoomState& state) { return state.seats.size() == 3; },
        5s));

    sendPayload(client1, message_type::ready, Ready{true}, "ready1");
    sendPayload(client2, message_type::ready, Ready{true}, "ready2");
    sendPayload(client3, message_type::ready, Ready{true}, "ready3");
    assert(waitForRoomState(
        client1,
        [](const RoomState& state) {
            if (state.seats.size() != 3) return false;
            for (const RoomSeat& seat : state.seats) {
                if (!seat.ready || !seat.connected) return false;
            }
            return true;
        },
        5s));

    sendPayload(client1, message_type::startGame, StartGame{}, "start");

    const TableView view1 = takeTableView(client1);
    const TableView view2 = takeTableView(client2);
    const TableView view3 = takeTableView(client3);
    assert(view1.table.players.size() == 3);
    assert(view2.table.players.size() == 3);
    assert(view3.table.players.size() == 3);
    assert(view1.meta.roomCode == roomCode);

    // 非行动玩家发送当前回合的动作必须被拒绝。
    ClientState states[3] = {
        {&client1, alice.playerId, view1, 0, 0, 0},
        {&client2, bob.playerId, view2, 0, 0, 0},
        {&client3, carol.playerId, view3, 0, 0, 0},
    };
    int nonActiveIndex = -1;
    for (int i = 0; i < 3; ++i) {
        if (!states[i].latest->table.awaitingHumanAction) {
            nonActiveIndex = i;
            break;
        }
    }
    assert(nonActiveIndex >= 0);
    {
        const TableView& view = *states[nonActiveIndex].latest;
        PlayerAction action;
        action.roomCode = roomCode;
        action.handId = view.meta.handId;
        action.turnSeq = view.meta.turnSeq;
        action.action = CALL;
        action.amount = 0;
        sendPayload(*states[nonActiveIndex].client, message_type::action,
                    action, "illegal-action");
        const auto errorEnvelope =
            states[nonActiveIndex].client->take(message_type::error, 2s);
        assert(errorEnvelope.has_value());
        const ErrorResponse error = parsePayload<ErrorResponse>(
            *errorEnvelope, message_type::error);
        assert(error.code == ErrorCode::NotYourTurn);
        assert(error.requestId.has_value());
        assert(*error.requestId == "illegal-action");
    }

    // 打三手牌：所有人只用 CALL/CHECK；每手结束后房主手动开始下一手。
    std::set<std::uint64_t> finishedHands;
    std::set<std::uint64_t> nextHandSent;
    const auto playDeadline = std::chrono::steady_clock::now() + 20s;
    while (finishedHands.size() < 3
           && std::chrono::steady_clock::now() < playDeadline) {
        for (ClientState& state : states) {
            drain(state, finishedHands);
        }

        for (ClientState& state : states) {
            if (!state.latest.has_value()) continue;
            const TableView& view = *state.latest;
            if (!view.table.awaitingHumanAction) continue;
            if (view.meta.handId == state.lastActedHand
                && view.meta.tableSeq == state.lastActedSeq) {
                continue;
            }
            PlayerAction action;
            action.roomCode = roomCode;
            action.handId = view.meta.handId;
            action.turnSeq = view.meta.turnSeq;
            action.action = CALL;
            action.amount = 0;
            sendPayload(*state.client, message_type::action, action,
                        "act-" + std::to_string(state.actionCounter++));
            state.lastActedHand = view.meta.handId;
            state.lastActedSeq = view.meta.tableSeq;
        }

        for (std::uint64_t handId : finishedHands) {
            if (finishedHands.size() >= 3) break;
            if (nextHandSent.insert(handId).second) {
                sendPayload(client1, message_type::nextHand,
                            NextHand{roomCode},
                            "next-" + std::to_string(handId));
            }
        }

        std::this_thread::sleep_for(2ms);
    }
    assert(finishedHands.size() == 3);

    // 断线重连：关闭 client1，等待服务端标记断线，再用 token 恢复。
    client1.stop();
    assert(waitForDisconnected(client2, alice.playerId, 5s));

    TestClient reconnected(port);
    sendPayload(reconnected, message_type::resume,
                Resume{alice.sessionToken, 0}, "resume");
    const auto resyncEnvelope =
        reconnected.take(message_type::resync, 5s);
    assert(resyncEnvelope.has_value());
    const Resync resync =
        parsePayload<Resync>(*resyncEnvelope, message_type::resync);
    assert(resync.room.roomCode == roomCode);
    assert(resync.room.phase == RoomPhase::Settled);
    assert(resync.table.has_value());
    assert(resync.table->table.roundEnded);

    // 优雅关闭：客户端仍连接时 stop 应能返回。
    server.stop();
    client2.stop();
    client3.stop();
    reconnected.stop();

    return 0;
}
