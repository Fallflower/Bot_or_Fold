#include "gui/app_settings.h"

#include "guiPresentation.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace app::settings {
namespace {

std::string settingsFilePath() {
    const char* path = std::getenv("HOLDEM_SETTINGS_FILE");
    return path != nullptr && *path != '\0' ? path : "holdem_settings.txt";
}

std::string sessionFilePath() {
    const char* path = std::getenv("HOLDEM_SESSION_FILE");
    return path != nullptr && *path != '\0' ? path : "holdem_session.txt";
}

} // namespace

bool loadChineseLanguage(bool currentValue) {
    static bool loaded = false;
    if (loaded) return currentValue;
    loaded = true;

    bool chinese = currentValue;
    bool explicitLanguage = false;
    if (const char* value = std::getenv("BOT_OR_FOLD_LANG")) {
        const std::string lang(value);
        if (lang == "zh" || lang == "zh-CN" || lang == "chinese") {
            chinese = true;
            explicitLanguage = true;
        } else if (lang == "en" || lang == "english") {
            chinese = false;
            explicitLanguage = true;
        }
    }

    if (!explicitLanguage) {
        std::ifstream in(settingsFilePath());
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line == "language=zh" || line == "language=zh-CN") {
                chinese = true;
                explicitLanguage = true;
            } else if (line == "language=en") {
                chinese = false;
                explicitLanguage = true;
            }
        }
    }

    if (!explicitLanguage) {
        const std::string language = holdem::gui::systemLanguageCode();
        chinese = language.rfind("zh", 0) == 0;
    }
    return chinese;
}

void saveChineseLanguage(bool chinese) {
    std::ofstream out(settingsFilePath(), std::ios::trunc);
    if (!out) return;
    out << "language=" << (chinese ? "zh" : "en") << '\n';
}

std::optional<SavedSession> loadSavedSession() {
    std::ifstream in(sessionFilePath());
    if (!in) return std::nullopt;

    SavedSession session;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);
        if (key == "server") session.serverAddress = value;
        else if (key == "name") session.playerName = value;
        else if (key == "token") session.token = value;
    }
    if (session.token.empty()) return std::nullopt;
    return session;
}

void saveSession(const SavedSession& session) {
    if (session.token.empty()) return;
    const std::string path = sessionFilePath();
    std::ofstream out(path, std::ios::trunc);
    if (!out) return;
    out << "server=" << session.serverAddress << '\n';
    out << "name=" << session.playerName << '\n';
    out << "token=" << session.token << '\n';
    out.close();
#if !defined(_WIN32)
    std::error_code error;
    std::filesystem::permissions(
        path,
        std::filesystem::perms::owner_read
            | std::filesystem::perms::owner_write,
        std::filesystem::perm_options::replace, error);
#endif
}

void clearSavedSession() {
    std::remove(sessionFilePath().c_str());
}

DemoOverrides readDemoOverrides() {
    static bool read = false;
    static DemoOverrides overrides;
    if (read) return overrides;
    read = true;

    if (const char* value = std::getenv("BOT_OR_FOLD_ONLINE")) {
        overrides.onlineSelected = std::string(value) == "1"
            || std::string(value) == "true";
    }
    if (const char* value = std::getenv("BOT_OR_FOLD_SERVER")) {
        overrides.serverAddressProvided = true;
        overrides.serverAddress = value;
    }
    if (const char* value = std::getenv("BOT_OR_FOLD_NAME")) {
        overrides.playerNameProvided = true;
        overrides.playerName = value;
    }
    if (const char* value = std::getenv("BOT_OR_FOLD_ROOM")) {
        overrides.onlineSelected = true;
        overrides.joinCodeProvided = true;
        overrides.joinCode = value;
    }
    if (const char* value = std::getenv("BOT_OR_FOLD_LOCAL")) {
        overrides.localServerProvided = true;
        overrides.localServer = std::string(value) == "1";
    }
    if (const char* value = std::getenv("BOT_OR_FOLD_AUTO_ROOM")) {
        const std::string action(value);
        if (action == "create" || action == "join") {
            overrides.onlineSelected = true;
            overrides.autoRoomProvided = true;
            overrides.createRoom = action == "create";
        }
    }
    return overrides;
}

} // namespace app::settings
