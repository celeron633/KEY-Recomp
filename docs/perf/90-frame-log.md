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
| `dx_draws`、`uploads`、`upload_bytes` | DX11 合并后实际 Draw 与 DrawIndexed 调用数之和、普通纹理上传次数和展开后的 RGBA8 字节数 |
| `writebacks`、`writeback_us` | 真正执行的延迟写回次数和耗时。完整覆盖后直接丢弃的副本不计入 |
| `full_hits`、`edge_hits` | 触发写回的 RAM 访问次数。按 FIFO 顺序首个相交副本的首个重叠字节分类，所在 4 KiB 页全部在该副本内计整页，否则计边缘。队列容量触发的写回不计 |
| `edge_misses`、`coarse_misses` | 进入精确检查但与所有副本字节均不相交的访问。与副本共用 4 KiB 页计前者，仅共用 1 MiB 页计后者。每次检查最多计一次 |
| `thread_cycles`、`cpu_100ns` | 游戏主机线程的 `QueryThreadCycleTime` 差值和 `GetThreadTimes` 内核加用户时间差值。后者单位为 100 纳秒，系统记账粒度较粗，应跨多帧汇总 |

开启 `KEY_RANGE_PROFILE` 后，另有 `stack_tries`、`stack_hits`、`range_tries`、`range_hits`。分别计栈和普通范围的实际解析次数与非空结果。命中率按区间命中总数除以尝试总数计算。被翻译器静态排除的范围没有调用，不计入分母。启用计数会改变代码布局与访存次数。

默认延迟读回，复制列只统计命令提交期间的工作。之后访问 RAM 引起的读回计入完整帧间隔。加 `--sync-copies` 可以强制同步读回，保留其他优化。复制耗时可能包含等待之前提交的 GPU 工作。单项计时发生转移时，优先看完整帧间隔。另行区分首次加载、稳定游玩和切换场景，避免用全程平均值掩盖长帧。

## GX 分项统计

将 `--frame-log` 换成 `--gx-profile`。每次覆盖 `captures/` 中的 `frame-times.csv`、`gx-layouts.csv` 和 `gx-writebacks.csv`，三表按 `xfb` 关联，首个间隔从第 2 次显示复制开始。普通帧日志只写第一份文件，目录里可能留有上一次诊断的明细。

`gx_us`、`max_burst_us`、`max_gap_us` 分别为 FIFO 消费总耗时、最长一次消费和消费之间的最长间隔。在显示复制处拆分跨帧的 32 字节块。消费包括解包、绘制、复制、驱动等待和窗口呈现。间隔可能包含游戏执行、输入、设备等待和主机调度。新增加的绘制计时在帧内累计后转为整数微秒，测量主机经过时间。GPU 执行时间仍需单独测量。

| 帧日志新增列 | 统计边界 |
| --- | --- |
| `state_us` | [绘制包检查与状态准备](../../gx/src/display/draw.cpp)，含 TEV 公式和常量，扣除纹理请求 |
| `texture_us` | [纹理查找](../../gx/src/display/display.cpp)、读取源数据、比对、维护缓存与发出合成命令。包含由读取触发的写回，扣除解码、上传和合成前的绘制提交 |
| `decode_us`、`upload_us` | 普通纹理未命中时转为 RGBA8、创建 DX11 纹理和资源视图 |
| `vertex_us` | 读取属性、顶点变换、光照、纹理坐标生成和非索引图元展开 |
| `batch_us`、`bind_us`、`submit_us` | [合批判断、追加和索引生成](../../gx/src/dx11/pipeline.cpp)、绑定绘制状态与常量、顶点和索引缓冲创建或映射到发出 Draw 或 DrawIndexed。提交包括复制前冲刷的最后一批 |
| `bp_writes`、`bp_changes`、`cp_writes`、`cp_changes`、`xf_words`、`xf_changes` | 写入字数和其中值改变的字数。BP 按掩码生效后的值比较，XF 含索引加载。重复值仍可能触发复制或中断 |
| `texture_requests`、`source_reads`、`source_bytes`、`snapshot_hits` | 每包按贴图单元去重后的请求、普通纹理 RAM 读取次数及请求字节数、直接采样 GPU 副本次数。源字节数不含调色板，不能据此推算实际内存总线流量 |
| `preparations`、`binds`、`indirect_binds`、`vertex_bytes` | 通过图元检查并准备 TEV 的包数、批次绑定次数、其中使用间接纹理状态的次数、实际复制进动态顶点缓冲的字节数 |
| `index_bytes` | 复制进动态索引缓冲的字节数，包含混合批次中列表的顺序索引。与 `vertex_bytes` 相加得到几何上传量 |
| `composites`、`composite_hits`、`tail_changes` | 部分覆盖合成的 GPU 调度次数、使用合成图像的请求数（含首次）、因 RAM 尾部不同而回退的次数。核对尾部的读取计入 `source_reads` 和 `source_bytes`。缺少底图时直接走普通纹理路径 |
| `gpu_base_composites` | 上述调度中直接使用全尺寸 GPU 快照作底图的次数。这条路径不读取 RAM 尾部。其余合成使用已核对尾部的普通纹理缓存 |

