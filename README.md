# 仙剑3 · H1 兼容引擎

目标：步步高 H1 / Y100、V1.41 固件。由 PAL3 for 9588 P197 兼容引擎继续移植，使用 H1 原生 MIPS 接口、480×272 横屏、实体键盘、触摸及声音。

本仓库按用户要求先设为 **私有**。Git 源码树只收录引擎源码、转换工具和验证说明；用户授权备份的完整 BDA、主资源与可选人物 LOD 作为私有 Release 附件单独保存。商业游戏数据、字库、云图、文字及图标不因此适用源码许可证。已验证版本移动约 7.68–8.18 FPS，尚未达到 15 FPS，也未自然全流程通关。

## 快速开始

具有仓库权限时，从 [v0.1.0-alpha.1 私有版本页面](https://github.com/HelloClyde/BBKH1-pal3/releases/tag/v0.1.0-alpha.1) 下载程序包、主资源包和可选 LOD。`program.zip` 解压到 A 盘根目录；`resources.zip` 整包解压到 A 或 B 盘根目录，可选 `actor-lod.zip` 解压到同一资源盘。具体目录、容量和校验见 [A/B 安装说明](docs/INSTALL_A_B.md)。下列本机私有构建会生成 `dist/仙剑3.bda`；CI 生成的 source-only ZIP 始终不含商业游戏数据。

```powershell
git submodule update --init sdk
python -m pip install -r requirements.txt
python tools/install_toolchain.py
python tools/generate_private_ui.py --install 'D:\Games\PAL3' --lzo 'C:\msys64\ucrt64\bin\liblzo2-2.dll'
python tools/build.py
python sdk/scripts/extract_bda_icons.py dist/仙剑3.bda -o build/icons
```

使用源码 ZIP 时没有 Git 子模块元数据，先运行 `python tools/bootstrap_sdk.py`，再执行其余依赖安装与构建命令。

`private/` 只保留在用户本机，生成器只读正版安装，不修改 Steam 或已有资源包。菜单字库、云图和说明文字会在这里重建；`private/icon.png` 可由用户提供，否则提取原版 `icon.ico`，已有图标不会被自动覆盖。自定义工具链可用 `H1_GNU_BIN` 或 `--toolchain`，SDK 可用 `--sdk` 指定；均无需开发者目录。

程序复制到内置存储 `A:\应用\程序\仙剑3.bda`，刷新设备桌面后启动。完整配套资源放在 A 或 B 盘的 `应用\数据\游戏\PAL3\`，其中包含 `manifest.p3m`、`PAL3.PAK`、音频、影片及可选 `PAL3LOD.PAK`；B 盘目录有 manifest 时整套优先读 B，不拼接另一盘的文件。**仅复制 BDA 不能运行游戏。** 主资源约 889 MiB，可选 LOD 约 83 MiB，A 盘空闲不足时使用 B。已有资源用户可沿用配套版本；转换工具在 `tools/` 与 `tools/legacy_assets/`，原始、转换后的数据均须自行保留。

操作：W/S/A/D 移动，方向键旋转/俯仰镜头，点击地面寻路；Enter/Z/空格确认，Esc/X 返回，M 打开菜单，机身返回键退出。菜单和战斗可用方向键及触摸。音乐、音效默认 10%，已有配置保持用户设置。

存档在 A 盘根目录：20 个 `PAL3S000.DAT`…`PAL3S019.DAT`，缩略图为相应 `PAL3P*.DAT`；配置 `PAL3CFG.DAT`。升级前保留这些文件。已修复首次保存时 H1 拒绝 EOF 外定位的问题；此前只有 5,792 字节且没有主记录的未完成档无法自动恢复进度。

设备端地图存储精简候选可将主资源加 LOD 从约 971.9 MiB 减至 716.4 MiB，现有正式 BDA 即可读取；三个 B 盘真机载入样本更快，详见 [设备端占用与验证范围](docs/DEVICE_STORAGE.md)。此项与电脑上的 ZIP/XZ 下载压缩不同，候选尚未替换当前 Release 附件。

## 截图

以下均为物理 H1 的 480×272 截图，不是宣传效果图。标题来自本项目同界面版本；存档菜单和读取场景来自本次修复 BDA 的显式 M06 测试初始状态，不是用户的实际进度。静止 FPS 不代表移动性能。画面中的游戏素材权利归原权利人，不纳入源码许可证。

![H1 原版素材标题页](docs/screenshots/title.png)
![H1 保存成功及实际缩略图](docs/screenshots/save-menu.png)
![H1 从标题读取后的场景](docs/screenshots/loaded-scene.png)

## 依赖

| 用途 | 依赖 |
| --- | --- |
| 运行 | H1/Y100 V1.41、用户自己的合法游戏及配套转换资源 |
| SDK | `sdk/` 子模块，[H1 SDK](https://github.com/MrDefinition1999/bbk-h1-bda-sdk)，固定 `067fe072477861dfc8949d7b1a55279fb92d2548`，不使用 9588 SDK 二进制 |
| 构建 | Windows，MIPS GCC 15.2.0；下载地址与 SHA-256 在 `sdk.lock.json`，工具链不随发布包分发 |
| Python | 本机验证 Python 3.11.5；Pillow 12.3.0、pyelftools 0.33，锁定于 requirements.txt |
| 私有数据生成 | 用户正版 Steam PAL3、外部 LZO2；读取 CPK 用 DLL，可通过 `--lzo` 指定，不打包 DLL |
| 可选转换 | FFmpeg/x264、NumPy，仅部分资源转换工具使用，不链接进 BDA |
| 验证 | 本机 GCC 16.1.0 的 4 个存档测试；完整 MIPS 模型另需 Unicorn 2.1.4、Capstone 5.0.9 及用户转换资源 |

### 无商业数据的 CI

```powershell
python tools/build.py --ci-fixtures --no-dist --output-dir build/ci-probe
python -m unittest discover -s tests -p 'test_save_*.py' -v
```

`--ci-fixtures` 用透明像素和空描述验证完整引擎能从源码编译，**不是可玩的游戏发行包，也不能冒充原版素材验收**。默认私有构建若缺少实际 UI 数据会明确失败。main/PR/手动构建及标签工作流只处理源码；完整私有附件使用已校验、已真机验证的 BDA 单独上传，不把 CI 探针当作可玩程序。详细验证范围见 [验证记录](docs/VALIDATION.md)。

## 感谢

- PAL3 for 9588 contributors：恢复的 P197 兼容引擎及原 Apache-2.0 署名，保留在 `reference/`。
- BBK H1 Native BDA SDK contributors；原 9588 SDK 作者 HelloClyde：接口、工具与历史开发基础。
- H1 PAL 音频端口贡献者与本工作区 H1 PS1 时钟实现：本机原生声音、可恢复时钟后端。
- Android/Hantro 及 tinyh264/h264bsd 贡献者：Apache-2.0 H.264 解码器，固定来源见 `reference/tinyh264/ORIGIN.json`。
- 原游戏开发者与原版素材作者；提供需求、设备和实际问题反馈的用户。

组合程序源码按 GPL-3.0-or-later 提供，原 Apache-2.0 文件保留原许可；第三方素材、字体、游戏数据与商标不因此获得再分发授权。见 [NOTICE](NOTICE.md)、[第三方说明](THIRD_PARTY.md) 和 [LICENSE](LICENSE)。
