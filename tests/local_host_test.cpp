#include "gui/localHost.h"
#include "holdem/client/remote_session.h"

#include <cassert>
#include <chrono>
#include <functional>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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
    // 本地加入不能拥有服务器；远程建房也不能另开本机服务器。
    static_assert(gui::startsLocalServer(true, true));
    static_assert(!gui::startsLocalServer(true, false));
    static_assert(!gui::startsLocalServer(false, true));
    static_assert(!gui::startsLocalServer(false, false));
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
    config.maxSeats = 9;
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

    // 本地房主与另一个本机客户端必须进入同一个服务器中的同一房间。
    gui::LocalHost guestHost;
    if (gui::startsLocalServer(true, false)) assert(guestHost.start());
    assert(!guestHost.running());
    client::RemoteSession guest;
    assert(guest.connect("127.0.0.1", host.port(), &error));
    assert(guest.sendHello("Guest"));
    assert(waitUntil(guest, [](const client::RemoteView& current) {
        return current.phase == client::SessionPhase::Lobby;
    }, 3s));
    assert(guest.joinRoom(view.room->roomCode));
    assert(waitUntil(guest, [&view](const client::RemoteView& current) {
        return current.phase == client::SessionPhase::InRoom
            && current.room && current.room->roomCode == view.room->roomCode;
    }, 3s));
    assert(host.running());

    guest.close();

    host.stop();
    assert(!host.running());
    assert(host.port() == 0);

    session.close();
    return 0;
}
