#ifndef HOLDEM_VERSION_H
#define HOLDEM_VERSION_H

// HOLDEM_VERSION_STRING 由 CMake 根据仓库根目录的 VERSION 文件注入。
// 保留回退值是为了让不经过 CMake 的静态分析或单文件编译仍能通过。
#ifndef HOLDEM_VERSION_STRING
#define HOLDEM_VERSION_STRING "1.0.0"
#endif

namespace holdem {

inline constexpr const char* kVersion = HOLDEM_VERSION_STRING;

} // namespace holdem

#endif // HOLDEM_VERSION_H
