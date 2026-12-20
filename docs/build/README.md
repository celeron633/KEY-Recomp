# Windows 构建

需要 Visual Studio 的 C++ 桌面开发工具、Windows SDK 和 CMake 3.25+。本机验证使用 VS 2026、SDK 10.0.26100、CMake 4.4。

四个仓库放在同级目录。WiiCompiled 使用本地分支 `codex/key-runtime`，基于上游 `e91045b`，提交 `7e1a37f` 拆出了 `guest_abi/gx_fifo.h`。无需初始化 Aurora 子模块。

```powershell
Set-Location D:\Project\KEY-Recomp\KEYRuntime
cmake --workflow --preset verify
```

产出 Release 静态库和测试程序。当前无需游戏数据。只编译 KEYGX 时从其目录执行以下命令。

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
```
