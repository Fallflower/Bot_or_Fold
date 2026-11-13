#include "holdem/server/hand_history.h"
#include "holdem/server/room.h"

#include "nlohmann/json.hpp"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace holdem;
using namespace holdem::server;

struct FakeClock {
    TimePoint value{TimePoint{} + std::chrono::seconds(100)};

    void advance(std::chrono::milliseconds duration) {
        value += duration;
    }
};

protocol::RoomConfig configFor(int seats) {
    protocol::RoomConfig config;
    config.mode = GameMode::Standard;
    config.maxSeats = seats;
    config.startingChips = 200;
    config.fillWithBots = false;
    return config;
}

} // namespace

int main() {
    const auto path = std::filesystem::temp_directory_path()
        / ("holdem_hand_history_"
           + std::to_string(std::chrono::steady_clock::now()
                                .time_since_epoch()
                                .count())
           + ".jsonl");
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    {
        FakeClock clock;
        RoomOptions options;
        options.actionTimeout = std::chrono::milliseconds(0);
        options.nextHandDelay = std::chrono::milliseconds(60000);
        options.seedBase = 0xBEEF;
        options.history = std::make_shared<HandHistory>(path.string());

        Room room(
            "HIST01", 1, "Alice", configFor(2), options,
            [](PlayerId, const protocol::Envelope&) {},
            [&] { return clock.value; });
        room.join(2, "Bob");
        room.sit(1, 0);
        room.sit(2, 1);
        room.setReady(1, true);
        room.setReady(2, true);
        room.startGame(1);

        for (int i = 0;
             i < 32 && room.phase() == protocol::RoomPhase::InHand; ++i) {
            clock.advance(std::chrono::milliseconds(1));
            room.tick(clock.value);
        }
        assert(room.phase() == protocol::RoomPhase::Settled);
    }

    std::ifstream input(path);
    assert(input.is_open());
    std::string line;
    assert(std::getline(input, line));
    assert(!line.empty());

    const nlohmann::json record = nlohmann::json::parse(line);
    assert(record.at("roomCode") == "HIST01");
    assert(record.at("handId") == 1);
    assert(record.at("seed") == 0xBEEF);
    assert(record.at("mode") == "standard");
    assert(record.at("seats").size() == 2);
    assert(record.at("playerIds").size() == 2);
    assert(!record.at("actions").empty());
    assert(record.at("actions").front().contains("action"));
    assert(record.at("actions").front().contains("street"));
    assert(record.at("actions").front().contains("pot"));
    assert(record.at("result").at("settled") == true);
    assert(record.at("finalChips").size() == 2);

    input.close();
    std::filesystem::remove(path, ignored);
    return 0;
}
