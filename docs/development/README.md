# 开发指南

从仓库根目录工作。修改前用 `git status -sb` 确认工作区状态，查看[项目约定](../../AGENTS.md)和对应模块的说明（[runtime](../../runtime/AGENTS.md)、[gx](../../gx/AGENTS.md)、[docs](../AGENTS.md)）。

- 日常开发用[一键验证](../build/README.md#一键验证)，合成测试无需游戏文件。
- 需要观察游戏行为时，按[本地游戏构建](../build/README.md#本地游戏构建)准备输入，再按[启动验收](../testing/README.md#本地游戏启动)核对窗口和离屏读回。已验证范围和后续任务见[路线图](../roadmap/README.md)。

## 代码入口

### Windows 安装器

[app.py](../../tools/installer/app.py) 连接窗口操作和后台任务，[view.py](../../tools/installer/view.py) 管理布局、进度与日志显示，[theme.py](../../tools/installer/theme.py) 绘制布纹和控件。[pipeline.py](../../tools/installer/pipeline.py) 负责构建与安装，不依赖 Qt。

修改界面、安装步骤和安装错误时，编辑 [setup_messages.py](../../tools/installer/setup_messages.py)。命令行与安装器共用的构建、打包提示在 [build_messages.py](../../tools/build/build_messages.py)。每条消息把英文和简体中文放在一起，动态参数使用同名占位符，例如 `{path}`。调用方只传一次参数，界面切换语言时重新显示对应文本，外部工具日志保持原文。两份文案随 Python 模块打包，无需单独编译翻译文件。修改后运行[安装器测试](../testing/README.md#安装器)。

### 游戏运行时

沿游戏启动路径阅读时，从 [`Run`](../../runtime/game/main.cpp) 开始。它在装载 DOL 和配置设备后，将 FIFO 消费端接到 `gx::CommandProcessor`，再调用游戏入口。只想跟踪一次绘制时，可以从[合成绘制测试](../../runtime/tests/dx11_fifo_test.cpp)的 `Run` 开始。它用 256 字节模拟内存串起 CPU、FIFO 和渲染器。

| 想查什么 | 从哪里读 |
| --- | --- |
| 合成指令、翻译和生成文件清单 | [Program.cs](../../runtime/tests/translation/Program.cs) 和 [CMakeLists.txt](../../runtime/tests/translation/CMakeLists.txt) |
| CPU 上下文、注册表、间接分发和 SPR | [runtime/src/cpu.cpp](../../runtime/src/cpu.cpp) 和 [runtime/tests/cpu_test.cpp](../../runtime/tests/cpu_test.cpp) |
| 游戏构建、入口和设备初始化 | [translate.cmake](../../runtime/game/translate.cmake) 和 [main.cpp](../../runtime/game/main.cpp) |
| 中断、原生入口和线程栈 | [interrupts.cpp](../../runtime/src/devices/interrupts.cpp)、[native](../../runtime/native/) 和 [continuations.cpp](../../runtime/src/threading/continuations.cpp) |
| Wii Remote 探测、报告和回调 | [WPAD 原生入口](../../runtime/native/devices/wpad.cpp) → [设备实现](../../runtime/src/devices/wpad.cpp) → [合成测试](../../runtime/tests/devices/wpad_test.cpp) |
| 游戏内设置 | [窗口与全屏](../../runtime/game/window.cpp) → [交互和绘制](../../runtime/game/osd/) → [OSD 测试](../testing/README.md#游戏内设置) |
| 手柄、倾斜与指针 | [SDL3 采样](../../runtime/game/input/gamepad.cpp) → [来源选择与体感换算](../../runtime/src/input/motion.cpp) → [合成和虚拟设备测试](../testing/README.md#倾斜与指针) |
| 光盘、IOS 和存档 | [disc.cpp](../../runtime/src/services/disc.cpp)、[ios_service.cpp](../../runtime/src/services/ios_service.cpp) 和 [nand.cpp](../../runtime/src/services/nand.cpp) |
| 启动寄存器、时基、FPSCR 和量化访存 | [startup_test.cpp](../../runtime/tests/startup_test.cpp)、[ppc_helpers.cpp](../../runtime/src/ppc_helpers.cpp) 和 [ppc_quantized.cpp](../../runtime/src/ppc_quantized.cpp) |
| 内存别名、越界和 MMIO 分流 | [runtime/src/memory.cpp](../../runtime/src/memory.cpp) |
| DOL 段、低内存和重置后装载 | [boot_memory.cpp](../../runtime/src/boot_memory.cpp) 和 [boot_memory_test.cpp](../../runtime/tests/boot_memory_test.cpp) |
| 翻译代码调用的六个写入函数 | [WiiCompiled 声明](../../third_party/wiicompiled/runtime/include/guest_abi/gx_fifo.h) → [runtime/src/gx_bridge.cpp](../../runtime/src/gx_bridge.cpp) |
| FIFO 环形队列、断点和中断 | [runtime/src/gx_fifo.cpp](../../runtime/src/gx_fifo.cpp) |
| 报错现场、符号化和调用栈 | [crash_report.cpp](../../runtime/src/crash_report.cpp) 和 [运行时错误报告](../testing/README.md#运行时错误报告) |
| 原始数据块、内存快照、展开命令和失败定位 | [runtime/src/gx_capture.cpp](../../runtime/src/gx_capture.cpp) 的 `GxRecorder` 与 `ReplayGxCapture` |
| 半包、显示列表和顶点步长 | [gx/src/fifo/gx_stream.cpp](../../gx/src/fifo/gx_stream.cpp) → [gx/src/fifo/command_processor.cpp](../../gx/src/fifo/command_processor.cpp) |
| 位置矩阵上传与回退 | [SDK 入口](../../runtime/native/pos_matrix.cpp) → [FIFO 写入](../../runtime/src/pos_matrix.cpp) |
| BP、CP、XF 状态与纹理缓存 | [display.cpp](../../gx/src/display/display.cpp) 和 [纹理解码](../../gx/src/display/texture.cpp) |
| 顶点属性、光照、投影及纹理坐标 | [draw.cpp](../../gx/src/display/draw.cpp) |
| TEV 寄存器、纹理选择和间接采样 | [绘制状态](../../gx/src/display/tev.cpp) → [顶点和像素着色器](../../gx/src/dx11/draw_shader.h) |
| DX11 设备与着色器编译 | [d3d11_renderer.cpp](../../gx/src/dx11/d3d11_renderer.cpp) 和[私有资源定义](../../gx/src/dx11/renderer_impl.h) |
| DX11 纹理上传、状态绑定和顶点合批 | [pipeline.cpp](../../gx/src/dx11/pipeline.cpp) |
| 内部分辨率、MSAA、快照和原生读回 | [efb.cpp](../../gx/src/dx11/efb.cpp) 和[计算着色器](../../gx/src/dx11/compute_shader.h) |
| 窗口缩放、FXAA、FSR 1、OSD 合成和呈现 | [present.cpp](../../gx/src/dx11/present.cpp)、[常规计算着色器](../../gx/src/dx11/compute_shader.h)和 [FSR 1 着色器](../../gx/src/dx11/fsr1_shader.h.in) |
| 帧缓冲复制参数和颜色转换 | [gx/src/display/xfb.cpp](../../gx/src/display/xfb.cpp) |

## 提交约定

项目提交采用 Conventional Commits。标题写成 `type(scope): 简述`，范围可省略。常用类型有 `feat`、`fix`、`refactor`、`test`、`docs`、`build` 和 `chore`。破坏性改动在冒号前加 `!`。通常用两三行说清改动和目的，标题和正文间空一行。

```text
fix(gx): reject truncated display lists

Stop decoding before the list reads into the parent FIFO.
```

关键问题随代码更新对应文档。设计取舍写入[架构](../architecture/README.md)，复现输入和通过条件写入[测试](../testing/README.md)，待解决的问题写入[路线图](../roadmap/README.md)。性能优化另按[性能索引](../perf/README.md#追加记录)追加编号文档，保留基线、复测结果和验证范围。

新检出后，在仓库根目录运行以下命令启用[提交检查](../../.githooks/commit-msg)。该设置只影响当前仓库。钩子检查标题、正文分隔和篇幅，标题与正文合计最多三行非空文本。

```powershell
git config --local core.hooksPath .githooks
```

游戏文件、翻译产物、存档、抓帧和本地配置分别放在 `disc/`、`generated/`、`saves/`、`captures/` 和 `local/`，这些目录由[根目录忽略规则](../../.gitignore)排除。
