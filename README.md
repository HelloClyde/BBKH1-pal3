# 仙剑3 · H1 兼容引擎

目标：步步高 H1 / Y100、V1.41 固件。由 PAL3 for 9588 P197 兼容引擎继续移植，使用 H1 原生 MIPS 接口、480×272 横屏、实体键盘、触摸及声音。

Git 源码树收录引擎源码、转换工具和验证说明；完整 BDA、主资源与可选人物 LOD 通过 Release 提供。游戏数据、字库、云图、文字及图标的权利归原权利人，源码许可证不适用于这些素材。

## 快速开始

当前源码补充了鉴宝、打苍蝇和露营的原版素材与交互、场景特效及五套天空盒，并恢复当铺和冶炼面板、剧情表情动画与搜宝鼠镜头提示；送衣按原版脚本自动交付。见 [原版表现对齐说明](docs/RETAIL_PRESENTATION.md)。这些更新需要配套 `PAL3VIS.PAK`、`PAL3UI.PAK` 和新清单；下方已发布版本的安装方式继续适用于其对应附件。

后续性能更新保持画质设置，省去镜头变化时的整屏地图复制并优化像素循环；真机城市移动约由 8.0 提升至 9.1 FPS，野外约由 8.3 提升至 8.8 FPS。测试条件与逐像素验证见 [无损性能更新](docs/PERFORMANCE-LOSSLESS-20261028.md)。这一轮只更新 BDA。

随后构建继续优化了平铺纹理坐标插值，保持原有颜色、深度和取样结果。两次真机移动路线平均约为城市 9.43 FPS、野外 9.10 FPS，室内约 13.47 FPS；属于小幅改善，测试条件和边界检查见 [纹理坐标性能记录](docs/PERFORMANCE-TILE-UV-20261029.md)。

RGB565 直接显示省去输出时的 32 位转换。该轮真机两次移动路线平均为城市 10.18 FPS、野外 9.88 FPS、室内 14.22 FPS，较当轮基线提升约 6%～9%；画质和资源不变，见 [显示路径与真机验证](docs/LCD565-INVESTIGATION-20261029.md)。

最新本地构建减少不透明地图取样的累加与寻址运算。同一程序两轮真机对照，城市、野外移动分别约快 2%、5%；正式程序复测约为城市 10.49 FPS、野外 10.31 FPS、室内 14.32 FPS，画质、资源和设置保持原样。测试范围及逐像素验证见 [不透明地图取样记录](docs/PERFORMANCE-RAW-OPAQUE-20261030.md)。

后续特效运算保持整数结果一致，室内同路线由约 14.4 FPS 提升至两轮约 17 FPS，城市、野外仍约 10 FPS；见 [精确特效除法优化](docs/PERFORMANCE-EFFECT-EXACT-20261030.md)。最新 [分项计时](docs/PERFORMANCE-CURRENT-MAP-20261030.md) 确认地图像素填充仍占主要耗时；未测出收益的实验保持关闭。

当前程序在主菜单「制作群」开头增加「H1 移植 / HelloClyde」，原版名单继续滚动显示。署名构建 SHA256 为 `d113acb17bafdcbab8dc17239e06b01f4b58e5919a3c7e7bf63febe168f93e86`，1,689,280 字节；3D 绘制路径与上述 D7 性能实测版本相同。

剧情接续修复补齐花楹的 B、F、T 表情贴图，解决 Q05 初遇花楹时换贴图失败、剧情输入持续锁定的问题。已有完整资源可只增加三份 P3A 并更新清单，BDA 不变；见 [剧情资源修复说明](docs/STORY_TEXTURES.md)。

后续剧情检查修正了学习特技的角色编号、隐藏主角的剧情指令、共享脚本中的无效 NPC 引用，以及缺失动作、不可达路径和越界退场的兼容处理。这轮需同时更新 BDA 和上述小资源补丁；电脑回归范围、结果与待验证分支见 [剧情检查记录](docs/PLOT-AUDIT-20261031.md)。

随后把保留的 15 个剧情起点逐项完成，并修复 Q08 剑选择分支重复移除灵珠时中止的问题；新版剧情指令对已不存在的物品按原规则跳过，交易扣除仍严格检查数量。结果与测试条件见 [剩余剧情判定](docs/PLOT-REMAINING-20261031.md)。这项修复需要更新 BDA。

