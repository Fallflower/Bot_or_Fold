#ifndef HOLDEM_GAME_FRONTEND_H
#define HOLDEM_GAME_FRONTEND_H

#include "gameConfig.h"
#include "gameState.h"

#include <string>

// 前端统一的视图状态。离线控制器与在线会话都通过这个接口对接 UI。
enum class ControllerState {
    Setup,
    BotThinking,
    WaitingForHuman,
    RoundFinished,
    Error
};

struct ControllerView {
    ControllerState state = ControllerState::Setup;
    bool hasGame = false;
    GameConfig config;
    TableSnapshot table;
    RoundResult roundResult;
    std::string errorMessage;
};

class IGameFrontend {
public:
    virtual ~IGameFrontend() = default;

    virtual bool startGame(const GameConfig& config) = 0;
    virtual bool submitHumanAction(const ActionCommand& command) = 0;
    virtual bool advanceBot() = 0;
    virtual bool settleRound() = 0;
    virtual bool nextRound() = 0;
    virtual void returnToSetup() = 0;
    virtual void dismissError() = 0;
    virtual ControllerView view() const = 0;
};

#endif
