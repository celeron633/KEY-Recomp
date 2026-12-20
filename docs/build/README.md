# Windows 构建

需要 Visual Studio 的 C++ 桌面开发工具、Windows SDK 和 CMake 3.25+。本机验证使用 VS 2026、SDK 10.0.26100、CMake 4.4。

## 一键验证

从仓库根目录运行。一次检出即包含 [WiiCompiled 源码子集](../../third_party/wiicompiled/README.md)，无需额外仓库、子模块或游戏文件。

```powershell
cmake --workflow --preset verify
```

根目录的 `CMakePresets.json` 依次配置 Windows x64、编译 Release 并运行 [6 项测试](../testing/README.md)。产物在 `build/Release/`，包括 `gx.lib`、`runtime.lib` 和测试程序。迁移后从根目录生成新的 `build/`，旧目录的 CMake 缓存包含绝对路径，不能复用。

`runtime` 依赖 `gx` 和仅提供头文件的 `wiicompiled_abi`。当前只用 `guest_abi/gx_fifo.h`，验证无需 .NET SDK。翻译器、完整 CPU 运行时和游戏程序尚未接入该构建。

## 单独验证 gx

仍从仓库根目录运行，独立构建目录为 `build-gx/`。

```powershell
cmake -S gx -B build-gx -A x64
cmake --build build-gx --config Release --parallel 4
ctest --test-dir build-gx -C Release --output-on-failure
```
