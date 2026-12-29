# KEY-Recomp

[English](README.md) | **简体中文**

Kirby’s Epic Yarn（美版 RK5E01）的 Windows x64 原生重编译项目。通过 FIFO 接收图形指令，使用 Direct3D 11 渲染画面。

**项目专注于提升 Windows x64 平台上的 GX 渲染性能。** 选择单一平台，便于我们集中优化 Direct3D 11 渲染流程，并接入新的超分辨率技术。目前已支持 [AMD FSR 1 放大与锐化](docs/testing/README.md#fsr-1-水下同帧对照)，Windows 安装器默认构建支持 [NVIDIA DLSS 与 DLAA](docs/usage/settings.md#nvidia-dlss-与-dlaa) 的版本。支持的设备可在 F10 图形页选择模式。

## 游戏截图

<p align="center">
  <img src="docs/screenshots/title.png" width="49%" alt="Kirby’s Epic Yarn 标题菜单，当前选中单人模式">
  <img src="docs/screenshots/prince-dialogue.png" width="49%" alt="卡比与王子在城堡中对话">
  <br>
  <img src="docs/screenshots/patch-castle.png" width="49%" alt="Patch Castle 的跳跃教学牌和空中的红色宝石">
  <img src="docs/screenshots/star-collected.png" width="49%" alt="卡比击碎砖块并收集星星后的关卡画面">
</p>

已用键盘验证选档、跳过开场动画、从 Quilty Square 进入第一关 Patch Castle，以及向上投掷击碎砖块并收集星星。窗口默认播放 [AX 立体声](docs/architecture/rk5e01.md#ax-混音与播放)，加 `--mute` 可静音。键鼠和 SDL3 手柄可共用一只横握 Wii Remote，支持分别选择[倾斜与指针来源](docs/usage/controls.md#倾斜与指针)。手柄已通过虚拟设备测试，实体设备待验证。

## 构建与运行

使用 [Windows 安装器](docs/installer/usage.md)时，运行 `KEY-Recomp-Setup.exe`，选择自己合法导出的美版 RK5E01 Rev 0 镜像（`.wbfs`、`.iso` 或 `.rvz`）和安装目录。安装器会联网准备工具，在本机编译并安装游戏。更新时选原目录即可保留存档和设置。

在 Windows x64 上使用 Python 3.10+，从仓库根目录运行[命令行构建脚本](docs/build/game.md#从光盘镜像构建)。首次传入自己的美版 RK5E01 Rev 0 镜像，脚本自动解包并准备工具链。[函数映射](prebuilt/README.md)随仓库提供。

```powershell
python tools/build/build.py "D:\Games\Kirby.wbfs"
.\build\rk5\key_recomp.exe
```

已有 `disc/DATA/` 时省略镜像路径。只验证项目时，按[工具链说明](docs/build/cmake.md#工具链)准备 LLVM-MinGW、Ninja、CMake 3.25+ 和 .NET 8 SDK 后，在仓库根目录运行

```powershell
cmake --workflow --preset verify
```

该命令在 `build/llvm/` 构建 `libgx.a`、`libruntime.a` 和 `gx_audit.exe`，并运行 33 项合成测试。CPU 需支持 SSSE3 和 SSE4.1。无需游戏文件或 Git 子模块。

方向键选择，空格确认，Ctrl 返回，Enter 对应 Wii ＋ 键。按 Insert、F10 或手柄 Back + Start 打开[游戏内设置](docs/usage/settings.md)。详见[完整键位](docs/usage/controls.md)和[存档位置](docs/usage/launch.md#存档与配置)。若运行时报错退出，查看 `captures/crashes/` 下的[诊断日志与截图](docs/testing/README.md#运行时错误报告)。

## 项目结构

| 目录 | 用途 |
| --- | --- |
| [runtime](runtime/README.md) | 主机服务、内存与 MMIO、FIFO 传输和样本回放 |
| [gx](gx/README.md) | GX 命令、顶点、图像格式和 D3D11 |
| [tools](tools/gx_audit/) | [GX 覆盖分析](docs/testing/gx-audit.md)，核对 DOL、资源和运行时绘制 |
| [third_party/wiicompiled](third_party/wiicompiled/README.md) | 固定版本的翻译器和 guest ABI |
| [docs](docs/README.md) | [开发指南](docs/development/README.md)、[构建](docs/build/README.md)、[游戏使用指南](docs/usage/README.md)、[测试](docs/testing/README.md)和[路线图](docs/roadmap/README.md) |

## 致谢

感谢以下项目的作者和贡献者。

- [RivierGrullon/kirby-epic-yarn-recomp](https://github.com/RivierGrullon/kirby-epic-yarn-recomp) 的重编译工作为本项目的游戏启动、FIFO 传输、设备模拟和输入处理提供了实现基础。
- [Swiftshine/key](https://github.com/swiftshine/key) 的反编译成果提供了 RK5E01 的符号和代码段信息，用于生成[函数映射](prebuilt/README.md)和核对 Wii SDK 接口。
- [patchzyy/WiiCompiled](https://github.com/patchzyy/wiicompiled) 提供了本项目使用的 [PowerPC 翻译器和通用 ABI](third_party/wiicompiled/README.md)。

项目许可见 [LICENSE](LICENSE)。来源与署名见 [gx/NOTICE](gx/NOTICE)、[runtime/NOTICE](runtime/NOTICE) 和 [WiiCompiled 第三方声明](third_party/wiicompiled/THIRD-PARTY-NOTICES.md)。
