> 历史 P197/9588 资料，保留原归属。H1 当前依赖、截图例外和发布范围以根目录 THIRD_PARTY.md 为准。

# 第三方资料与工具依赖

本清单覆盖 PAL3 for 9588 源码、目标端 BDA 和本机资源转换流程。项目本体使用
Apache License 2.0；下列组件仍服从各自许可证，不能由本项目重新授权。本文件是发布审计
记录，不是法律意见。

## 会参与构建或转换的外部组件

| 组件 | 用途与边界 | 许可证/版本 | 发布处理 |
| --- | --- | --- | --- |
| [BBK 9588 Native BDA SDK](https://github.com/HelloClyde/bbk9588-bda-sdk) | 公开 BDA 头、打包器、模拟器 NAND 工具和交叉工具链引导；锁定 commit `ac4558a4c7d8ffbadf8de8f227cb9869e44d716c`，只下载到 `.deps/` | Apache-2.0；其 `LICENSE`、`NOTICE`、`DATA_NOTICE.md` 的 SHA-256 已写入 `deps.lock.psd1` | SDK 源码不进入本项目源码包；含 SDK 材料的 BDA 发布保留本项目 `LICENSE`/`NOTICE` 及 SDK 归属声明 |
| [Python](https://docs.python.org/3/license.html) | 主机构建、转换与测试；目标设备不依赖 Python | PSF License Version 2；当前验证 3.11.5 | 外部解释器，不打包 |
| [Pillow](https://github.com/python-pillow/Pillow/blob/main/LICENSE) | 主机贴图、字体和图像转换；唯一的 PyPI 运行依赖 | MIT-CMU；`requirements-build.txt` 锁定 12.3.0 | 外部 Python 包，不打包到 BDA 或源码发布物 |
| [LZO](https://www.oberhumer.com/opensource/lzo/) | 通过 `ctypes` 调用用户提供的 `lzo1x_decompress`，只读取正版 CPK | GPL-2.0-or-later；当前验证 MSYS2 lzo 2.10-3 | DLL/源码不由本项目下载或打包；BDA 不链接 LZO。任何将 DLL 与发布物合并分发的方案必须另行履行 GPL |
| [FFmpeg](https://ffmpeg.org/legal.html) | 作为独立子进程解码用户正版安装中的 MP3/Bink；可用 `--ffmpeg` 显式选择 | 默认 LGPL-2.1-or-later；启用 GPL 组件的构建变为 GPL-2.0-or-later。当前本机 5.1.2 构建启用了 GPL | 可执行文件和 codec 不打包。发布工具只记录外部要求，不复制 FFmpeg |
| [GNU GCC/binutils](https://www.gnu.org/licenses/gcc-exception.html) | SDK 下载的 MIPS 交叉编译器/链接器；位于 `.deps/.../.toolchain` | 工具本体服从 GNU 许可证；适用文件带 GCC Runtime Library Exception 3.1 | 工具链不打包；目标码可按项目许可证分发，仍保留适用第三方声明 |

`tools/pal3_storage.py` 和目标端解码器独立实现公开的 LZ4 block sequence 语法；项目不导入、
链接或分发 `liblz4` 代码。Bink SDK 也不是依赖，转换器只把用户文件交给外部 FFmpeg 进程。

## 格式与行为研究资料

- [OpenPAL3](https://github.com/dontpanic92/OpenPAL3) 的仓库包含 GPL-3.0 和 MIT 许可材料。
  本项目只把它列为外部格式/行为研究线索，没有导入模块、复制源文件或链接其代码。若未来
  直接复用，必须逐文件确认来源并重新完成兼容许可审查，不能继续沿用当前结论。
- [Pal3.Unity](https://github.com/0x7c13/Pal3.Unity) 以 GPL-3.0 发布；本轮行为
  核对固定在 commit `cfed96a21fde248e93e64a47d465b2a9f839ccf8`。本项目只用它佐证
  SCN type-23 开关与链接物件的原版语义，没有复制、改写、导入或链接其代码。
  若未来直接复用，必须改按 GPL-3.0 兼容条件重新审查发布方案。
- PAL3 零售程序、CPK/RST、模型、场景、脚本、贴图、字体、音频和影片均是用户本机正版
  安装中的商业数据。项目只在本地只读解析并生成忽略目录下的私有转换物；Apache-2.0
  不覆盖这些数据。
- BBK 固件、NAND、原机应用、字典和设备资源不属于 SDK 的 Apache-2.0 授权范围，也不进入
  本项目源码或发布物。

## 发布停止条件

源码发布和二进制发布都必须通过 `tools/audit_release.py`。任何 CPK、PAL3 原格式、转换后的
P3 pack、音视频、图像、存档、日志、NAND、外部 DLL/EXE 或 SDK/toolchain 文件进入候选包，
均为阻断错误。若新增非标准库 Python import、外部静态/动态链接库、复制的格式实现或新的
研究资料，必须先更新本清单、锁定许可证证据并重新审查后才能发布。
