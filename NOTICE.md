# PAL3 H1

本工程继续用户此前的 PAL3 for 9588（P197）兼容引擎，现接入 H1/Y100 V1.41 原生接口。
原工程的 Apache-2.0 许可证及署名保留于 `reference/LICENSE` 和 `reference/NOTICE`。
恢复归档只在开发者本地保留，候选收录实际引擎源码，不携带该 ZIP。

`platform/h1_audio.c` 改编自本工作区 `h1-pal/src/port/native_audio.c`，
采用 GPL-3.0-or-later。包含该模块的组合程序按 GPL-3.0-or-later 提供，全文见 `LICENSE`。
原有 Apache-2.0 文件保留其原许可证和署名。H1 SDK 位于固定子模块 `sdk/`，
构建直接引用其头文件；H1 版不链接 9588 固件地址或 9588 SDK 二进制。

`platform/pal3_lcd565.inc`、`.h` 改编自本工作区 H1 PS1 的 RGB565 LCD 所有权后端，
保留 GPL-2.0-or-later；组合程序按 GPL-3.0-or-later。来源摘要和适配说明见
`docs/LCD565-INVESTIGATION-20261029.md`。

H.264 视频解码使用 Android/Hantro 衍生的 tinyh264/h264bsd C 解码器（Apache-2.0），
固定于 `udevbe/tinyh264` 的 `524a702b6d98f8b9271238fdda9a064a1e6861e7`。
原许可、来源及 H1 适配记录保留于 `reference/tinyh264/`，原文件署名保留在源码中。
FFmpeg/x264 只用于本机离线转换，不随游戏程序发布。

游戏数据由本机用户已有的《仙剑奇侠传三》Steam 安装转换。游戏画面、文字、音乐、影片、
图标及字体的权利仍归各自权利人；本源码许可证不授予这些素材的再分发权。
完整资源包是用户本机生成的安装产物，经用户授权作为 Release 附件保存，不进入源码 Git 树或源码 ZIP。素材的使用与分发须遵守原权利人的许可。固件镜像仅用于独立本地验证，不上传。

本项目与游戏、设备或平台的权利人无隶属、授权背书关系。
