# 路线图

## 下一步 · 从腕带提示到标题

当前 [WPAD 设备](../../runtime/src/devices/wpad.cpp)的四个通道都返回未连接状态。`WPADSetSamplingCallback` 只保存回调地址，自动采样缓冲区也只写入初始的未连接报告。先验证游戏能收到输入，再判断继续启动还缺哪些条件。

1. **接通一个 Wii Remote。** 先用合成输入让通道 0 连接，保留其余通道的未连接行为。让 `WPADProbe`、`WPADRead` 和自动采样缓冲区反映同一份状态。在 [WPAD 测试](../../runtime/tests/devices/wpad_test.cpp)中核对连接、按下、保持、松开和断开时的报告与回调顺序。
2. **验证窗口输入。** 建议先从[窗口消息处理](../../runtime/game/main.cpp)接入键盘，按横握方式映射方向和按键。跟踪游戏实际读取的报告和回调，确认它能否离开腕带提示，记录到达的下一屏或首个未支持的调用。
3. **继续到标题。** 跟踪后续 FIFO，按实际出现的状态补齐索引顶点、矩阵、纹理、调色板、TEV 和复制。采集读取时的纹理和顶点快照，验证新命令可独立回放。标题画面显示且能响应输入后再验收这一阶段。

## 已验证 · 运行到 Wii 腕带提示

[游戏构建](../build/README.md#本地游戏构建)使用 26 个原生入口重新翻译，保留全部 GX SDK 的 FIFO 路径。实测从 `__start` 到 `main`，经过 Hollywood 时钟设置、DSP 初始化、设备中断、IOS 读盘和 Windows Fiber 线程切换。已在 DX11 窗口和[离屏读回](../testing/README.md#本地游戏启动)看到腕带安全提示。

启动绘制支持直接四边形、正交矩阵、I4 和 RGBA8 纹理、有限 TEV 组合、透明混合和 XFB 写回。当前 WPAD 报告四个通道未连接，AX 保留任务邮箱、DMA 和中断时序，未混音。标题与关卡尚未验证。

## 已验证 · 合成 PowerPC 指令到 FIFO 回放

WiiCompiled 已将三段合成 PowerPC 指令翻译为 C++。LLVM-MinGW 编译生成的函数、批量注册表和静态间接分发表。寄存器、栈、访存和 MMIO 检查通过，两组完整 FIFO 样本与手写基线逐字节一致。六个 FIFO 写入符号由 `runtime` 唯一提供。见[CPU 与访存](../architecture/cpu.md)。

清空模拟内存后，WARP 和硬件显卡各自回放的像素与原图一致。未支持的 BP 写入在同一条命令失败，显示列表展开错误也能从原始数据块和读取快照复现。见[采集与回放](../architecture/README.md)和[验收命令](../testing/README.md)。

## 已验证 · 启动所需的主机符号、寄存器和内存布局

美版 Rev 0 的入口、初始寄存器和 DOL 段已静态核对。基线缺少的 13 个主机符号已由 `runtime` 提供。[合成启动测试](../testing/README.md#合成启动验证)覆盖 FPSCR、时基回绕、量化访存、SPR 1017 轮询和其余启动寄存器。

空替换清单全量翻译后，Debug 和 Release 完整链接均通过。两张表各含 32,737 项，旧清单排除的 31 个入口全部恢复。唯一未注册的直接目标为低内存调试钩子 `0x60`，保留缺失目标诊断。该结果用于对照，见[静态核对与链接证据](../architecture/rk5e01.md)。

[启动内存测试](../testing/README.md#启动内存验证)已用合成数据核对 10 个 DOL 段、低内存、IOS56 布局和重置后再次装载。`_sdata2` 位于 BSS 总范围内，两次装载均保留全部初始化字节。

## 后续里程碑

1. **核对显示与声音。** 对照 VI 场地址和 XFB 内容，核对帧切换、游戏侧读回、AX 混音、声音输出和中断调度节奏。
2. **验证游戏流程。** 从标题继续到地图、关卡、变身、Boss 和过场，逐项核对画面、操作、声音及重启读档。
3. **替换高频 GX SDK 调用。** 在函数入口测次数和耗时，FIFO 操作码计数无法还原 SDK 调用频率。每次核对一个 RK5E01 入口的地址和 ABI，使用与 FIFO 共用的状态。对照命令顺序、内存可见性、中断和像素，保留 FIFO 回退。

## 旧工程参考

以下路径相对 `kirby-epic-yarn-recomp`（`2e9a279` 加本地修改）。沿用实现时核对 RK5E01 地址、调用约定和许可，已移植部分见 [runtime/NOTICE](../../runtime/NOTICE) 和 [gx/NOTICE](../../gx/NOTICE)。

| 任务 | 对照源码 | 核对重点 |
| --- | --- | --- |
| 输入 | `runtime/native-src/input/wpad.cpp`、`runtime/src/input/` | 横握方向、按键映射、采样环和完成回调 |
| 音频 | `runtime/src/devices/ax.cpp`、`patches/wiicompiled/04-ax-hardware.patch` | 任务消息和混音输出顺序，保留 DMA 与中断检查 |
| GX | `runtime/src/graphics/pos_matrix.cpp`、`runtime/src/graphics/gx_draw.cpp`、`docs/scene-bench.md` | 矩阵上传先写 5 字节头再读 48 字节矩阵，索引数组按最大引用下标限定范围。纹理与调色板比较内容快照，性能在 DX11 上重新测量 |
