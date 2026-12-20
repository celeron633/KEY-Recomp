# CPU 与访存

手写基线与 WiiCompiled 生成的 C++ 都包含 [guest_abi.h](../../third_party/wiicompiled/runtime/include/guest_abi/guest_abi.h)。LLVM-MinGW 保留 Win64 公开入口和 System V 函数体之间的调用约定。当前已验证三段合成函数及其注册表，尚未验证 RK5E01 游戏代码。

[合成样本](../../runtime/tests/translation/Program.cs)按大端序组装 PowerPC 指令，用 `FunctionTranslator` 逐个翻译函数。关闭叶函数内联以保留一次真实的跨函数调用。`TranslatedBuildShardEmitter` 生成函数和注册表。测试从注册表查找入口，绘制函数通过 `bl` 调用顶点函数，最后经间接分发补齐写管道。见[构建方式](../build/README.md)和[通过条件](../testing/README.md)。

## 函数分发

[cpu.cpp](../../runtime/src/cpu.cpp) 实现注册和特殊寄存器访问。启动阶段单线程注册基础翻译函数，拒绝空入口、未对齐地址和重复地址。若同时提供静态间接分发表，`Finalize()` 会检查地址顺序、页索引、入口和非易失浮点寄存器掩码。发布后禁止修改，保证 WiiCompiled 内联缓存里的指针有效。

直接调用经 `InvokeDirectCpu`，间接调用经 `InvokeIndirectCpu`。静态表没有对应记录时回查已注册函数，未知目标报错。进入时由 WiiCompiled 安装当前 `CpuContext` 和浮点模式。退出或抛出异常时恢复外层执行地址、上下文和应保留的浮点寄存器。

## 普通内存

[memory.cpp](../../runtime/src/memory.cpp) 使用 WiiCompiled 的页表和大端标量接口。每个内存区只分配一份存储。下表列出 `RamConfig` 产生的窗口基址，大小由调用方指定，默认上限沿用当前 WiiCompiled 头文件的常量。

| 内存区 | 物理地址 | 缓存地址 | 非缓存地址 |
| --- | --- | --- | --- |
| MEM1 | `0x00000000` | `0x80000000` | `0xC0000000` |
| MEM2 | `0x10000000` | `0x90000000` | `0xD0000000` |

`Memory::Init(256)` 只建立 256 字节 MEM1 的三个窗口。跨页访问必须完整落在同一窗口内。越界、地址回绕和未支持的 MMIO 访问抛出 `Memory::AccessViolation`，包含地址、长度和当前函数入口。`ResolveGuestRam` 仅为 RAM 返回指针，供 FIFO 及采集器使用。重新初始化或释放内存后，原指针失效。

Windows 上游默认直接访问固定的 4 GiB 主机映射。本项目使用[带检查的主机适配](../../third_party/wiicompiled/README.md)，让普通访存、栈写入和范围解析失败后的访问经过边界检查。尚未接入固定地址映射、可执行页写保护和延迟读回。

## MMIO 与写管道

| 入口 | 行为 |
| --- | --- |
| CP `0xCC000000`、PE `0xCC001000` | 16 位访问，具体寄存器由 [gx_fifo.cpp](../../runtime/src/gx_fifo.cpp) 判定 |
| PI `0xCC00300C` 至 `0xCC003014` | 对齐的 32 位 FIFO 基址、末端和写指针 |
| SPR 921 | 设置或读取写管道地址 `0x0C008000` |
| `0xCC008000` 至 `0xCC0080FF` | 只写。MMIO 与直接调用的 `GX_HLE_FIFO_Write*` 共用同一条写管道，每满 32 字节交付一次 |

当前只模拟寄存器状态和中断标志，尚未向 CPU 投递异常。RAM、FIFO 和 PE 是单实例，测试在启动前分别初始化，释放 RAM 前断开 FIFO 消费回调。详见[合成验证](../testing/README.md)。
