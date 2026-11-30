#include "tableText.h"
#include "cliText.h"

#include <cassert>
#include <sstream>
#include <string>

namespace {

using namespace holdem;

TableSnapshot makeTable() {
    TableSnapshot table;
    table.stateCode = 1;
    table.state = "flop";
    table.pot = 12;
    table.dealerIndex = 0;
    table.activePlayerIndex = 1;
    table.humanPlayerIndex = 0;
    table.roundEnded = false;
    table.roundSettled = false;
    table.awaitingHumanAction = false;
    table.publicCards = {
        CardSnapshot{12, 2, true}, CardSnapshot{11, 1, true},
        CardSnapshot{10, 0, true}, CardSnapshot{}, CardSnapshot{}};

    PlayerSnapshot alice;
    alice.index = 0;
    alice.name = "Alice";
    alice.position = " S B ";
    alice.chips = 198;
    alice.committed = 2;
    alice.human = true;
    alice.handType = HandTypeDisplayData{ONE_PAIR, {12}, 11, false};
    alice.cards = {CardSnapshot{12, 0, true}, CardSnapshot{11, 3, true}};
    alice.lastAction = actInfo();
    table.players.push_back(alice);

    PlayerSnapshot bob;
    bob.index = 1;
    bob.name = "Bob";
    bob.position = " B B ";
    bob.chips = 198;
    bob.committed = 1;
    bob.active = true;
    bob.hasLastAction = true;
    bob.lastAction = actInfo(1, 0, CALL, 2);
    bob.cards = {CardSnapshot{}, CardSnapshot{}};
    table.players.push_back(bob);

    table.sidePots = {
        SidePot{10, {0, 1}},
        SidePot{2, {1}},
    };
    return table;
}

bool contains(const std::string& text, const std::string& needle) {
    return text.find(needle) != std::string::npos;
}

} // namespace

int main() {
    assert(holdem::cli::displayWidth("中文") == 4);
    assert(holdem::cli::padRight("中文", 6) == "中文  ");
    assert(holdem::cli::padLeft("7", 2) == " 7");
    assert(holdem::cli::positionText(" S B ") == "小盲");

    const TableSnapshot table = makeTable();
    std::ostringstream output;
    printTableSnapshot(output, table);
    const std::string text = output.str();

    assert(contains(text, "公共牌："));
    assert(contains(text, "阶段：  翻牌"));
    assert(contains(text, "底池：  12"));
    assert(contains(text, "主池："));
    assert(contains(text, "边池1："));
    assert(contains(text, "Alice"));
    assert(contains(text, "Bob"));
    assert(contains(text, "[ ??]"));
    assert(contains(text, "Bob 正在思考..."));
    assert(!contains(text, "你的牌型："));

    // 本地视角显示自己的牌型。
    TableSnapshot ownView = table;
    ownView.activePlayerIndex = 0;
    ownView.players[0].active = true;
    ownView.players[1].active = false;
    std::ostringstream ownOutput;
    printTableSnapshot(ownOutput, ownView);
    assert(contains(ownOutput.str(),
                    "你的牌型：一对 A（踢脚 K）"));

    // 摊牌后显示 Hand ended，隐藏牌由快照决定。
    TableSnapshot ended = table;
    ended.roundEnded = true;
    ended.stateCode = 4;
    ended.state = "end";
    ended.activePlayerIndex = -1;
    ended.players[1].cards = {
        CardSnapshot{9, 2, true}, CardSnapshot{8, 1, true}};
    ended.players[1].handType =
        HandTypeDisplayData{HIGH_CARD, {9}, -1, false};
    std::ostringstream endedOutput;
    printTableSnapshot(endedOutput, ended);
    const std::string endedText = endedOutput.str();
    assert(contains(endedText, "本手结束。"));
    assert(contains(endedText, "高牌 J"));

    // 牌型文本与 HandType::to_string 保持一致。
    assert(handTypeDisplayText(
               HandTypeDisplayData{HIGH_CARD, {12}, -1, false})
           == "高牌 A");
    assert(handTypeDisplayText(
               HandTypeDisplayData{TWO_PAIR, {12, 11}, 10, false})
           == "两对 A K（踢脚 Q）");
    assert(handTypeDisplayText(
               HandTypeDisplayData{FULL_HOUSE, {12, 11}, -1, false})
           == "葫芦 A 带 K");
    assert(handTypeDisplayText(
               HandTypeDisplayData{STRAIGHT_FLUSH, {12}, -1, true})
           == "皇家同花顺");

    return 0;
}
