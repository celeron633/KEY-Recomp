# 启动游戏与管理存档

[使用指南](README.md) · [键鼠与手柄](controls.md) · [游戏内设置](settings.md)

## 启动目录

光盘数据、存档、设置和诊断文件的路径都相对于游戏的**工作目录**。启动前请确认工作目录下有 `disc/DATA/`。

| 来源 | 工作目录 | 启动方式 |
| --- | --- | --- |
| [Windows 安装器](../installer/usage.md) | 安装目录 | 点击“启动游戏”、使用桌面快捷方式 `KEY` 或双击 `key_recomp.exe` |
| [本地 ZIP 运行包](../build/game.md#打包游戏) | 完整解压后的可写 NTFS 目录 | 双击 `key_recomp.exe`。自行创建快捷方式时将“起始位置”设为解压目录 |
| [源码构建](../build/game.md) | 仓库根目录 | 运行 `.\build\rk5\key_recomp.exe`。仅执行 `verify` 不会生成游戏程序 |

窗口模式和[离屏运行](../testing/README.md#本地游戏启动)使用相同的工作目录规则。以下命令以源码构建为例，安装版和 ZIP 运行包请在上表对应目录中将程序路径换为 `.\key_recomp.exe`。

## 存档与配置

| 启动方式 | 存档（NAND 和 SRAM） | 窗口设置 |
| --- | --- | --- |
| 正常启动 | `saves/RK5E01/` | `local/settings.json` |
| 加 `--test-profile` | `local/test-profile/RK5E01/` | `local/test-profile/settings.json` |

以下命令从仓库根目录启动隔离配置。下次加同一参数即可复用测试存档。

```powershell
.\build\rk5\key_recomp.exe --test-profile
```

NAND 元数据使用 NTFS 备用数据流。请等待游戏完成存档写入再退出。[直接进入关卡](../perf/91-deep-dive-deep.md#直接进入关卡)时使用所选配置中 1 号档的临时副本，关卡进度不会写回原档。

缺少设置文件时使用默认值，首次保存更改才创建文件。启动参数优先于对应的[体感选项](controls.md#倾斜与指针)，未编辑的临时覆盖值不会写回。若文件无效或运行期间被外部改动，保存会被阻止，请检查文件后重新启动。`--frames` 不读取或修改窗口设置。

## 声音与垂直同步

窗口模式默认通过 Windows XAudio2 2.9 向默认音频设备播放立体声，无需安装额外组件。`--mute` 与 `--frames` 均保留 AX 混音、DMA 和中断，跳过主机播放。无声时可查看退出日志中的[音频统计](../testing/README.md#音频输出)。

窗口默认启用垂直同步。`--no-vsync` 将 DXGI 呈现间隔设为 0，保留游戏自身的 VI 时序。

## 画面与性能排查

| 目的 | 启动参数与输出 |
| --- | --- |
| 对照画面异常 | 默认启用 GPU 快照。加 `--sync-copies` 让 XFB 和纹理复制立即写回 RAM，用同一存档和路线对照。此选项独立于垂直同步 |
| 记录帧耗时 | `--frame-log` 覆盖 `captures/frame-times.csv`。见[记录方法](../perf/90-frame-log.md#记录方法) |
| 排查长帧 | `--gx-profile` 额外统计 FIFO 和绘制阶段耗时，覆盖 `captures/gx-layouts.csv` 和 `captures/gx-writebacks.csv`。逐包计时有开销，日常游玩可关闭。见 [GX 分项统计](../perf/90-frame-log.md#gx-分项统计) |
| 复现指定关卡 | 单独使用 `--stage list` 查看编号，`--stage 22` 直接进入 Deep-Dive Deep。存档要求见[选关说明](../perf/91-deep-dive-deep.md#直接进入关卡) |
| 定位异常像素 | `--stage 1 --stage-pos 460 32` 从 Fountain Gardens 终点附近开始。追加 `--frames 1000 --gx-probe` 离屏抓帧。`--frames` 的最后一帧始终同步读回并保存为 BMP。见 [GX 定点调试](../testing/gx-probe.md) |
| 排查 GX 功能缺口 | `--gx-audit` 在退出时将绘制统计写入 `captures/gx-live.md`。见[运行时统计](../testing/gx-audit.md#运行时统计) |

若运行时报错退出，查看 `captures/crashes/` 下的[诊断日志与截图](../testing/README.md#运行时错误报告)。
