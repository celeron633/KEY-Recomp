# 测试

先运行[一键构建](../build/README.md)。自动测试使用合成数据，10 项均应通过。

| CTest | 检查内容 |
| --- | --- |
| runtime.cpu | 嵌套分发、寄存器和浮点环境恢复、RAM 别名、跨页边界、MMIO 宽度和写管道 |
| runtime.boot_memory | DOL 逐段装载、低内存与 IOS56 布局、非法输入拒绝、重置后再装载 |
| runtime.startup | 三段翻译入口及直接 ABI 调用覆盖启动阶段的 13 个主机符号、SPR、时基回绕和量化访存 |
| runtime.fifo | 六个写入接口、大端序、环形队列、PE 中断 |
| runtime.capture | 嵌套列表、同址多次读取、展开失败、错误差异与样本截断 |
| gx.stream | 分片、嵌套列表、边界和失败处理 |
| gx.command_processor | 顶点布局、格式切换、命令统计 |
| gx.xfb | 复制尺寸、分块布局和 YUYV 转换 |
| runtime.dx11_warp | 软件渲染、像素回读、清空内存后回放与 BP 失败定位 |
| runtime.translated | 通过生成的两张注册表调用绘制样本，检查寄存器与访存，逐字节比较 FIFO 样本和像素 |

## CPU 与设备验证

`runtime.cpu` 使用合成函数和两张注册表。表项不一致必须阻止发布，未注册的目标和越界读写必须报错。MEM1 和 MEM2 各自的三个地址窗口共享字节。跨页读写、错误写入后原字节保持不变、PE 令牌应答和两种 FIFO 写入方式拼成同一块均须通过。

`runtime.dx11_warp` 通过直接调用配置寄存器、写显示列表并开始绘制，再通过间接调用补齐第二个数据块。回放前释放模拟内存。详细边界见[CPU 与访存](../architecture/cpu.md)。

## 启动内存验证

在仓库根目录运行 `ctest --preset release -R '^runtime\.boot_memory$'`。[测试](../../runtime/tests/boot_memory_test.cpp)在内存中构造 DOL、盘头、BI2、FST、TMD 和 apploader。只使用[已核对的地址和长度](../architecture/rk5e01.md#mem1-的装载顺序)，不读取游戏文件或调用 DOL 入口。

- 逐字节比对 10 个段。位于 BSS 范围内的 `_sdata2` 必须保留全部 31,040 字节，两侧空隙和预留栈均为零。
- 盘头和低内存指针按大端序读回。32 字节 FST 预留 82,312 字节容量，对齐后起点应为 `0x817EBE60`，BI2 和 arena 上界均为 `0x817E9E60`。检查时钟、IOS56 工作区、两组 RAM 的三种别名和边界。合成 apploader 写入的最低版本应为 `0x0038007B`，与主机提供的 `0x0038161E` 分开核对。
- 改写低内存、代码、BSS、`_sdata2`、栈、BI2、FST 和 MEM2。传入截断、重叠、地址回绕、侵入保留区或元数据不符的输入，必须报出对应错误，原映射与抽查的字节保持不变。
- 调用 `Memory::Reset()` 后两组映射均应消失。用同一份输入重新初始化，重复全部装载检查。

## 合成启动验证

在仓库根目录运行 `ctest --preset release -R '^runtime\.startup$'`。[启动测试](../../runtime/tests/startup_test.cpp)使用 128 字节 MEM1 和三个[合成入口](../../runtime/tests/translation/Program.cs)。CTest 的 10 秒超时用于发现轮询无法退出。

| 入口 | 输入与通过条件 |
| --- | --- |
| `0x80001300` | 写 FPSCR、置 NI 并读回 `0xC0000006`。向 SPR 1017 写 `0x80201235`，轮询后读到 `0x80201234`，反序写入 `34 12` 并执行 `sc`。将目标改到 RAM 末字节时，应报告入口且不留下部分写入 |
| `0x80001400` | 按高、低、高读取时基。合成时钟在第三次读取时从 tick `0xFFFFFFFF` 跨到 `0x100000001`，必须重试一次并返回后一值。另核对 SPR 268、269、每秒 tick 数和大时间跨度 |
| `0x80001500` | 双元素 S16 输入 -5、64，加载为 -2.5、32，存成 S8 字节 `F6 7F`。单元素栈输入 U8 201，加载为 402、1，存成 U16 201 |

直接调用补测两个 `<1u, true>` 回退模板、浮点栈保存和恢复、NaN 和次正规数、GQR 假设不符、保留类型、越界和未支持的 MMIO。另检查 FPSCR 字段掩码、嵌套异常退出时的 NI 恢复、五种陷阱条件、启动寄存器独立读回和复位。对应[主机实现边界](../architecture/cpu.md)。

## 绘制翻译验证

`runtime.translated` 以 `SyntheticDraw` 和 `SyntheticFlush` 为手写对照。[合成指令](../../runtime/tests/translation/Program.cs)使用以下三个入口，这些地址仅用于测试。

| 入口 | 通过条件 |
| --- | --- |
| `0x80001000` | 配置 SPR 921、CP 和 PI，写显示列表并调用顶点函数。返回时栈指针和 LR 恢复，CP 控制值加 7 后，r3 和栈上结果都为 `0x18` |
| `0x80001100` | 从缓存地址读取经非缓存地址写入的坐标和颜色，最后一次加载的 f1 等于 `0.8f`。首块中绘制命令已收到 23 字节，还缺 16 字节 |
| `0x80001200` | 通过生成的间接分发表调用，根据 r4 选择补零或写入 BP。正常路径检查 CR0 和 PI 写指针回绕，错误路径检查失败位置和上下文恢复 |

两组都逐字节比较完整 `.keyfifo` 内容及全部 RGBA8 像素。采集数据包含原始块、列表快照、展开命令和结束状态。从仓库根目录单独运行软件验证或硬件对照。

```powershell
ctest --preset release -R '^runtime\.translated$'
.\build\llvm\runtime_dx11_test.exe --hardware --translated
```

## 显卡验证

在仓库根目录单独验证硬件显卡。

```powershell
.\build\llvm\runtime_dx11_test.exe --hardware
```

两次 32 字节传输引用一个显示列表，绘制橙色三角形。测试先检查中心和背景颜色，再清空模拟内存、清屏、回放，比对全部 65 × 63 像素。第二组在绘制后加入 BP 写入，要求采集与回放在同一条命令报错，失败前的像素仍须一致。两组符合预期时程序返回 0。

## 保存和独立回放

在仓库根目录运行。`--capture` 将两份合成样本写入已忽略的 `captures/`，再次运行会覆盖同名文件。默认使用 WARP。

```powershell
.\build\llvm\runtime_dx11_test.exe --capture
.\build\llvm\runtime_dx11_test.exe --replay .\captures\triangle.keyfifo
.\build\llvm\runtime_dx11_test.exe --replay .\captures\bp.keyfifo
```

- `triangle.keyfifo` 应返回 0，报告展开后 87 字节、1 次绘制。
- `bp.keyfifo` 应返回 1，报告 `GX burst #2: command #24 opcode 0x61`。显示列表含 2 次 CP 写入和 20 条 NOP，第 23 条是绘制，第 24 条写 BP 寄存器 `0x52`。

独立回放按[样本格式](../architecture/README.md)检查命令和错误，像素对比由双组测试完成。目前快照仅覆盖显示列表，尚未接入纹理和索引数组。
