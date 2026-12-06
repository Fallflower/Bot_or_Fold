#include "gui/localHost.h"
#include "holdem/client/remote_session.h"
#include "holdem/client/demo_startup.h"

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

    // 旧房间缓存不算入房成功，脚本只能收到本次服务器确认后的房号。
    const auto directory = std::filesystem::temp_directory_path()
        / ("bot-fold-ready-" + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(std::filesystem::create_directory(directory));
    const auto marker = directory / "room.ready";
    const std::string markerPath = marker.string();
    const char* oldValue = std::getenv("BOT_OR_FOLD_READY_FILE");
    const bool hadValue = oldValue != nullptr;
    const std::string previous = hadValue ? oldValue : "";
#if defined(_WIN32)
    assert(_putenv_s("BOT_OR_FOLD_READY_FILE", markerPath.c_str()) == 0);
#else
    assert(setenv("BOT_OR_FOLD_READY_FILE", markerPath.c_str(), 1) == 0);
#endif
    client::RoomReadyFile ready;
    client::RemoteView pending = view;
    pending.phase = client::SessionPhase::Connecting;
    ready.notify(pending);
    assert(!std::filesystem::exists(marker));
    ready.notify(guest.snapshot());
    assert(std::filesystem::exists(marker));
    std::ifstream input(marker);
    std::string published;
    std::getline(input, published);
    assert(published == view.room->roomCode);
    input.close();
    assert(!std::filesystem::exists(markerPath + ".tmp"));
#if defined(_WIN32)
    assert(_putenv_s("BOT_OR_FOLD_READY_FILE", previous.c_str()) == 0);
#else
    if (hadValue) assert(setenv("BOT_OR_FOLD_READY_FILE", previous.c_str(), 1) == 0);
    else assert(unsetenv("BOT_OR_FOLD_READY_FILE") == 0);
#endif
    std::filesystem::remove_all(directory);
    guest.close();

    host.stop();
    assert(!host.running());
    assert(host.port() == 0);

    session.close();
    return 0;
}
