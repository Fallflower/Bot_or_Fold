#ifndef HOLDEM_GAME_SESSION_H
#define HOLDEM_GAME_SESSION_H

#include "game.h"
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

class IGameSession {
public:
    virtual ~IGameSession() = default;

    virtual int seatCount() const = 0;
    virtual SeatKind seatKind(int seat) const = 0;
    virtual TableSnapshot snapshot() const = 0;
    virtual TableSnapshot snapshotForSeat(int seat) const = 0;
    virtual void submitAction(const ActionCommand& command) = 0;
    virtual void submitActionForSeat(int seat, const ActionCommand& command) = 0;
    virtual void advanceBot() = 0;
    virtual bool isBotTurn() const = 0;
    virtual bool isEnd() const = 0;
    virtual int activeSeat() const = 0;
    virtual RoundResult settleRound() = 0;
    virtual void nextRound() = 0;
};

template<typename NumT>
class GameSession final : public IGameSession {
public:
    GameSession(const Position& position, int initialChips,
                const std::string& playerName, int humanPlayerIndex)
        : game_(position, initialChips,
                HumanPlayer<NumT>(playerName, initialChips), humanPlayerIndex) {}

    // 服务端构造：无本地视图座位，所有座位由显式 SeatSpec 指定。
    GameSession(const TableRules& rules, std::vector<SeatSpec> seats,
                int dealerIndex, std::uint64_t seed)
        : game_(rules, std::move(seats), dealerIndex, seed, -1) {}

    int seatCount() const override { return game_.seatCount(); }

    SeatKind seatKind(int seat) const override { return game_.seatKind(seat); }

    TableSnapshot snapshot() const override { return game_.snapshot(); }

    TableSnapshot snapshotForSeat(int seat) const override {
        return game_.snapshotForSeat(seat);
    }

    void submitAction(const ActionCommand& command) override {
        game_.submitAction(command);
    }

    void submitActionForSeat(int seat, const ActionCommand& command) override {
        game_.submitActionForSeat(seat, command);
    }

    void advanceBot() override { game_.advanceBot(); }

    bool isBotTurn() const override { return game_.isBotTurn(); }

    bool isEnd() const override { return game_.isEnd(); }

    int activeSeat() const override { return game_.activeSeat(); }

    RoundResult settleRound() override { return game_.settleRound(); }

    void nextRound() override { game_.nextRound(); }

private:
    Game<NumT> game_;
};

inline std::unique_ptr<IGameSession> makeGameSession(
    GameMode mode, const TableRules& rules, std::vector<SeatSpec> seats,
    int dealerIndex, std::uint64_t seed) {
    switch (mode) {
    case GameMode::Standard:
        return std::make_unique<GameSession<CARDNUM>>(
            rules, std::move(seats), dealerIndex, seed);
    case GameMode::ShortDeck:
        return std::make_unique<GameSession<SHORT_CARDNUM>>(
            rules, std::move(seats), dealerIndex, seed);
    }
    throw std::invalid_argument("Unsupported game mode.");
}

#endif
