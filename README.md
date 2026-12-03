# 仙剑3 · H1 兼容引擎

面向步步高 H1 / Y100、V1.41 固件，支持 480×272 横屏、实体键盘、触摸与声音。基于 PAL3 for 9588 P197 兼容引擎，由 HelloClyde 移植维护。

## 下载与安装

从 [v0.1.0-alpha.4 发布页](https://github.com/HelloClyde/BBKH1-pal3/releases/tag/v0.1.0-alpha.4) 下载：

1. **首次安装**：解压 `full-install.zip`，将 `A/`、`B/` 内的内容分别复制到对应盘根目录。
2. **更新程序**：已有资源时，解压 `program.zip` 替换 `应用\程序\仙剑3.bda`；新增音乐与技能表现需要配套新资源。
3. 刷新设备桌面，打开「仙剑3」。

完整资源含 LOD，设备端占用约 **814.2 MiB**。资源可整套放在 A 或 B 盘的 `应用\数据\游戏\PAL3\`；两盘都有资源清单时优先 B，不混读两盘。仅复制 BDA 无法运行游戏。详细路径与校验见 [安装说明](docs/INSTALL_A_B.md)。

当前版本为预发布，已通过 CI、主机与电脑模型验证，尚未完成本轮真机验收；范围见 [验证记录](docs/VALIDATION.md)。

## 操作与设置

W/S/A/D 移动，方向键调整镜头，点击地面寻路，点击左下角司南恢复镜头。M 打开菜单，Enter/Z/空格确认，Esc/X 取消；菜单退出返回主菜单，机身返回键退出应用。滑雪使用 Z 加速、上方向键/X 跳跃、M 返回主菜单。

音乐、音效默认 10%，**超频默认关闭**；可在设置选择 384/408 MHz，退出到桌面后重新打开生效。若开启后无法启动，删除资源数据目录内的 `PAL3CFG.DAT` 即可关闭超频，存档不受影响。

存档、缩略图和配置保存在当前资源盘的 `应用\数据\游戏\PAL3\`，兼容读取 A 盘根目录旧文件；保存只写新目录。旧根目录配置保留画质、方向和音量，超频需重新选择保存。详见 [存档说明](docs/SAVE_STORAGE.md) 与 [超频设置](docs/CPU_CLOCK_SETTINGS.md)。

## 截图

此前版本的 H1 真机截图，仅作界面参考。

![H1 主菜单](docs/screenshots/title.png)
![H1 游戏场景](docs/screenshots/loaded-scene.png)

## 从源码构建

需要 Windows、Python 3.11、MIPS GCC 15.2.0，以及用户自己的正版游戏与 LZO2。固定的 [H1 SDK](https://github.com/MrDefinition1999/bbk-h1-bda-sdk) 和工具链信息见 [sdk.lock.json](sdk.lock.json)，Python 依赖见 [requirements.txt](requirements.txt)。

```powershell
git submodule update --init sdk
python -m pip install -r requirements.txt
python tools/install_toolchain.py
python tools/generate_private_ui.py --install 'D:\Games\PAL3' --lzo 'C:\msys64\ucrt64\bin\liblzo2-2.dll'
python tools/build.py
```

输出为 `dist/仙剑3.bda`。从源码 ZIP 构建时，先用 `python tools/bootstrap_sdk.py` 代替子模块初始化。原版界面素材在本机 `private/` 生成；不含这些素材的 CI 编译只作源码检查，不能作为可玩程序分发。

## 文档与来源

- [更新说明](RELEASE_NOTES.md) · [原版表现](docs/RETAIL_PRESENTATION.md)
- [音乐与技能资源](docs/RETAIL_MUSIC_EFFECTS.md) · [资源无损精简](docs/SKILL_STORAGE.md)
- [验证记录](docs/VALIDATION.md) · [其他开发记录](docs/)

感谢上游 PAL3 for 9588 引擎、H1 SDK、Android/Hantro 与 tinyh264/h264bsd 的贡献者，以及原游戏作者和提供测试反馈的玩家。完整来源与署名见 [NOTICE](NOTICE.md) 和 [第三方说明](THIRD_PARTY.md)。

组合程序源码按 [GPL-3.0-or-later](LICENSE) 提供，上游文件保留原许可；游戏素材、字体和商标的权利归原权利人，源码许可证不适用于这些素材。
