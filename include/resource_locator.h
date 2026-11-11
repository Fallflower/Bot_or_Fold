#ifndef HOLDEM_RESOURCE_LOCATOR_H
#define HOLDEM_RESOURCE_LOCATOR_H

#include <filesystem>
#include <string>

namespace holdem::resources {

// 显式资源根目录。服务端应在加载牌型表前设置，避免依赖进程工作目录。
// root 等价于“原工作目录”：locate("resources/x.bin") 会先尝试 root/resources/x.bin。
void setResourceRoot(const std::filesystem::path& root);
std::filesystem::path resourceRoot();

// Resolve a project resource relative to the runtime resource root.
// The returned path is suitable for std::ifstream on desktop and Android.
std::filesystem::path locate(const std::string& relativePath);

} // namespace holdem::resources

#endif
