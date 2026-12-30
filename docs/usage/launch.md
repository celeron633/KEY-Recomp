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

## 超宽屏

从仓库根目录运行以下命令，以 21∶9 窗口启动。已开启无边框全屏时使用当前显示器比例。无需打开引擎追踪。要永久启用，请在[图形页](settings.md#超宽屏)保存开关，对应 JSON 字段为 `ultrawide`。命令行只覆盖本次启动。

```powershell
.\build\rk5\key_recomp.exe --ultrawide
```

与 `--frames` 一起使用时，普通场景按 21∶9 计算视野，过场保留 16∶9 构图。离屏 BMP 和 `--gx-probe` 像素坐标仍使用原生 640 × 480。普通场景按 1120 × 480 查看可还原比例，过场画面按 16∶9 查看。两侧的星星布料只出现在窗口和全屏输出中。

## 声音与垂直同步

窗口模式默认通过 Windows XAudio2 2.9 向默认音频设备播放立体声，无需安装额外组件。`--mute` 与 `--frames` 均保留 AX 混音、DMA 和中断，跳过主机播放。无声时可查看退出日志中的[音频统计](../testing/README.md#音频输出)。

窗口默认启用垂直同步。`--no-vsync` 将 DXGI 呈现间隔设为 0，保留游戏自身的 VI 时序。

## DLSS 与 DLAA 实验

使用[启用 Streamline 的本地构建](../build/game.md#可选的-dlss-与-dlaa-实验)，可直接启动后在 [F10 图形页](settings.md#nvidia-dlss-与-dlaa)选择并保存模式。以下参数可临时覆盖菜单设置。两者仅用于窗口或无边框全屏，不能同时启用，也不能和 `--frames` 一起使用。省略参数时读取已保存的模式和运动设置。离屏运行忽略两项设置。

| 参数 | 用途 | 2560 × 1440 全屏下的示例 |
| --- | --- | --- |
| `--dlaa` | 在输出分辨率做时域抗锯齿 | `DLAA active 2560x1440 -> 2560x1440` |
| `--dlss` | 使用超分辨率质量模式 | `DLSS SR Quality active 1707x960 -> 2560x1440` |

以日志的 `active` 行确认成功，退出时的 `DLAA frames` 或 `DLSS frames` 统计成功处理的帧数。两者都保留内部倍率和 MSAA，生效时跳过 FXAA 和 FSR 1，最后叠加 F10 菜单。游戏内文字与场景一起处理，快速移动或转场可能出现残影。

想在 2560 × 1440 试用 DLAA，可用 4 倍 EFB（2560 × 1920），按 F10 进入 Graphics 开启无边框全屏，按 Esc 保存。EFB 会先按客户区重采样到 2560 × 1440，再送入 DLAA。若内部倍率偏低，放大到客户区时仍可能损失细节。若负载过高，可先关闭 4x MSAA 并重启。DLSS 质量模式可以从 2 倍 EFB 和关闭抗锯齿开始试用。

窗口最小化、宽度小于 640 或高度小于 360 时暂用原流程。显卡不支持、运行库缺失或执行失败时会输出原因并回退。详见[输入与限制](../architecture/README.md#内部分辨率与抗锯齿)。

### 几何运动矢量

用 `--dlss` 或 `--dlaa` 指定模式时默认仅用亮度块匹配。再加 `--geometry-motion` 后，优先用引擎对象的历史顶点计算运动，未通过检查的像素仍使用亮度块匹配。两个模式可用同一份存档分次比较。几何模式会增加显存和 CPU 开销，尚未验证画质或帧率提升。

```powershell
.\build\rk5\key_recomp.exe --dlaa --geometry-motion
.\build\rk5\key_recomp.exe --dlss --geometry-motion
.\build\rk5\key_recomp.exe --motion-debug
```

`--motion-debug` 单独显示运动，不需要 Streamline，不能与 `--dlss` 或 `--dlaa` 同用。**深蓝**表示无有效几何矢量，**灰色**表示静止或接近静止。画面中的物体向右移动时红色通道增强，向下移动时绿色通道增强，反方向时减弱。F10 菜单仍显示在最上层。

加 `--frames` 可在离屏结束时同时保存普通画面和运动图。加 `--engine-trace` 可另存配对记录，单独启用几何运动不会写 CSV。见[调试与实测](../testing/engine-trace.md#像素运动矢量)。

## 画面与性能排查

| 目的 | 启动参数与输出 |
| --- | --- |
| 对照画面异常 | 默认启用 GPU 快照。加 `--sync-copies` 让 XFB 和纹理复制立即写回 RAM，用同一存档和路线对照。此选项独立于垂直同步 |
| 记录帧耗时 | `--frame-log` 覆盖 `captures/frame-times.csv`。见[记录方法](../perf/90-frame-log.md#记录方法) |
| 排查长帧 | `--gx-profile` 额外统计 FIFO 和绘制阶段耗时，覆盖 `captures/gx-layouts.csv` 和 `captures/gx-writebacks.csv`。逐包计时有开销，日常游玩可关闭。见 [GX 分项统计](../perf/90-frame-log.md#gx-分项统计) |
| 复现指定关卡 | 单独使用 `--stage list` 查看编号，`--stage 22` 直接进入 Deep-Dive Deep。存档要求见[选关说明](../perf/91-deep-dive-deep.md#直接进入关卡) |
| 定位异常像素 | `--stage 1 --stage-pos 460 32` 从 Fountain Gardens 终点附近开始。追加 `--frames 1000 --gx-probe` 离屏抓帧。`--frames` 的最后一帧始终同步读回并保存为 BMP。见 [GX 定点调试](../testing/gx-probe.md) |
| 统计引擎对象可追踪范围 | `--engine-trace` 覆盖 `captures/engine-trace.csv`。见[跨帧配对与实测](../testing/engine-trace.md) |
| 排查 GX 功能缺口 | `--gx-audit` 在退出时将绘制统计写入 `captures/gx-live.md`。见[运行时统计](../testing/gx-audit.md#运行时统计) |

若运行时报错退出，查看 `captures/crashes/` 下的[诊断日志与截图](../testing/README.md#运行时错误报告)。
