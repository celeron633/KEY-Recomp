# Windows 构建

## 图形安装器

在 Windows 10 及以上 x64 系统运行 `KEY-Recomp-Setup.exe`。CPU 需支持 SSSE3 和 SSE4.1，显卡需支持 D3D11。安装器自带 Python、PyQt6 和独立的 WiiCompiled 翻译器，无需安装 Git、Python 或 .NET SDK。

安装器每次启动默认使用英语。点击右上角的“简体中文”或“English”可随时切换界面和安装器日志的语言，已选路径和安装进度保持不变。Windows 系统消息和外部工具输出保留原文，语言选择不影响游戏设置。

1. 选择自己合法导出的美版 RK5E01 Rev 0 镜像（`.wbfs`、`.iso` 或 `.rvz`）。安装器只在本机读取镜像。选择可写的 NTFS 空目录，默认使用 `%USERPROFILE%\Games\KEY-Recomp`。更新时先退出游戏，选择原安装目录。
2. 点击“开始安装”。安装器按需下载并校验 DolphinTool、CMake、Ninja 和 LLVM-MinGW。CMake 还会下载 SDL、Dear ImGui 和 nlohmann/json。可展开日志查看具体命令输出。若 DolphinTool 缺少运行库，见[从光盘镜像构建](#从光盘镜像构建)。
3. 安装完成后点击“启动游戏”，或从安装目录运行 `key_recomp.exe`。请保留同目录的 `disc/DATA/`。更新只替换运行包内的文件，保留 `saves/`、`local/`、`captures/` 和额外文件。存档依赖 NTFS 备用数据流，详见[键盘与存档](#键盘与存档)。

进度列表中的粉色毛线球表示当前步骤，绿色勾表示已完成，米色纽扣表示尚未开始。点击“展开日志”，再点右上角的“复制日志”，可复制日志框中保留的全部文本（最多 3,000 行）。对外分享前请检查日志中的本地路径和用户名。

“创建桌面快捷方式”（Create desktop shortcut）默认勾选。安装成功后会在当前用户的桌面创建 `KEY.lnk`，指向安装目录中的 `key_recomp.exe`，起始位置为安装目录。已有同名快捷方式指向该程序时直接保留。若同名文件指向其他目标或桌面不可写，安装器会提示并保留已安装的游戏。取消勾选不会删除已有快捷方式。

[安装流程](../../tools/installer/pipeline.py)在目标目录下创建独占的 `.key-setup/`，让工作区、备份和安装文件位于同一卷。请为解包数据、编译产物和临时 ZIP 预留空间。构建使用同一个 `game` 预设，[打包脚本](../../tools/build/package.py)从安装器读取提交号。安装器解压并复核运行包，按光盘文件表逐项替换。

### 清理编译文件

“安装结束后清理编译文件”（Remove build files after setup）默认勾选，安装成功或报错后都会清理本次工作区。取消勾选可保留编译产物、翻译日志和已生成的本地 ZIP 供排查。工作区可能含有游戏数据，请勿上传。

如果保留了工作区或上次安装意外中断，请先确认其他安装任务已停止。选择原安装目录，点击“清理编译文件”（Clean build files），核对弹窗路径后确认。无需选择镜像。清理会删除整个 `.key-setup/`，包括其中的 ZIP。下次安装会重新构建。已安装的游戏、存档、设置和 `%LOCALAPPDATA%\KEY-Recomp\tools\` 下的工具缓存均保留。

替换时若文件被占用，安装器会尝试还原旧文件。如果存在 `.key-backup/`，请先按相对路径检查并恢复其中的旧文件，再移走备份目录。安装器拒绝清理正在使用、无法识别或包含链接、光盘镜像的工作区。遇到文件占用时，关闭占用程序后重试。

### 生成安装器

在 Windows x64 的 Git 工作区根目录使用带 pip 的 Python 3.13 或更新版本。生成脚本使用[构建脚本](../../tools/build/build.py)准备 .NET 8 SDK，从 NuGet 还原翻译器依赖。

```powershell
python -m pip install -r tools/installer/requirements.txt
python tools/installer/freeze.py
```

[生成脚本](../../tools/installer/freeze.py)从指定目录收集 Git 跟踪的源码、函数映射和许可文件，发布 win-x64 独立翻译器，并用 PyInstaller 生成单文件程序。[自测](../testing/README.md#安装器)通过后输出到 `build/installer/KEY-Recomp-Setup.exe`。安装界面采用[参考工程](https://github.com/RivierGrullon/kirby-epic-yarn-recomp)的布纹、缝线和纽扣样式。

[GitHub Actions](../../.github/workflows/installer.yml)在推送到 `main`、手动运行或发布 Release 时生成 `KEY-Recomp-Setup-win64` 构件。发布 Release 时另将 EXE 附到该版本。CI 无需光盘镜像，只上传安装器。

## 从光盘镜像构建

Windows 10 及以上 x64 主机需支持 SSSE3、SSE4.1 和硬件 D3D11。安装 Python 3.10 或更新版本，无需 pip 包。在仓库根目录运行[构建脚本](../../tools/build/build.py)，把示例路径换成你自己的美版 RK5E01 Rev 0 镜像。支持 WBFS、Wii ISO 和 RVZ，扩展名不区分大小写，无需转换格式。

```powershell
python tools/build/build.py "D:\Games\Kirby.wbfs"
.\build\rk5\key_recomp.exe
```

已有 `disc/DATA/` 时，省略镜像路径，见[增量编译](#增量编译)。首次导入只想准备光盘和工具链时，加 `--prepare-only`。

1. 脚本先校验仓库随附的[函数映射](../../prebuilt/README.md)。缺失或校验失败时，从当前版本的仓库恢复 `prebuilt/RK5E01-functions.txt`。构建不再下载符号表，也不读取 `local/` 中的旧映射。
2. 首次导入先检查扩展名和对应的镜像文件头，再调用 DolphinTool 的 `extract -g`，在 `disc/` 的临时目录中解包。核对版本、`main.dol`、`fst.bin` 和文件表中每个资源的大小后才写入 `disc/DATA/`。已有该目录时显式传入镜像会停止，换盘前请先移走旧目录。
3. 工具优先使用项目 `local/` 下的版本，再检查 PATH，缺少时从[固定下载地址](../../tools/build/packages.json)获取并核对摘要。CMake、Ninja、LLVM-MinGW、.NET 8 SDK 分别放在 `local/cmake/`、`local/ninja/`、`local/llvm-mingw/`、`local/dotnet/`。仅解包时需要 `DolphinTool.exe`，自动安装到 `local/dolphin/` 时会临时下载 7zr。脚本不修改系统 PATH。如果 DolphinTool 提示缺少 MSVCP 或 VCRUNTIME，请安装 [Microsoft Visual C++ x64 运行库](https://aka.ms/vs/17/release/vc_redist.x64.exe)。
4. 脚本从根目录调用下文的 `game` 工作流。首次构建需联网下载依赖。若 CMake 和 Ninja 仅在 `local/` 中，后续继续使用 Python 入口即可。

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

根目录的 `CMakePresets.json` 依次配置 Windows x64、编译 Release 并运行 [33 项测试](../testing/README.md)。产物在 `build/llvm/`，包括 `libgx.a`、`libruntime.a`、[gx_audit.exe](../testing/gx-audit.md) 和测试程序。

### 独立访存构建

默认 `verify` 和 `game` 保留 Checked。以下预设设置 `KEY_FASTMEM=ON`，分别输出到 `build/llvm-fastmem/` 和 `build/rk5-fastmem/`。两种后端都通过 `wiicompiled_abi` 传递 KEY 主机适配，运行时、翻译分片和游戏预编译头随构建目录隔离。`runtime.cpu` 检查编译出的后端名称。游戏共用同一份 `generated/` 输入，两次游戏配置请顺序执行。

```powershell
cmake --workflow --preset verify-fastmem
cmake --workflow --preset game-fastmem
```

Fastmem 需要 Windows 10 1803 或更高版本，启动时必须能从 16 TiB 处预留连续 4 GiB 虚拟地址空间。若系统不支持或地址已占用，使用 `build/rk5/key_recomp.exe`。两种构建都支持 `--sync-copies`。

范围访存由 `KEY_MEMORY_RANGES` 控制，`OFF` 强制逐项回退，`STACK` 只启用栈范围，`ALL` 同时启用普通范围。合成验证预设用 `ALL`，游戏预设默认 `OFF`。例如运行 `cmake --preset game -DKEY_MEMORY_RANGES=ALL`，再运行 `cmake --build --preset game`。重新执行游戏工作流会恢复预设指定的 `OFF`。附加 `-DKEY_RANGE_PROFILE=ON` 会在翻译代码中加入命中计数，配合 `--frame-log` 查看。配置值保存在各自构建目录的缓存内。比较时要用相同计数设置。

## 本地游戏构建

`game` 预设面向 Windows 10 及以上的 x64 主机，使用硬件 D3D11 设备。首次配置会从 GitHub 下载 [SDL 3.4.10](../../runtime/game/input/CMakeLists.txt)、[Dear ImGui 1.92.5 和 nlohmann/json 3.12.0](../../runtime/game/osd/CMakeLists.txt)，核对 SHA-256 后静态构建，无需另放 SDL3.dll。`verify` 预设无需下载这些依赖。游戏构建使用本地解包数据和仓库随附的映射。

| 路径 | 输入 |
| --- | --- |
| `disc/DATA/` | 美版 Rev 0 的解包分区，保留 `sys/`、`files/`、`tmd.bin` 和 `ticket.bin`。启动时按 FST 核对文件大小 |
| `prebuilt/RK5E01-functions.txt` | 随仓库提供的 32,697 行函数映射，见[来源、许可和转换方式](../../prebuilt/README.md) |

在仓库根目录执行。首次构建会翻译整个 DOL。

```powershell
cmake --workflow --preset game
.\build\rk5\key_recomp.exe
```

[配置脚本](../../runtime/game/translate.cmake)核对 DOL SHA-256。源码构建时通过 NuGet 还原 YamlDotNet 和 Tomlyn 并编译仓库内的 Translator.Cli。安装器通过子进程环境变量 `KEY_TRANSLATOR` 指定同版本的独立翻译器。两种方式都从 `runtime/native/` 生成原生索引，使用同一份索引翻译和分片。`generated/` 保存本地配置、注册表、分片和符号表，翻译日志在 `build/rk5/runtime/game/translate.log`。装载器从已核对的 DOL 逐段复制，游戏目标不链接生成的一次性数据初始化器。

游戏和安装器共用 [assets/KEY.ico](../../assets/KEY.ico)。游戏构建通过 [key_recomp.rc](../../runtime/game/key_recomp.rc) 将多尺寸图标嵌入 `key_recomp.exe`，窗口从资源 ID 1 加载图标，运行时无需另放 ICO。替换图标后执行[增量编译](#增量编译)即可更新游戏图标。重新[生成安装器](#生成安装器)可同步更新安装器图标和内置游戏源码中的图标。

性能测试可用 `--stage list` 查看关卡编号，或加 `--stage 22` 直接进入 Deep-Dive Deep。选关使用已有 1 号档的临时副本，进度不会写回。见[直接进入关卡](../perf/91-deep-dive-deep.md#直接进入关卡)。

定位关卡内的画面问题时，用 `--stage 1 --stage-pos 460 32` 从花园终点附近开始。追加 `--frames 1000 --gx-probe` 可以离屏抓取一帧。参见[定点调试与像素查询](../testing/gx-probe.md)。

排查 GX 功能缺口时可加 [`--gx-audit`](../testing/gx-audit.md#运行时统计)，退出时将绘制统计写入 `captures/gx-live.md`。

## 打包运行

完成[本地游戏构建](#本地游戏构建)后，在仓库根目录运行以下命令。需要 Git 和 Python 3.10+。

```powershell
python tools/build/package.py
```

[打包脚本](../../tools/build/package.py)使用已有的 `build/rk5/key_recomp.exe`，不会重新编译。输出为 `build/key_recomp-xxxxx.zip`，其中 `xxxxx` 取当前 Git HEAD 完整提交哈希的前五个字符。同名包在新包写完后替换。

压缩包根目录包含 `key_recomp.exe` 和 `disc/DATA/`。脚本复用构建时的光盘校验，只收录启动文件、标题元数据和文件表列出的资源，跳过存档、个人设置和抓帧。包内含游戏数据，请仅供本地使用。

完整解压到可写的 NTFS 目录，在该目录中双击 `key_recomp.exe` 即可运行。使用快捷方式时将“起始位置”设为解压目录，程序按工作目录查找 `disc/DATA/` 并创建存档。

## 增量编译

首次游戏构建成功后，保留 `disc/DATA/`、`generated/` 和 `build/rk5/`。日常修改 C++ 后，在仓库根目录运行以下命令，**无需再传入镜像**。

```powershell
cmake --build --preset game
```

Ninja 只重建受改动影响的目标。看到 `Re-running CMake...` 表示正在自动更新构建配置，看到 `ninja: no work to do.` 表示构建产物已是最新。编译成功后可从仓库根目录运行 `.\build\rk5\key_recomp.exe`。

如果只执行过 `--prepare-only`、清理过构建目录，或终端中找不到 `cmake`，可用下列命令重新配置并编译。脚本会复用 `disc/DATA/` 和仓库随附的 `prebuilt/RK5E01-functions.txt`。

```powershell
python tools/build/build.py
```

要在编译成功后自动启动游戏，改用 `python tools/build/build.py --run`。

## 游戏内设置

按 **Insert**、**F10** 或手柄 **Back + Start** 打开 OSD。菜单打开时游戏继续运行，键鼠、手柄和体感输入由菜单接管。需要暂停时先在游戏里暂停。鼠标可点击选项、拖动音量滑块、滚动列表。

| 页面 | 可用设置 |
| --- | --- |
| Basic · 基本 | 主音量 0～100%，左右键每次调 1%。OSD Language（菜单语言）默认英语，可切换为简体中文，游戏文本保持原样。中文使用系统微软雅黑或宋体，缺少字体时回退英语 |
| Graphics · 图形 | AMD FSR 1 可实时预览。无边框全屏保存后立即切换，退出全屏时还原窗口位置和大小。内部分辨率和抗锯齿保存后重启游戏生效 |
| Controls · 按键 | 11 个动作各有手柄、键盘两栏。可改绑、交换或清除。摇杆和扳机的按钮触发阈值分别为 5%～95%，默认 50% |
| Motion · 体感 | [倾斜与指针](#倾斜与指针)的来源、反转、灵敏度、死区，键盘辅助，手柄选择、实时预览、回中和陀螺仪校准 |

| 操作 | 键盘 | 手柄 |
| --- | --- | --- |
| 切换页面 | Q / E | LB / RB |
| 选择行、调整数值或选择设备栏 | 上下、左右 | 十字键 |
| 确认或录入按键 | Enter / 空格 | 下方面键 |
| 重置按键页或体感页 | R | 左方面键 |
| 保存 | S | 上方面键 |
| 保存并关闭，录入或校准中先取消 | Esc | 右方面键 |
| 放弃未保存的更改并关闭 | D | 可用鼠标点击“放弃更改” |

音量和菜单语言可即时预览。除内部分辨率和抗锯齿外，保存后立即生效。直接关闭游戏窗口会丢弃未保存的更改。`--mute` 仍禁止主机播放。配置保存在仓库根目录下的 `local/settings.json`，使用 `--test-profile` 时改用 `local/test-profile/settings.json`。缺少文件时使用默认值，首次保存更改才创建文件。`--frames` 不读取或修改配置。启动参数优先于文件中对应的体感选项，未编辑的临时覆盖值不会写回。若文件无效或运行中被外部改动，保存会被阻止，请检查文件后重新启动。

**画质。** 内部分辨率可选 1～6 倍或 8 倍。1 倍为 640 × 480，3 倍为 1920 × 1440，窗口大小独立设置。抗锯齿可选关闭、FXAA、4x MSAA 或 4x MSAA + FXAA。FXAA 平滑边缘，可能柔化细节。4x MSAA 改善多边形边缘，配合高倍率时需要更多显存。启动日志中的 `DX11 EFB` 行显示实际渲染尺寸、采样数、FXAA 和 FSR 1 开关。

**AMD FSR 1** 默认关闭，配置项为 `fsr1`。在图形页用左右键即时切换，Esc 保存并关闭，D 放弃预览。放大时使用边缘自适应缩放和锐化，等大或缩小时仅追加锐化。以 2560 × 1440 全屏为例，2 倍内部分辨率可直接体验放大效果，4 倍则先缩小再锐化。游戏中的文字也会受影响，F10 菜单保持原样。见[水下同帧对照](../testing/README.md#fsr-1-水下同帧对照)。

旧配置默认 1 倍、关闭抗锯齿。若显卡不支持 4x MSAA 或显存不足导致无法启动，可在退出后将 JSON 顶层的 `resolution_scale` 和 `msaa_samples` 都改为 `1`，将 `fxaa` 改为 `false`。其他设置可保留。

**改键。** 选中目标栏，按确认后在 15 秒内按新键。支持手柄按钮、摇杆方向和扳机。先松开已有按键并让摇杆回中，遇到冲突可确认交换或按 Esc 取消。Del 清除当前栏，移动、跳跃、毛线、＋、－至少保留一种输入。默认方向同时响应十字键和左摇杆，改绑的摇杆方向优先。菜单快捷键独立于游戏绑定。Insert 和 F10 保留给菜单。要将 Esc 用于游戏，请在录入时点击“使用 Esc”，之后用 Alt+F4 或窗口关闭按钮退出。

**体感预览。** 选择预览手柄不会改变玩家分配。绿线显示倾角，粉点显示摇杆或陀螺仪指针。用肩键倾斜时，选中“倾斜来源”一行可试按 LB / RB。校准需要加速度计和陀螺仪，保持静止至少两秒，移动会重新计时。切页、更换设备、断开或失焦会取消未完成的校准。保存后按 SDL GUID 匹配一种手柄型号，重置体感会清除该校准。若 Q / E、R、C 与游戏按键冲突，可关闭键盘体感辅助。

## 键盘与存档

窗口模式下，键鼠和第一只可用的 SDL 手柄共同控制通道 0 的横握 Wii Remote。支持热插拔，拔掉手柄后可继续用键鼠。切换到其他窗口会清空按键、倾斜和指针。手柄面键按位置识别，下、右、上、左分别对应 Wii 2、1、A、B。十字键和左摇杆控制方向，Start、Back、Guide 分别对应 ＋、－、HOME。

| 键盘 | Wii Remote | 常用操作 |
| --- | --- | --- |
| 方向键 | 横握方向 | 选择菜单项 |
| 空格 | 2 | 确认、推进对话 |
| Ctrl | 1 | 菜单返回、甩出毛线。按住可卷起敌人，再按投掷 |
| Enter | ＋ | 关卡内打开或关闭[暂停菜单](../testing/README.md#关卡暂停菜单)，动画中打开跳过确认框 |
| Tab | － | 由游戏决定 |
| X / Z | A / B | 由游戏决定 |
| F1 | HOME | 发送按键，系统菜单待验证 |
| Esc | 主机窗口 | 默认退出程序，菜单打开时用于保存并关闭或取消录入、校准 |

正常启动使用 `saves/RK5E01/` 下的 NAND 和 SRAM。NAND 元数据使用 NTFS 备用数据流。需要隔离验证时，从仓库根目录运行 `.\build\rk5\key_recomp.exe --test-profile`，存档放在 `local/test-profile/RK5E01/`，下次加同一参数即可复用。请等待游戏完成存档写入再退出。

窗口启动与[离屏读回](../testing/README.md#本地游戏启动)均需在仓库根目录运行。`verify` 预设不构建或运行游戏。

窗口模式默认使用 Windows 的 XAudio2 2.9 向默认音频设备播放立体声，无需安装额外组件。`--mute` 与 `--frames` 均保留 AX 混音、DMA 和中断，跳过主机播放。无声时可查看退出日志中的[音频统计](../testing/README.md#音频输出)。

窗口默认启用垂直同步。`--no-vsync` 将 DXGI 呈现间隔设为 0，保留游戏自身的 VI 时序。`--frame-log` 记录[帧耗时](../perf/90-frame-log.md)，每次启用会覆盖 `captures/frame-times.csv`。排查长帧时可改用 [`--gx-profile`](../perf/90-frame-log.md#gx-分项统计)，记录 FIFO 和绘制阶段耗时，并覆盖 `captures/gx-layouts.csv` 和 `captures/gx-writebacks.csv`。逐包计时会增加开销，日常游玩可不带记录选项。

默认启用 GPU 快照。遇到画面异常时，加 `--sync-copies` 让 XFB 和纹理复制立即写回 RAM，用同一存档和路线对照。该选项独立于垂直同步。`--frames` 的最后一帧始终同步读回以保存 BMP。

## 倾斜与指针

默认自动选择。按住 **Q / E** 可暂时向左或向右倾斜，松开恢复手柄输入。**R** 或按下右摇杆让陀螺仪或摇杆指针回中。使用鼠标时，在游戏画面内移动瞄准，游戏启用红外指针且有目标时，左键对应 Wii A。

| 启动参数 | 选择 |
| --- | --- |
| `--tilt` | `auto` 依次尝试加速度计 `sensor`、左右扳机 `triggers`、右摇杆 `right_stick_y`、`right_stick_x` 和肩键 `shoulders`。也可指定其中一项、仅键盘 `keyboard` 或关闭 `disabled` |
| `--cursor` | `auto` 优先陀螺仪 `gyro`，用扳机倾斜时可用空闲右摇杆 `right_stick`，最后回退到鼠标 `mouse`。也可指定其中一项或关闭 `disabled` |
| `--tilt-gain`、`--cursor-speed` | 手柄倾斜倍率 0.25～3，默认 1。陀螺仪和摇杆指针速度 0.1～5，默认 1.5 |
| `--stick-deadzone`、`--gyro-deadzone` | 右摇杆死区 0～0.9，默认 0.2。陀螺仪死区 0～0.1 rad/s，默认 0.008 |
| `--invert-tilt`、`--invert-x`、`--invert-y` | 分别反转倾斜、手柄指针横轴和纵轴 |

自动倾斜会避开已用于按钮的轴、肩键及明确指定给指针的右摇杆。若两项都手动指定右摇杆，倾斜优先，指针回退到鼠标。手动指定的倾斜来源缺失时手柄保持水平。两个扳机等量按下时抵消，单侧按到底默认倾斜 50°。陀螺仪指针漂移时，可按 **C** 并静置手柄至少两秒，移动会重新计时。C 键临时校准需要加速度计和陀螺仪，失焦或更换手柄后清除。要长期保留请用[体感页](#游戏内设置)校准并保存。

例如从仓库根目录启动，使用扳机倾斜和右摇杆瞄准。

```powershell
.\build\rk5\key_recomp.exe --test-profile --tilt triggers --cursor right_stick
```

## 合成指令如何参与构建

生成的 C++ 文件名随内容变化。[翻译测试构建脚本](../../runtime/tests/translation/CMakeLists.txt)在配置时运行 [TranslateSample](../../runtime/tests/translation/Program.cs)，读取 WiiCompiled 生成的 `shards/shards.cmake`。Ninja 按清单把基础函数、批量注册表和静态间接分发表编译为 `synthetic_ppc` 对象库，直接链接进 `runtime_startup_test.exe` 和 `runtime_dx11_test.exe`。生成的函数体可能保留顺序执行的标签和未使用的条件寄存器临时量，仅这些函数体关闭对应两项警告。

中间文件位于 `build/llvm/runtime/tests/translation/`。检查翻译结果看 `functions/` 和 `metadata.json`，检查实际编译的源码看 `shards/`。这些文件可由验证命令重新生成。

## 单独验证 gx

在仓库根目录完成首次验证后，也可以只构建和测试图形模块。

```powershell
cmake --build --preset release --target gx_stream_test gx_command_processor_test gx_xfb_test gx_display_test gx_effects_test gx_quality_test
ctest --preset release -R '^gx\.'
```
