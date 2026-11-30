#ifndef HOLDEM_CLI_TEXT_H
#define HOLDEM_CLI_TEXT_H

#include "handType.h"
#include "player.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdlib>
#include <cstdint>
#include <string_view>
#include <clocale>
#include <string>
#include <string_view>
#include <vector>

namespace holdem::cli {

// CLI 默认保持中文（现有回归测试依赖）；入口可依据系统语言或 --lang 覆盖。
inline bool g_chineseLanguage = true;

inline void setChineseLanguage(bool chinese) {
    g_chineseLanguage = chinese;
}

inline bool chineseLanguage() {
    return g_chineseLanguage;
}

inline std::string tr(const std::string& english, const std::string& chinese) {
    return g_chineseLanguage ? chinese : english;
}

inline bool systemPrefersChinese();

inline std::string languageOptionFromArgs(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument(argv[i]);
        if (argument == "--lang" && i + 1 < argc) {
            return argv[i + 1];
        }
        if (argument.rfind("--lang=", 0) == 0) {
            return std::string(argument.substr(7));
        }
    }
    return "auto";
}

inline void applyLanguageOption(const std::string& option) {
    std::string value = option;
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) {
                       return static_cast<char>(std::tolower(ch));
                   });
    if (value == "zh" || value == "zh-cn" || value == "chinese") {
        setChineseLanguage(true);
        return;
    }
    if (value == "en" || value == "english") {
        setChineseLanguage(false);
        return;
    }
    // auto/空值：HOLDEM_LANG 优先，否则跟随系统。
    if (const char* env = std::getenv("HOLDEM_LANG")) {
        const std::string envValue(env);
        if (!envValue.empty() && envValue != "auto") {
            applyLanguageOption(envValue);
            return;
        }
    }
    setChineseLanguage(systemPrefersChinese());
}

inline bool systemPrefersChinese() {
    for (const char* key : {"LC_ALL", "LC_MESSAGES", "LANG", "LANGUAGE"}) {
        const char* value = std::getenv(key);
        if (value == nullptr || *value == '\0') continue;
        std::string language(value);
        std::transform(language.begin(), language.end(), language.begin(),
                       [](unsigned char ch) {
                           return static_cast<char>(std::tolower(ch));
                       });
        if (language.rfind("zh", 0) == 0
            || language.find("chinese") != std::string::npos) {
            return true;
        }
        if (language.rfind("c", 0) == 0
            || language.rfind("posix", 0) == 0
            || language.rfind("en", 0) == 0) {
            return false;
        }
    }
    if (const char* name = std::setlocale(LC_ALL, nullptr)) {
        const std::string localeName(name);
        return localeName.find("zh") != std::string::npos
            || localeName.find("Chinese") != std::string::npos;
    }
    return false;
}

// UTF-8 终端显示宽度：CJK/全角字符占 2 列，ASCII 占 1 列。
// ANSI 颜色序列不占宽度，也不能参与 std::setw 的字节数计算。
inline std::size_t utf8Length(unsigned char lead) {
    if ((lead & 0x80u) == 0) return 1;
    if ((lead & 0xE0u) == 0xC0u) return 2;
    if ((lead & 0xF0u) == 0xE0u) return 3;
    if ((lead & 0xF8u) == 0xF0u) return 4;
    return 1;
}

inline std::uint32_t decodeCodepoint(std::string_view text, std::size_t& i) {
    const unsigned char lead = static_cast<unsigned char>(text[i]);
    const std::size_t length = std::min(utf8Length(lead), text.size() - i);
    std::uint32_t codepoint = 0;
    if (length == 1) {
        ++i;
        return lead;
    }
    codepoint = lead & (0xFFu >> (length + 1));
    for (std::size_t j = 1; j < length; ++j) {
        const unsigned char ch = static_cast<unsigned char>(text[i + j]);
        if ((ch & 0xC0u) != 0x80u) {
            ++i;
            return lead;
        }
        codepoint = (codepoint << 6) | (ch & 0x3Fu);
    }
    i += length;
    return codepoint;
}

inline bool isZeroWidth(std::uint32_t cp) {
    return (cp >= 0x0300u && cp <= 0x036Fu)
        || (cp >= 0x1AB0u && cp <= 0x1AFFu)
        || (cp >= 0x1DC0u && cp <= 0x1DFFu)
        || (cp >= 0x20D0u && cp <= 0x20FFu)
        || (cp >= 0xFE20u && cp <= 0xFE2Fu)
        || cp == 0x200Bu || cp == 0x200Cu || cp == 0x200Du;
}

inline bool isWide(std::uint32_t cp) {
    return (cp >= 0x1100u && cp <= 0x115Fu)
        || (cp >= 0x2E80u && cp <= 0xA4CFu && cp != 0x303Fu)
        || (cp >= 0xAC00u && cp <= 0xD7A3u)
        || (cp >= 0xF900u && cp <= 0xFAFFu)
        || (cp >= 0xFE10u && cp <= 0xFE19u)
        || (cp >= 0xFE30u && cp <= 0xFE6Fu)
        || (cp >= 0xFF00u && cp <= 0xFF60u)
        || (cp >= 0xFFE0u && cp <= 0xFFE6u)
        || (cp >= 0x1F300u && cp <= 0x1FAFFu)
        || (cp >= 0x20000u && cp <= 0x3FFFD);
}

