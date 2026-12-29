# Windows 构建

项目使用 Windows x64、LLVM-MinGW 和 Ninja。命令均从仓库根目录运行。

| 目标 | 入口 |
| --- | --- |
| 首次从镜像编译游戏 | [从光盘镜像构建](game.md#从光盘镜像构建) · [已有解包数据时使用 CMake](game.md#本地游戏构建) |
| 修改代码或生成本地运行包 | [增量编译](game.md#增量编译) · [打包游戏](game.md#打包游戏) |
| 不使用镜像验证项目 | [工具链](cmake.md#工具链) · [一键验证](cmake.md#一键验证) · [单独验证 gx](cmake.md#单独验证-gx) |
| 调整构建或检查生成代码 | [独立访存构建](cmake.md#独立访存构建) · [合成指令如何参与构建](cmake.md#合成指令如何参与构建) |

使用图形界面请看 [Windows 安装器](../installer/README.md)。已完成构建请看[游戏使用指南](../usage/README.md)。
