# 安装和更新游戏

[安装器文档](README.md) · [游戏内设置](../usage/settings.md) · [默认按键](../usage/controls.md#默认按键) · [存档位置](../usage/launch.md#存档与配置)

## 安装前准备

- Windows 10 或更高版本的 x64 系统，CPU 支持 SSSE3 和 SSE4.1，显卡支持 Direct3D 11。
- 自己合法导出的美版 RK5E01 Rev 0 光盘镜像。支持 `.wbfs`、`.iso` 和 `.rvz`，无需转换格式。
- 可写的 NTFS 目录。存档依赖 NTFS 备用数据流。安装期间还需要空间存放解包数据、编译产物和临时 ZIP。
- 联网下载构建依赖。安装器自带 Python、PyQt6 和 WiiCompiled 翻译器，无需安装 Git、Python 或 .NET SDK。

## 首次安装

从 [Releases](https://github.com/celeron633/KEY-Recomp/releases) 的版本附件下载 `KEY-Recomp-xxxxx-Setup-win64.zip`，解压得到 `KEY-Recomp-Setup.exe`。文件名中的 `xxxxx` 是该版本提交号的前 5 位。

1. 运行 `KEY-Recomp-Setup.exe`。界面默认使用英语，点击右上角的“简体中文”即可切换，已选路径和进度保持不变。安装器语言与游戏内菜单语言相互独立。
2. 在“光盘镜像”中选择镜像，在“安装位置”中选择空目录，默认路径为 `%USERPROFILE%\Games\KEY-Recomp`。镜像只在本机读取。
3. 点击“开始安装”。安装器按需下载并校验 DolphinTool、CMake、Ninja、LLVM-MinGW 和 NVIDIA Streamline。首次下载 Streamline 约 263 MiB，之后可复用已校验的缓存。CMake 会下载 SDL、Dear ImGui 和 nlohmann/json。若 DolphinTool 提示缺少 MSVCP 或 VCRUNTIME，请安装 [Microsoft Visual C++ x64 运行库](https://aka.ms/vs/17/release/vc_redist.x64.exe)。
4. 安装完成后点击“启动游戏”，也可在安装目录双击 `key_recomp.exe`。请保留同目录下的 `disc/DATA/` 和 `dlss/`。

安装器默认编译 DLSS 和 DLAA 支持。新配置默认关闭这两项，按 F10 进入[图形页](../usage/settings.md#nvidia-dlss-与-dlaa)选择模式。不支持的显卡仍可使用常规渲染。安装时即使没有 RTX 显卡也会准备 SDK，下载或校验失败会中止安装，恢复网络后可重试。

## 安装选项

| 默认勾选的选项 | 作用 |
| --- | --- |
| 创建桌面快捷方式（Create desktop shortcut） | 安装成功后在当前用户桌面创建 `KEY.lnk`，指向 `key_recomp.exe`，起始位置为安装目录。保留已有同名文件。若目标冲突或桌面不可写，会显示提示，仍可直接启动游戏 |
| 安装结束后清理编译文件（Remove build files after setup） | 安装成功、停止或报错后清理本次工作区。取消勾选可保留编译产物、翻译日志和已生成的本地 ZIP，重新安装前需要清理 |

取消创建快捷方式不会删除已有快捷方式。工作区和本地 ZIP 可能含有游戏数据，请勿上传。

## 更新与排查

先退出游戏，运行新版安装器，选择镜像和**原安装目录**。更新会补齐旧版缺少的 `dlss/`，只替换运行包中的文件，保留 `saves/`、`local/`、`captures/` 和其他额外文件。

进度列表中的粉色毛线球表示当前步骤，绿色勾表示已完成，米色纽扣表示尚未开始。毛线进度条来回移动时，当前步骤的总进度还未知。

开始安装后，右下角的“开始安装”会变成红色的“停止”。需要中止时点击它，等按钮恢复为“开始安装”后即可重试。开始替换游戏文件后，按钮会变灰并显示“安装中…”，此时无法停止。

点击“展开日志”再点“复制日志”，可复制日志框中保留的全部文本（最多 3,000 行）。Windows 系统消息和外部工具输出保留原文。对外分享前请检查本地路径和用户名。

## 清理编译文件

如果保留了编译文件或上次安装意外中断，请先确认没有正在运行的安装任务。选择原安装目录，点击“清理编译文件”（Clean build files），核对弹窗中的路径后点击“删除”，无需选择镜像。弹窗默认选中“取消”。

| 路径 | 清理时的处理 |
| --- | --- |
| 安装目录下的 `.key-setup/` | 删除整个临时工作区，包括其中的 ZIP。下次安装重新构建 |
| 安装目录下的 `.key-backup/` | 保留回滚备份，并阻止清理。请先按相对路径检查并恢复旧文件，再移走备份目录 |
| `%LOCALAPPDATA%\KEY-Recomp\tools\` | 保留已下载的工具，供下次安装复用 |

清理不会删除已安装的游戏、存档、设置或截图。安装器拒绝清理正在使用、无法识别或包含链接、光盘镜像的工作区。遇到文件占用时，关闭占用程序后重试。
