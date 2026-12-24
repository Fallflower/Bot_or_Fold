#pragma once

#include <optional>
#include <string>

namespace app::settings {

struct SavedSession {
    std::string serverAddress;
    std::string playerName;
    std::string token;
};

struct DemoOverrides {
    bool onlineSelected = false;
    bool serverAddressProvided = false;
    std::string serverAddress;
    bool playerNameProvided = false;
    std::string playerName;
    bool joinCodeProvided = false;
    std::string joinCode;
    bool localServerProvided = false;
    bool localServer = false;
    bool autoRoomProvided = false;
    bool createRoom = true;
};

bool loadChineseLanguage(bool currentValue);
void saveChineseLanguage(bool chinese);
std::optional<SavedSession> loadSavedSession();
void saveSession(const SavedSession& session);
void clearSavedSession();
DemoOverrides readDemoOverrides();

} // namespace app::settings
