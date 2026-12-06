#include "gui/localHost.h"

#include "holdem/server/server.h"
#include "holdem/version.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <utility>

#if defined(__linux__) || defined(__APPLE__) || defined(__ANDROID__)
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#define HOLDEM_HAS_GETIFADDRS 1
#else
#define HOLDEM_HAS_GETIFADDRS 0
#endif

namespace holdem::gui {

namespace {

#if HOLDEM_HAS_GETIFADDRS
int addressPriority(const std::string& interfaceName,
                    const std::string& address) {
    std::string name = interfaceName;
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char ch) {
                       return static_cast<char>(std::tolower(ch));
                   });

    // Android 热点接口通常叫 ap0/swlan0，部分厂商使用 wlan1/rndis0。
    if (name.rfind("ap", 0) == 0 || name.find("swlan") != std::string::npos
        || name == "wlan1" || name == "rndis0") {
        return 0;
    }
    if (address.rfind("192.168.", 0) == 0) return 1;
    if (address.rfind("10.", 0) == 0) return 2;
    if (address.rfind("172.", 0) == 0) return 3;
    return 4;
}

std::string lowerInterfaceName(const char* name) {
    std::string value = name != nullptr ? name : "";
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) {
                       return static_cast<char>(std::tolower(ch));
                   });
    return value;
}
#endif

} // namespace

LocalHost::LocalHost() = default;

LocalHost::~LocalHost() {
    stop();
}

bool LocalHost::start(std::uint16_t requestedPort, std::string* error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (server_) return true;

    const std::uint16_t candidates[2] = {requestedPort, 0};
    const int candidateCount = requestedPort == 0 ? 1 : 2;
    std::string lastError;

    for (int i = 0; i < candidateCount; ++i) {
        server::ServerOptions options;
        options.bindAddress = "0.0.0.0";
        options.port = candidates[i];
        options.maxConnections = 16;
        options.handshakeTimeout = std::chrono::seconds(10);
        options.lobby.maxRooms = 4;
        options.lobby.sessionTtl = std::chrono::seconds(30);
        options.lobby.serverVersion = holdem::kVersion;

        auto server = std::make_unique<server::Server>(std::move(options));
        std::string startError;
        if (server->start(&startError)) {
            server_ = std::move(server);
            return true;
        }
        lastError = std::move(startError);
    }

    if (error != nullptr) {
        *error = lastError.empty()
            ? "could not start the local server"
            : lastError;
    }
    return false;
}

void LocalHost::stop() {
    std::lock_guard<std::mutex> lock(mutex_);
    server_.reset();
}

bool LocalHost::running() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return server_ != nullptr;
}

std::uint16_t LocalHost::port() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return server_ != nullptr ? server_->port() : 0;
}

std::vector<std::string> LocalHost::addresses() const {
    std::vector<std::pair<int, std::string>> candidates;

#if HOLDEM_HAS_GETIFADDRS
    ifaddrs* interfaces = nullptr;
    if (getifaddrs(&interfaces) != 0) {
        return {};
    }

    for (ifaddrs* entry = interfaces; entry != nullptr;
         entry = entry->ifa_next) {
        if (entry->ifa_addr == nullptr || entry->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        if ((entry->ifa_flags & IFF_LOOPBACK) != 0) {
            continue;
        }

        const auto* address =
            reinterpret_cast<const sockaddr_in*>(entry->ifa_addr);
        char text[INET_ADDRSTRLEN] = {};
        if (inet_ntop(AF_INET, &address->sin_addr, text, sizeof(text)) == nullptr) {
            continue;
        }

        const std::string ip(text);
        if (ip == "0.0.0.0" || ip.rfind("127.", 0) == 0) {
            continue;
        }
        candidates.emplace_back(
            addressPriority(lowerInterfaceName(entry->ifa_name), ip), ip);
    }
    freeifaddrs(interfaces);
#endif

    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const auto& left, const auto& right) {
                         return left.first < right.first;
                     });

    std::vector<std::string> result;
    for (const auto& candidate : candidates) {
        if (std::find(result.begin(), result.end(), candidate.second)
            == result.end()) {
            result.push_back(candidate.second);
        }
    }
    return result;
}

} // namespace holdem::gui
