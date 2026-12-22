# 帧日志与统计口径

[性能索引](README.md) · [Deep-Dive Deep 复测示例](91-deep-dive-deep.md)

## 记录方法

完成[本地游戏构建](../build/README.md#本地游戏构建)后，在根目录运行 `.\build\rk5\key_recomp.exe --test-profile --frame-log`。从同一存档进入目标关卡，在相同位置停留数秒再退出。日志写入 `captures/frame-times.csv`，下次启用时覆盖。要对照窗口同步的影响，可在下一次运行时加 `--no-vsync`。

[记录入口](../../runtime/game/main.cpp)使用主机单调时钟。首个 XFB 没有前一帧可比较，日志从第二次显示复制开始。只在启用记录时对复制命令单独计时。

| 列 | 含义 |
| --- | --- |
| `xfb`、`interval_us` | 显示复制序号、距上次显示复制完成的微秒数。窗口模式包含 DXGI 呈现等待 |
| `display_copy_us` | 本次显示复制的主机耗时，含快照或同步写回、呈现及按需清屏 |
| `texture_copy_us`、`texture_copies` | 两次显示复制之间纹理复制的总耗时与次数 |
| `draws`、`vertices`、`bursts` | 同一间隔内的 FIFO 绘制命令、原始顶点和 32 字节数据块数量 |
| `idle_us`、`max_wait_us`、`disc_reads` | 调度器等待设备的总时间、最长一次等待和光盘读取请求数。等待包含正常的 VI 限速 |
| `matrices`、`matrix_fallback` | 完成的原生位置矩阵上传次数及回退到原翻译函数的次数 |
| `dx_draws`、`uploads`、`upload_bytes` | DX11 合并后实际 Draw 调用数、普通纹理上传次数和展开后的 RGBA8 字节数 |
| `writebacks`、`writeback_us` | 真正执行的延迟写回次数和耗时。完整覆盖后直接丢弃的副本不计入 |
| `full_hits`、`edge_hits` | 触发整批写回的 RAM 访问次数。按 FIFO 顺序首个相交副本的首个重叠字节分类，所在 4 KiB 页全部在该副本内计整页，否则计边缘。队列容量触发的写回不计 |
| `edge_misses`、`coarse_misses` | 进入精确检查但与所有副本字节均不相交的访问。与副本共用 4 KiB 页计前者，仅共用 1 MiB 页计后者。每次检查最多计一次 |
| `thread_cycles`、`cpu_100ns` | 游戏主机线程的 `QueryThreadCycleTime` 差值和 `GetThreadTimes` 内核加用户时间差值。后者单位为 100 纳秒，系统记账粒度较粗，应跨多帧汇总 |

开启 `KEY_RANGE_PROFILE` 后，另有 `stack_tries`、`stack_hits`、`range_tries`、`range_hits`。分别计栈和普通范围的实际解析次数与非空结果。命中率按区间命中总数除以尝试总数计算。被翻译器静态排除的范围没有调用，不计入分母。启用计数会改变代码布局与访存次数。

进一步定位时，将 `--frame-log` 换成 `--gx-profile`。它逐个 32 字节块读取主机时钟，会增加测量开销。额外三列 `gx_us`、`max_burst_us`、`max_gap_us` 分别为 FIFO 消费总耗时、最长一次消费和消费之间的最长间隔，单位为微秒。在显示复制处拆分跨帧的计时。消费包括解包、绘制、复制、驱动等待和窗口呈现。间隔可能包含游戏执行、输入、设备等待和主机调度。复制和写回可能已在消费时间内，不能简单相加。

默认延迟读回，复制列只统计命令提交期间的工作。之后访问 RAM 引起的读回计入完整帧间隔。加 `--sync-copies` 可以强制同步读回，保留其他优化。复制耗时可能包含等待之前提交的 GPU 工作。单项计时发生转移时，优先看完整帧间隔。另行区分首次加载、稳定游玩和切换场景，避免用全程平均值掩盖长帧。

## 如何比较两次记录

- 先对齐存档、路线和操作，再按实际画面取样。记录提交号、设备、构建类型、分辨率、抗锯齿、声音、垂直同步、窗口或离屏模式。做基准时关闭 [GX 覆盖统计](../testing/gx-audit.md)。
- 选择连续的 XFB 序号区间，注明起止帧和排除原因。保留首次上传或转场造成的峰值，若单独测稳定游玩，再另列一个区间。对比 `draws` 和 `vertices`，确认两次实际负载接近。
- 平均 FPS 用 `1,000,000 × 间隔数 / interval_us 总和`。P95 和 P99 先把间隔按数值升序排列，再取从 0 开始的下标 `floor(N × p)`。超过 25 ms 的帧按 `interval_us > 25000` 统计。早期 Patch Castle 表中的中位数取中间两项的均值，Deep-Dive Deep 表中取排序后下标为 `floor(N × 0.5)` 的值。
- 窗口记录包含 DXGI 呈现等待。离屏整段包含游戏逻辑和 VI 调度，单帧命令回放只测渲染路径。三者分开报告。
