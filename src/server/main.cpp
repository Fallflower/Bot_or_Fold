#include "card.h"
#include "handType_.h"
#include "holdem/server/hand_history.h"
#include "holdem/server/server.h"
#include "holdem/version.h"
#include "resource_locator.h"

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <thread>

namespace {

volatile std::sig_atomic_t g_stop = 0;

void handleSignal(int) {
    g_stop = 1;
}

void printUsage(const char* program) {
    std::cout
        << "Usage: " << program << " [options]\n"
        << "  --bind ADDRESS              Bind address (default 0.0.0.0)\n"
        << "  --port PORT                 TCP port (default 7777)\n"
        << "  --resources DIR             Resource root containing resources/\n"
        << "  --max-rooms N               Maximum concurrent rooms\n"
        << "  --max-connections N         Maximum concurrent TCP connections\n"
        << "  --handshake-timeout-ms MS   Unauthenticated connection deadline\n"
        << "  --hand-history PATH         Append completed hands as JSONL\n"
        << "  --stats-interval-ms MS      Periodically print server stats (0=off)\n"
        << "  --action-timeout-ms MS      Human action timeout\n"
        << "  --next-hand-delay-ms MS     Delay before the next hand\n"
        << "  --bot-delay-ms MS           Bot decision delay\n"
        << "  --reconnect-grace-ms MS     Disconnect grace period\n"
        << "  --session-ttl-ms MS         Disconnected session/token TTL\n"
        << "  --seat-switch-cooldown-ms MS\n"
        << "  --ready-cancel-cooldown-ms MS\n"
        << "  --re-ready-cooldown-ms MS\n"
        << "  --help                      Show this message\n";
}

bool parseInteger(const char* text, long long& value) {
    if (text == nullptr || *text == '\0') return false;
    char* end = nullptr;
    const long long parsed = std::strtoll(text, &end, 10);
    if (end == nullptr || *end != '\0' || parsed < 0) return false;
    value = parsed;
    return true;
}

} // namespace

