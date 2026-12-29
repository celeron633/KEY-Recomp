# WiiCompiled

本仓库以源码快照引入 [patchzyy/Wiicompiled](https://github.com/patchzyy/Wiicompiled) 的以下部分。上游版本和完整提交号见 [VERSION.txt](VERSION.txt)。

| 路径 | 用途 |
| --- | --- |
| `translator/src/` | PowerPC 翻译器和命令行程序 |
| `Launcher/WiiCompiled.Setup.Common/` | 翻译器 CLI 引用的共享项目 |
| `runtime/include/guest_abi/`、`runtime/include/isa/`、`runtime/include/ppc_isa_memory.h` | guest 接口和指令辅助头 |
| [LICENSE](LICENSE)、[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) | 上游许可和完整署名清单，部分组件未随本项目引入 |

本地改动将六个 `GX_HLE_FIFO_Write*` 声明从 `guest_abi/memory_access.h` 拆到 [guest_abi/gx_fifo.h](runtime/include/guest_abi/gx_fifo.h)，原头文件包含它。升级时保留此接口并核对调用约定。项目专用实现放在根目录的 [runtime](../../runtime/README.md) 和 [gx](../../gx/README.md)。

## 带检查的主机适配

`wiicompiled_abi` 统一定义 `WIICOMPILED_CHECKED_HOST`，由 [runtime](../../runtime/README.md) 提供主机实现。[翻译测试](../../runtime/tests/translation/Program.cs)直接引用 `Translator.Core`，编译生成的合成函数及注册表。构建不引入上游游戏工程或图形子模块。参见[CPU 与访存](../../docs/architecture/cpu.md)。

| 本地改动 | 目的 |
| --- | --- |
| [Translator.Cli.csproj](translator/src/Translator.Cli/Translator.Cli.csproj) | 将 YamlDotNet 从 15.1.2 更新至 [18.1.2](https://github.com/YamlDotNet/YamlDotNet/releases/tag/v18.1.2)，修复[递归哈希问题](https://github.com/advisories/GHSA-r5w3-c3gf-w53h)，避免首次还原触发 NU1903。安装器随附[依赖许可](../../tools/installer/NOTICE) |
| [dispatch.h](runtime/include/guest_abi/dispatch.h) | 关闭上游游戏专用的地址映射、调用参数过滤和原生替换。缺失目标交给主机报告 |
| [flat_memory.h](runtime/include/guest_abi/flat_memory.h) | 两版的 `RequiresCheckedAccess()` 都返回真，避免进入依赖上游异常处理和回绕镜像的路径 |
| [memory_access.h](runtime/include/guest_abi/memory_access.h) | 八种常规 D 型写入直接调用对应标量入口。定义 `WIICOMPILED_FASTMEM` 时，标量和栈通过软件权限检查后使用固定基址，含 `FlatWriteRam*` |
| [memory.h](runtime/include/guest_abi/memory.h) | 允许 `TryWrite32` 传播同步设备异常，地址错误仍返回 false |

[范围分组](translator/src/Translator.Core/CodeGen/GuestMemoryRangeLowering.cs)与[生成入口](translator/src/Translator.Core/CodeGen/CxxLinearCodeGenerator.cs)在上游分组后加一道借用检查。跨基本块、调用或可能触发同步 GPU 复制的其他存储时，不发出指针解析，保留空指针回退。[访存辅助头](runtime/include/guest_abi/memory_access.h)通过 `WIICOMPILED_STACK_RANGES` 接入同页栈范围，`WIICOMPILED_DATA_RANGES` 开启普通范围的读写权限证明，`WIICOMPILED_RANGE_PROFILE` 单独启用命中计数。

[浮点栈生成器](translator/src/Translator.Core/CodeGen/CxxLinearCodeGenerator.StackFprs.cs)用 `ResolveStackRangeHost` 验证相邻的 2～4 个 16 字节槽，包含双精度值和 GQR0 单精度对。原有逐条回退不变，无需上游 D 型回绕镜像。

[Windows 映射](../../runtime/src/fastmem.cpp)对照上游 [d779ae2 的 guest_flat_memory.cpp](https://github.com/patchzyy/Wiicompiled/blob/d779ae237d002a8bd2bad5aba738e50bde2f9354/runtime/src/guest_flat_memory.cpp)，仅使用占位区切分和共享视图方案。KEY 自行管理重载、部分失败清理和挂起写回。未引入上游的未映射区按需提交或异常接管。

## 更新源码

1. 选定上游提交，按表中路径同步源码和许可。检查 [CLI 工程](translator/src/Translator.Cli/Translator.Cli.csproj)引用的项目及 ABI 头文件依赖是否变化。
2. 核对独立 FIFO 头和[主机侧实现](../../runtime/src/gx_bridge.cpp)的函数签名。对照上游同一版本的 `runtime/include/guest_abi/`，逐项核对本地改动。
3. 更新 [VERSION.txt](VERSION.txt) 和本页的本地差异说明，从仓库根目录运行 `cmake --workflow --preset verify`。如果改动涉及翻译器，还需单独验证其构建和生成代码。
