# 第三方版权与许可

本项目的 AGPL-3.0-only 授权只适用于本项目原创代码，不覆盖下列第三方内容。
第三方保留各自的版权与许可；分发时请同时保留本文件及 `licenses/` 中的原文。
源码中的上游版权声明也应保留。

| 组件 | 许可 | 源码或说明 |
| --- | --- | --- |
| EUI-NEO 原创代码 | Apache-2.0 | `external/EUI-NEO/LICENSE` |
| nlohmann/json | MIT | `external/json/LICENSE.MIT` |
| GLFW | Zlib | `external/EUI-NEO/3rd/glfw/LICENSE.md` |
| yyjson、MD4C、tray | MIT | 各自目录的 LICENSE 文件 |
| FreeType | FreeType License（本项目选择 FTL） | `packaging/licenses/FreeType-FTL.txt`；其他组件声明见其 LICENSE.TXT 及源文件 |
| libpng、zlib | 各自的 libpng、Zlib 许可 | 各自目录的 LICENSE 文件 |
| stb_image | MIT（双许可中选择 MIT） | `external/EUI-NEO/3rd/stb_image.h` 末尾 |
| glad / Khronos 头文件 | MIT / Apache-2.0 等上游声明 | glad 上游许可及 `KHR/khrplatform.h` 中的版权声明 |
| SDL2（Android） | Zlib | Gradle 获取的 SDL2 源码中的 LICENSE.txt |
| Font Awesome 7 Free 图标字体 | SIL OFL 1.1 | `packaging/licenses/Font-Awesome.txt` |

本软件部分使用 FreeType 项目（https://freetype.org）的成果。
软件还可能链接操作系统提供的库，或在平台打包时附带运行库，这些库遵循其各自许可。

## 字体及资源

EUI-NEO 自带的字体、图像和图标不自动适用 Apache-2.0 或本项目 AGPL。
字体文件保持上游原样，不修改其内部版权信息：

- 荆南俊俊体：Copyright (c) 2020 武汉光谷字造创意有限公司；
  [字体发布说明](https://www.maoken.com/freefonts/17414.html)。
- 优设标题黑：Copyright (c) YouShe Network Technology Co., Ltd；
  [作者发布说明](https://www.uisdc.com/uisdc-first-free-font)。
- Font Awesome：Copyright (c) Font Awesome；图标字体使用 SIL OFL 1.1。

中文字体按作者的免费商用声明使用，不能据此将字体本身重新许可为 AGPL。
字体的修改、独立销售与嵌入授权范围以上游条款为准。
