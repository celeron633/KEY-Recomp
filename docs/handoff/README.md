# Agent 快速上手

在 Codex 打开 **`D:\Project\KEY-Recomp`**。整个项目共用根目录的 Git 仓库和 CMake 预设。先读[根目录约定](../../AGENTS.md)，再按需查看 [runtime](../../runtime/AGENTS.md)、[gx](../../gx/AGENTS.md) 或 [docs](../AGENTS.md) 的约定。

## 建立基线

从仓库根目录运行，当前无需游戏文件。

```powershell
git status -sb
cmake --workflow --preset verify
```

预期 9 项通过，静态库和测试程序在 `build/llvm/`。见[LLVM-MinGW 与 .NET 8 构建说明](../build/README.md)和[显卡测试与样本回放](../testing/README.md)。

## 提交约定

项目提交采用 Conventional Commits。标题写成 `type(scope): 简述`，范围可省略。常用类型有 `feat`、`fix`、`refactor`、`test`、`docs`、`build` 和 `chore`。破坏性改动在冒号前加 `!`。通常用两三行说清改动和目的，标题和正文间空一行。

```text
fix(gx): reject truncated display lists

Stop decoding before the list reads into the parent FIFO.
```

关键问题随代码更新对应文档。设计取舍写入[架构](../architecture/README.md)，复现输入和通过条件写入[测试](../testing/README.md)，待解决的问题写入[路线图](../roadmap/README.md)。

新检出后，从仓库根目录执行一次以下命令，启用[提交检查](../../.githooks/commit-msg)。该设置只影响当前仓库。钩子检查标题、正文分隔和篇幅，标题与正文合计最多三行非空文本。

```powershell
git config --local core.hooksPath .githooks
```

## 第一段读什么代码

从 [runtime/tests/dx11_fifo_test.cpp](../../runtime/tests/dx11_fifo_test.cpp) 的 `Run` 开始。它用 256 字节模拟内存把 CPU、FIFO 和渲染器串起来。`--translated` 会在同一设备上比对手写入口和 WiiCompiled 生成的函数。主机侧接口在 [key::runtime](../../runtime/include/runtime)，图形接口在 [key::gx](../../gx/include/gx)。

| 想查什么 | 从哪里读 |
| --- | --- |
| 合成指令、翻译和生成文件清单 | [Program.cs](../../runtime/tests/translation/Program.cs) 和 [CMakeLists.txt](../../runtime/tests/translation/CMakeLists.txt) |
| CPU 上下文、注册表、间接分发和 SPR | [runtime/src/cpu.cpp](../../runtime/src/cpu.cpp) 和 [runtime/tests/cpu_test.cpp](../../runtime/tests/cpu_test.cpp) |
| 启动寄存器、时基、FPSCR 和量化访存 | [startup_test.cpp](../../runtime/tests/startup_test.cpp)、[ppc_helpers.cpp](../../runtime/src/ppc_helpers.cpp) 和 [ppc_quantized.cpp](../../runtime/src/ppc_quantized.cpp) |
| 内存别名、越界和 MMIO 分流 | [runtime/src/memory.cpp](../../runtime/src/memory.cpp) |
| 翻译代码调用的六个写入函数 | [WiiCompiled 声明](../../third_party/wiicompiled/runtime/include/guest_abi/gx_fifo.h) → [runtime/src/gx_bridge.cpp](../../runtime/src/gx_bridge.cpp) |
| FIFO 环形队列、断点和中断 | [runtime/src/gx_fifo.cpp](../../runtime/src/gx_fifo.cpp) |
| 原始数据块、内存快照、展开命令和失败定位 | [runtime/src/gx_capture.cpp](../../runtime/src/gx_capture.cpp) 的 `GxRecorder` 与 `ReplayGxCapture` |
| 半包、显示列表和顶点步长 | [gx/src/gx_stream.cpp](../../gx/src/gx_stream.cpp) → [gx/src/command_processor.cpp](../../gx/src/command_processor.cpp) |
| 支持哪些绘制状态 | [gx/src/d3d11_renderer.cpp](../../gx/src/d3d11_renderer.cpp) 的 `Submit` |
| 帧缓冲复制参数和颜色转换 | [gx/src/xfb.cpp](../../gx/src/xfb.cpp) |

## 下一步从哪里开始

先读[RK5E01 启动前核对](../architecture/rk5e01.md)和[开发顺序](../roadmap/README.md)。13 个主机符号已通过合成测试。下一步重建基础分片和注册表，复查旧清单排除的 31 个原生替换入口及低地址目标。注意 DOL 的 BSS 总范围与已装载的 `_sdata2` 重叠。采集与回放沿用 `GxRecorder` 和 `ReplayGxCapture`。

旧工程仅供对照，验收以本仓库的构建和测试为准。光盘数据、生成代码、存档和抓帧分别放在根目录的 `disc/`、`generated/`、`saves/` 和 `captures/`，本地配置放在 `local/`。这些目录都由[根目录忽略规则](../../.gitignore)排除。
