# 路线图

## 下一步 · 窗口帧间隔与关卡流程

1. 按[调试步骤](../testing/deep-dive-deep.md)在实际窗口重测 Deep-Dive Deep 的红色纽扣、水母和水流区域。先用 `--frame-log` 检查窗口呈现和首次纹理上传，再用 `--gx-profile` 区分 FIFO 消费与包间等待。重点核对首次载入多张 512 × 512 纹理时的峰值。
2. 从星星砖块后的水池继续到关卡结算，核对后续变形、特效和 HUD。保留[错误报告](../testing/README.md#运行时错误报告)，补充顶点数组与纹理读取快照，使关卡绘制可独立回放。
3. 核对过关存档、退出和重新加载。测试使用独立存档，保留正常游玩数据。

## 已验证 · AX 混音与主机播放

[AXWii 混音](../architecture/rk5e01.md#ax-混音与播放)已接入 AID 和 XAudio2。隔离存档的[音频回放](../testing/README.md#音频输出)覆盖标题、选档与 Patch Castle。待对照实机音色、音画同步和长时间播放稳定性，尤其是多相重采样使用线性插值时的差异。

## 已验证 · Deep-Dive Deep 水下性能

按 XFB 序号重放本地输入，已从 1 号档进入关卡并在水下经过高负载区域。[帧间隔与像素对照](../testing/performance.md#deep-dive-deep)覆盖 RAM 快速访问、GPU 快照、延迟读回、相邻绘制合并、位置矩阵上传、索引数组读取和纹理缓存淘汰。离屏样本接近 60 FPS，实际窗口及全关流程待核对。

## 已验证 · 南瓜场景向左切换地图

使用高进度 1 号档在游戏窗口向左移动，已通过先前中断的 [RGB565 纹理复制](../testing/README.md#南瓜场景的-rgb565-复制) 并进入左侧地图。该结果只覆盖这条路线，其他地图和纹理复制格式仍需逐项验证。

## 已验证 · 星星砖块和水池

键盘输入可卷起蓝色水滴怪并向上投掷。隔离存档回归已通过击碎砖块、收集星星和进入水池。窗口故障中捕获的位置投影纹理坐标由[合成测试](../testing/README.md#星星砖块与投影纹理)覆盖。下一次仍需在窗口里核对同一特效。

## 已验证 · 教学牌与帧间隔

Patch Castle 第一块教学牌在叠加高光前已有图案。按 XF 灯光和顶点法线计算高光后，角色与按键轮廓清晰可见。调度器按 VI 时序等待，DX11 追加写入顶点缓冲区，并预编译常用 TEV 变体。离屏测试的关卡帧间隔更稳定，窗口呈现和切换场景仍需分别核对。见[实测数据与旧工程对照](../testing/performance.md)。

## 已验证 · 进入 Patch Castle

从 Quilty Square 门口按 ↑ 并确认，已通过关卡加载，看到 READY? 和宝石计数。[离屏复测](../testing/README.md#进入-patch-castle)验证了向右移动、跳跃和镜头跟随。此处需要 GX 透明度比较及 TEV 独立缩放。另已在城堡前的对话中核对面剔除，王子眼睛周围的矩形暗块已消失。

## 已验证 · 键盘、标题与开场转场

[游戏构建](../build/README.md#本地游戏构建)保留 GX SDK 的 FIFO 路径。实测从 `__start` 进入 `main`，通过设备中断、IOS 读盘和 Windows Fiber 线程切换到达腕带与横握说明。窗口验证了首次建档、标题和选档。键盘模拟通道 0 的横握 Wii Remote，其他三个通道未连接。

[隔离存档回归](../testing/README.md#标题与跳过开场动画)验证了切换单人和双人选项、进入选档、返回标题、重新选档及跳过开场动画。跳过后已通过 [RGBA8 纹理复制和六级 TEV 绘制](../architecture/README.md#游戏显示复制)，到达城堡前的对话。实际双人游玩和实体手柄尚未验证。

## 已验证 · 合成 PowerPC 指令到 FIFO 回放

WiiCompiled 已将三段合成 PowerPC 指令翻译为 C++。LLVM-MinGW 编译生成的函数、批量注册表和静态间接分发表。寄存器、栈、访存和 MMIO 检查通过，两组完整 FIFO 样本与手写基线逐字节一致。六个 FIFO 写入符号由 `runtime` 唯一提供。见[CPU 与访存](../architecture/cpu.md)。

清空模拟内存后，WARP 和硬件显卡各自回放的像素与原图一致。未支持的 BP 写入在同一条命令失败，显示列表展开错误也能从原始数据块和读取快照复现。见[采集与回放](../architecture/README.md)和[验收命令](../testing/README.md)。

## 已验证 · 启动所需的主机符号、寄存器和内存布局

美版 Rev 0 的入口、初始寄存器和 DOL 段已静态核对。基线缺少的 13 个主机符号已由 `runtime` 提供。[合成启动测试](../testing/README.md#合成启动验证)覆盖 FPSCR、时基回绕、量化访存、SPR 1017 轮询和其余启动寄存器。

空替换清单全量翻译后，Debug 和 Release 完整链接均通过。两张表各含 32,737 项，旧清单排除的 31 个入口全部恢复。唯一未注册的直接目标为低内存调试钩子 `0x60`，保留缺失目标诊断。该结果用于对照，见[静态核对与链接证据](../architecture/rk5e01.md)。

[启动内存测试](../testing/README.md#启动内存验证)已用合成数据核对 10 个 DOL 段、低内存、IOS56 布局和重置后再次装载。`_sdata2` 位于 BSS 总范围内，两次装载均保留全部初始化字节。

## 后续里程碑

1. **核对显示与声音。** 对照 VI 场地址和 XFB 内容，核对帧切换、游戏侧读回、AX 混音、声音输出和中断调度节奏。
2. **验证游戏流程。** 从第一关继续到变身、Boss 和其他过场，逐项核对画面、操作、声音及重启读档。
3. **测量下一个 GX SDK 入口。** `GXLoadPosMtxImm` 已接入。 在函数入口测次数和耗时，FIFO 操作码计数无法还原 SDK 调用频率。每次核对一个 RK5E01 入口的地址和 ABI，使用与 FIFO 共用的状态。对照命令顺序、内存可见性、中断和像素，保留 FIFO 回退。

## 旧工程参考

以下路径相对 `kirby-epic-yarn-recomp`（`2e9a279` 加本地修改）。沿用实现时核对 RK5E01 地址、调用约定和许可，已移植部分见 [runtime/NOTICE](../../runtime/NOTICE) 和 [gx/NOTICE](../../gx/NOTICE)。

| 任务 | 对照源码 | 核对重点 |
| --- | --- | --- |
| 输入 | `runtime/native-src/input/wpad.cpp`、`runtime/src/input/` | 横握方向、按键映射、采样环和完成回调 |
| 音频 | `runtime/src/devices/ax.cpp`、`patches/wiicompiled/04-ax-hardware.patch` | 任务消息和混音输出顺序，保留 DMA 与中断检查 |
| GX | `runtime/src/graphics/pos_matrix.cpp`、`runtime/src/graphics/gx_draw.cpp`、`docs/scene-bench.md` | 矩阵上传先写 5 字节头再读 48 字节矩阵，索引数组按最大引用下标限定范围。纹理与调色板比较内容快照，性能在 DX11 上重新测量 |
