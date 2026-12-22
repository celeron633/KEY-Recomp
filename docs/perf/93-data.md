# 性能测量数据目录

[性能索引](README.md) · [帧日志字段](90-frame-log.md) · [PowerShell 复算示例](91-deep-dive-deep.md#从-csv-找出长帧)

归档保留 CSV 的原始数值、表头和行序。完整帧日志从 XFB 2 开始，因为首帧没有前一个显示间隔。节选保留原帧号。早期版本只记录前八列，缺失的计数不能按零处理。以下采样区间均含首尾，按 `xfb` 列筛选。

## 三角扇和三角带索引

[第 14 轮](14-triangle-indices.md)的[数据目录](data/triangle-indices/)保留原始帧日志节选。下表中台阶每份保留 R+115～R+514 共 400 行，对齐时比较前 386 行的 `draws`、`vertices`、`texture_copies`，另核对 `dx_draws`。普通计时和分项计时分别统计。水下两份均取 S+526～S+1895 共 1,370 行。

| 条件 | 旧版 | 新版 |
| --- | --- | --- |
| 台阶分项 | [R=1916](data/triangle-indices/before-steps-prof-1.csv) | [R=1915](data/triangle-indices/after-steps-prof-1.csv) |
| 水下分项 | [S=522](data/triangle-indices/before-dive-prof-1.csv) | [S=522](data/triangle-indices/after-dive-prof-1.csv) |
| 台阶离屏 | [第 1 轮](data/triangle-indices/before-steps-base-1.csv)、[第 2 轮](data/triangle-indices/before-steps-base-2.csv)、[补测](data/triangle-indices/before-steps-base-3.csv) | [第 1 轮](data/triangle-indices/after-steps-base-1.csv)、[第 2 轮](data/triangle-indices/after-steps-base-2.csv)、[补测](data/triangle-indices/after-steps-base-3.csv) |
| 台阶窗口 | [第 1 轮](data/triangle-indices/winold-steps-base-1.csv)、[补测](data/triangle-indices/winold-steps-base-2.csv) | [第 1 轮](data/triangle-indices/winnew-steps-base-1.csv) |

分项文件同名的 `-layout.csv` 为布局明细按 `xfb` 汇总的 `expanded` 总数。旧版无索引缓冲，`vertex_bytes` 应等于 `expanded × 112`。新版几何上传量用 `vertex_bytes + index_bytes`，区间内先求和再与全展开字节数相除。

[水下 XFB 3601](data/triangle-indices/replay2.csv) 和 [XFB 4651](data/triangle-indices/replay5.csv) 分别来自第 2、第 5 份[历史抓帧](91-deep-dive-deep.md#当时怎样重复同一段操作)。`run` 为运行顺序，`version` 为旧版或新版，`iteration` 从 1 开始。每轮取第 31～330 次的 `ms` 中位数。

## 同址纹理合成

[GPU 合成对照](13-gpu-prefix.md)的草坡普通帧日志按有效轮次排列为[旧版 1](data/gpu-prefix/before-1.csv)、[新版 1](data/gpu-prefix/after-1.csv)、[旧版 2](data/gpu-prefix/before-2.csv)、[新版补测](data/gpu-prefix/after-3.csv)。均取 XFB 2031～2310 共 280 行，同版两组拼接后取每列均值。新版第 2 轮采样区间不完整，未进入对照表。

分项组与普通帧日志分开。[首版缓存尾部校验](data/gpu-prefix/cache-profile.csv)保留 XFB 1915～2325，含两次效果切换。[最终版草坡](data/gpu-prefix/slope-profile.csv)保留 XFB 2～2450 和[全部写回事件](data/gpu-prefix/slope-events.csv)。对照稳定区间时仍取 XFB 2031～2310。全程合成次数和请求次数分别按 `composites`、`composite_hits` 求和，`gpu_base_composites` 仅最终版提供。[水下游动](data/gpu-prefix/dive-profile.csv)取 XFB 1053～2422，区间内无写回事件。

## 按访问范围写回

[草坡交叉复测](12-selective-copies.md)使用[原有帧日志字段](90-frame-log.md)。每轮以达到草坡负载条件的帧 R 为基准，取 R+115～R+394。将同版两份普通日志拼接后按列取平均，比较前后版本。按相对帧号检查绘制量，排除最终截图。

| 按运行顺序 | R | 普通帧日志 |
| --- | ---: | --- |
| 旧版 1 | 1916 | [2031～2310](data/selective-copies/before-slope-base-1.csv) |
| 新版 1 | 1915 | [2030～2309](data/selective-copies/after-slope-base-1.csv) |
| 新版 2 | 1916 | [2031～2310](data/selective-copies/after-slope-base-2.csv) |
| 旧版 2 | 1916 | [2031～2310](data/selective-copies/before-slope-base-2.csv) |

另跑新版分项组。[草坡日志](data/selective-copies/after-slope-prof-1.csv)和[写回事件](data/selective-copies/after-slope-prof-1-events.csv)取 2031～2310，R 为 1916。按 `xfb` 关联，核对每帧仅有一条 `texture,overlap`。[水下游动](data/selective-copies/after-dive-prof-1.csv)的加载阶段 5 首帧 S 为 523，取 1049～2418。

## GX 分项统计

[绘制阶段与写回瓶颈](11-gx-profile.md)按下表截取连续帧。普通组用 `--frame-log`，分项组用 `--gx-profile`。S 为首次进入加载阶段 5 的帧，R 为花园路线达到绘制量与复制次数条件的首帧。

| 场景 | 普通组 | 分项组 | 布局汇总 |
| --- | --- | --- | --- |
| 草坡 | [2032～2311](data/gx-profile/slope-base.csv)，R=1917 | [2031～2310](data/gx-profile/slope-prof.csv)，R=1916 | [草坡布局](data/gx-profile/slope-layouts.csv) |
| 台阶 | [2031～2430](data/gx-profile/steps-base.csv)，R=1916 | [2031～2430](data/gx-profile/steps-prof.csv)，R=1916 | [台阶布局](data/gx-profile/steps-layouts.csv) |
| 水下游动 | [1046～2415](data/gx-profile/dive-base.csv)，S=520 | [1047～2416](data/gx-profile/dive-prof.csv)，S=521 | [游动布局](data/gx-profile/dive-layouts.csv) |
| 水下静止 | [1048～1647](data/gx-profile/still-base.csv)，S=522 | [1044～1643](data/gx-profile/still-prof.csv)，S=518 | [静止布局](data/gx-profile/still-layouts.csv) |

布局表是区间汇总。去掉[布局明细](90-frame-log.md#布局和写回明细)的 `xfb`，按图元、VCD、VAT、级数分组，分别加总后三列。按 `primitive` 汇总 `packets` 并除以总包数可得各图元占比。仅草坡分项区间发生写回，保留[全部 560 条事件](data/gx-profile/slope-writebacks.csv)。按 `kind,reason` 分组后取 `elapsed_ns` 平均值除以一百万得到每份副本平均毫秒数。

## 范围访存

[栈与批量访存](10-guest-ranges.md)沿用阶段 3 的延迟复制对照。关闭计数的各表为 S+526～S+1125 的 600 行帧日志。[Checked 仅栈组](data/fastmem/pages-checked-stack.csv) 的 S 为 522。[Checked 增加普通范围](data/fastmem/pages-checked-data.csv) 的 S 为 520。两组均未在翻译代码加入计数。

启用完整范围优化、关闭计数的 [Checked](data/fastmem/pages-checked-all.csv) 和 [Fastmem](data/fastmem/pages-fast-all.csv) 分别从 S 为 522、521 的运行中取样。

独立计数版 [Checked](data/fastmem/pages-checked-count.csv) 和 [Fastmem](data/fastmem/pages-fast-count.csv) 保留 XFB 2～1800 的全部 1799 行，S 分别为 521 和 522。静止区间分别取 1047～1646 和 1048～1647。只用末四列计算命中率，时序对照用关闭计数的日志。

## 整页与边缘页

[阶段 3 测量](09-copy-pages.md)的 [Checked](data/fastmem/guard-checked.csv) 和 [Fastmem](data/fastmem/guard-fast.csv) 合成表按策略、页位置和访问方向分组。每行合计 600 轮。`setup_ns` 含快照登记或同步填充，`adjacent_ns` 为副本外的连续写入，`access_ns` 含触发读写及解除保护。`protect` 统计保护与解除调用，`read_faults`、`write_faults` 统计接管的读写异常，`edge_misses` 统计无关访问。`writeback_ns` 已含在访问耗时内。

游戏日志沿用[帧日志](90-frame-log.md)，保留 S+526～S+1125 共 600 行。按运行顺序为 [Checked 延迟](data/fastmem/pages-checked-base.csv)、[Fastmem 延迟](data/fastmem/pages-fast-base.csv)、[Fastmem 同步](data/fastmem/pages-fast-sync.csv)、[Checked 同步](data/fastmem/pages-checked-sync.csv)。两份延迟组同时作为后续范围优化的关闭对照。

## MEM1 标量测试

[mem1-scalar.csv](data/fastmem/mem1-scalar.csv) 按进程启动顺序保存[固定映射对照](07-fastmem-mapping.md)的 20 次结果。`backend` 为编译时后端，`iterations` 为一次读改写循环的总迭代数，`thread_cycles` 为该循环前后游戏外测试线程的周期差。每个进程先预热一轮，计时后校验全部字。按后端分组取中位数。

## 延迟写回边界

[关卡 22 冒烟测试](08-deferred-edges.md)每组保留 XFB 1048～1050 的原始行。Checked 的[同步](data/fastmem/copies-checked-sync.csv)与[延迟](data/fastmem/copies-checked-delay.csv)、Fastmem 的[同步](data/fastmem/copies-fast-sync.csv)与[延迟](data/fastmem/copies-fast-delay.csv)均用 `--frame-log`。重点核对 `writebacks` 和 `writeback_us`，第 1050 帧包含最终截图。

## Fountain Gardens

[03 · 重复纹理校验](03-fountain-gardens.md)的四份日志均来自 `--gx-profile`，字段见[帧日志](90-frame-log.md)。每个文件保留同一次运行的连续行。

| 位置 | 基线 `b668c85` | 优化 `92aa384` | XFB 区间 |
| --- | --- | --- | --- |
| 蓝色纽扣前的草坡 | [slope-before.csv](data/fountain-gardens/slope-before.csv) | [slope-after.csv](data/fountain-gardens/slope-after.csv) | 2,031～2,310 |
| 经过坡底并停在水池台阶 | [steps-before.csv](data/fountain-gardens/steps-before.csv) | [steps-after.csv](data/fountain-gardens/steps-after.csv) | 1,925～2,430。分别统计 1,925～1,974 和 2,031～2,430，避开第 2,025 帧的截图 |

## Patch Castle

[00 · 教学牌交叉复测](00-patch-castle-frame-pacing.md#交叉复测)使用 XFB 1,910～2,509。每轮 600 个间隔，另用 100～2,509 检查包含转场的长帧。四份日志来自 `local/level/`。

| 顺序 | 版本 | 帧日志 | 超过 25 ms |
| --- | --- | --- | ---: |
| 1 | 基线 | [old1.csv](data/patch-castle/old1.csv) | 106 |
| 2 | 优化后 | [new.csv](data/patch-castle/new.csv) | 0 |
| 3 | 优化后 | [new2.csv](data/patch-castle/new2.csv) | 0 |
| 4 | 基线 | [old2.csv](data/patch-castle/old2.csv) | 127 |

## Deep-Dive Deep

### Fastmem 交叉复测

[05 · Fastmem 与延迟写回](05-fastmem.md#deep-dive-deep-性能对照)使用本地原型直接选关。[以 checked 或 fast 开头的八份 CSV](data/fastmem/) 只保存实际统计区间。按文件名区分模式、场景和轮次。游动记录每份 1,370 行，带 `still` 的静止记录每份 600 行。每组直接合并两轮的原始帧后计算分位数。

在[标准帧日志](90-frame-log.md)末尾增加两列。每行是两次 XFB 之间的游戏线程计数差值。`thread_cycles` 为周期数，`thread_100ns` 为用户态加内核态 CPU 时间，单位 100 ns。后者总和除以行数再除以 10,000 得到每帧平均 CPU 毫秒数。不要将周期数按标称主频换算成耗时。

### Fastmem 异常定位

[单页对照和 MEM1 对照](05-fastmem.md#访存异常定位)另用本地诊断副本。[cause-page.csv](data/fastmem/cause-page.csv) 按读写方向和异常地址汇总 `page-3-f` 在 `0x9012C000` 页内的命中次数与最后一次记录的 guest 入口。页外次数可由该轮总数减去页内总数得到。

[cause-blocks.csv](data/fastmem/cause-blocks.csv) 每行保留一段连续样本。`run` 为轮次，`swim` 开头的是游动，其余为静止。`stage_xfb` 为加载标记，`block` 从零计数，`mode` 见下表。首尾帧均包含在内。从 `interval_us` 开始均为各列区间总和，除以 `frames` 得到每帧均值。`rd` 和 `wr` 是异常处理器接管的读写次数。`protect` 和 `unprotect` 是实际修改页保护的次数，`protect_check` 含复用已有保护的检查。`updates` 和 `update_ns` 是页表更新次数及总纳秒数。

| 轮次中的编号 | 试验与模式 |
| --- | --- |
| 0、3 | 600 帧连续样本。checked 为默认模式，4 为完整 Fastmem，3 号试验额外按地址记录异常 |
| 1 | 每段 30 帧。模式 0 关闭全部直接窗口，1 只开缓存 MEM1，2 只开缓存 MEM2，3 同时开两个缓存窗口，4 开全部六个窗口 |
| 2 | 每段 30 帧。模式 5 和 6 分别把缓存 MEM2 的直接窗口上界设为 `0x9012C000` 和 `0x9012D000`，上界不计入。其余窗口照常开启 |
| 6 | 每段 20 帧。交替使用 0、4、5、6 和 9。模式 9 在 5 的基础上让缓存 MEM1 已有的通用整页偏移指向同一个 guest 别名 |
| 7 | 每段 5 帧。交替使用 0、1、11、12 和 13。后三者在模式 0 上把缓存 MEM1 已有的非零页偏移改为指向缓存别名。11 改读、写和通用整页偏移，12 改标量读写偏移，13 只改读偏移 |

切换模式的轮次都从 S+526 开始，每段去掉第一帧，避免混入切换前的地址窗口。1、2 号试验静止取 600 帧，游动取 1,320 帧。6、7 号试验均取 1,200 帧。配对时 2 号每两段一组，6、7 号每五段一组。短段内 `GetThreadTimes` 量化误差大，优先比较 `thread_cycles` 和扣除设备等待的帧间隔。

### 早期回放

以下数据来自 `local/dive/`。[01 · 延迟 EFB 读回](01-defer-efb-readback.md)与 [02 · 长帧定位](02-reduce-texture-stalls.md)的离屏路线取 XFB 3,050～4,419，共 1,370 个间隔。此范围不适用于窗口实录或 `--stage 22`。

| 帧日志 | 用途 | 对应数据 |
| --- | --- | --- |
| [before.csv](data/deep-dive-deep/before.csv) | 同步读回基线 | `4fcff79` |
| [fast.csv](data/deep-dive-deep/fast.csv) | GPU 快照、RAM 快速访问、相邻合批 | `4ac038d` |
| [inspect.csv](data/deep-dive-deep/inspect.csv) | 定位顶点 Map 等待，含额外调用计时 | [peaks.csv](data/deep-dive-deep/peaks.csv)、[misses.csv](data/deep-dive-deep/misses.csv) |
| [flush.csv](data/deep-dive-deep/flush.csv) | 离屏每帧提交，仍使用旧缓存和解码器 | [peaks2.csv](data/deep-dive-deep/peaks2.csv)、[misses2.csv](data/deep-dive-deep/misses2.csv) |
| [updated.csv](data/deep-dive-deep/updated.csv) | 最终常规帧日志 | `6f25ce3` |
| [repeat.csv](data/deep-dive-deep/repeat.csv) | 同版逐块计时复测 | `6f25ce3`、`--gx-profile` |

### 窗口与按键

- [frames.csv](data/deep-dive-deep/frames.csv) 记录最初由玩家操作的 4,776 次显示复制，含 4,775 个间隔。窗口时序与离屏回放不同。
- [input.csv](data/deep-dive-deep/input.csv) 是游戏窗口的 206 条操作记录。[replay-input.csv](data/deep-dive-deep/replay-input.csv) 是校准关卡入口后的 208 条记录。两者均无表头，列为已完成的 XFB 序号、虚拟键码、按下标志。键码 0 表示释放全部按键。同一序号的事件按行序投递，详见[输入回放](91-deep-dive-deep.md#当时怎样重复同一段操作)。
- [detail.csv](data/deep-dive-deep/detail.csv) 是早期窗口诊断版的无表头计时。第 N 行在第 N 次 XFB 复制开始前写出，因此复制一列包含上次 XFB 和本次之前的纹理复制。第 1～4 列为纹理处理耗时、未命中数、未命中源字节数和未命中处理耗时。第 5～11 列为复制、绘制、DX11 三角形提交、绑定、映射到解除映射、Draw 调用和更新常量至绑定结束的耗时，单位均为纳秒，存在嵌套。第 12 列未用，最后两列为缓存项数和缓存字节数。

### 逐帧诊断

这几类文件没有表头。每份明细只与对应轮次的帧日志对齐。测量时的位置和帧号在不同运行之间会变化。

- [matrix.csv](data/deep-dive-deep/matrix.csv) 来自替换 SDK 入口之前的独立计数。三列依次为 XFB、内联执行次数、原函数调用次数。
- `peaks.csv` 和 `peaks2.csv` 第一列为 XFB，后八列为该帧内各调用的最大耗时，单位为纳秒。依次为顶点 Map、Unmap、Draw、UpdateSubresource、Bind、PSSetShaderResources、Dispatch、IASetVertexBuffers。第二轮将回绕时的 DISCARD Map 计入末列，复核阈值时同时检查第 2 和第 9 列。
- `misses.csv` 和 `misses2.csv` 每次纹理未命中写一行，依次为 XFB、地址、图像描述字、宽、高、格式、更新前缓存字节数、解码纳秒、上传纳秒。清空时写四列，依次为 XFB、`reset`、原缓存项数和字节数。按帧汇总前先分出这些行。

例如在 `misses2.csv` 搜索 `3579,reset`，可见清空了 424 项。该帧另有 98 条上传记录，解码合计 24.28 ms、上传合计 3.71 ms。对应的 `flush.csv` 记录整帧 41.89 ms。后续 `updated.csv` 在同一位置只上传 8 张，帧间隔为 16.95 ms。
