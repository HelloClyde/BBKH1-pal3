# H1 视频占用精简

52 段影片直接从用户的 Steam 原始 Bink 资源重新编码，未对现有有损 H.264 二次转码。保持原有裁切、480×272、15 FPS、全部 32,430 帧及独立音轨。

| 项目 | 原资源 | 精简资源 |
| --- | ---: | ---: |
| 52 段视频 | 248,248,791 字节 / 236.75 MiB | 195,213,047 字节 / 186.17 MiB |
| 含此前地图精简的整套资源 | 751,199,102 字节 / 716.40 MiB | 698,163,320 字节 / 665.82 MiB |

视频减少 50.58 MiB（21.36%）；整套资源合计还包含 manifest 减少的 38 字节。这是安装后的文件大小，FAT 分配簇会有少量取整差异。2026-10-27 已把地图精简包及本页的视频资源安装到 H1 的 B 盘，整套资源从此前约 971.87 MiB 降至 665.82 MiB。

## 编码与画质

选择保守档：保留 CRF 23 和 ultrafast 的整数运动、16×16 预测；电脑端加入 40 帧码率预分析、强度 0.8 的自适应量化、系数删减，把关键帧间隔从 30 改为 60。实际编码参数逐片核对为 CAVLC、单参考帧、I/P、无 B 帧、无加权预测、无去块滤波、无 8×8 变换、subme=0；没有引入更多参考帧或分数像素运动搜索。

原始 Bink 经同一裁切、缩放及帧率过滤后作为画质参照，全片逐帧比较结果：

| 指标 | 此前 H.264 | 精简版 |
| --- | ---: | ---: |
| 平均 SSIM（按帧加权） | 0.97654 | 0.97299 |
| PSNR（按均方误差合并） | 41.84 dB | 40.60 dB |

单片平均 SSIM 最大下降 0.007153。指标不是“画质百分比”，也不能代替观看。检查了片头、人物、暗部、闪电、法阵和指标下降较大的五段影片；480×272 下主体与文字保持清楚，纹理和烟雾有轻微变化。更高压缩档在三段样本中能省约四分之一，但指标下降更多，因此没有用于此候选。

## 验证与限制

- 52 段共 32,430 帧均由游戏的 C 解码器完整解码，YUV 逐帧与 FFmpeg 解码同一候选码流的结果一致。这证明解码正确，不代表有损转码与原 Bink 完全一致。
- 画质测量的 Annex B 输入与实际 P3V 中的所有访问单元做 SHA-256 绑定；检查 P3V 头、长度、CRC、帧数、源 Bink SHA 和 manifest 记录。
- 195 个其他实际资源文件逐字节哈希一致，包括地图 PAK、人物 LOD 和 193 条音轨；所有非视频 manifest 项保留。
- 原生 MIPS 播放回归通过 63 项、659 个断言：52 段片头、6 段片中 GOP、跳过、损坏文件、旧格式等。对照 RGB565 完全一致，句柄及内存无残留，模拟时钟寄存器恢复。测试框架补齐了现有 408 MHz 游戏构建所需的 MMIO 模型。
- 一次 5 秒宿主执行切片的 Unicorn 运行出现 `UcError`，同一构建重跑通过；改为 20 秒切片后又通过。尚未确认该模型异常的根因，也未在物理 H1 验证新视频；不能据此宣称真机速度不变或已完成播放稳定性验收。

生产 BDA 和运行时源码没有更改，原 BDA 的 SHA-256 仍为 `8b9f6259067bd957dd332e6b69522fc48e33e9afaf374d18f326dae8dc46e1fc`。

2026-10-27 安装时先通过 H1Debug 完成地图包及 18 段视频的原生 CRC 事务；用户切换到 USB 磁盘模式后，核对 BBK NAND/SD 的设备身份，用磁盘方式补齐剩余 35 个文件，最后替换 manifest。设备上全部 248 个资源文件的 SHA-256 与本地精简包一致，合计 698,163,320 字节。存档、配置、原性能日志和生产 BDA 的哈希保持不变。复制验收已完成，新视频的物理播放速度验收仍待恢复调试连接；文件校验不能代替播放测试。

## 本地输出及重建

候选完整资源目录为 `build/device-video-compact/PAL3/`，其中含之前已验证的地图精简 PAK。视频编码报告在 `build/device-video-compact/extraction.json`，全片画质及文件核对在 `verification.json`，MIPS 报告在 `build/movie-storage-codec-mips/verification.json`。所有游戏资源、原始影片和对照截图均在忽略目录内，不提交到源码 Git。

```powershell
python tools/reencode_movies480.py --install 'PATH/TO/Steam/PAL3' --base build/device-compact/PAL3 --output build/device-video-compact/PAL3 --work build/movie-compact-encode --report build/device-video-compact/extraction.json --storage-profile compact --crf 23
python tools/verify_movie_storage.py --original-work 'PATH/TO/original-movie480-work'
python platform/tests/movie_codec_mips.py --resources build/device-video-compact/PAL3 --output-dir build/movie-storage-codec-mips
```

对已有资源做更新时需要成套替换 `movie/` 的 52 个 P3V 和配套 `manifest.p3m`，无需更换 BDA 或音频。原版本保留在电脑上。安装记录及逐文件 SHA-256 在忽略目录 `build/hardware-resource-update-20261027/usb-copy-verification.json`；原生 CRC 回执同目录保留，后续磁盘补齐没有重复写入已完成的地图。`v0.1.0-alpha.2` 运行附件使用上述精简资源。
