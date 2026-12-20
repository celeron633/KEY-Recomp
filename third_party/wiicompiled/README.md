# WiiCompiled

本仓库以源码快照引入 [patchzyy/Wiicompiled](https://github.com/patchzyy/Wiicompiled) 的以下部分。上游版本和完整提交号见 [VERSION.txt](VERSION.txt)。

| 路径 | 用途 |
| --- | --- |
| `translator/src/` | PowerPC 翻译器和命令行程序 |
| `Launcher/WiiCompiled.Setup.Common/` | 翻译器 CLI 引用的共享项目 |
| `runtime/include/guest_abi/`、`runtime/include/isa/`、`runtime/include/ppc_isa_memory.h` | guest 接口和指令辅助头 |
| [LICENSE](LICENSE)、[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) | 上游许可和完整署名清单，部分组件未随本项目引入 |

本地改动将六个 `GX_HLE_FIFO_Write*` 声明从 `guest_abi/memory_access.h` 拆到 [guest_abi/gx_fifo.h](runtime/include/guest_abi/gx_fifo.h)，原头文件包含它。升级时保留此接口并核对调用约定。项目专用实现放在根目录的 [runtime](../../runtime/README.md) 和 [gx](../../gx/README.md)。

根构建只通过 `wiicompiled_abi` 引用头文件。当前验证不编译 .NET 翻译器，也不引入上游游戏工程、主机运行时或图形子模块。参见[构建说明](../../docs/build/README.md)。

## 更新源码

1. 选定上游提交，按表中路径同步源码和许可。检查 [CLI 工程](translator/src/Translator.Cli/Translator.Cli.csproj)引用的项目及 ABI 头文件依赖是否变化。
2. 核对独立 FIFO 头和[主机侧实现](../../runtime/src/gx_bridge.cpp)的函数签名。对照上游同一版本的 `runtime/include/guest_abi/`，逐项核对本地改动。
3. 更新 [VERSION.txt](VERSION.txt) 和本页的本地差异说明，从仓库根目录运行 `cmake --workflow --preset verify`。如果改动涉及翻译器，还需单独验证其构建和生成代码。
