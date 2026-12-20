# KEY-Recomp

Kirby’s Epic Yarn（美版 RK5E01）的 Windows x64 原生重编译项目。当前已用合成 FIFO 验证 Direct3D 11 离屏渲染、采集和回放，尚未接入游戏启动。

安装 Visual Studio C++ 桌面开发工具、Windows SDK 和 CMake 3.25+ 后，在仓库根目录运行

```powershell
cmake --workflow --preset verify
```

该命令构建 `gx.lib` 和 `runtime.lib`，并运行 6 项测试。无需游戏文件或 Git 子模块。

| 目录 | 用途 |
| --- | --- |
| [runtime](runtime/README.md) | 主机服务、内存与 MMIO、FIFO 传输和样本回放 |
| [gx](gx/README.md) | GX 命令、顶点、图像格式和 D3D11 |
| [third_party/wiicompiled](third_party/wiicompiled/README.md) | 固定版本的翻译器和 guest ABI |
| [docs](docs/README.md) | [快速上手](docs/handoff/README.md)、[构建](docs/build/README.md)、[测试](docs/testing/README.md)和[路线图](docs/roadmap/README.md) |

项目许可见 [LICENSE](LICENSE)。来源与署名见 [gx/NOTICE](gx/NOTICE)、[runtime/NOTICE](runtime/NOTICE) 和 [WiiCompiled 第三方声明](third_party/wiicompiled/THIRD-PARTY-NOTICES.md)。
