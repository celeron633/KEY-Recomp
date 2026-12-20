# KEY-Recomp

Windows x64 · LLVM-MinGW · C++20 · Direct3D 11 · RK5E01。KEY 取自 Kirby's Epic Yarn。

- Git 和 CMake 入口都在根目录。先看 `git status -sb` 和目标目录的 AGENTS.md，相关的代码、测试与文档一起提交。
- 所有项目提交遵循 Conventional Commits，标题用 `type(scope): 简述`，范围可省略。通常写 2～3 行，正文与标题间空一行。关键问题、决策依据和验证方法写进 `docs/` 的对应页面。见[提交约定](docs/development/README.md#提交约定)。
- `runtime/` 负责主机和游戏适配，`gx/` 负责图形，`docs/` 集中维护中文文档。C++ 使用 `key::runtime` 和 `key::gx`，通过各模块的公开头互相调用。
- `third_party/wiicompiled/` 保存固定版本的翻译器和通用 ABI。第三方源码更新时同步记录来源与本地差异。保留上游名称、SDK 符号、ABI、游戏标识和署名。
- 工具链跟随 WiiCompiled 的 Windows x64 方案，统一使用 LLVM-MinGW 和 Ninja。通过根目录的 CMake 预设构建。
- 先跑通 FIFO 与 DX11，保留 FIFO 作为对照。游戏验证后再按实测频率逐个替换 GX SDK 函数。
- 旧工程仅供对照。避免把旧路径、Aurora、Dawn、Vulkan 和跨平台分支带入新构建。
- 游戏文件、翻译产物、存档、抓帧和本地配置留在被忽略的目录。测试使用合成数据。

从根目录运行 `cmake --workflow --preset verify`。架构、编译、测试见[项目文档](docs/README.md)。
