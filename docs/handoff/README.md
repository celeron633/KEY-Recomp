# Agent 快速上手

在 Codex 打开 **`D:\Project\KEY-Recomp`**。整个项目共用根目录的 Git 仓库和 CMake 预设。先读[根目录约定](../../AGENTS.md)和目标模块的 `AGENTS.md`。

## 建立基线

从仓库根目录运行，当前无需游戏文件。

```powershell
git status -sb
cmake --workflow --preset verify
```

预期 6 项通过，静态库和测试程序在 `build/Release/`。见[构建说明](../build/README.md)和[显卡测试与样本回放](../testing/README.md)。

## 第一段读什么代码

从 `runtime/tests/dx11_fifo_test.cpp` 的 `Run` 开始。它用 256 字节模拟内存把 FIFO、命令处理器和渲染器串起来。按下表定位，路径均相对仓库根目录。

| 想查什么 | 从哪里读 |
| --- | --- |
| 翻译代码调用的六个写入函数 | `third_party/wiicompiled/runtime/include/guest_abi/gx_fifo.h` → `runtime/src/gx_bridge.cpp` |
| FIFO 环形队列、断点和中断 | `runtime/src/gx_fifo.cpp` |
| 原始数据块、内存快照、展开命令和失败定位 | `runtime/src/gx_capture.cpp` 的 `GxRecorder` 与 `ReplayGxCapture` |
| 半包、显示列表和顶点步长 | `gx/src/gx_stream.cpp` → `gx/src/command_processor.cpp` |
| 支持哪些绘制状态 | `gx/src/d3d11_renderer.cpp` 的 `Submit` |
| 帧缓冲复制参数和颜色转换 | `gx/src/xfb.cpp` |

## 下一步从哪里开始

先读[架构](../architecture/README.md)和[开发顺序](../roadmap/README.md)。下一步梳理 WiiCompiled 的 CPU 运行时依赖，用合成代码验证访存、MMIO 和 FIFO 接线。采集与回放沿用 `GxRecorder` 和 `ReplayGxCapture`。等游戏能通过 FIFO 正常运行，再测 SDK 热点。

旧工程 `D:\Project\kirby-epic-yarn-recomp` 仅供对照。启动接线看 `runtime/src/app/main.cpp`，绘制和回读看 `runtime/src/graphics/gx_draw.cpp`、`gx_xfb.cpp`。旧工程的运行结果不能作为新工程的验收结果。游戏数据、生成代码、存档和真实抓帧仅保存在本地忽略目录。