inline std::size_t displayWidth(std::string_view text) {
    std::size_t width = 0;
    std::size_t i = 0;
    while (i < text.size()) {
        if (text[i] == '\x1b') {
            ++i;
            if (i < text.size() && text[i] == '[') {
                ++i;
                while (i < text.size()
                       && !(text[i] >= '@' && text[i] <= '~')) {
                    ++i;
                }
                if (i < text.size()) ++i;
            }
            continue;
        }
        const std::uint32_t cp = decodeCodepoint(text, i);
        if (cp < 0x20u || (cp >= 0x7Fu && cp < 0xA0u)
            || isZeroWidth(cp)) {
            continue;
        }
        width += isWide(cp) ? 2u : 1u;
    }
    return width;
}

inline std::string padRight(std::string_view text, std::size_t width) {
    std::string result(text);
    const std::size_t current = displayWidth(result);
    if (current < width) result.append(width - current, ' ');
    return result;
}

inline std::string padLeft(std::string_view text, std::size_t width) {
    const std::size_t current = displayWidth(text);
    if (current >= width) return std::string(text);
    return std::string(width - current, ' ') + std::string(text);
}

inline std::string trim(std::string value) {
    const auto notSpace = [](unsigned char ch) {
        return ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n';
    };
    value.erase(value.begin(),
                std::find_if(value.begin(), value.end(), notSpace));
    value.erase(std::find_if(value.rbegin(), value.rend(), notSpace).base(),
                value.end());
    return value;
}

inline std::string actionText(ACTION action, bool chinese = true) {
    if (chinese) {
        switch (action) {
        case FOLD: return "弃牌";
        case CALL: return "跟注";
        case RAISE: return "加注";
        }
        return "未知";
    }
    switch (action) {
    case FOLD: return "Fold";
    case CALL: return "Call";
    case RAISE: return "Raise";
    }
    return "Unknown";
}

inline std::string streetText(const std::string& street,
                              bool chinese = true) {
    if (!chinese) return street;
    if (street == "preflop") return "翻前";
    if (street == "flop") return "翻牌";
    if (street == "turn") return "转牌";
    if (street == "river") return "河牌";
    if (street == "end") return "结算";
    return street;
}

inline std::string positionText(const std::string& position,
                                bool chinese = true) {
    std::string value;
    value.reserve(position.size());
    for (char ch : position) {
        if (std::isspace(static_cast<unsigned char>(ch)) == 0) {
            value.push_back(ch);
        }
    }
    if (!chinese) return value.empty() ? trim(position) : value;
    if (value == "SB") return "小盲";
    if (value == "BB") return "大盲";
    if (value == "D") return "庄家";
    if (value == "UTG") return "枪口";
    if (value == "MP") return "中位";
    if (value == "HJ") return "劫位";
    if (value == "CO") return "后位";
    if (value.rfind("UTG+", 0) == 0) return "枪口+" + value.substr(4);
    return trim(position);
}

inline std::string rankText(int rank) {
    if (rank < 0) return "?";
    return num2str(static_cast<CARDNUM>(rank));
}

inline std::string handTypeText(const HandTypeDisplayData& data,
                                bool chinese = true) {
    const auto defining = [&](std::size_t index) {
        return index < data.definingRanks.size()
            ? rankText(data.definingRanks[index])
            : std::string("?");
    };
    if (!chinese) {
        const std::string kicker =
            data.hasKicker() ? " (kicker " + rankText(data.kickerRank) + ")"
                             : std::string();
        switch (data.rank) {
        case HIGH_CARD: return "High: " + defining(0);
        case ONE_PAIR: return "Pair: " + defining(0) + kicker;
        case TWO_PAIR:
            return "Two Pair: " + defining(0) + " " + defining(1) + kicker;
        case THREE_OF_A_KIND: return "Trips: " + defining(0) + kicker;
        case STRAIGHT: return "Straight: " + defining(0) + "-high";
        case FLUSH: return "Flush: " + defining(0) + "-high";
        case FULL_HOUSE:
            return "Full House: " + defining(0) + " over " + defining(1);
        case FOUR_OF_A_KIND: return "Quads: " + defining(0) + kicker;
        case STRAIGHT_FLUSH:
            return data.royalFlush
                ? "Royal Flush"
                : "Straight Flush: " + defining(0) + "-high";
        }
        return "Unknown";
    }
    const std::string kicker =
        data.hasKicker() ? "（踢脚 " + rankText(data.kickerRank) + "）"
                         : std::string();
    switch (data.rank) {
    case HIGH_CARD: return "高牌 " + defining(0);
    case ONE_PAIR: return "一对 " + defining(0) + kicker;
    case TWO_PAIR:
        return "两对 " + defining(0) + " " + defining(1) + kicker;
    case THREE_OF_A_KIND: return "三条 " + defining(0) + kicker;
    case STRAIGHT: return "顺子 " + defining(0) + " 高";
    case FLUSH: return "同花 " + defining(0) + " 高";
    case FULL_HOUSE:
        return "葫芦 " + defining(0) + " 带 " + defining(1);
    case FOUR_OF_A_KIND: return "四条 " + defining(0) + kicker;
    case STRAIGHT_FLUSH:
        return data.royalFlush
            ? "皇家同花顺"
            : "同花顺 " + defining(0) + " 高";
    }
    return "未知牌型";
}

} // namespace holdem::cli

#endif
