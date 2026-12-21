# KEY-Recomp

Kirby’s Epic Yarn（美版 RK5E01）的 Windows x64 原生重编译项目。通过 FIFO 和 Direct3D 11 显示画面。已用键盘验证选档、跳过开场动画和从 Quilty Square 进入第一关 Patch Castle。第一关已验证向上投掷击碎砖块并收集星星。窗口默认播放 [AX 立体声](docs/architecture/rk5e01.md#ax-混音与播放)，加 `--mute` 可静音。键鼠和 SDL3 手柄可共用一只横握 Wii Remote，支持分别选择[倾斜与指针来源](docs/build/README.md#倾斜与指针)。手柄已通过虚拟设备测试，实体设备待验证。

按[构建说明](docs/build/README.md)准备 LLVM-MinGW、Ninja、CMake 3.25+ 和 .NET 8 SDK 后，在仓库根目录运行

```powershell
cmake --workflow --preset verify
```

该命令在 `build/llvm/` 构建 `libgx.a`、`libruntime.a` 和 `gx_audit.exe`，并运行 32 项合成测试。CPU 需支持 SSSE3 和 SSE4.1。无需游戏文件或 Git 子模块。

本地已有解包数据和函数映射时，按[游戏构建说明](docs/build/README.md#本地游戏构建)运行 `cmake --workflow --preset game`，随后从根目录启动 `.\build\rk5\key_recomp.exe`。方向键选择，空格确认，Ctrl 返回，Enter 对应 Wii ＋ 键。按 Insert、F10 或手柄 Back + Start 打开[游戏内设置](docs/build/README.md#游戏内设置)。[完整键位与存档位置](docs/build/README.md#键盘与存档)。若运行时报错退出，查看 `captures/crashes/` 下的[诊断日志与截图](docs/testing/README.md#运行时错误报告)。

| 目录 | 用途 |
| --- | --- |
| [runtime](runtime/README.md) | 主机服务、内存与 MMIO、FIFO 传输和样本回放 |
| [gx](gx/README.md) | GX 命令、顶点、图像格式和 D3D11 |
| [tools](tools/gx_audit/) | [GX 覆盖分析](docs/testing/gx-audit.md)，核对 DOL、资源和运行时绘制 |
| [third_party/wiicompiled](third_party/wiicompiled/README.md) | 固定版本的翻译器和 guest ABI |
| [docs](docs/README.md) | [开发指南](docs/development/README.md)、[构建](docs/build/README.md)、[测试](docs/testing/README.md)和[路线图](docs/roadmap/README.md) |

项目许可见 [LICENSE](LICENSE)。来源与署名见 [gx/NOTICE](gx/NOTICE)、[runtime/NOTICE](runtime/NOTICE) 和 [WiiCompiled 第三方声明](third_party/wiicompiled/THIRD-PARTY-NOTICES.md)。
