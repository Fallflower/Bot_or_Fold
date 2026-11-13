# P4 多桌与慢客户端回归

## 多房间/Bot 压测

`multi_room_soak_test` 默认创建 6 个房间，交替使用 Standard 与 Short Deck，
每房 2 名真人 + 4 个 Bot，驱动完成一手并校验：

- 每个房间的 `roomCode` 只出现在自己的牌桌视图中；
- 双方 `handId` 一致、牌桌始终 6 人；
- Standard / Short Deck 模式互不串扰；
- 服务端连接数、会话数、房间数符合预期。

```bash
# CTest 默认规模
ctest --test-dir build -R multi_room_soak --output-on-failure

# 50 桌 × 6 座位 = 100 条并发连接（单手）
HOLDEM_SOAK_ROOMS=50 ./build/multi_room_soak_test
```

## 慢客户端

`slow_client_test` 让一个只发送、不读取的原始 TCP 客户端进入房间；另一名
正常玩家仍能完成整手牌。服务端每条连接使用独立写线程和有界发送队列
（256 帧），队列溢出时只断开该连接，不会阻塞牌桌调度线程。

```bash
ctest --test-dir build -R slow_client --output-on-failure
```

## 服务端指标与复盘

```bash
./build/holdem_server --bind 127.0.0.1 --port 7777 \
  --hand-history /tmp/holdem_history.jsonl \
  --stats-interval-ms 5000
```

- `stats` 行为 JSON：`connections`、`sessions`、`rooms`、`rssBytes`。
- `hand-history` 每手追加一行 JSONL，包含 `handId`、`seed`、座位、
  行动序列、结算结果与最终筹码，供离线复盘。
