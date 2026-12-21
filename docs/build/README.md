# Windows 构建

## 工具链

使用 WiiCompiled 的 Windows x64 工具链。准备 CMake 3.25+、Ninja 和 LLVM-MinGW 的 UCRT x86_64 发行包。确保 `cmake`、`ninja` 在 PATH 中，将 LLVM-MinGW 解压到仓库的 `local/llvm-mingw/`，使 `bin/x86_64-w64-mingw32-clang++.exe` 位于该目录下。若这个编译器已在 PATH 中，可直接使用。

运行主机需支持 SSSE3 和 SSE4.1。WiiCompiled 的浮点栈保存和量化访存内联函数分别使用字节重排和整数扩展指令。`wiicompiled_abi` 向运行时和生成代码传递 `-mssse3 -msse4.1`，保留严格浮点选项。`gx` 单独构建时不受影响。

翻译测试需要 .NET 8 SDK。可将 SDK 解压到 `local/dotnet/`，使 `local/dotnet/dotnet.exe` 可用，或使用 PATH 中的 `dotnet`。测试直接引用 `Translator.Core`，没有外部 NuGet 包依赖。仅构建两个 C++ 库时，可关闭 `BUILD_TESTING` 和 `KEY_BUILD_GAME`，无需 .NET。

本机验证用 CMake 4.4、Ninja 1.13.2、LLVM-MinGW 20261104（Clang 23.1.5）和 .NET SDK 8.0.428。工具链和生成目录都由 Git 忽略。

## 一键验证

从仓库根目录运行。一次检出即包含 [WiiCompiled 源码子集](../../third_party/wiicompiled/README.md)，无需额外仓库、子模块或游戏文件。

```powershell
cmake --workflow --preset verify
```

根目录的 `CMakePresets.json` 依次配置 Windows x64、编译 Release 并运行 [28 项测试](../testing/README.md)。产物在 `build/llvm/`，包括 `libgx.a`、`libruntime.a` 和测试程序。

## 本地游戏构建

`game` 预设面向 Windows 10 及以上的 x64 主机，使用硬件 D3D11 设备。除上述工具链外，还需准备两组本地输入。它们和构建产物均由 Git 忽略。

| 路径 | 输入 |
| --- | --- |
| `disc/DATA/` | 美版 Rev 0 的解包分区，保留 `sys/`、`files/`、`tmd.bin` 和 `ticket.bin`。启动时按 FST 核对文件大小 |
| `local/RK5E01-functions.txt` | 已核对的 32,697 行函数映射，每行是 8 位十六进制地址和符号名，以空格分隔。可复用同版 `prepare` 的映射，见[输入核对](../architecture/rk5e01.md#样本与编译边界) |

在仓库根目录执行。首次构建会翻译整个 DOL，日常只改 C++ 可用 `cmake --build --preset game` 增量编译。

```powershell
cmake --workflow --preset game
.\build\rk5\key_recomp.exe
```

[配置脚本](../../runtime/game/translate.cmake)核对 DOL SHA-256，编译仓库内的 Translator.Cli，从 `runtime/native/` 生成原生索引，使用同一份索引翻译和分片。`generated/` 保存本地配置、注册表、分片和符号表，翻译日志在 `build/rk5/runtime/game/translate.log`。装载器从已核对的 DOL 逐段复制，游戏目标不链接生成的一次性数据初始化器。

## 键盘与存档

窗口模式下，键盘控制第一个横握的 Wii Remote。切换到其他窗口会释放所有按键。

| 键盘 | Wii Remote | 常用操作 |
| --- | --- | --- |
| 方向键 | 横握方向 | 选择菜单项 |
| 空格 | 2 | 确认、推进对话 |
| Ctrl | 1 | 菜单返回、甩出毛线。按住可卷起敌人，再按投掷 |
| Enter | ＋ | 打开跳过动画的确认框 |
| Tab | － | 由游戏决定 |
| X / Z | A / B | 由游戏决定 |
| F1 | HOME | 发送按键，系统菜单待验证 |
| Esc | 主机窗口 | 退出程序 |

正常启动使用 `saves/RK5E01/` 下的 NAND 和 SRAM。NAND 元数据使用 NTFS 备用数据流。需要隔离验证时，从仓库根目录运行 `.\build\rk5\key_recomp.exe --test-profile`，存档放在 `local/test-profile/RK5E01/`，下次加同一参数即可复用。请等待游戏完成存档写入再退出。

窗口启动与[离屏读回](../testing/README.md#本地游戏启动)均需在仓库根目录运行。`verify` 预设不构建或运行游戏。

窗口模式默认使用 Windows 的 XAudio2 2.9 向默认音频设备播放立体声，无需安装额外组件。`--mute` 与 `--frames` 均保留 AX 混音、DMA 和中断，跳过主机播放。无声时可查看退出日志中的[音频统计](../testing/README.md#音频输出)。

窗口默认启用垂直同步。`--no-vsync` 将 DXGI 呈现间隔设为 0，保留游戏自身的 VI 时序。`--frame-log` 记录[帧耗时](../testing/performance.md)，每次启用会覆盖 `captures/frame-times.csv`。排查长帧时可改用 `--gx-profile`，额外记录 FIFO 消费耗时和最长间隔。逐块计时会增加开销，日常游玩可不带记录选项。

默认启用 GPU 快照。遇到画面异常时，加 `--sync-copies` 让 XFB 和纹理复制立即写回 RAM，用同一存档和路线对照。该选项独立于垂直同步。`--frames` 的最后一帧始终同步读回以保存 BMP。

## 合成指令如何参与构建

生成的 C++ 文件名随内容变化。[翻译测试构建脚本](../../runtime/tests/translation/CMakeLists.txt)在配置时运行 [TranslateSample](../../runtime/tests/translation/Program.cs)，读取 WiiCompiled 生成的 `shards/shards.cmake`。Ninja 按清单把基础函数、批量注册表和静态间接分发表编译为 `synthetic_ppc` 对象库，直接链接进 `runtime_startup_test.exe` 和 `runtime_dx11_test.exe`。生成的函数体可能保留顺序执行的标签和未使用的条件寄存器临时量，仅这些函数体关闭对应两项警告。

中间文件位于 `build/llvm/runtime/tests/translation/`。检查翻译结果看 `functions/` 和 `metadata.json`，检查实际编译的源码看 `shards/`。这些文件可由验证命令重新生成。

## 单独验证 gx

在仓库根目录完成首次验证后，也可以只构建和测试图形模块。

```powershell
cmake --build --preset release --target gx_stream_test gx_command_processor_test gx_xfb_test gx_display_test
ctest --preset release -R '^gx\.'
```
