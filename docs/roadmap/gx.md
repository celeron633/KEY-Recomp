# GX 实现进度

[支持范围](#支持范围) · [静态需求与复测重点](#rk5e01-静态需求与复测重点) · [图形优化路线图](#图形优化路线图)

范围为美版 RK5E01 的 FIFO → Direct3D 11 路径。**关卡实测**表示在指定场景看到预期结果，**合成验证**表示用构造的命令核对了解码或像素。静态扫描只说明资源或代码中出现过该配置。未统计整体完成百分比，动态生成的绘制和未解析的资源仍会引入新状态。

## 支持范围

| 模块 | 已实现及验证 | 已知限制 |
| --- | --- | --- |
| FIFO 与状态 | 合成验证覆盖分片、嵌套 Display List、CP/VAT、BP 掩码、直接与索引 XF 写入、采集回放。关卡实测走同一条命令路径 | 回放记录不包含渲染器全部顶点和纹理访存 |
| 图元与顶点 | 四边形、三角形、三角带、三角扇、独立线段、折线和点。支持线宽、点大小、纹理偏移、直接与 8/16 位索引属性、位置和纹理矩阵索引。见[顶点测试](../testing/README.md#tev-运算与逐顶点纹理矩阵) | NBT 法线、第二个顶点颜色属性和非 RGBA8 顶点颜色待实现。斜线边界与端点覆盖待实机对照 |
| 变换与光照 | 正交投影，方向光、聚光衰减、漫反射。[Fountain Gardens 柱子与铃铛](../testing/README.md#fountain-gardens-柱子与铃铛)已实测两路 XF 光栅颜色。Patch Castle 教学牌高光和星星砖块的[投影纹理](../testing/README.md#星星砖块与投影纹理)有像素测试 | 透视投影、局部视口和裁剪、镜面衰减待实现 |
| 纹理坐标 | 位置、法线或纹理属性生成坐标，支持八路矩阵、后变换和插值后除以 Q | 其他坐标来源及特殊生成器仍有限制 |
| 间接纹理 | 最多四个偏移源，支持 8/5/4/3 位分量、偏置、三组矩阵、动态 S/T、坐标缩放与回绕、前级累加和凹凸透明度。[WARP 和硬件像素测试](../testing/README.md#线段折线点和间接纹理)通过 | 当前采样固定在第 0 层，尚不能区分使用偏移前后坐标计算的多级纹理 LOD |
| 纹理与采样 | I4、I8、IA4、IA8、RGB565、RGB5A3、RGBA8、C4、C8、CMPR，支持调色板、同址更新、点采样和线性采样 | C14X2、多级纹理过滤、分别指定缩小和放大滤镜待实现。各格式的像素测试覆盖度见[扫描报告](../testing/gx-audit.md) |
| TEV | 最多八级，支持通道交换、常量、插值、加减、±128 偏移、独立缩放、限幅和有符号中间结果。一级、两级、六级和七级有像素用例，七级另有[暂停菜单实测](../testing/README.md#关卡暂停菜单) | TEV 比较模式和超过八级的管线待实现。普通运算的舍入仍需实机对照 |
| 像素输出 | 最终透明度测试、深度测试、四种面剔除和加法混合。关卡实测覆盖透明度阈值、面剔除和高光 | 帧缓冲减法混合与逻辑操作待实现，独立于 TEV 减法 |
| 显示与复制 | 全尺寸 XFB、RGBA8 和 RGB565 纹理复制、半尺寸过滤、延迟写回、DXGI 呈现。关卡实测见[南瓜场景](../testing/README.md#南瓜场景的-rgb565-复制) | 其他纹理复制目标、深度复制、XFB 垂直缩放和按 VI 地址独立扫描待实现 |
| 内部分辨率与抗锯齿 | 支持 1～6 倍及 8 倍渲染、4x MSAA、FXAA 和两者组合，可实时预览 [FSR 1 放大与锐化](../testing/README.md#fsr-1-水下同帧对照)。[画质测试](../testing/README.md#内部分辨率与抗锯齿)核对边缘覆盖、原生读回、快照和窗口缩放 | 内部分辨率与抗锯齿重启后生效。高倍率显存占用和帧耗时取决于设备与场景 |

## RK5E01 静态需求与复测重点

使用 [gx_audit](../testing/gx-audit.md) 默认输入扫描本机解包目录。下表的材质、绘制包和直调位置各自计数，不代表每帧执行次数。

| 状态 | 静态证据 | 验证结论 |
| --- | --- | --- |
| TEV 偏移 | 79 条材质，例 `PGW10008` 的透明度公式 `0x0AF2F0` | 正负偏移均通过合成验证 |
| TEV 减法 | 8 条材质，例 `PLAY01` 的颜色公式 `0x0C8FF0` | 颜色和透明度减法均通过合成验证。该模型还使用间接纹理，整体效果待对照 |
| 逐顶点纹理矩阵 | 211 个绘制包，例 `cloth_fastner_01` 的 VCD `0x1405/0x2` | 已按实际字段顺序合成验证。对应关卡画面待核对 |
| 线段、折线、点 | `GXBegin` 分别有 2、2、1 个常量直调位置 | 合成验证覆盖线段配对、折线连接、单点、宽度和纹理偏移。实际可达性待确认 |
| 间接纹理 | 13 条材质和 1 处显式启用的直调。12 条材质使用矩阵偏移，其中 7 条还使用回绕 | 合成验证覆盖 `BULLET00` 和 `PLAY01` 两类配置。`WoodsBreath_01` 只启用间接级数，静态材质中未发现活动偏移 |

默认静态扫描在已识别的配置中没有报告缺失项。仍有参数由运行时决定，尤其是 28 处未能确定图元类型的 `GXBegin` 直调。

Melody Town 的隔离存档回放完成 4,550 次显示复制，暂停、进入 Controls、返回和再次暂停均正常。该轮统计到 2,808 个使用纹理交换的绘制包，未命中上表的线段、折线、点、间接纹理、TEV 偏移与减法或逐顶点纹理矩阵路径。另有 239,568 个绘制包的缩小与放大滤镜设置不同，值得优先对照。

更新本页时同时核对[渲染实现](../architecture/README.md#游戏显示复制)、[扫描器判定](../../tools/gx_audit/audit.cpp)和[合成测试](../../gx/tests/display_test.cpp)。用 `cmake --workflow --preset verify` 验证后重跑静态扫描，另用 `--gx-audit` 确认关卡实际使用的状态。

## 图形优化路线图

**三角扇和三角带已使用索引，下一步单独测四边形和紧凑顶点。** [关卡分项统计](../perf/11-gx-profile.md)显示，台阶和水下最耗时的绘制阶段是顶点处理，状态准备与绑定的优先级相应下调。继续使用 FIFO 和 DX11，以同步路径核对命令顺序、RAM 内容和像素。下列待办参考 Mario Kart Wii 的 WiiCompiled `d779ae2` 和 Aurora `6aed231`，不增加构建依赖。

### 选取基线

下表按[帧日志口径](../perf/90-frame-log.md)复算 KEY 历史离屏记录，均为每帧平均值。草坡和台阶使用 3 倍内部分辨率，水下使用原生分辨率。写回可能发生在 FIFO 消费期间，两列耗时不能相加。

| 场景与 XFB 区间 | FIFO 绘制包 | DX11 Draw | FIFO 耗时 | 写回次数 / 耗时 | 普通纹理上传量 |
| --- | ---: | ---: | ---: | ---: | ---: |
| [Fountain Gardens 草坡](../perf/data/fountain-gardens/slope-after.csv) 2031～2310 | 2,874 | 158 | 7.22 ms | 2 / 3.84 ms | 1,228,800 B |
| [Fountain Gardens 台阶](../perf/data/fountain-gardens/steps-after.csv) 2031～2430 | 2,854 | 150 | 2.67 ms | 0 / 0 ms | 0 B |
| [Deep-Dive Deep 水下](../perf/data/deep-dive-deep/repeat.csv) 3050～4419 | 2,733 | 287 | 5.69 ms | 0 / 0 ms | 约 22 KiB |

相邻合批已经大幅减少 DX11 调用，[绘制解码](../../gx/src/display/draw.cpp)仍按包执行。台阶适合测状态和顶点处理，草坡适合查[同址不同尺寸的纹理复制](../perf/03-fountain-gardens.md)，水下适合检查优化对[已有 GPU 快照路径](../perf/01-defer-efb-readback.md)的影响。草坡的 3.84 ms 包含等待 GPU 的时间，实际可节省的时间待测。

### 第一轮 · 绘制提交与写回

- [x] **补充分项统计。** [`--gx-profile`](../perf/90-frame-log.md#gx-分项统计) 记录八个绘制阶段、寄存器变化、图元布局、上传量和每个延迟写回的触发范围与耗时。Fountain Gardens 与 Deep-Dive Deep 已跑分项和普通帧日志两组离屏测试。
- [x] **按范围选择写回副本。** 参考[复制目标的区间失效][copy]。[RAM 访问](../architecture/cpu.md#gpu-写回与-ram-可见性)只触发相交副本和更早的重叠依赖，按 FIFO 顺序执行。覆盖别名访问、失败重试、重置和队列容量。[草坡复测](../perf/12-selective-copies.md)每帧从两次写回降为一次。
- [x] **让纹理采样复用多个有效快照。** 参考[GPU 副本缓存][copies]，[纹理读取](../../gx/src/display/display.cpp)跟踪最近的纹理副本及全尺寸底图。完整底图可跨不相交复制复用，被半尺寸副本覆盖前缀后只提供尾部。其他覆盖关系继续回退。
- [x] **验证草坡的部分覆盖。** 将 320 × 240 RGBA8 副本按 [GX 瓦片顺序](../architecture/README.md#dx11-快照与提交顺序)写入 640 × 480 图像前四分之一，其他像素取全尺寸快照或已校验的纹理缓存。已核对[合成用例的 RAM 与原生像素](../testing/README.md#同址-rgba8-部分覆盖)及[关卡写回和上传量](../perf/13-gpu-prefix.md)。
- [x] **三角扇和三角带索引绘制。** 参考[图元索引表][indices]，使用批内 16 位索引和独立的 DX11 动态索引缓冲。已核对[混合批次、剔除、最大包和回绕](../testing/README.md#三角扇和三角带索引)。[关卡对照](../perf/14-triangle-indices.md)中，台阶和水下的几何上传量比同一输入全部展开少 31.0% 和 26.8%，整帧耗时未见稳定改善。
- [ ] **分开验证四边形索引和紧凑顶点。** 先测启动阶段的四边形，再按实际所需的纹理坐标组数试用 0、1、2 组布局，保留 [116 字节通用顶点](../../gx/include/gx/d3d11_renderer.h)处理复杂状态。分别测顶点处理时间和上传量，核对是否增加 Draw 次数。
- [ ] **按变化复用状态。** 参考 [Aurora 的分类脏标记][dirty]和[绘制绑定缓存][bind]，在 [PrepareTev](../../gx/src/display/tev.cpp) 复用未变的公式、常量与采样配置，在 [DX11 提交](../../gx/src/dx11/pipeline.cpp)跳过相同的绑定与常量上传。按 BP 掩码生效后的值判定变化。即使寄存器值相同，复制、调色板加载、Token 和 Finish 仍要执行。用同址纹理改写和连续相同命令核对像素及 PE 通知顺序。

### 后续候选与启用条件

| 顺序 | 待验证的改动 | 如何决定是否保留 |
| --- | --- | --- |
| 1 | 参考[显示列表扫描缓存][dl]，先缓存 VCD/VAT 对应的步长和命令边界 | 测重复列表占比。核对列表内容及入口布局，按顺序重放 CP 写入。嵌套列表先走[现有解析器](../../gx/src/fifo/gx_stream.cpp)，保留快照、深度和字节预算限制 |
| 2 | 参考[按 64 KiB 区域记录写入版本][generation]，跨 FIFO 块复用纹理校验和已上传的顶点数组。另测 I8 以 [R8 存储][r8]并将红色分量复制到四个通道 | 在 Checked 和 Fastmem 下覆盖 CPU、原生函数、DMA、GPU 写回及 RAM 别名。无法证明写入通知完整时继续比对内容。分别统计比较字节数、上传量和缓存占用，核对调色板及透明度 |
| 3 | 参考[着色器输入分析][shader]，根据关卡高频 TEV 公式增加专用 HLSL，保留现有 1、2、8 级及间接纹理路径 | [启动样本](../perf/96-gx-boot.md)的 690 包均为四边形，其中一级 TEV 659 包、两级 31 包。另采关卡分布再选变体，核对整数舍入、通道交换和透明度测试。高倍率与 MSAA 下测 GPU 耗时，观察到编译卡顿后再评估持久化缓存 |
| 4 | 参考 [GX 工作线程][worker]，按顺序批量提交命令，保留同步执行开关 | 先补齐列表、顶点与纹理读取快照，替代当前单块内客机暂停的保证。核对 PE 中断、CPU 读回、呈现、重置和异常退出。比较两线程总开销、等待时间及 P99 |

**采样画质单独验证。** 优先复测 Melody Town 的缩小与放大滤镜差异。参考[独立过滤设置][filter]，同时检查 [DX11 采样器](../../gx/src/dx11/pipeline.cpp)和[固定第 0 层采样](../../gx/src/dx11/draw_shader.h)。分别用缩小、放大和间接偏移用例核对像素，再评估多级纹理、LOD 偏移与各向异性过滤。

### 回归与验收

每次只切换一项优化。合成用例对照 FIFO 命令、RAM 字节、PE 通知和 WARP／硬件像素。关卡按[复测步骤](../perf/91-deep-dive-deep.md)固定存档副本、路线、画质与复制策略，分别报告窗口和离屏结果。对齐绘制量后比较游戏线程周期、P95、P99 和超过 25 ms 的帧数。重复测量的收益超过同版波动且正确性通过后，再考虑默认启用。实测结果按[性能索引](../perf/README.md#追加记录)归档。

[dirty]: https://github.com/patchzyy/aurora-wiicompiled/blob/6aed231f32b045e978d1d6ff83d5bb6d120ba84b/lib/gx/command_processor.cpp#L560-L607
[bind]: https://github.com/patchzyy/aurora-wiicompiled/blob/6aed231f32b045e978d1d6ff83d5bb6d120ba84b/lib/gx/pipeline.cpp#L66-L137
[indices]: https://github.com/patchzyy/aurora-wiicompiled/blob/6aed231f32b045e978d1d6ff83d5bb6d120ba84b/lib/gx/command_processor.cpp#L32-L90
[copy]: https://github.com/patchzyy/Wiicompiled/blob/d779ae237d002a8bd2bad5aba738e50bde2f9354/runtime/src/hle/gx/gx_copy.cpp#L15-L106
[copies]: https://github.com/patchzyy/aurora-wiicompiled/blob/6aed231f32b045e978d1d6ff83d5bb6d120ba84b/lib/gx/texture.cpp#L742-L770
[dl]: https://github.com/patchzyy/Wiicompiled/blob/d779ae237d002a8bd2bad5aba738e50bde2f9354/runtime/src/hle/gx/gx_dl.cpp#L1251-L1385
[generation]: https://github.com/patchzyy/Wiicompiled/blob/d779ae237d002a8bd2bad5aba738e50bde2f9354/runtime/include/gx_guest_write.h#L1-L109
[r8]: https://github.com/patchzyy/aurora-wiicompiled/blob/6aed231f32b045e978d1d6ff83d5bb6d120ba84b/lib/gfx/texture.cpp#L101-L124
[shader]: https://github.com/patchzyy/aurora-wiicompiled/blob/6aed231f32b045e978d1d6ff83d5bb6d120ba84b/lib/gx/shader_info.cpp#L300-L342
[worker]: https://github.com/patchzyy/Wiicompiled/blob/d779ae237d002a8bd2bad5aba738e50bde2f9354/runtime/include/gx_worker.h#L11-L80
[filter]: https://github.com/patchzyy/aurora-wiicompiled/blob/6aed231f32b045e978d1d6ff83d5bb6d120ba84b/lib/gfx/texture.cpp#L347-L368
