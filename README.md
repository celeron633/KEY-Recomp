# KEY-Recomp

Kirby’s Epic Yarn（美版 RK5E01）的 Windows x64 原生重编译项目。已验证合成 PowerPC 指令经 WiiCompiled 翻译、CPU 分发、访存和 FIFO 到 Direct3D 11 离屏绘制与回放的路径。尚未接入游戏启动。

按[构建说明](docs/build/README.md)准备 LLVM-MinGW、Ninja、CMake 3.25+ 和 .NET 8 SDK 后，在仓库根目录运行

```powershell
cmake --workflow --preset verify
```

该命令在 `build/llvm/` 构建 `libgx.a` 和 `libruntime.a`，并运行 10 项测试。CPU 需支持 SSSE3 和 SSE4.1。无需游戏文件或 Git 子模块。

| 目录 | 用途 |
| --- | --- |
| [runtime](runtime/README.md) | 主机服务、内存与 MMIO、FIFO 传输和样本回放 |
| [gx](gx/README.md) | GX 命令、顶点、图像格式和 D3D11 |
| [third_party/wiicompiled](third_party/wiicompiled/README.md) | 固定版本的翻译器和 guest ABI |
| [docs](docs/README.md) | [快速上手](docs/handoff/README.md)、[构建](docs/build/README.md)、[测试](docs/testing/README.md)和[路线图](docs/roadmap/README.md) |

项目许可见 [LICENSE](LICENSE)。来源与署名见 [gx/NOTICE](gx/NOTICE)、[runtime/NOTICE](runtime/NOTICE) 和 [WiiCompiled 第三方声明](third_party/wiicompiled/THIRD-PARTY-NOTICES.md)。
