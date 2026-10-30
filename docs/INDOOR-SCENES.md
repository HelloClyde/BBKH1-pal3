# 室内场景镜头与背景

永安当餐厅是 `Q01/yn08`。Steam 原版 `Q01.cpk` 中的 SCN 场景类型为 1，天空盒编号为 0；进入餐厅的脚本过程 113 调用 `CameraDefault(1)`。

旧转换器把 SCN 头部 `+0x72` 的场景类型命名为 `global_scene_index`，但数值已经原样写入现有 PAK。运行时直接使用这个字段判断室内，无须重新分发资源包。类型 0 是室外，1 是室内，2 是迷宫。

室内采用固定镜头，方向键不改变视角；WASD 和触屏寻路仍可使用。剧情脚本的镜头旋转、移动及镜头栈继续工作。离开室内后按新场景类型恢复镜头。

原版镜头预设 1、2、3 的距离均为 688，俯角为 -0.34 弧度，水平角分别为 +0.580147445、-0.580147445、0 弧度；视场角参数为 24.05。预设由本地原版运行时 `0x41D100` 及其 `0x41C710` 矩阵计算核对，角色跟随高度偏移 32 由 `0x41BF9D` 的初始化值核对。H1 使用整数基向量，不在每帧进行浮点计算。

使用的原版运行时研究快照 SHA256：`1ef09ab486a26de4933e1b88b6d4a5973b75056b741d30a9bfa19b3647c787b1`。仓库不包含这份快照或原版可执行代码。

天空盒编号 0 表示没有天空盒。此类室内场景的几何之外清为黑色，替换旧版统一的蓝色渐变占位背景。

`platform/tests/indoor_scene_mips.py` 是离线模型检查：从真实 PAK 载入餐厅，在房间 9 个位置检查对联覆盖、黑色背景、室内按键限制、剧情镜头和室外旋转恢复。它产生的独立测试 BDA 不用于真机部署。真机只使用完整游戏 BDA，并保留用户存档和配置。

参考交叉核对：[PAL3.Unity SCN 读取](https://github.com/0x7c13/Pal3.Unity/blob/master/Assets/Scripts/Pal3.Core/DataReader/Scn/ScnFileReader.cs)、[镜头预设与操作限制](https://github.com/0x7c13/Pal3.Unity/blob/master/Assets/Scripts/Pal3.Game/Camera/CameraManager.cs)、[天空盒选择](https://github.com/0x7c13/Pal3.Unity/blob/master/Assets/Scripts/Pal3.Game/Scene/GameScene.cs)。具体常数以本地原版代码及数据为准。
