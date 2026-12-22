# CPU 与访存

手写基线与 WiiCompiled 生成的 C++ 都包含 [guest_abi.h](../../third_party/wiicompiled/runtime/include/guest_abi/guest_abi.h)。LLVM-MinGW 保留 Win64 公开入口和 System V 函数体之间的调用约定。当前已验证启动、绘制和范围访存合成函数及其注册表，并通过[游戏启动配置](rk5e01.md#游戏启动配置)进入 Patch Castle。

[合成样本](../../runtime/tests/translation/Program.cs)按大端序组装 PowerPC 指令，用 `FunctionTranslator` 逐个翻译函数。关闭叶函数内联以保留一次真实的跨函数调用。`TranslatedBuildShardEmitter` 生成函数和注册表。测试从注册表查找入口，绘制函数通过 `bl` 调用顶点函数，最后经间接分发补齐写管道。见[构建方式](../build/README.md)和[通过条件](../testing/README.md)。

## 函数分发

[cpu.cpp](../../runtime/src/cpu.cpp) 实现注册和特殊寄存器访问。启动阶段单线程注册基础翻译函数和完整上下文原生入口，拒绝空入口、未对齐地址和重复地址。若同时提供静态间接分发表，`Finalize()` 会检查地址顺序、页索引、入口和非易失浮点寄存器掩码。发布后禁止修改，保证 WiiCompiled 内联缓存里的指针有效。

直接调用经 `InvokeDirectCpu`，间接调用经 `InvokeIndirectCpu`。静态表没有对应记录时回查已注册函数，未知目标报错。进入时由 WiiCompiled 安装当前 `CpuContext` 和浮点模式。退出或抛出异常时恢复外层执行地址、上下文和应保留的浮点寄存器。

## 启动寄存器与时基

保持 WiiCompiled ABI v6 的 `CpuContext` 布局。FPSCR、GQR 等随上下文切换。以下新增机器状态由同一主机线程上的 guest 调用共享。两次运行之间可在 guest 调用外使用 [ResetCpu](../../runtime/include/runtime/cpu.h) 清空持久上下文和机器寄存器，重新设置时基起点。调用方自有上下文、RAM 和 FIFO 分别重置。

| SPR | 主机行为 |
| --- | --- |
| 1017（L2CR） | 缓存失效同步完成，L2IP 始终读零，保留其余位供软件读改写，包括由软件清除的 L2I。位掩码见 [PowerPC 寄存器定义](https://codebrowser.dev/linux/linux/arch/powerpc/include/asm/reg.h.html#693) |
| 952–954、956–958、1011 | 分别保存和读回写入值，未模拟事件计数和中断。其他未知编号仍报错 |
| 22（DEC） | 写入时记录低 32 位时基加计数值，读取按模 2³² 递减。闹钟投递使用 SDK 队列，不做逐指令异常检查 |
| 268、269 | 分别读取时基低字、高字，只读 |

时基从零开始，使用单调时钟，未接入日历时间。按 WiiCompiled 的 `timebase_contract.h` 将每 4000 纳秒换算为 243 个 tick（60.75 MHz），分别计算商和余数以免乘法溢出。`PPC_ReadTimeBase` 一次取完整值。`PPC_Mftbu` 和 `PPC_Mftb` 分别采样，跨低字回绕时由 guest 比较两次高字并重读。

## 指令辅助函数

[ppc_helpers.cpp](../../runtime/src/ppc_helpers.cpp) 按位传递 FPR 低字与 FPSCR，写入时保留 FEX 和 VX，并将 NI 同步到 MXCSR 的 FTZ、DAZ 和 WiiCompiled 的线程局部状态。当前未模拟完整浮点异常。`sthbrx` 交换低半字的两个字节后调用 `Memory::Write16`。满足 `tw` 条件时报告入口和操作数。`sc` 沿用上游的 `OSSystemCall` 返回 0，尚未投递系统调用异常。

[ppc_quantized.cpp](../../runtime/src/ppc_quantized.cpp) 分别从 GQR 的高、低半字解码加载和存储类型及六位缩放值。运行时 GQR 和显式传值的栈回退共用 [WiiCompiled 量化函数](../../third_party/wiicompiled/runtime/include/isa/ppc_isa_quantized.h)，支持浮点、U8、U16、S8、S16。保留类型和违反翻译器 GQR 假设的写入抛出异常，阻止继续使用错误的特化代码。

## 普通内存

[memory.cpp](../../runtime/src/memory.cpp) 使用 WiiCompiled 的页表和大端标量接口。每个内存区只分配一份存储。下表列出 `RamConfig` 产生的窗口基址，大小由调用方指定，默认上限沿用当前 WiiCompiled 头文件的常量。

| 内存区 | 物理地址 | 缓存地址 | 非缓存地址 |
| --- | --- | --- | --- |
| MEM1 | `0x00000000` | `0x80000000` | `0xC0000000` |
| MEM2 | `0x10000000` | `0x90000000` | `0xD0000000` |

`Memory::Init(256)` 只建立 256 字节 MEM1 的三个窗口。跨页访问必须完整落在同一窗口内。越界、地址回绕和未支持的 MMIO 访问抛出 `Memory::AccessViolation`，包含地址、长度和当前函数入口。`ResolveGuestRam` 仅为 RAM 返回指针，供 FIFO 及采集器使用。返回的指针只供当前操作使用。跨过 guest 执行、GPU 写入或重新初始化后要重新解析。

两个[构建](../build/README.md#独立访存构建)共用[带检查的主机适配](../../third_party/wiicompiled/README.md)。每个 1 MiB 页的末尾另有至少 7 字节连续 RAM 时，才能直接读最长 8 字节的非对齐标量。装入固定 DOL 后，只有位于最后一个代码段之后的完整 MEM1 数据页及 MEM2 数据页才开放快速标量写入。末页、未映射区和 MMIO 保留检查路径。

Checked 通过页偏移定位主机存储。Fastmem 在 [fastmem.cpp](../../runtime/src/fastmem.cpp) 从 16 TiB 处预留 4 GiB，按地址升序切分占位区。每个内存区用一个匿名 Windows 文件映射，三个客机窗口和独立主机视图共享数据。RK5E01 实际配置为 24 MiB MEM1 和 64 MiB MEM2。合成小窗口只在系统映射时向上取整，访问仍以原始长度为界。配置错误保留旧 RAM。重载时先释放旧映射，系统调用失败会释放已创建的视图、占位区和句柄，保持 RAM 未初始化并报告原因。

Fastmem 每个 1 MiB 页用一个字节标识直接读写权限。先按 32 位计算有效地址，权限命中后用固定基址加零扩展地址。写入可跨页，挂起写回时连同前一页的直接写权限一起撤销。翻译器的 `IsProvenRamStore` 只排除回绕和 MMIO，栈地址也来自运行时寄存器，因此 `FlatWriteRam*` 仍查权限。两版都不依赖访问异常、主机页保护或两端回绕镜像。范围解析失败仍逐项执行。

### 短期范围指针

[范围分组](../../third_party/wiicompiled/translator/src/Translator.Core/CodeGen/GuestMemoryRangeLowering.cs)复用同一基址和位移，保留原地址和标量顺序。KEY 的 FIFO 写入能在普通存储指令中同步执行 GPU 复制。最终生成前再检查每个消费者，只允许同一基本块中没有跨越其他范围的写入、未解析存储或调用的组借用指针。当前组自身写入在解析成功时已证明是 RAM。无法证明时指针始终为空，保留原回退调用。可恢复函数沿用上游限制。

栈范围最多 64 KiB，必须完整落入同一个有读写权限的 1 MiB 页。检查页内剩余长度，避免先算末地址溢出。Checked 使用已发布偏移，Fastmem 使用相同权限对应的固定视图。最后一页、混合代码页、挂起副本、未映射地址和设备保守回退。解析本身不调用设备或写回回调。GPR 组直接复用上游成对及四字、八字辅助函数。

普通范围对基址和最小位移做 32 位加法，之后按长度证明整个访问区间。同页只读组查读权限，能读取代码页。只写组查写权限，混合组同时检查两者。没有访问需求或长度为零时拒绝。保留上游的分组阈值，普通函数通常要求八次访问，已证明无客机调用且有入口 GQR 常量的内核可处理短组。未命中时按原顺序逐个访问，包括成对操作中第二个字出错时已生效的第一个字。

浮点保存复用上游对连续 `stfd`、`psq_st` 的识别，仅覆盖已知 GQR0 为零的标量。以最低一对的地址减 8 作为起点，验证整组 2～4 个 16 字节槽，命中后按高寄存器到低寄存器依次保存。仅验证第一对会漏掉最低双精度值或最高单精度对。恢复连续 `lfd` 时使用已有的栈范围和成对大端还原。任何失败仍逐条执行，保留首个错误位置和之前的副作用。

### GPU 写回与 RAM 可见性

[DeferRamWrite](../../runtime/src/memory.cpp) 先检查物理目标，再按顺序保留最多八次整段写入。新数据完整覆盖旧区间时释放旧副本。宽高均减半的紧密 RGBA8 副本只覆盖同址全尺寸图像的前四分之一字节（尺寸按块对齐时），仍须保留旧图尾部。移除完整覆盖项后若队列仍满，先按顺序写回全部挂起项。

挂起期间同时撤销三个别名的页表指针、读写偏移和直接读写权限。副本从页内偏移 0～6 开始时，最长 8 字节的标量可能从前一页跨入副本，此时还要撤销前一页的快速访问。偏移达到 7 后可保留前一页。跨页长范围始终按真实长度核对。

普通读取、局部写入、栈写入、缓存行清零和 FIFO 解析都按实际访问的物理字节范围处理。命中时从队尾向前选择所有与访问相交的副本，以及与已选副本相交的更早写入，然后按 FIFO 顺序执行选中项。每次写回都填满整个目标。若只执行直接命中的新副本，较早的副本可能在后续读回时覆盖这些新字节。倒序选择能覆盖多次间接重叠，最多八项，无需另建区间索引。

同页相邻的 XFB 可以继续留在 GPU，直到真实访问、被完整覆盖或队列已满。访问旧图尾部时，较新的前缀也可以保留。同页无关访问及 `Memory::Contains` 不触发写回。若生产者抛错，只移除实际完成的项，保留失败项、尚未执行项和跳过的副本。按剩余队列重建所有别名的页表与权限，后续访问重新选择依赖。重置时丢弃旧 RAM 的副本。该方案依赖当前单线程 guest 和短期借用的内存指针。

## MMIO 与写管道

| 入口 | 行为 |
| --- | --- |
| CP `0xCC000000`、PE `0xCC001000` | 16 位访问，具体寄存器由 [gx_fifo.cpp](../../runtime/src/gx_fifo.cpp) 判定 |
| PI `0xCC00300C` 至 `0xCC003014` | 对齐的 32 位 FIFO 基址、末端和写指针 |
| SPR 921 | 设置或读取写管道地址 `0x0C008000` |
| `0xCC008000` 至 `0xCC0080FF` | 只写。MMIO 与直接调用的 `GX_HLE_FIFO_Write*` 共用同一条写管道，每满 32 字节交付一次 |

[设备分流](../../runtime/src/devices/interrupts.cpp)覆盖 PI 掩码与原因、MI、VI、SI、EXI、IPC、DSP、AI、Hollywood 音频时钟和 AV 编码器。只对 MMIO 窗口的 16/32 位访问轮询设备，普通 RAM 慢路径直接访问页表。对调试构建的采样发现，若每次 MEM2 慢路径读写都轮询 VI，音频回调开销会持续积压。未知地址或位域仍会报错。

## 调度与中断

[调度器](../../runtime/native/threading/scheduler.cpp)在恢复中断、DSP 任务上传和空闲等边界检查设备 IRQ。投递前保存异常上下文，执行原 SDK 分发函数，通过 `OSLoadContext` 恢复。空闲时检查闹钟队列、IOS 完成队列和 IRQ，持续五秒没有就绪线程则报告错误。

窗口直接呈现 XFB 时，VI 仍负责视频中断。等待下一场的时间由 VI 寄存器和最近一次轮询时间决定，最长请求 1 毫秒，给音频、IOS 和闹钟留出轮询机会。Windows 使用调度线程自己的高精度单次计时器，系统不支持时回退到标准睡眠。没有修改全局计时器分辨率。

[线程切换](../../runtime/src/threading/continuations.cpp)为每个已核对的 SDK 线程建立 Windows Fiber，主线程首次切换时转换为 Fiber。交接当前 CPU 指针、翻译执行地址、浮点控制和中断状态。工作线程失败后切回主栈再重抛异常。游戏进程每次运行一个会话，退出时断开 FIFO 回调并释放 Fiber 和 RAM。
