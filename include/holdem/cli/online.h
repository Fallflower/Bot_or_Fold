#ifndef HOLDEM_CLI_ONLINE_H
#define HOLDEM_CLI_ONLINE_H

namespace holdem::cli {

// 在线 CLI 入口。支持 --connect、--name、--room、--create 等参数。
int runOnlineCli(int argc, char** argv);

} // namespace holdem::cli

#endif
