# 仙剑3 H1 v0.1.0-alpha.2

本版精简设备端地图与视频资源，含人物 LOD 的安装占用从约 971.9 MiB 降至 **665.8 MiB**。程序延续首次存档及冷读取修复，支持 H1 / Y100 V1.41、480×272、实体键盘、触摸、声音及 A/B 盘资源加载。

- 地图采用现有 P3Z1/LZ4 存储，解码数据保持一致；三处 B 盘真机地图载入对照更快。
- 52 段影片从 Steam 原始素材重新编码，保持 480×272、15 FPS，视频占用从 236.7 MiB 降至 186.2 MiB。
- 整套资源已装入 H1，248 个文件的 SHA-256 均与发布输入一致；保留现有存档和配置。
- 更新 A/B 安装说明、资源压缩工具及画质验证记录。

| 附件 | 用法 |
| --- | --- |
| `BBKH1-pal3-v0.1.0-alpha.2-program.zip` | 解压到 A 盘根目录，得到 `A:\应用\程序\仙剑3.bda` |
| `BBKH1-pal3-v0.1.0-alpha.2-resources.zip` | 主资源展开约 583 MiB，整包解压到 A 或 B 盘根目录 |
| `BBKH1-pal3-v0.1.0-alpha.2-actor-lod.zip` | 可选人物 LOD，展开约 83 MiB，解压到同一资源盘根目录 |
| `H1PAL3.bda` | 与程序包中相同的完整 BDA，可改名为 `仙剑3.bda` 后手动安装 |
| `INSTALL-A-B.md`、`runtime-manifest.json`、`RUNTIME-SHA256SUMS.txt` | 安装说明、运行附件清单及 SHA-256 |
| `*-source-only.zip`、`source-manifest.json`、`SHA256SUMS.txt`、`RELEASE_NOTES.md` | 标签提交对应的源码、清单与校验记录 |

资源目录为所选盘的 `应用\数据\游戏\PAL3\`。两盘均有清单时优先读 B，整套资源使用同一盘；程序、存档和配置位于 A。升级时完整替换主资源包，保留自己的存档及配置。

程序 SHA-256：`8b9f6259067bd957dd332e6b69522fc48e33e9afaf374d18f326dae8dc46e1fc`。SDK 固定 `067fe072477861dfc8949d7b1a55279fb92d2548`。

验证细节见 [验证记录](https://github.com/HelloClyde/BBKH1-pal3/blob/v0.1.0-alpha.2/docs/VALIDATION.md)、[地图存储](https://github.com/HelloClyde/BBKH1-pal3/blob/v0.1.0-alpha.2/docs/DEVICE_STORAGE.md) 和 [视频体积与画质](https://github.com/HelloClyde/BBKH1-pal3/blob/v0.1.0-alpha.2/docs/VIDEO_STORAGE.md)。游戏素材权利归原权利人，源码许可证不适用于这些素材。