八个绘制阶段互相扣除了嵌套时间。它们未覆盖命令解析、寄存器写入、统计自身和全部复制工作。`writeback_us` 可能落在纹理或顶点读取内，复制计时也可能包含批次提交。不要将这些列直接相加。逐包计时、分组和写日志会影响开销，复测完整帧时改回 `--frame-log`。

### 布局和写回明细

- `gx-layouts.csv` 按帧、图元操作码高五位（`primitive` 保留原位）、VCD 两个字、VAT 三个字和 TEV 级数分组，均为十进制。`packets`、`vertices`、`expanded` 分别为包数、输入顶点和按三角形列表展开后的等效顶点数。每帧 `expanded` 之和乘 112 是全部展开时的上传字节数。三角带（152）和三角扇（160）改取 `vertices`，其余仍取 `expanded`，求和乘 112 应等于 `vertex_bytes`。查布局种数时只按 VCD/VAT 五个字去重。
- `gx-writebacks.csv` 按 [RAM 写回顺序](../../runtime/src/memory.cpp)记录实际成功的副本。`batch` 相同表示同一次写回。`access,length` 是触发访问的物理地址和字节数，`destination,bytes` 是该副本的物理范围。`kind` 区分 `xfb` 和 `texture`。`reason` 为 `overlap` 时与访问相交，`other` 为随同写回，`capacity` 为队列已满（访问长度为零）。同批可以有多个相交副本。按范围选择后，`other` 只包含更早的重叠依赖。[旧版记录](11-gx-profile.md)还会包含整批写回时的无关副本。
- `elapsed_ns` 只计该副本生产函数的主机耗时，包含可能的 GPU 等待。帧表的 `writeback_us` 还含队列维护等开销。完整覆盖后被丢弃的快照、未完成的生产函数和同步复制不产生明细。每帧事件行数应等于 `writebacks`。

## 如何比较两次记录

- 先对齐存档、路线和操作，再按实际画面取样。记录提交号、设备、构建类型、分辨率、抗锯齿、声音、垂直同步、窗口或离屏模式。做基准时关闭 [GX 覆盖统计](../testing/gx-audit.md)。
- 选择连续的 XFB 序号区间，注明起止帧和排除原因。保留首次上传或转场造成的峰值，若单独测稳定游玩，再另列一个区间。对比 `draws` 和 `vertices`，确认两次实际负载接近。
- 平均 FPS 用 `1,000,000 × 间隔数 / interval_us 总和`。P95 和 P99 先把间隔按数值升序排列，再取从 0 开始的下标 `floor(N × p)`。超过 25 ms 的帧按 `interval_us > 25000` 统计。早期 Patch Castle 表中的中位数取中间两项的均值，Deep-Dive Deep 表中取排序后下标为 `floor(N × 0.5)` 的值。
- 窗口记录包含 DXGI 呈现等待。离屏整段包含游戏逻辑和 VI 调度，单帧命令回放只测渲染路径。三者分开报告。
