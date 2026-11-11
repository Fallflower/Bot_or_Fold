#ifndef HOLDEM_GAME_SESSION_H
#define HOLDEM_GAME_SESSION_H

#include "game.h"
#include <string>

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

    RoundResult settleRound() override { return game_.settleRound(); }

    void nextRound() override { game_.nextRound(); }

private:
    Game<NumT> game_;
};

#endif
