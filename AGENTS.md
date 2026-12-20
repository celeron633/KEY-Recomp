# KEY-Recomp

Windows x64 · C++20 · Direct3D 11 · RK5E01。KEY 取自 Kirby's Epic Yarn。

- 这里是工作区，四个子目录各自管理 Git。先看目标仓库的 AGENTS.md 和 git status，跨仓库改动分开提交。
- WiiCompiled 维护翻译器和通用 ABI。KEYRuntime 负责主机、游戏适配和总构建。KEYGX 负责图形。KEYDoc 集中维护中文文档。
- 项目自有符号与目录优先用 KEY、KEYRuntime、KEYGX。保留上游名称、SDK 符号、ABI、游戏标识和署名。
- 先跑通 FIFO 与 DX11，保留 FIFO 作为对照。游戏验证后再按实测频率逐个替换 GX SDK 函数。
- 旧工程仅供对照。避免把旧路径、Aurora、Dawn、Vulkan 和跨平台分支带入新构建。
- 游戏文件、翻译产物、存档、抓帧和本地配置留在被忽略的目录。测试使用合成数据。

从 KEYRuntime 运行 `cmake --workflow --preset verify`。架构、编译、测试见 [KEYDoc](KEYDoc/README.md)。
