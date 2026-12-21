# Deep-Dive Deep 性能调试

[性能索引](README.md) · [历次测量对照](02-reduce-texture-stalls.md#deep-dive-deep) · [直接进入关卡](#直接进入关卡)

要复测卡顿，先用窗口版确认位置，再查最长的几帧。一次 XFB 指游戏完成一次显示复制，序号从本次启动开始累计。

## 窗口记录

1. 从仓库根目录启动[游戏](../build/README.md#本地游戏构建)。本次使用能到达海滩地图的 1 号存档。默认读取 `saves/RK5E01/`。若隔离存档 `local/test-profile/RK5E01/` 已有对应进度，启动时加 `--test-profile`。
2. 在海滩地图找到 Deep-Dive Deep，按 ↑ 进门，空格确认。进入水下后经过水流和水母，游到右侧能看到红色纽扣的位置。分别观察首次进入、来回游动和原地停留约 10 秒的表现。退出前记下卡顿时的画面和动作。
3. 用 Esc 退出，保存 CSV 后再跑下一组。以相同的存档、路线和垂直同步设置比较两轮。窗口模式的耗时包含呈现。要测默认的垂直同步，两轮都去掉 `--no-vsync`。

```powershell
.\build\rk5\key_recomp.exe --no-vsync --frame-log
Copy-Item -LiteralPath captures/frame-times.csv -Destination captures/dive-window.csv
.\build\rk5\key_recomp.exe --no-vsync --gx-profile
```

每次开启记录都会覆盖 `captures/frame-times.csv`。第一轮适合看实际帧间隔，第二轮增加 FIFO 分段计时。常规程序只记录性能数据，不录制按键。要判断 GPU 快照是否影响结果，另跑一次 `--sync-copies`，其余参数保持相同。

## 从 CSV 找出长帧

先按 `interval_us` 数值降序查看最慢的 5 帧。若需确定手动游玩的大致位置，可从退出前的停留段倒推，结合 `draws`、`vertices` 和 `bursts` 核对负载。日志不含关卡坐标。

```powershell
Import-Csv captures/frame-times.csv | Sort-Object { [long]$_.interval_us } -Descending |
    Select-Object -First 5 | Format-List
```

下面的 PowerShell 示例在仓库根目录读取已归档的逐块计时日志，无需启动游戏。所选范围只适用于当时从菜单进门的离屏回放。`--stage 22` 会跳过这段流程，不能套用旧帧号。分析自己的记录时，把输入文件改为 `captures/frame-times.csv`，替换起止 XFB 序号，排除标题、加载和写截图的帧。P95 使用从 0 开始的下标，FPS 按区间总耗时计算。

```powershell
$frames = Import-Csv -LiteralPath 'docs/perf/data/deep-dive-deep/repeat.csv'
$sample = @($frames | Where-Object { [int]$_.xfb -ge 3050 -and [int]$_.xfb -le 4419 })
if (!$sample.Count) { throw '所选范围没有数据，请检查 XFB 序号' }
$sorted = @($sample | Sort-Object { [long]$_.interval_us })
$total = ($sample | Measure-Object -Property interval_us -Sum).Sum
[pscustomobject]@{
    Frames = $sample.Count
    FPS = [math]::Round(1000000 * $sample.Count / $total, 2)
    P95_ms = [long]$sorted[[math]::Floor($sample.Count * 0.95)].interval_us / 1000
    Max_ms = [long]$sorted[-1].interval_us / 1000
    Over25ms = @($sample | Where-Object { [long]$_.interval_us -gt 25000 }).Count
}
$sorted | Select-Object -Last 5 | Format-Table xfb, interval_us, uploads, upload_bytes, writeback_us, max_wait_us, max_burst_us
```

| 观察到的变化 | 下一步核对 |
| --- | --- |
| `uploads` 和 `upload_bytes` 同时突增 | 查首次纹理解码、同址内容变化和缓存淘汰。此次发现的整表清空会在同一帧重传近百张图 |
| `gx_us` 升高且 `max_burst_us` 很长 | 查单次 FIFO 消费中的绘制、缓冲区映射和复制。此次用额外的 DX11 调用计时定位到离屏顶点 Map 等待 |
| `display_copy_us` 或 `writeback_us` 升高 | 分别检查呈现等待和访问 RAM 引发的延迟读回 |
| `max_gap_us` 升高，FIFO 耗时平稳 | 对照 `max_wait_us`、`idle_us` 和 `disc_reads`，区分设备等待和读盘。正常等待下一场也会计入空闲时间 |

详细列仅在 `--gx-profile` 下提供。时间可能重叠，见[字段定义](90-frame-log.md#记录方法)。

## 直接进入关卡

完成[本地游戏构建](../build/README.md#本地游戏构建)后，从仓库根目录运行。第一条列出编号 0～42 的关卡。第二条自动确认启动提示、跳过标题和世界地图，在第 1050 次显示复制后退出。去掉 `--frames 1050` 可在窗口中操作。

```powershell
.\build\rk5\key_recomp.exe --stage list
.\build\rk5\key_recomp.exe --stage 22 --frames 1050 --frame-log
```

需要已有进度且未接任务的 1 号档。启动时从 `saves/RK5E01/` 复制 NAND 和 SRAM，加 `--test-profile` 则从 `local/test-profile/RK5E01/` 复制。本次进度只写入 `local/stage/` 下的临时副本，正常退出后清理。窗口配置仍按[游戏内设置](../build/README.md#游戏内设置)保存。

检查 `[stage]` 日志、`captures/boot.bmp` 和 `captures/frame-times.csv`。下次记录会覆盖输出。下面的离屏样本核对了角色、场地和宝石计数。关卡结算、返回地图和其余关卡待验证。

| 已验证关卡 | `--stage` | 内部标识 | 关卡 / 资源 / 分区 | 样本进入加载阶段 5 的 XFB |
| --- | ---: | --- | --- | ---: |
| Patch Castle | 0 | `SN01` | 0 / 100 / 1 | 493 |
| Melody Town | 16 | `SN34` | 16 / 116 / 1 | 491 |
| Deep-Dive Deep | 22 | `SN44` | 22 / 122 / 1 | 524 |
| Battleship Halberd | 42 | `SN76` | 42 / 142 / 1 | 514 |

同一存档按原路线进门时，Deep-Dive Deep 在 XFB 2524 到达相同[加载阶段](../architecture/rk5e01.md#选关入口)。此标记用于对齐加载进度，启动白幕未消失时也能读到阶段 5。复测红色纽扣附近的负载仍需从起点游到相同位置，重新划定采样区间。若帧数上限过短、2000 次显示复制仍未进入关卡或关卡信息不匹配，程序返回非零退出码。

## 当时怎样重复同一段操作

[记录与回放说明](https://github.com/celeron633/KEY-Recomp/commit/608661586fba0dab0c9e9984b2e5be288116de6a)早于[直接选关](https://github.com/celeron633/KEY-Recomp/commit/21c8243fff16414e6d958694108c0a99a42a762c)。以下步骤使用本地诊断版，[CSV 数据](93-data.md)随文档归档，诊断程序、存档和抓帧保留在本地。当时的窗口实录共 4,776 次显示复制，[frames.csv](data/deep-dive-deep/frames.csv) 记录帧间隔，[detail.csv](data/deep-dive-deep/detail.csv) 记录 GX 内部分段耗时。当时使用完整的菜单和地图路线，未用 `--stage`。

1. **记录输入。** 使用独立的 `profile/` 存档副本。在游戏窗口处理按键消息时，只记录映射到 Wii Remote 的按下和松开事件，过滤键盘自动重复。[input.csv](data/deep-dive-deep/input.csv) 每行依次为已完成的 XFB 序号、Windows 虚拟键码和按下标记（1 按下，0 松开）。失焦时写入键码 0、标记 0，表示全部释放。
2. **重放路线。** 从同一启动状态读取 [replay-input.csv](data/deep-dive-deep/replay-input.csv)，每次显示复制后按文件顺序把已到期的事件交给 `WpadKey` 或 `ReleaseWpadKeys`。最初的短按 ↑ 在慢速版本上错过了入口，因此在回放副本中改为第 2,160 帧按下、第 2,190 帧松开，再用同一份修订记录测各版本。保留原始输入。
3. **核对区间。** 在第 3,000 帧和最后一帧存图核对场景，统计第 3,050 至 4,419 帧，共 1,370 个间隔。用 [updated.csv](data/deep-dive-deep/updated.csv) 查看普通计时，用 [repeat.csv](data/deep-dive-deep/repeat.csv) 查看逐块计时。若角色仍在地图或两次负载明显不同，应重新校准进门时机。
4. **核对像素。** 本地诊断版按 F8 从下一条命令开始抓取，可能只包含半帧。用帧边界标记抓到的第 2 和第 5 组才用于整帧对比，分别对应窗口实录的 XFB 3,601 和 4,651。自上一次 XFB 后的第一条命令起，保存 BP、CP、XF、TEV 和调色板初始状态，以及展开的命令、顶点布局和读取时发生变化的 RAM 数据。例如第 5 组用 `state5.bin` 恢复状态，按 `packets5.bin` 的顺序重放内存更新和命令，交换 `frame5.bmp` 的红蓝通道后与 DX11 输出逐字节比较 640 × 480 RGBA。单帧回放只检查渲染结果与提交耗时，整段回放才包含游戏逻辑和 VI 等待。
