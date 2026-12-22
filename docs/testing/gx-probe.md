# GX 定点调试

用 [gx_probe.py](../../tools/gx_probe.py) 到指定地点抓取一帧，再从异常像素查找绘制包。从仓库根目录运行，使用 [game 预设](../build/README.md#本地游戏构建)和 Python 标准库。选关需要有进度且未接任务的 1 号档，每次启动使用临时存档副本。加 `--test-profile` 可选择隔离档作为来源。

## 直接到达目标

下面两条命令分别定位 Fountain Gardens 终点前的柱子和终点铃铛。默认离屏运行到第 1,000 次 XFB 显示复制，保存截图并列出指定像素的候选绘制包。给预设追加 `--window` 可直接在该位置开始游戏，窗口模式不抓帧。

```powershell
python tools/gx_probe.py pole
python tools/gx_probe.py bell
```

| 预设 | 关卡 | 世界坐标 X、Y | 原生画面像素 X、Y | 目标材质的 raster 顺序 |
| --- | ---: | --- | --- | --- |
| pole | 1 | 460, 32 | 219, 230 | 0, 1 |
| bell | 1 | 484, 32 | 368, 231 | 7, 7, 0, 1 |

自定义起点时，`--pos` 使用关卡坐标，`--pixel` 使用截图左上角为原点的像素坐标。可省略像素，先看截图再离线选点。下列两条命令分别通过脚本和游戏程序抓取柱子。

```powershell
python tools/gx_probe.py --stage 1 --pos 460 32 --pixel 219 230 --frames 1000 --full
.\build\rk5\key_recomp.exe --stage 1 --stage-pos 460 32 --frames 1000 --gx-probe --mute
```

仅在第一小节首次放置玩家时改一次 X、Y，继续执行原始位置调整、碰撞和摄像机逻辑。检查日志中的 `start position` 和 `StageInfo 1/101/1`。起点可能落在空中、墙内或触发区之外，跳过前面的机关也可能改变场景。涉及任务、变身或动画时，选择更早的安全落点，再用窗口模式走到现场。其他关卡的可用落点需实测。

## 从截图定位绘制包

每次抓取在 `captures/gx-probe-数字/` 生成 `frame.bmp` 和 `draws.txt`。截图为 640 × 480，取自写入 XFB 前的游戏画面，不含窗口缩放、FXAA、FSR 和 OSD。抓帧额外计入格式化和读回时间，测性能时去掉 `--gx-probe`。

下例从最新一次抓取中查询铃铛。也可以把 `$dir` 换成日志中 `[gx-probe]` 后的目录。使用 `--read` 不会启动游戏。

```powershell
$dir = Get-ChildItem captures -Directory -Filter 'gx-probe-*' | Sort-Object LastWriteTime -Descending | Select-Object -First 1
python tools/gx_probe.py --read $dir.FullName --pixel 368 231 --full
```

1. 在 `frame.bmp` 选物体内部像素，避开边缘和 HUD。查询按像素中心与包围盒相交筛选，按提交顺序输出。背景、全屏合成和被遮挡的几何也可能入选。只凭包围盒不能确定最终写入像素的三角形。
2. `draw` 后依次是本帧内序号和左、上、右、下边界。记录发生在 DX11 合批前，序号与 GPU Draw Call 不一一对应。先根据范围和光栅通道顺序缩小搜索，再看 `--full` 输出的纹理地址、尺寸格式寄存器、XF 控制字和 TEV 公式。
3. 每包最多显示前六个变换后顶点，含两路 RGBA 和 STQ。直接采样按 TEV 级排列，间接采样按坐标生成器排列。未使用的第二路不会计算。记录没有纹理内容或完整的客机内存，不能独立回放。

## 这次如何找到坐标

1. 按 `StageInfo` 找到本地 `disc/DATA/files/mapdata/stage101.gfa`，参照 [GFA 解包](../../tools/gx_audit/resources.cpp)读取 `1.mapbin`。本关样本里 `START` 对应 (15,21)，`goalcam` 附近有 (493,37.5)。检查碰撞线段，柱子在 X 约 457.5，终点平台在 X 477～497.5、Y 30。选择略高于地面的起点，靠截图确认位置。这些数据来自本关，不能把文件偏移套到其他关卡。
2. 用[函数映射](../../prebuilt/RK5E01-functions.txt)定位 `PlayerBase::SetStartPosition`，记录调用者 LR 和 r4 指向的向量，区分对象初始化和实际出生。已将[一次性位置覆盖](../architecture/rk5e01.md#玩家初始位置)接入原生入口，无需修改关卡资源、翻译产物或正式存档。
3. 两处都抓到末级 `order=0x0BF`、`raster=1`。第二路环境光为零，灯光掩码为空，实际顶点 `rgba1=000000FF`。旧路径把第一路颜色又加了一遍，造成大面积限幅。参见[修复与像素验证](README.md#fountain-gardens-柱子与铃铛)。

从根目录运行 `cmake --workflow --preset verify` 验证位置覆盖、调用来源、存档隔离和绘制包记录。运行 `python -B tools/test_gx_probe.py -v` 验证离线选点及窗口启动参数。合成测试无需游戏文件。
