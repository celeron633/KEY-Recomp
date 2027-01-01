# 从源码构建游戏

[构建索引](README.md) · [增量编译](#增量编译) · [打包游戏](#打包游戏) · [启动与存档](../usage/launch.md)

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
4. 脚本从根目录调用 [`game` 工作流](#本地游戏构建)，生成 `build/rk5/key_recomp.exe`。首次构建需联网下载依赖。若 CMake 和 Ninja 仅在 `local/` 中，后续继续使用 Python 入口即可。

## 本地游戏构建

`game` 预设面向 Windows 10 及以上的 x64 主机，使用硬件 D3D11 设备。首次配置会从 GitHub 下载 [SDL 3.4.10](../../runtime/game/input/CMakeLists.txt)、[Dear ImGui 1.92.5](../../runtime/game/ui/CMakeLists.txt) 和 [nlohmann/json 3.12.0](../../runtime/game/osd/CMakeLists.txt)，核对 SHA-256 后静态构建，无需另放 SDL3.dll。`verify` 预设无需下载这些依赖。游戏构建使用本地解包数据和仓库随附的映射。

| 路径 | 输入 |
| --- | --- |
| `disc/DATA/` | 美版 Rev 0 的解包分区，保留 `sys/`、`files/`、`tmd.bin` 和 `ticket.bin`。启动时按 FST 核对文件大小 |
| `prebuilt/RK5E01-functions.txt` | 随仓库提供的 32,697 行函数映射，见[来源、许可和转换方式](../../prebuilt/README.md) |

已有解包数据和[工具链](cmake.md#工具链)时，可在仓库根目录直接使用 CMake。首次构建会翻译整个 DOL。

```powershell
cmake --workflow --preset game
```

[配置脚本](../../runtime/game/translate.cmake)核对 DOL SHA-256 后，通过 NuGet 还原 YamlDotNet 和 Tomlyn，编译仓库内的 Translator.Cli。翻译器从 `runtime/native/` 生成原生索引，使用同一份索引翻译和分片。`generated/` 保存本地配置、注册表、分片和符号表，翻译日志在 `build/rk5/runtime/game/translate.log`。装载器从已核对的 DOL 逐段复制，游戏目标不链接生成的一次性数据初始化器。

游戏构建通过 [key_recomp.rc](../../runtime/game/key_recomp.rc) 将多尺寸图标 [assets/KEY.ico](../../assets/KEY.ico) 嵌入 `key_recomp.exe`，窗口从资源 ID 1 加载图标，运行时无需另放 ICO。替换图标后执行[增量编译](#增量编译)即可更新游戏图标。

## 可选的 DLSS 与 DLAA 实验

DLSS 和 DLAA 共用同一套 Streamline 运行库。[Windows 安装器](../installer/usage.md)会自动准备 SDK 并启用支持。直接从源码构建时，SDK 仍为可选依赖。需要试用时，从 [Streamline v2.14.16](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16) 下载 x64 版 `streamline-sdk-v2.14.16.zip`，核对 SHA-256 为 `32041e51db0cab709a271b72a352281b690c2abbd669a827809401a5dd23956b`，解压到 `local/streamline/`。确认该目录下有 `include/sl.h`、`bin/x64/` 和 SDK 根目录的 `license.txt`。已有本地游戏构建时，从根目录运行以下命令。

```powershell
cmake --preset game -DGX_STREAMLINE_SDK="$PWD/local/streamline"
cmake --build --preset game
.\build\rk5\key_recomp.exe --dlss
```

CMake 将发行版的 `sl.interposer.dll`、`sl.common.dll`、`sl.dlss.dll`、`nvngx_dlss.dll` 以及 `nvngx_dlss.license.txt`、`streamline.license.txt` 两份许可复制到可执行文件旁的 `dlss/`。SDK 和 DLL 不提交到仓库。CMake 会记住 SDK 路径，清空 `GX_STREAMLINE_SDK` 并重新构建即可去掉支持。运行开关与限制见[启动说明](../usage/launch.md#dlss-与-dlaa-实验)，硬件测试见[验收步骤](../testing/README.md#dlss-与-dlaa-实验)。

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

## 打包游戏

完成[本地游戏构建](#本地游戏构建)后，在仓库根目录运行以下命令。需要 Git 和 Python 3.10+。

```powershell
python tools/build/package.py
```

[打包脚本](../../tools/build/package.py)使用已有的 `build/rk5/key_recomp.exe`，不会重新编译。输出为 `build/key_recomp-xxxxx.zip`，其中 `xxxxx` 取当前 Git HEAD 完整提交哈希的前五个字符。同名包在新包写完后替换。

压缩包根目录包含 `key_recomp.exe` 和 `disc/DATA/`。启用 Streamline 的构建还会携带完整的 `dlss/`。脚本读取 `build/rk5/CMakeCache.txt` 的 `GX_STREAMLINE_SDK`，显式关闭时忽略旧 DLL。没有缓存项时按 `build/rk5/dlss/` 是否存在判断。只打包[固定清单](../../tools/build/packages.json)列出的四个发行版 DLL 和两份许可，逐文件核对 SHA-256。缺件或内容不符时停止打包，保留旧 ZIP。此前只复制过五个文件的本地构建需要补齐 SDK 根目录的许可并重新运行 CMake。

脚本复用构建时的光盘校验，只收录启动文件、标题元数据和文件表列出的资源，跳过存档、个人设置和抓帧。包内含游戏数据，请仅供本地使用。

使用运行包时请[完整解压并从解压目录启动](../usage/launch.md#启动目录)。
