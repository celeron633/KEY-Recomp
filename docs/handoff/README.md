# Agent 快速上手

在 Codex 打开 **`D:\Project\KEY-Recomp`**。整个项目共用根目录的 Git 仓库和 CMake 预设。先读[根目录约定](../../AGENTS.md)，再按需查看 [runtime](../../runtime/AGENTS.md)、[gx](../../gx/AGENTS.md) 或 [docs](../AGENTS.md) 的约定。

## 建立基线

从仓库根目录运行，当前无需游戏文件。

```powershell
git status -sb
cmake --workflow --preset verify
```

预期 10 项通过，静态库和测试程序在 `build/llvm/`。见[LLVM-MinGW 与 .NET 8 构建说明](../build/README.md)和[显卡测试与样本回放](../testing/README.md)。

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
| DOL 段、低内存和重置后装载 | [boot_memory.cpp](../../runtime/src/boot_memory.cpp) 和 [boot_memory_test.cpp](../../runtime/tests/boot_memory_test.cpp) |
| 翻译代码调用的六个写入函数 | [WiiCompiled 声明](../../third_party/wiicompiled/runtime/include/guest_abi/gx_fifo.h) → [runtime/src/gx_bridge.cpp](../../runtime/src/gx_bridge.cpp) |
| FIFO 环形队列、断点和中断 | [runtime/src/gx_fifo.cpp](../../runtime/src/gx_fifo.cpp) |
| 原始数据块、内存快照、展开命令和失败定位 | [runtime/src/gx_capture.cpp](../../runtime/src/gx_capture.cpp) 的 `GxRecorder` 与 `ReplayGxCapture` |
| 半包、显示列表和顶点步长 | [gx/src/gx_stream.cpp](../../gx/src/gx_stream.cpp) → [gx/src/command_processor.cpp](../../gx/src/command_processor.cpp) |
| 支持哪些绘制状态 | [gx/src/d3d11_renderer.cpp](../../gx/src/d3d11_renderer.cpp) 的 `Submit` |
| 帧缓冲复制参数和颜色转换 | [gx/src/xfb.cpp](../../gx/src/xfb.cpp) |

## 下一步从哪里开始

先读[RK5E01 启动前核对](../architecture/rk5e01.md)和[开发顺序](../roadmap/README.md)。空清单全量翻译已通过两种配置的完整链接，启动内存已用合成数据验证，未运行游戏。接下来核对 Hollywood 时钟和启动所需的设备寄存器。采集与回放沿用 `GxRecorder` 和 `ReplayGxCapture`。

本机诊断结果在 `local/rk5-link/`。`reference/generated/build_shards/shards.cmake` 对应从翻译阶段就启用空清单的结果，`verified.json` 列出原 32 个目标的逐项复查和 PE 检查结果。`shards/` 仅作旧逐函数源码重新分片的对照。链接映射见 `build/empty-Debug/full.map` 和 `build/empty-Release/full.map`。这些本地产物均不参与常规构建。

## 旧工程可复用的实现和测试

下表路径相对旧工程 `kirby-epic-yarn-recomp`（`2e9a279` 加本地修改）。先核对测试和调用约定，移入实现时保留许可和来源，按当前模块接口接线。

| 优先级 | 对照源码 | 复用范围 |
| --- | --- | --- |
| 设备 | `runtime/src/boot/clock.cpp`、`runtime/src/devices/interrupts.cpp`、`tests/unit/devices/` | 对照 Hollywood 音频时钟写掩码、PI 中断、EXI DMA 和 DSP 邮箱样本。保留本项目的 MMIO 宽度和越界检查，避免重复实现 PI 的 FIFO 寄存器 |
| 中断与调度 | `runtime/native-src/services/ios.cpp`、`runtime/native-src/threading/scheduler.cpp`、`runtime/src/threading/continuations.cpp` | 核对恢复中断时投递完成回调的顺序。切换主机栈时同步当前 CPU 指针、浮点控制和中断状态。旧代码依赖 `HostContext`，本项目计划使用 Windows Fiber。启用原生入口前须重查完整上下文和内联情况 |
| GX 数据与性能 | `runtime/src/graphics/pos_matrix.cpp`、`gx_draw.cpp`、`docs/scene-bench.md` | 矩阵上传要先写 5 字节头，再读 48 字节矩阵，保留量化与访存回退。索引数组按最大引用下标限定读取范围，纹理和调色板比较内容快照。在 DX11 上分别测量不变状态、状态切换和同步读回，旧后端耗时仅作实验设计参考 |

旧工程的启动内存实现和合成测试已移入 [runtime.boot_memory](../testing/README.md#启动内存验证)，来源见 [runtime/NOTICE](../../runtime/NOTICE)。Hollywood 时钟合成测试已用本项目 LLVM-MinGW 独立编译，通过 10 项检查，尚未纳入 CTest。旧工程的 `tools/kirby.py` 与 `tools/audits/` 可用于复核同版输入的函数地址、长度、摘要和对象位置。

旧工程仅供对照，验收以本仓库的构建和测试为准。光盘数据、生成代码、存档和抓帧分别放在根目录的 `disc/`、`generated/`、`saves/` 和 `captures/`，本地配置放在 `local/`。这些目录都由[根目录忽略规则](../../.gitignore)排除。
