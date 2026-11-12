# PTY 在线客户端同步测试

`two_client_sync.py` 用真实 `holdem_server` + 两个 PTY 终端里的
`holdem_cli` 跑一条长链路：

1. 启动服务器（随机端口，`--next-hand-delay-ms 60000` 关闭自动下一手）；
2. Alice 创建 9 人房（只用两个座位），Bob 用房码加入；
3. 两人入座、准备，Alice 开始游戏；
4. 第一手双方一路 Check/Call 到摊牌，逐步比对双方视图；
5. Alice 开下一手，第一行动玩家 Fold，验证弃牌者仍能看到自己的底牌、
   最后赢家不向对手亮牌；
6. 验证行动菜单各行等长对齐；
7. 验证 q/Esc 退出会先询问 y/N，取消后回到菜单；
8. Bob 确认退出，Alice 应看到其连接状态变化；
9. 输出 PASS/FAIL 汇总，并把双方原始终端输出写入 artifact 目录。

## 依赖

- Python 3
- `pexpect`：`python3 -m pip install pexpect`
- 构建目录里有 `holdem_cli` 与 `holdem_server`，且 `resources/` 已由
  CMake 复制到构建目录。项目需以 `HOLDEM_BUILD_CLI=ON` 和
  `HOLDEM_BUILD_SERVER=ON` 构建。

## 用法

```bash
python3 tests/pty/two_client_sync.py --build-dir build
# 或指定产物目录
python3 tests/pty/two_client_sync.py --build-dir build --artifacts /tmp/p3-sync
```

脚本退出码非 0 表示至少一项检查失败。它**不**注册进 CTest，因为它依赖
PTY 和真实终端时序，适合 UI/同步改动后的手动或夜间回归。

## 检查项

- 9 人房配置、空座位、双方准备/连接状态；
- 双方看到的房号、阶段、配置、底池、街道、公共牌、筹码/投入/动作列一致；
- 任意时刻恰有一个行动菜单，另一个客户端显示 `<active> is thinking...`；
- 第一手摊牌结果双方一致，未弃牌者可互相看到底牌；
- 弃牌者结束阶段仍能看到自己的底牌，对方看不到；
- 只剩最后赢家（其他人全部弃牌）时不向对手亮牌；
- 行动菜单各行等长对齐；
- q/Esc 退出需要 y/N 确认，取消后回到菜单；
- 对手退出后房主视图中的连接状态变化。

## 当前状态（2026-11-12）

初版测试发现 `hand_result` 偶发不显示，根因是“渲染完成”与“进入阻塞
菜单”之间的 generation 竞态。修复后：

- `waitMenu` 以渲染时的 generation 为基线，进入等待前和每轮循环都会
  比较；主循环渲染后也会再检查一次；
- 行动菜单改为可刷新按键循环，不再使用阻塞 `Choice`；
- `RemoteSession` 暂存结算时的 `room_state(Settled)`，等最终
  `roundEnded` 的 `table_view` 到达后一次性应用。

后续 UI 细节（最后赢家不亮牌、菜单等长对齐、q/Esc 退出确认）已加入
检查项。**Debug 与 Release 各跑一轮均为 107/107 通过。** 若脚本再次
失败，优先检查 `RemoteSession` 的 generation、`waitMenu` 基线、菜单
宽度计算与确认逻辑。完整报告见
`design-notes/p3-1-cli-sync-test-report.md`。
