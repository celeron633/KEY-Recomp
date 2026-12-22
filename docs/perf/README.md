# 性能优化历史

后续计划见[性能路线图](../roadmap/perf.md)。当前默认使用 Checked，Fastmem 使用[独立构建](../build/README.md#独立访存构建)。

## 按提交顺序查找

| 编号与主题 | 日期 | 实现提交 | 各关卡的离屏实测 |
| --- | --- | --- | --- |
| [00 · Patch Castle 帧间隔与顶点提交](00-patch-castle-frame-pacing.md) | 2026-12-21 | [`bfacfde`](https://github.com/celeron633/KEY-Recomp/commit/bfacfdea010da1d067ecfb3d7c359288e9a6da4e) | 教学牌附近两轮 P95 从 32.26 / 32.58 ms 降至 17.38 / 17.51 ms |
| [01 · Deep-Dive Deep 延迟 EFB 读回](01-defer-efb-readback.md) | 2026-12-21 | [`4ac038d`](https://github.com/celeron633/KEY-Recomp/commit/4ac038d8640f70109b38c408bcadf93a33ca17da) | 水下 1,370 帧平均从 29.83 降至 16.71 ms，仍有 2 帧超过 25 ms |
| [02 · Deep-Dive Deep 纹理上传与长帧](02-reduce-texture-stalls.md) | 2026-12-21 | [`6f25ce3`](https://github.com/celeron633/KEY-Recomp/commit/6f25ce31eac308da645093c8b5a79a1f660ae7ba) | 同一区间两轮均为 59.94 FPS，均无超过 25 ms 的帧 |
| [03 · Fountain Gardens 重复纹理校验](03-fountain-gardens.md) | 2026-12-21 | `92aa384` | 蓝色纽扣前 280 帧平均从 27.05 降至 16.68 ms，超过 25 ms 的帧从 279 降至 0 |
| [04 · D 型写入内联](04-displaced-stores.md) | 2026-12-22 | `dfc4587` | 已核对汇编和合成测试，未测帧率 |
| [05 · Fastmem 与延迟写回](05-fastmem.md) | 2026-12-22 | 基于 `dfc4587` 的本地原型 | Deep-Dive Deep 水下游动两种模式均为 59.94 FPS。游戏线程平均每帧 CPU 时间为 Checked 7.94 ms、Fastmem 9.09 ms |
| [06 · 双构建与访存基线](06-memory-backends.md) | 2026-12-22 | `07759b2` | 核对合成分片、编译选项和 Checked 汇编 |
| [07 · 固定映射与标量访存](07-fastmem-mapping.md) | 2026-12-22 | `6710690` | 两版同步复制进入关卡 22，MEM1 合成测试线程周期中位数减少 16.4% |
| [08 · 延迟写回边界与重试](08-deferred-edges.md) | 2026-12-22 | `f551e94` | 两版同步和延迟复制均进入关卡 22，合成相邻写入未触发提前写回 |
| [09 · 整页与边缘页](09-copy-pages.md) | 2026-12-22 | `09d7c3f` | 整页保护单独测量，两个后端静止时均约 390 次边缘未命中每帧，无提前写回 |
| [10 · 栈范围与批量访存](10-guest-ranges.md) | 2026-12-22 | 栈 `92c742e`，普通范围 `c956f42`，浮点 `31be6fc` | 完整范围相对各自关闭组，静止样本 Checked 和 Fastmem 每帧周期分别减少 7.6% 和 5.4% |

数值只代表对应提交、设备和采样区间。窗口呈现、其他关卡和更高内部分辨率需单独测量。

## 记录与复测

- [90 · 帧日志与统计口径](90-frame-log.md) — 选择计时选项，解释 CSV 各列。
- [91 · Deep-Dive Deep 调试指南](91-deep-dive-deep.md) — 窗口记录、直接选关、输入回放、长帧筛选和像素核对。
- [92 · 旧工程优化对照](92-reference-project.md) — 对照两个项目的实现与适用范围。

## 历史数据与覆盖报告

- [93 · 测量数据目录](93-data.md) — 原始帧日志、诊断计数和游戏按键记录，含各文件的采样范围、列定义和复算方法。
- [94 · GX 静态扫描](94-gx-audit.md)、[95 · 暂停界面](95-gx-pause.md)、[96 · 启动 FIFO 对照](96-gx-boot.md) — 三份覆盖报告记录当时的功能命中情况，不能据此推断耗时。

## 追加记录

历史从 `00` 顺排，下一篇编号为 `11`，文件名采用 `NN-short-title.md`。在索引追加对应行，保留已有编号和历史数据。复测方法和参考资料用 `90` 起的编号，随当前程序更新。

每篇写明基线与实现提交、症状和定位证据、改动及取舍、复测条件、前后数据、正确性检查和未覆盖范围。若后续测量推翻旧判断，在新记录里链接原文并说明原因。用于支撑结论的 CSV 按场景归档到 [data/](data/)，在数据目录中补充说明。保留用于复测的版本，后续运行另存新文件。游戏文件、存档、抓帧和本地配置留在忽略目录。
