# H1 A / B 盘安装

从 [v0.1.0-alpha.3 版本页面](https://github.com/HelloClyde/BBKH1-pal3/releases/tag/v0.1.0-alpha.3) 下载 `program.zip` 或 `H1PAL3.bda`，核对 `PROGRAM-SHA256SUMS.txt`。首次安装还需从 [v0.1.0-alpha.2](https://github.com/HelloClyde/BBKH1-pal3/releases/tag/v0.1.0-alpha.2) 下载 `resources.zip` 和可选的 `actor-lod.zip`，核对该页 `RUNTIME-SHA256SUMS.txt`（压缩包文件名均含版本前缀）。已有完整 v0.1.0-alpha.2 资源时仅替换 BDA，无需重新传输资源包。源代码 ZIP 不包含运行资源。

| 文件 | 解压位置 | 结果 |
| --- | --- | --- |
| program.zip | H1 A 盘根目录 | `A:\应用\程序\仙剑3.bda` |
| resources.zip | H1 A 或 B 盘根目录 | 所选盘的 `应用\数据\游戏\PAL3\manifest.p3m`、`PAL3.PAK`、`audio/`、`movie/` |
| actor-lod.zip（可选） | 与主资源相同的盘根目录 | 同一目录的 `PAL3LOD.PAK` |

主资源展开 611,258,370 字节（约 583 MiB），LOD 86,904,950 字节（约 83 MiB），资源合计约 665.8 MiB；程序另约 1.6 MB。A 盘空间不够时用 B；不要求把同一套数据复制两份。不要在解压路径里再增加一层压缩包文件名。

本版地图包、52 段视频及清单配套发布。升级主资源时完整覆盖 `resources.zip`，不要只换清单或只换部分影片。资源包不包含存档和配置。

启动时先查 B 盘的 manifest，存在则整套使用 B，否则使用 A。模型、贴图、文字、菜单、音频、影片、LOD 都跟随这一选择。不会将 B 盘的残包和 A 盘拼接；如需切回 A，先退出程序并移除 B 上残留的 manifest，或补齐 B 上完整资源。移动或卸载资源前保留自己的存档。

存档 `PAL3S000.DAT`…`PAL3S019.DAT`、缩略图 `PAL3P*.DAT` 与配置 `PAL3CFG.DAT` 仍在 A 盘根目录，不会跟随资源盘移动。运行附件没有个人存档或配置，升级不会要求删除这些文件。

刷新设备桌面后启动。W/S/A/D 移动、方向键转镜头、触摸地面寻路并显示目的地；点击左下角司南恢复镜头。M 菜单，Enter/Z/空格确认，Esc/X 取消；游戏菜单和小游戏的退出返回标题，机身返回键退出应用。滑雪使用 Z 加速、上方向键/X 跳跃、M 返回标题。默认新配置音量 10%。

本版已修复首次保存失败及随后读档返回标题的问题；旧版已产生的缺失主记录存档不能恢复丢失进度。A/B 行为已用确切完整 BDA 的文件系统模型验证；设备上已有 B 盘资源和存读档真机证据，未把模型结果冒充新的 A/B 真机矩阵或帧率测试。
