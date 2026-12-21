# 旧工程优化对照

[性能索引](README.md) · [Patch Castle](00-patch-castle-frame-pacing.md) · [GPU 快照](01-defer-efb-readback.md) · [纹理和顶点](02-reduce-texture-stalls.md)

对照 `kirby-epic-yarn-recomp` 的 `perf-optimize` 工作区（`2e9a279` 加本地修改）、`docs/performance.md` 和 `docs/scene-bench.md`。两个工程的渲染后端不同，性能数据只取本项目。保留 FIFO 和同步写回选项作为正确性对照。

| 项目 | KEY-Recomp 的实现与边界 |
| --- | --- |
| VI 与调度 | 原先仅在安装 VI 显示观察器时才参考下一场时间，直接呈现时退回普通睡眠。实测请求 1 ms 的空闲等待有时约 16 ms。现按[VI 截止时间](../architecture/cpu.md#调度与中断)使用高精度单次计时器 |
| 窗口与输入 | 旧工程默认关闭垂直同步。当前窗口默认保留同步，可用 `--no-vsync` 对照。窗口消息在每次显示复制和每 128 个 FIFO 块时处理，避免每块都查询消息队列 |
| 主机访存 | 利用 WiiCompiled 原有页表，初始化普通 RAM 的读偏移与 DOL 数据页写偏移。保留边界、别名和 MMIO 检查。详见[内存可见性](../architecture/cpu.md#gpu-写回与-ram-可见性) |
| 顶点提交 | [DX11](../../gx/src/dx11/pipeline.cpp) 将小批顶点顺序追加到动态缓冲区，用 `WRITE_NO_OVERWRITE` 避开在用区间，回绕时才 `WRITE_DISCARD`。复用转换后的顶点暂存区。相邻同状态三角形按原顺序合并，仍逐包解码并读取 RAM |
| 着色器与状态 | 复用混合、深度、采样与光栅化状态。按实际级数选择预编译的 TEV 变体。未引入旧工程的后端和管线缓存文件 |
| 纹理和顶点数组 | 同址纹理、调色板已有内容比对和缓存，保留同帧写后重读。使用单包可读页视图减少对索引数组的重复解析，逐项检查边界 |
| FIFO 和 SDK | 已复用半包长度，基础翻译函数有静态直调和间接分发缓存。已替换位置矩阵上传，未满 32 字节的标量写直接追加。缓存维护入口仍需先测调用频率和等价性 |
| GPU 复制 | DX11 保留 XFB 和符合条件的 RGBA8 副本，使用计算着色器执行整数半尺寸过滤。重叠访问按顺序写回。未引入独立渲染线程 |
