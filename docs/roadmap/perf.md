# 性能路线图 · Wii 访存与 Fastmem

**目标是让 RK5E01 在独立的 Fastmem 构建中跑通游戏，保留 Checked 作为正确性和性能对照。** 首个游戏里程碑是用直接映射完成启动并进入 Deep-Dive Deep。切换默认构建另看实测结果。

Checked 代码基线为 `dfc4587`，使用 [1 MiB 软件页表](../architecture/cpu.md#普通内存)，保留 [D 型标量写入内联](../perf/04-displaced-stores.md) 和 DX11 延迟写回。已完成[双构建隔离](../perf/06-memory-backends.md)和[同步复制下的关卡 22 验证](../perf/07-fastmem-mapping.md)。[原型实测记录](../perf/05-fastmem.md)仅用于历史对照。

## 九项能力与实施顺序

| 能力 | KEY 当前状态 | 下一步 | 阶段 |
| --- | --- | --- | --- |
| 编译期选择访存路径 | 已分开 Checked 和 Fastmem 构建 | 后续测试保持同一份翻译输入 | 1 |
| 固定 4 GiB 虚拟内存映射 | Fastmem 已映射六个 RAM 窗口 | 复测延迟写回和跨场景重载 | 2 |
| 已证明为 RAM 的写入 | Fastmem 的 `FlatWriteRam*` 查页权限后直写 | 复测挂起写回和范围访问 | 2、3 |
| GPU 显示复制跳过 RAM 写回 | 两版均已验证快照覆盖和按需写回 | 继续使用软件检查，观察跨场景写回 | 3 |
| GX FIFO 直接调用 | 已支持六个写入符号，部分调用可直达 | 两个构建共享写管道，按实际调用热点扩大覆盖 | 2、5 |
| 栈范围一次性解析 | 生成了调用，Checked 返回空指针 | 优先处理同页栈帧，一次确认可访问范围 | 4 |
| 连续访存共享地址解析 | 普通范围也回退到逐项访问 | 复用翻译器划分的范围，分别验证可读和可写权限 | 4 |
| 多寄存器批量读写 | 已生成成对操作，依赖范围解析成功 | 先恢复 GPR 成对读写，再验证 FPR 和成对单精度操作 | 4 |
| MOVBE 大端访存 | 当前构建未要求 MOVBE | 单独编译指令集变体，保留兼容基线 | 5 |

## 1 · 先建立两个可比较的构建

- [x] 在[根 CMake](../../CMakeLists.txt) 和[预设](../../CMakePresets.json)中分开构建目录、运行时和翻译分片。保留现有默认预设。另设编译期访存选项，保持同一可执行文件内所有翻译单元的 ABI 定义一致。
- [x] 分离访存选择与主机适配。`WIICOMPILED_CHECKED_HOST` 同时影响 [dispatch.h](../../third_party/wiicompiled/runtime/include/guest_abi/dispatch.h) 的函数分发，直接去掉它会改变游戏接入。两版都要保留 KEY 的注册表、原生替换及错误处理。
- [x] 从当前 Checked 重测基线。保存生成代码摘要、编译选项、二进制大小和热点汇编。确认 Checked 不含 Fastmem 窗口查询、异常表或处理器，切换构建不复用另一版的对象文件。

**完成条件**　两个构建可共存，能编译同一组合成程序，测试日志能确认所选后端。映射接入前只验证构建隔离，不记录 Fastmem 性能。

## 2 · 跑通最小 Fastmem

- [x] 在 [runtime](../../runtime/src/memory.cpp) 预留 4 GiB 虚拟地址空间。MEM1 的 24 MiB 和 MEM2 的 64 MiB 各共享一份后备存储，物理、缓存、非缓存窗口与主机视图一致。验证地址冲突、部分初始化失败、重置和重载。预留失败要明确报错，Checked 可单独启动。
- [x] 先让可证明位于普通 RAM 内的访问使用基址加 32 位有效地址。核对 [WiiCompiled 的地址分类](../../third_party/wiicompiled/translator/src/Translator.Core/CodeGen/CxxLinearCodeGenerator.FlatGuestMemory.cs)。排除 MMIO 仍不足以证明整段落在有效 RAM 内。动态访问保留必要检查，未知设备继续报错。
- [x] 先按 32 位回绕位移，再形成主机指针。若另试上游的位移折叠，须先实现两端镜像及一致的保护。单次访存越过窗口末端仍须拒绝，写入失败不能留下部分修改。
- [x] 先在两版都启用同步复制，隔离 GPU 页保护的影响。比较普通读、已证明的写、栈保存和恢复的汇编，检查重复基址装载、模式分支、回退调用和寄存器溢出。保留 [MMIO 与写管道](../architecture/cpu.md#mmio-与写管道) 的设备副作用和 32 字节提交顺序。

**完成条件**　合成测试覆盖全部别名、非对齐与跨页标量、地址回绕、越界、设备宽度和 FIFO 字节流。两个游戏构建均能启动并进入关卡 22，确认 `StageInfo 22/122/1`。用无异常 MEM1 样本单独比较线程周期，同步复制的整帧耗时只用于同条件对照。

## 3 · 接入 GPU 延迟写回

[软件权限与写回复测](../perf/08-deferred-edges.md)覆盖两版的同步和延迟复制。[整页与边缘页实测](../perf/09-copy-pages.md)已完成，主机保护限于合成实验。

[原型定位记录](../perf/05-fastmem.md#访存异常定位)给出了两个独立的回归用例。仅在 MEM1 做无异常直接访问时，原型仍有额外开销。另一个问题发生在 MEM2，XFB 末端与手柄状态相隔 32 字节，整页保护导致每帧 364 次无关写异常。两个实验的差值不能相加。

- [x] 沿用 [GPU 快照与写回顺序](../architecture/cpu.md#gpu-写回与-ram-可见性)。先用软件标记所有可能与挂起区间相交的页，命中后按真实字节范围判断。地址已证明属于 RAM，也不能绕过挂起写回。覆盖标量、范围、栈、缓存行清零、原生函数及 FIFO 读取。
- [x] 分开测整页和首尾部分页。候选方案只对完全被副本覆盖的页使用主机保护。首尾页在访问前走软件检查，跨页访问检查两端，三个别名同步更新。不能只取消保护，也不能硬编码实测地址。若软件判断拖慢普通 RAM，先保留可验证版本，再比较不同的检查粒度。
- [x] 用合成数据重现同页相邻写入。连续写入副本外的手柄区应有 **零次保护异常、零次提前写回**。随后从另一个别名读入副本或局部覆盖它，必须先按序写回，保留未覆盖的尾部。再测多个重叠副本、生产者失败和挂起时重置。
- [x] 区分显示复制与纹理复制。让没有消费者的 XFB 保持在 GPU，完整覆盖时可丢弃旧快照。遇到真实 CPU 读回仍要给出正确像素。用确定性 FIFO 回放核对颜色、清屏、PE 通知和读回时序。

**完成条件**　Checked 和 Fastmem 各跑同步、延迟两组。先比同一后端的两种复制策略，再比相同策略下的两个后端。分别记录实际保护调用、读写异常、无关命中、写回次数和耗时。手柄区不再反复触发异常，确定性样本的 RAM 与像素一致。

## 4 · 让两种后端共享范围优化

本阶段可在阶段 1 后并行推进。保留未优化基线，分别测量每项收益。

1. **栈范围。** 在 [memory_access.h](../../third_party/wiicompiled/runtime/include/guest_abi/memory_access.h) 中让 `ResolveStackRangeHost` 对有效的同页栈帧返回短期指针。先核对读写权限、范围和挂起写回，无法证明时维持逐项回退。
2. **普通范围。** 接好 `ResolveRangeHost` 的读写需求。复用 [GuestMemoryRangeLowering](../../third_party/wiicompiled/translator/src/Translator.Core/CodeGen/GuestMemoryRangeLowering.cs) 的分组和失效边界。不得跨可能执行客机代码、触发 GPU 写入、切换线程或重置 RAM 的边界保留指针。解析失败本身不得触发 MMIO 或提前写回。
3. **批量读写。** 检查成对 GPR 保存和恢复、浮点负零、NaN 位型与大端字节序。扩充 [CPU 测试](../../runtime/tests/cpu_test.cpp) 中的范围回退用例，同时覆盖成功和失败。

**完成条件**　合成四个连续字的读写，普通同页样本只解析一次，命中路径没有逐字回退调用。跨界、MMIO 和挂起写回样本与原标量路径的结果、执行顺序及报错位置一致。再测游戏中的范围命中率、线程周期和代码体积。汇编中出现 SIMD 指令只能证明编译器合并了操作。

## 5 · 独立评估指令集和 FIFO 热点

- [ ] 保持相同访存后端，单独比较当前指令集与启用 MOVBE 的构建。先检查 CPU 支持与实际汇编，再比较周期、代码大小和 P99。不要同时更换整个 CPU 配置或放宽浮点语义。
- [ ] 统计 RK5E01 的 SDK 入口和通用 FIFO 写入热点，逐个核对地址与 ABI。直调和原路径共用图形状态，核对分片、显示列表、中断和像素。SDK 调用次数与 FIFO 指令数分别记录。

**完成条件**　兼容构建仍能在原指令集基线上运行。MOVBE 变体逐宽度核对大端读写，记录与兼容版的独立对照。每个新增 FIFO 直调入口通过合成命令流逐字节比较和游戏场景复测。两项实验各自决定是否保留。

## 如何决定是否默认启用

| 检查项 | 复测与决策 |
| --- | --- |
| 正确性 | 先过两版合成测试和确定性回放。游戏覆盖启动、选档、Deep-Dive Deep、Patch Castle 教学牌及 Fountain Gardens 蓝色纽扣。检查跨场景和重载。随机动画的单帧哈希只作线索 |
| 可比性 | 同机、同存档副本、同翻译输入、同画质和同复制策略，按 Checked → Fastmem → Fastmem → Checked 交叉复测。静止与游动分开，核对绘制、顶点和 FIFO 数据量。离屏与窗口结果分开 |
| 主指标 | 参照[历史采样方法](../perf/05-fastmem.md#复测方法)，将关卡首次进入加载阶段 5 的 XFB 帧号记为 S，静止取 S+526～S+1125，游动取 S+526～S+1895。补齐诊断版的按键回放和线程计时，主看游戏线程周期与 CPU 时间，辅看 [P95、P99 和超过 25 ms 的帧数](../perf/90-frame-log.md#如何比较两次记录) |
| 默认选择 | 正确性通过，且重复测量中 CPU 收益超过同版波动、长帧没有稳定恶化，再考虑默认启用。结果不清楚时保留独立 Fastmem 目标，继续以 Checked 发布。若单项回退，保留其余通过验证的优化 |

每项实现单独提交，附合成测试和实测结论。按[性能索引](../perf/README.md#追加记录)归档结果，游戏文件、生成分片、抓帧、存档和本地配置留在忽略目录。

## 上游对照

KEY 使用[固定版本的 WiiCompiled 子集](../../third_party/wiicompiled/README.md)。对照上游 `d779ae2` 的 [Windows 映射](https://github.com/patchzyy/Wiicompiled/blob/d779ae237d002a8bd2bad5aba738e50bde2f9354/runtime/src/guest_flat_memory.cpp)、[访存辅助函数](https://github.com/patchzyy/Wiicompiled/blob/d779ae237d002a8bd2bad5aba738e50bde2f9354/runtime/include/guest_abi/memory_access.h)和[翻译器分组逻辑](https://github.com/patchzyy/Wiicompiled/blob/d779ae237d002a8bd2bad5aba738e50bde2f9354/translator/src/Translator.Core/CodeGen/CxxLinearCodeGenerator.cs#L171-L181)。两款游戏共享 Wii 地址规则，可以复用访存分类与批处理思路。

对照版本的 [GXCopyDisp](https://github.com/patchzyy/aurora-wiicompiled/blob/6aed231f32b045e978d1d6ff83d5bb6d120ba84b/lib/dolphin/gx/GXFrameBuffer.cpp#L387-L410) 忽略目标 RAM 指针。RK5E01 是否读取显示副本要按实际场景验证。项目继续使用现有 FIFO 和 DX11 后端。