int main(int argc, char** argv) {
    holdem::server::ServerOptions options;
    options.lobby.serverVersion = holdem::kVersion;
    std::string resourceRoot;
    std::shared_ptr<holdem::server::HandHistory> handHistory;
    long long statsIntervalMs = 0;

    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        auto next = [&](const char* name) -> const char* {
            if (i + 1 >= argc) {
                std::cerr << "missing value for " << name << '\n';
                std::exit(2);
            }
            return argv[++i];
        };

        if (argument == "--help" || argument == "-h") {
            printUsage(argv[0]);
            return 0;
        }
        if (argument == "--bind") {
            options.bindAddress = next("--bind");
        } else if (argument == "--resources") {
            resourceRoot = next("--resources");
        } else if (argument == "--port") {
            long long value = 0;
            if (!parseInteger(next("--port"), value) || value > 65535) {
                std::cerr << "invalid --port\n";
                return 2;
            }
            options.port = static_cast<std::uint16_t>(value);
        } else if (argument == "--max-connections") {
            long long value = 0;
            if (!parseInteger(next("--max-connections"), value)) {
                std::cerr << "invalid --max-connections\n";
                return 2;
            }
            options.maxConnections = static_cast<std::size_t>(value);
        } else if (argument == "--handshake-timeout-ms") {
            long long value = 0;
            if (!parseInteger(next("--handshake-timeout-ms"), value)) {
                std::cerr << "invalid --handshake-timeout-ms\n";
                return 2;
            }
            options.handshakeTimeout = std::chrono::milliseconds(value);
        } else if (argument == "--max-rooms") {
            long long value = 0;
            if (!parseInteger(next("--max-rooms"), value)) {
                std::cerr << "invalid --max-rooms\n";
                return 2;
            }
            options.lobby.maxRooms = static_cast<std::size_t>(value);
        } else if (argument == "--stats-interval-ms") {
            if (!parseInteger(next("--stats-interval-ms"), statsIntervalMs)) {
                std::cerr << "invalid --stats-interval-ms\n";
                return 2;
            }
        } else if (argument == "--hand-history") {
            handHistory = std::make_shared<holdem::server::HandHistory>(
                next("--hand-history"));
        } else if (argument == "--action-timeout-ms") {
            long long value = 0;
            if (!parseInteger(next("--action-timeout-ms"), value)) {
                std::cerr << "invalid --action-timeout-ms\n";
                return 2;
            }
            options.lobby.roomOptions.actionTimeout =
                std::chrono::milliseconds(value);
        } else if (argument == "--next-hand-delay-ms") {
            long long value = 0;
            if (!parseInteger(next("--next-hand-delay-ms"), value)) {
                std::cerr << "invalid --next-hand-delay-ms\n";
                return 2;
            }
            options.lobby.roomOptions.nextHandDelay =
                std::chrono::milliseconds(value);
        } else if (argument == "--bot-delay-ms") {
            long long value = 0;
            if (!parseInteger(next("--bot-delay-ms"), value)) {
                std::cerr << "invalid --bot-delay-ms\n";
                return 2;
            }
            options.lobby.roomOptions.botActionDelay =
                std::chrono::milliseconds(value);
        } else if (argument == "--session-ttl-ms") {
            long long value = 0;
            if (!parseInteger(next("--session-ttl-ms"), value)) {
                std::cerr << "invalid --session-ttl-ms\n";
                return 2;
            }
            options.lobby.sessionTtl = std::chrono::milliseconds(value);
        } else if (argument == "--reconnect-grace-ms") {
            long long value = 0;
            if (!parseInteger(next("--reconnect-grace-ms"), value)) {
                std::cerr << "invalid --reconnect-grace-ms\n";
                return 2;
            }
            options.lobby.roomOptions.reconnectGrace =
                std::chrono::milliseconds(value);
        } else if (argument == "--seat-switch-cooldown-ms") {
            long long value = 0;
            if (!parseInteger(next("--seat-switch-cooldown-ms"), value)) {
                std::cerr << "invalid --seat-switch-cooldown-ms\n";
                return 2;
            }
            options.lobby.roomOptions.seatSwitchCooldown =
                std::chrono::milliseconds(value);
        } else if (argument == "--ready-cancel-cooldown-ms") {
            long long value = 0;
            if (!parseInteger(next("--ready-cancel-cooldown-ms"), value)) {
                std::cerr << "invalid --ready-cancel-cooldown-ms\n";
                return 2;
            }
            options.lobby.roomOptions.readyCancelCooldown =
                std::chrono::milliseconds(value);
        } else if (argument == "--re-ready-cooldown-ms") {
            long long value = 0;
            if (!parseInteger(next("--re-ready-cooldown-ms"), value)) {
                std::cerr << "invalid --re-ready-cooldown-ms\n";
                return 2;
            }
            options.lobby.roomOptions.reReadyCooldown =
                std::chrono::milliseconds(value);
        } else {
            std::cerr << "unknown option: " << argument << '\n';
            printUsage(argv[0]);
            return 2;
        }
    }

    options.lobby.roomOptions.history = handHistory;
    if (handHistory && !handHistory->enabled()) {
        std::cerr << "warning: could not open hand history file: "
                  << handHistory->path() << '\n';
    }
    if (!resourceRoot.empty()) {
        std::error_code resourcesError;
        if (!std::filesystem::is_directory(resourceRoot, resourcesError)) {
            std::cerr << "invalid --resources directory: " << resourceRoot
                      << '\n';
            return 2;
        }
        holdem::resources::setResourceRoot(resourceRoot);
    }

    const std::string standardRanker =
        holdem::resources::locate("resources/card5_dic_zipped.bin").string();
    const std::string shortRanker = holdem::resources::locate(
        "resources/card5_dic_zipped_shortdeck.bin").string();
    if (!ensureAdvancedRanker<CARDNUM>(standardRanker)
        || !ensureAdvancedRanker<SHORT_CARDNUM>(shortRanker)) {
        std::cerr << "failed to load hand ranker resources: "
                  << standardRanker << ", " << shortRanker << '\n';
        return 1;
    }

    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);

    holdem::server::Server server(std::move(options));
    std::string error;
    if (!server.start(&error)) {
        std::cerr << "failed to start server: " << error << '\n';
        return 1;
    }

    std::cout << "holdem_server listening on port " << server.port()
              << std::endl;

    auto nextStats = std::chrono::steady_clock::now();
    while (!g_stop) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (statsIntervalMs > 0) {
            const auto now = std::chrono::steady_clock::now();
            if (now >= nextStats) {
                const holdem::server::ServerStats stats = server.stats();
                std::cout << "{\"event\":\"stats\",\"connections\":"
                          << stats.connections << ",\"sessions\":"
                          << stats.sessions << ",\"rooms\":" << stats.rooms
                          << ",\"rssBytes\":" << stats.residentBytes
                          << "}" << std::endl;
                nextStats = now + std::chrono::milliseconds(statsIntervalMs);
            }
        }
    }

    server.stop();
    return 0;
}
