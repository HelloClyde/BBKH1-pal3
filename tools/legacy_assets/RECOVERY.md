# PAL3 资源转换工具来源

本目录来自用户原 `pal3-for9588` 工程的 P197 最终工具，2026-10-23 从保存的开发会话逐条恢复。原目录已删除；恢复结果位于工作区 `tmp/pal3-recovery-research/recovered/pal3-for9588/tools`。

`pack_audio.py` 和 `pack_movie.py` 只增加 FFmpeg 解码/过滤各 2 线程限制。`../prepare_resources.py` 负责从保留的旧资源备份增量补齐主角和 NPC 动作、片头和高清影片，并执行原版源闭包与完整性审计。它不会写入 Steam 安装目录或旧备份。

`../native_movie_codec.c` 是主机上的可选编码加速器，输出仍为原 P3V v3 格式。启用前穷举检查全部 65,536 种 RGB565 值，并将 50 组边界、重复、相等及随机 delta 帧与恢复的 Python 编码器逐字节比较；未提供编译器时继续使用 Python。

使用用户自己已有的正版 Steam 安装进行本地转换：

```powershell
python -X utf8 h1-pal3/tools/prepare_resources.py `
  --install '你的 Steam PAL3 目录' `
  --backup '你的旧 PAL3 资源目录' `
  --lzo '你的 liblzo2-2.dll' `
  --phase all
```

默认输出 `h1-pal3/build/resources/PAL3`，验证与来源记录在 `h1-pal3/build/reports/resources`。可通过 `--phase seed/actors/movies/audit` 分阶段重跑；场景、脚本、UI、现有音轨和已有动作都从校验通过的备份复用。商业游戏资源仅存放于本机，不属于可公开的引擎源码。