同一新版普通 BDA 已在 H1 真机从用户提供的存档完成鉴宝、影片、花楹表情及返回永安当，确认可恢复移动并正常退出；原有存档、配置与日志已校验保留。具体范围见 [真机存档验证](docs/HARDWARE-STORY-20261031.md)。

完整安装包已支持 `A/` 程序与 `B/` 完整资源的分盘布局，含 LOD 和两份表现补充包；解压后把两个文件夹内的内容分别复制到对应盘根目录。打包工具 `tools/package_full_install.py` 绑定确切 BDA、资源库存及验证记录，明确标注真机或电脑验证范围，并逐个读回验证 ZIP 成员；不包含个人存档或配置。下方现有 Release 链接仍指向已发布的旧附件，新完整包不应与旧版资源混装。

技能资源另有共享贴图与独立帧无损重排的本地候选，从 990.9 MiB 精简至 814.2 MiB；已完成解码字节对比、主机回归和完整游戏电脑模型验证，物理 H1 性能尚待验收。格式、转换工具和更新顺序见 [技能紧凑存储](docs/SKILL_STORAGE.md)。

从 [v0.1.0-alpha.4 版本页面](https://github.com/HelloClyde/BBKH1-pal3/releases/tag/v0.1.0-alpha.4) 下载完整安装包或程序更新包。完整包包含当前配套资源与 LOD，展开约 814.2 MiB：将包内 `A/` 的内容复制到 A 盘根目录、`B/` 的内容复制到 B 盘根目录，不额外套一层目录。已有资源时可仅解压 `program.zip` 到程序所在盘根目录；新增音乐和技能表现需要新资源。默认关闭超频，设置及兼容规则见下文。当前程序和紧凑资源已通过主机/电脑模型验证，尚未完成本次真机验收。具体目录与校验见 [A/B 安装说明](docs/INSTALL_A_B.md)。下列本地构建会生成 `dist/仙剑3.bda`；CI 生成的 source-only ZIP 不含游戏数据。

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

程序复制到内置存储 `A:\应用\程序\仙剑3.bda`，刷新设备桌面后启动。完整配套资源放在 A 或 B 盘的 `应用\数据\游戏\PAL3\`，其中包含 `manifest.p3m`、`PAL3.PAK`、音频、影片及可选 `PAL3LOD.PAK`；当前源码的原版表现更新另有 `PAL3VIS.PAK`、`PAL3UI.PAK` 和送衣音效 `audio/sfx/wa007.p3w`。B 盘目录有 manifest 时整套优先读 B，不拼接另一盘的文件。**仅复制 BDA 不能运行游戏。** 已发布的基础资源加 LOD 约 665.8 MiB，含两份表现补充包合计约 680.7 MiB；A 盘空闲不足时使用 B。转换工具在 `tools/` 与 `tools/legacy_assets/`，原始、转换后的数据均须自行保留。

操作：W/S/A/D 移动，方向键旋转/俯仰镜头；室内遵循原版固定镜头预设。点击地面寻路并显示目的地；左下角司南显示方向，点击可恢复镜头。Enter/Z/空格确认，Esc/X 返回或取消，场景中仅 M 唤起菜单。游戏菜单的退出和小游戏退出返回主菜单；在主菜单离开游戏或按机身返回键退出应用。菜单和战斗可用方向键及触摸。音乐、音效默认 10%，已有配置保持用户设置。

系统页提供「CPU超频」：关闭、384 MHz、408 MHz 三档，默认关闭。选择后退出到 H1 桌面、重新打开程序生效。若开启超频后无法进入程序，删除当前资源盘 `应用\数据\游戏\PAL3\PAL3CFG.DAT` 即可关闭超频，存档不受影响。新目录配置保存的档位继续生效；兼容读取根目录旧配置时，画质、方向和音量保留，超频从关闭开始。设置只需更新 BDA；配置兼容及验证范围见 [超频设置说明](docs/CPU_CLOCK_SETTINGS.md)。

新存档写在当前资源盘的 `应用\数据\游戏\PAL3\`：20 个 `PAL3S000.DAT`…`PAL3S019.DAT`、相应缩略图 `PAL3P*.DAT` 和最新存档 `PAL3SAVE.DAT`。读档优先使用该目录，找不到编号存档时兼容 A 盘根目录的旧档；旧文件无需手动搬移，读取后再次保存才写入新目录。配置 `PAL3CFG.DAT` 也写在同一数据目录；新配置不存在时兼容读取 `A:\PAL3CFG.DAT`，保存设置时只写新目录。升级前保留这些文件；切换资源盘时也应保留原数据目录的存档和配置。规则与验证见 [存档目录说明](docs/SAVE_STORAGE.md)。已修复首次保存时 H1 拒绝 EOF 外定位的问题；此前只有 5,792 字节且没有主记录的未完成档无法自动恢复进度。

已发布的资源采用地图存储精简及视频重编码，含 LOD 的设备端资源从约 971.9 MiB 减至 665.8 MiB。地图还原数据一致，影片保持 480×272、15 FPS；当时安装后的全部 248 个文件已核对 SHA-256。本次补充资源不改变原主包、LOD、音频或影片内容。详情见 [地图存储与加载验证](docs/DEVICE_STORAGE.md) 和 [视频体积及画质对比](docs/VIDEO_STORAGE.md)。

## 截图

以下均为此前已验证版本在物理 H1 上的 480×272 截图，保留作界面参考。存档菜单和读取场景采用显式 M06 测试初始状态，不是用户的实际进度。静止 FPS 不代表移动性能。本次交互、滑雪和战斗取景检查见[交互修复验证](docs/INTERACTION_FIXES.md)。画面中的游戏素材权利归原权利人，不纳入源码许可证。

![H1 原版素材标题页](docs/screenshots/title.png)
![H1 保存成功及实际缩略图](docs/screenshots/save-menu.png)
![H1 从标题读取后的场景](docs/screenshots/loaded-scene.png)

## 依赖

| 用途 | 依赖 |
| --- | --- |
| 运行 | H1/Y100 V1.41、用户自己的合法游戏及配套转换资源 |
| SDK | `sdk/` 子模块，[H1 SDK](https://github.com/MrDefinition1999/bbk-h1-bda-sdk)，固定 `067fe072477861dfc8949d7b1a55279fb92d2548`，不使用 9588 SDK 二进制 |
| 构建 | Windows，MIPS GCC 15.2.0；下载地址与 SHA-256 在 `sdk.lock.json`，工具链不随发布包分发 |
| Python | 本机验证 Python 3.11.5；Pillow 12.3.0、pyelftools 0.33、LZ4 4.4.5，锁定于 requirements.txt |
| 素材生成 | 用户正版 Steam PAL3、外部 LZO2；读取 CPK 用 DLL，可通过 `--lzo` 指定，不打包 DLL |
| 可选转换 | FFmpeg/x264、NumPy，仅部分资源转换工具使用，不链接进 BDA |
| 验证 | 主机 GCC，执行不依赖商业资源的回归；完整 MIPS 模型另需 Unicorn 2.1.4、Capstone 5.0.9 及用户转换资源 |

### 无商业数据的 CI

```powershell
python tools/build.py --ci-fixtures --no-dist --output-dir build/ci-probe
python -m unittest discover -s tests -p 'test_*.py' -v
```

`--ci-fixtures` 用透明像素和空描述检查完整引擎编译；默认构建使用本地生成的原版 UI，缺少输入时会报错。main、PR、手动构建及标签工作流执行源码检查并生成 source-only ZIP。运行游戏请下载程序包和配套资源。详细验证范围见 [验证记录](docs/VALIDATION.md)。

## 感谢

- PAL3 for 9588 contributors：恢复的 P197 兼容引擎及原 Apache-2.0 署名，保留在 `reference/`。
- BBK H1 Native BDA SDK contributors；原 9588 SDK 作者 HelloClyde：接口、工具与历史开发基础。
- H1 PAL 音频端口贡献者与本工作区 H1 PS1 时钟实现：本机原生声音、可恢复时钟后端。
- Android/Hantro 及 tinyh264/h264bsd 贡献者：Apache-2.0 H.264 解码器，固定来源见 `reference/tinyh264/ORIGIN.json`。
- 原游戏开发者与原版素材作者；提供需求、设备和实际问题反馈的用户。

组合程序源码按 GPL-3.0-or-later 提供，原 Apache-2.0 文件保留原许可；第三方素材、字体、游戏数据与商标不因此获得再分发授权。见 [NOTICE](NOTICE.md)、[第三方说明](THIRD_PARTY.md) 和 [LICENSE](LICENSE)。
