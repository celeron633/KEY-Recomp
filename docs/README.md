# KEY-Recomp

Windows x64 · Kirby’s Epic Yarn（KEY）· 美版 RK5E01

[本地游戏构建](build/game.md#本地游戏构建)已验证 RK5E01 标题菜单、键盘选档、开场转场和[进入 Patch Castle](testing/README.md#进入-patch-castle)。操作和存档位置见[游戏使用指南](usage/README.md)。

| 入口 | 内容 |
| --- | --- |
| [开发指南](development/README.md) | 代码入口、验证方式和提交约定 |
| [架构](architecture/README.md) | 目标架构、当前调用链、模块边界 |
| [CPU 与访存](architecture/cpu.md) | 函数注册、RAM 别名、设备寄存器和检查范围 |
| [RK5E01 启动](architecture/rk5e01.md) | 启动配置、完整链接、DOL 入口、内存布局和低地址调试钩子 |
| [技术选型](architecture/stack.md) | 已采用的组件与选择理由 |
| [Windows 安装器](installer/README.md) | [安装与更新](installer/usage.md)、[开发与发布](installer/development.md)、[测试与验收](installer/testing.md) |
| [游戏使用指南](usage/README.md) | [启动与存档](usage/launch.md)、[键鼠与手柄](usage/controls.md)、[游戏内设置](usage/settings.md) |
| [编译](build/README.md) | [源码构建与打包](build/game.md)、[工具链与验证](build/cmake.md) |
| [WiiCompiled](../third_party/wiicompiled/README.md) | 源码范围、固定版本、FIFO 接口差异和更新步骤 |
| [测试](testing/README.md) | 自动测试、硬件验证和[运行时错误报告](testing/README.md#运行时错误报告) |
| [GX 实现进度](roadmap/gx.md) | 按功能查看渲染支持范围、验证证据和剩余缺口 |
| [性能路线图](roadmap/perf.md) | 独立 Fastmem 构建、GPU 写回、访存优化与对照标准 |
| [GX 定点调试](testing/gx-probe.md) | 指定玩家起点，抓取一帧并按像素筛选绘制包 |
| [GX 覆盖分析](testing/gx-audit.md) | 静态扫描游戏代码和资源，结合 FIFO 回放与实时统计定位渲染缺口 |
| [性能优化历史](perf/README.md) | 分版本实测、[帧日志](perf/90-frame-log.md)、[Deep-Dive Deep 调试步骤](perf/91-deep-dive-deep.md)和旧工程对照 |
| [路线图](roadmap/README.md) | 已验证的游戏流程、图形限制和后续里程碑 |
