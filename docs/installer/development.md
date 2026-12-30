# 安装器开发与发布

[安装器文档](README.md) · [测试与验收](testing.md)

## 生成安装器

在 Windows x64 的 Git 工作区根目录使用带 pip 的 Python 3.13 或更新版本。生成安装器无需光盘镜像。

```powershell
python -m pip install -r tools/installer/requirements.txt
python tools/installer/freeze.py
```

[生成脚本](../../tools/installer/freeze.py)复用[构建脚本](../../tools/build/build.py)准备 .NET 8 SDK，从 NuGet 还原依赖，发布 win-x64 独立翻译器。脚本从指定目录收集 Git 跟踪的源码、[函数映射](../../prebuilt/README.md)、图标和许可文件，并用 PyInstaller 生成单文件程序。[自测](testing.md#单文件自测)通过后输出到 `build/installer/KEY-Recomp-Setup.exe`。

安装器和游戏共用 [assets/KEY.ico](../../assets/KEY.ico)。替换图标后重新生成安装器，更新安装器自身和内置游戏源码中的图标。

## GitHub Actions

[Windows installer 工作流](../../.github/workflows/installer.yml)在推送到任意分支、手动运行或发布 Release 时都会执行[三组自动测试](testing.md#自动测试)。推送到 `main` 或在 `main` 上手动运行时，测试通过后，`setup` 任务还会生成并自测安装器，上传一个 Actions 构件。其他分支只运行测试。

发布 Release 时，`setup` 也会在测试通过后生成、自测并上传安装器。只有此时才运行 `publish` 任务，把安装器打包为 ZIP 附到该版本。Actions 构件和 Release 附件的下载文件名均为 `KEY-Recomp-xxxxx-Setup-win64.zip`，其中 `xxxxx` 取本次构建的提交 SHA 前 5 位。

构建任务设置 `PYTHONUTF8=1` 和 `PYTHONIOENCODING=utf-8`。Windows 上 Python 3.13 重定向输出时可能使用 CP1252，导致中文日志触发 `UnicodeEncodeError`，掩盖测试原本要检查的异常。

## 本地安装流程

安装器通过子进程环境变量 `KEY_TRANSLATOR` 指定随附的翻译器，调用与[源码构建](../build/game.md#本地游戏构建)相同的 `game` 预设。[打包脚本](../../tools/build/package.py)从安装器读取提交号，在用户本机生成临时 ZIP。

安装器 EXE 和 Release 附件只携带构建逻辑及[依赖清单](../../tools/build/packages.json)，不内嵌 NVIDIA SDK、运行库或游戏文件。安装时从 [Streamline v2.14.16](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16) 获取 Windows x64 压缩包。独立缓存键取 SDK 压缩包 SHA-256 前 16 位，每次复用核对完整摘要。缓存损坏时先下载到临时目录，校验通过后替换。Streamline 单独更新不改变旧工具链缓存键。

工作区 `build/streamline/` 只解出头文件、四个发行版 DLL 和两份许可。安装子进程传入环境变量 `GX_STREAMLINE_SDK`，由 GX 的 CMake 脚本初始化同名缓存项。打包前和发布前均按固定摘要检查六个运行文件。升级 SDK 时同步核对压缩包、组件摘要、[CMake 复制清单](../../gx/CMakeLists.txt)和[手工构建说明](../build/game.md#可选的-dlss-与-dlaa-实验)。

[安装流程](../../tools/installer/pipeline.py)在目标目录下独占 `.key-setup/`，让工作区、备份和安装文件位于同一卷。安装器解压并复核运行包，将游戏程序、`dlss/` 清单及光盘文件表内的资源一起逐项替换。替换失败时尝试还原旧文件。工作区和回滚备份的处理见[清理编译文件](usage.md#清理编译文件)。

## 代码入口

| 维护内容 | 文件 |
| --- | --- |
| 窗口操作和后台任务 | [app.py](../../tools/installer/app.py)、[build_task.py](../../tools/installer/build_task.py) |
| 布局、消息弹窗、进度和日志 | [view.py](../../tools/installer/view.py) |
| 布纹、缝线和纽扣控件 | [theme.py](../../tools/installer/theme.py)，样式参考 [kirby-epic-yarn-recomp](https://github.com/RivierGrullon/kirby-epic-yarn-recomp) |
| 构建、安装与回滚 | [pipeline.py](../../tools/installer/pipeline.py)，不依赖 Qt |
| Windows 桌面快捷方式 | [shortcut.py](../../tools/installer/shortcut.py) |

消息提示与清理确认共用 `MessageDialog`，复用主窗口的布纹、缝线卡片和毛线球。镜像和安装目录仍用 Windows 原生选择器。日志和弹窗的滚动条沿用 Qt 的滑块位置与拖动行为，只自绘毛线和缝线。

## 双语文案

界面、安装步骤和安装错误在 [setup_messages.py](../../tools/installer/setup_messages.py) 中维护。命令行与安装器共用的构建、打包提示在 [build_messages.py](../../tools/build/build_messages.py) 中维护。

每条消息把英文和简体中文放在一起，动态参数使用同名占位符，例如 `{path}`。调用方只传一次参数，界面切换语言时重新显示对应文本。两份文案随 Python 模块打包，无需单独编译翻译文件。
