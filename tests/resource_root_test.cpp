#include "resource_locator.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>

int main() {
    namespace fs = std::filesystem;

    const fs::path root = fs::temp_directory_path() / "holdem-resource-root-test";
    fs::remove_all(root);
    fs::create_directories(root / "resources");
    {
        std::ofstream probe(root / "resources" / "probe.txt");
        probe << "probe";
    }

    // 资源根目录指向工程/安装根：root/resources/probe.txt。
    holdem::resources::setResourceRoot(root);
    const fs::path fromProjectRoot =
        holdem::resources::locate("resources/probe.txt");
    assert(fs::equivalent(fromProjectRoot, root / "resources" / "probe.txt"));

    // 资源根目录直接指向 resources/：同样能解析 "resources/..." 前缀。
    holdem::resources::setResourceRoot(root / "resources");
    const fs::path fromResourcesRoot =
        holdem::resources::locate("resources/probe.txt");
    assert(fs::equivalent(fromResourcesRoot, root / "resources" / "probe.txt"));

    holdem::resources::setResourceRoot({});
    fs::remove_all(root);
    return 0;
}
