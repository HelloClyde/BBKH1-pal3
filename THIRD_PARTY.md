# 当前 H1 源码候选的来源与数据边界

| 组成 | 来源 / 许可 | 本次处理 |
| --- | --- | --- |
| 兼容引擎基础 | PAL3 for 9588 P197，Apache-2.0；原署名见 reference/NOTICE | 实际修改后的源码在 src/include/tools，保留 Apache 文本，不携带恢复 ZIP 或其他项目工作树 |
| H1 原生音频 | 本工作区 H1 PAL 音频端口，GPL-3.0-or-later | 组合程序按 GPL-3.0-or-later；不把该许可套在商业游戏数据上 |
| H1 时钟后端 | 本工作区 H1 PS1 实现，GPL-2.0-or-later | 保留代码及来源，组合使用 GPL-3.0-or-later；不升压 |
| H1 RGB565 显示后端 | 本工作区 H1 PS1 的 `src/lcd565.c`、`.h`，GPL-2.0-or-later | 适配为 `platform/pal3_lcd565.inc`、`.h`，保留许可；退出展开使用完整 RGB565，来源摘要见显示验证说明 |
| H1 SDK | bbk-h1-bda-sdk，Apache-2.0，067fe072477861dfc8949d7b1a55279fb92d2548 | sdk/ 固定子模块，未复制/发布整个开发工作区；其 NOTICE 保留于子模块 |
| H.264 | Android/Hantro 衍生 tinyh264/h264bsd，Apache-2.0；上游 524a702b6d98f8b9271238fdda9a064a1e6861e7 | source headers 与 reference/tinyh264/LICENSE、ORIGIN.json 保留，H1/MXU 改动在本源码中 |
| Python/Pillow/pyelftools | PSF / MIT-CMU / public domain，具体版本见 requirements | 仅构建工具，不打包解释器、DLL 或库二进制 |
| GCC/binutils | GNU 工具链及适用的 GCC Runtime Library Exception 3.1 | 安装脚本校验固定 ZIP 摘要；工具链不打包 |
| LZO2、FFmpeg/x264、NumPy | LZO2 GPL-2.0-or-later；FFmpeg 依构建为 LGPL/GPL，x264 GPL；NumPy BSD | 只在用户主机转换时使用，不打包工具、DLL 或编解码器二进制 |
| python-lz4 4.4.5 / LZ4 | Python 绑定 BSD-3-Clause；仅电脑侧可选编码依赖 | 生成已有 P3Z1 格式的地图存储，不链接进 BDA，不分发库二进制；解码仍由既有引擎实现 |

游戏字体、文字说明、云图、UI 图、图标、模型、脚本、音视频和转换后的资源包归原权利人。它们不在源码树及源码 ZIP 中；生成器从用户自己的正版安装写入忽略目录 private/。源码中的布局坐标和资源 ID 模板没有原版说明字符串或像素。完整 BDA 含这些本地数据，与主资源和 LOD 包作为用户授权的 Release 附件保存，不适用源码 GPL；素材的使用与分发须遵守原权利人的许可。

仅白名单 docs/screenshots/ 中的三张实际验证截图随源码保存，用于展示项目运行情况；画面中原版素材、名称与商标仍归原权利人，不适用项目 GPL。它们不充当可提取使用的游戏资源包。

测试 I/O 框架基于本工作区 tests/mips_smoke.py 的 H1 服务模型，已去除无关 ROM 生成依赖；测试只在内存中操作显式输入，不提供固件或商业资源。reference/THIRD_PARTY.md 是继承的 9588 历史记录，不是当前 H1 SDK 的依赖清单。

发布检查 tools/audit_source.py 拒绝生成素材目录、固件、存档、商业数据包、嵌入字库/云图、未批准的图像和编译成品进入源码候选；tools/verify_dist.py 只允许源码 ZIP、来源清单、发布说明及 SHA-256。合成 UI 的编译探针不作为可玩的 BDA 发布。
