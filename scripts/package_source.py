#!/usr/bin/env python3
"""打包 Git 跟踪的源码（含子模块），排除构建产物、配置和宣传素材。"""

import argparse
from pathlib import Path
import subprocess
import tarfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="输出的 .tar.gz 路径")
    parser.add_argument("--sdl2", type=Path, required=True, help="已解压的 SDL2 源码目录")
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    status = subprocess.check_output(
        ["git", "submodule", "status", "--recursive"], cwd=root, text=True
    )
    if any(line.startswith(("-", "+", "U")) for line in status.splitlines()):
        parser.error("请先将所有子模块初始化到记录的提交")
    if not (args.sdl2 / "LICENSE.txt").is_file() or not (args.sdl2 / "CMakeLists.txt").is_file():
        parser.error("SDL2 源码目录缺少 LICENSE.txt 或 CMakeLists.txt")
    version = (root / "VERSION").read_text().strip()
    prefix = f"Bot-or-Fold-{version}"
    files = subprocess.check_output(
        ["git", "ls-files", "--recurse-submodules", "-z"], cwd=root
    ).decode("utf-8").split("\0")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tarfile.open(args.output, "w:gz") as archive:
        for name in sorted(set(filter(None, files))):
            archive.add(root / name, arcname=f"{prefix}/{name}", recursive=False)
        archive.add(args.sdl2, arcname=f"{prefix}/Android/.deps/SDL2-2.32.10")
    print(f"已生成含子模块和 SDL2 的源码包：{args.output}")


if __name__ == "__main__":
    main()
