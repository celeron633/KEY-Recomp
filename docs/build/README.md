# Windows 构建

## 工具链

使用 WiiCompiled 的 Windows x64 工具链。准备 CMake 3.25+、Ninja 和 LLVM-MinGW 的 UCRT x86_64 发行包。确保 `cmake`、`ninja` 在 PATH 中，将 LLVM-MinGW 解压到仓库的 `local/llvm-mingw/`，使 `bin/x86_64-w64-mingw32-clang++.exe` 位于该目录下。若这个编译器已在 PATH 中，可直接使用。

运行主机需支持 SSSE3 和 SSE4.1。WiiCompiled 的浮点栈保存和量化访存内联函数分别使用字节重排和整数扩展指令。`wiicompiled_abi` 向运行时和生成代码传递 `-mssse3 -msse4.1`，保留严格浮点选项。`gx` 单独构建时不受影响。

翻译测试需要 .NET 8 SDK。可将 SDK 解压到 `local/dotnet/`，使 `local/dotnet/dotnet.exe` 可用，或使用 PATH 中的 `dotnet`。测试直接引用 `Translator.Core`，没有外部 NuGet 包依赖。关闭 `BUILD_TESTING` 时，两个 C++ 库的构建无需 .NET。

本机验证用 CMake 4.4、Ninja 1.13.2、LLVM-MinGW 20261104（Clang 23.1.5）和 .NET SDK 8.0.428。工具链和生成目录都由 Git 忽略。

## 一键验证

从仓库根目录运行。一次检出即包含 [WiiCompiled 源码子集](../../third_party/wiicompiled/README.md)，无需额外仓库、子模块或游戏文件。

```powershell
cmake --workflow --preset verify
```

根目录的 `CMakePresets.json` 依次配置 Windows x64、编译 Release 并运行 [10 项测试](../testing/README.md)。产物在 `build/llvm/`，包括 `libgx.a`、`libruntime.a` 和测试程序。

## 合成指令如何参与构建

生成的 C++ 文件名随内容变化。[翻译测试构建脚本](../../runtime/tests/translation/CMakeLists.txt)在配置时运行 [TranslateSample](../../runtime/tests/translation/Program.cs)，读取 WiiCompiled 生成的 `shards/shards.cmake`。Ninja 按清单把基础函数、批量注册表和静态间接分发表编译为 `synthetic_ppc` 对象库，直接链接进 `runtime_startup_test.exe` 和 `runtime_dx11_test.exe`。生成的函数体可能保留顺序执行的标签和未使用的条件寄存器临时量，仅这些函数体关闭对应两项警告。

中间文件位于 `build/llvm/runtime/tests/translation/`。检查翻译结果看 `functions/` 和 `metadata.json`，检查实际编译的源码看 `shards/`。这些文件可由验证命令重新生成。

## 单独验证 gx

在仓库根目录完成首次验证后，也可以只构建和测试图形模块。

```powershell
cmake --build --preset release --target gx_stream_test gx_command_processor_test gx_xfb_test
ctest --preset release -R '^gx\.'
```
