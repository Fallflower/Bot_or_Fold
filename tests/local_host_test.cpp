#include "gui/localHost.h"
#include "holdem/client/remote_session.h"

#include <cassert>
#include <chrono>
#include <functional>
#include <string>

namespace {

using namespace holdem;
using namespace std::chrono_literals;

bool waitUntil(client::RemoteSession& session,
               const std::function<bool(const client::RemoteView&)>& predicate,
               std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (predicate(session.snapshot())) return true;
        session.waitForChange(50ms);
    }
    return predicate(session.snapshot());
}

} // namespace

int main() {
    gui::LocalHost host;
    std::string error;
    assert(host.start(0, &error));
    assert(host.running());
    assert(host.port() != 0);

    client::RemoteSession session;
    assert(session.connect("127.0.0.1", host.port(), &error));
    assert(session.sendHello("Host"));
    assert(waitUntil(session,
        [](const client::RemoteView& view) {
            return view.phase == client::SessionPhase::Lobby;
        }, 3s));

    protocol::RoomConfig config;
    config.maxSeats = 2;
    config.startingChips = 200;
    assert(session.createRoom(config));
    assert(waitUntil(session,
        [](const client::RemoteView& view) {
            return view.room.has_value() && !view.room->roomCode.empty();
        }, 3s));

    const client::RemoteView view = session.snapshot();
    assert(view.room.has_value());
    assert(!view.room->roomCode.empty());
    assert(view.playerId != 0);

    host.stop();
    assert(!host.running());
    assert(host.port() == 0);

    session.close();
    return 0;
}
