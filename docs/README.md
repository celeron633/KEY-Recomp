# KEY-Recomp

Windows x64 · Kirby’s Epic Yarn（KEY）· 美版 RK5E01

**首次接手先读 [Agent 快速上手](handoff/README.md)。** 已验证合成 CPU 调用经访存和 MMIO 到 FIFO 的路径，以及 D3D11 离屏绘制、独立回放和失败定位。尚未接入游戏启动、完整 GX 和窗口显示。

| 入口 | 内容 |
| --- | --- |
| [架构](architecture/README.md) | 目标架构、当前调用链、模块边界 |
| [CPU 与访存](architecture/cpu.md) | 函数注册、RAM 别名、设备寄存器和检查范围 |
| [技术选型](architecture/stack.md) | 已采用和待接入的组件、选择理由 |
| [编译](build/README.md) | 工具链、第三方依赖和根目录构建 |
| [WiiCompiled](../third_party/wiicompiled/README.md) | 源码范围、固定版本、FIFO 接口差异和更新步骤 |
| [测试](testing/README.md) | 自动测试和硬件验证 |
| [开发顺序](roadmap/README.md) | 从可回放的游戏命令到原生 SDK 替换 |
