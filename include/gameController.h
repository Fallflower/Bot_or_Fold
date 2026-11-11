#ifndef HOLDEM_GAME_CONTROLLER_H
#define HOLDEM_GAME_CONTROLLER_H

#include "gameConfig.h"
#include "gameFrontend.h"
#include <memory>

class GameController final : public IGameFrontend {
public:
    GameController();
    ~GameController() override;

    GameController(const GameController&) = delete;
    GameController& operator=(const GameController&) = delete;

    bool startGame(const GameConfig& config) override;
    bool submitHumanAction(const ActionCommand& command) override;
    bool advanceBot() override;
    bool settleRound() override;
    bool nextRound() override;

    void returnToSetup() override;
    void dismissError() override;
    // Returns the last published copy without reading the live game session.
    ControllerView view() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

#endif
