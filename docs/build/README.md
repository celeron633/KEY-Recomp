# Windows 构建

## 工具链

使用 WiiCompiled 的 Windows x64 工具链。准备 CMake 3.25+、Ninja 和 LLVM-MinGW 的 UCRT x86_64 发行包。确保 `cmake`、`ninja` 在 PATH 中，将 LLVM-MinGW 解压到仓库的 `local/llvm-mingw/`，使 `bin/x86_64-w64-mingw32-clang++.exe` 位于该目录下。若这个编译器已在 PATH 中，可直接使用。

本机验证用 CMake 4.4、Ninja 1.13.2 和 LLVM-MinGW 20261104（Clang 23.1.5）。预设仅在构建期间优先查找本地工具。工具链和生成目录都由 Git 忽略。

## 一键验证

从仓库根目录运行。一次检出即包含 [WiiCompiled 源码子集](../../third_party/wiicompiled/README.md)，无需额外仓库、子模块或游戏文件。

```powershell
cmake --workflow --preset verify
```

根目录的 `CMakePresets.json` 依次配置 Windows x64、编译 Release 并运行 [7 项测试](../testing/README.md)。产物在 `build/llvm/`，包括 `libgx.a`、`libruntime.a` 和测试程序。该目录与之前的 Visual Studio 缓存分开。

`runtime` 依赖 `gx` 和 `wiicompiled_abi`。自动测试直接编译合成的 guest 函数，包含 `guest_abi/guest_abi.h`。验证无需 .NET SDK。翻译器和游戏程序尚未接入该构建。

## 单独验证 gx

在仓库根目录完成首次验证后，也可以只构建和测试图形模块。

```powershell
cmake --build --preset release --target gx_stream_test gx_command_processor_test gx_xfb_test
ctest --preset release -R '^gx\.'
```
