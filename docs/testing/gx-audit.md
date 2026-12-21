# GX 覆盖分析

[gx_audit](../../tools/gx_audit/) 将 RK5E01 的 GX 直调位置、静态资源和 FIFO 命令按功能汇总。先查缺失项的文件和调用地址，再用实际绘制判断优先级。工具只读游戏输入，解压数据保存在内存。新报告默认写入被 Git 忽略的目录。历史样本见 [GX 静态扫描](../perf/94-gx-audit.md)、[暂停界面](../perf/95-gx-pause.md)和[启动 FIFO 对照](../perf/96-gx-boot.md)。归档中的状态和输入路径以采集时为准。

## 静态扫描

在仓库根目录执行。第一条命令只需要[构建工具链](../build/README.md#工具链)，第二条还需要[本地游戏输入](../build/README.md#本地游戏构建)。

```powershell
cmake --workflow --preset verify
.\build\llvm\gx_audit.exe
```

默认扫描 `disc/DATA/sys/main.dol`、`prebuilt/RK5E01-functions.txt` 和 `disc/DATA/files/`，覆盖写入 `local/gx-audit.md`。显式传入 `--dol`、`--resources`、`--capture` 中任意一项时只分析指定的输入。可用 `--symbols` 替换函数映射，用 `--out` 指定 Markdown 报告。

只查游戏内界面，或把已有启动回放与静态数据放在一张表里。

```powershell
.\build\llvm\gx_audit.exe --resources disc/DATA/files/env/Common/InGameCommon.gfa --out local/gx-pause.md
.\build\llvm\gx_audit.exe --dol disc/DATA/sys/main.dol --resources disc/DATA/files --capture captures/boot-120.keyfifo --out local/gx-boot.md
```

退出码 0 表示完成扫描，发现缺失功能也可以正常结束。1 表示有资源或回放解析失败，文末列出诊断，计数可能只覆盖部分输入。2 表示参数、输入文件、DOL 或输出错误，旧报告可能仍在。

## 运行时统计

用 [game 预设](../build/README.md#本地游戏构建)构建后，窗口或离屏启动时加 `--gx-audit`。下面的命令使用隔离存档，另会覆盖 `captures/boot.bmp`。

```powershell
.\build\rk5\key_recomp.exe --test-profile --frames 120 --gx-audit
```

退出或捕获到运行时异常时写入 `captures/gx-live.md`。检查 XFB 复制数和 FIFO 绘制包数是否与日志一致。窗口验证时去掉 `--frames 120`，进入目标关卡，完成操作后正常退出。每次覆盖上次报告。统计会增加 CPU 开销，跑帧耗时基准时关闭。

实时统计与回放共用[命令观察器](../../tools/gx_audit/audit.cpp)。它在绘制提交前取样，包含引发报错的绘制。每次绘制只计活动级，同一功能出现多次只计一次。寄存器组合按 GENMODE、混合、透明度测试和活动 TEV 公式分组，最多保留前 4,096 种，展示其中最常用的 20 种。它不检查 GPU 输出。实时统计不保存完整命令流。

回放使用 [InspectGxCapture](../../runtime/src/gx_capture.cpp) 核对 KEYFIFO 记录的原始块、内存读取和展开命令。若记录器因下游停止而在块中间结束，核对块号、命令号与操作码后报告停止原因。要求原错误重现的测试继续使用 `ReplayGxCapture`。

## 判读与边界

- **DOL** 按映射识别 PowerPC 直接带链接跳转。只在直线代码内传播少量整数常量，在分支目标和函数入口清空。调用总数按 SDK 名称列出。参数核对覆盖图元、纹理、坐标生成、TEV 运算与交换、间接纹理级数和混合。间接调用、内联写 FIFO 和无符号入口可能遗漏。
- **资源** 统计每个材质、纹理或网格绘制包。支持 GFAC 中的 GFCP 方法 1、U8、BRRES 中的 MDL0 v11 和 TEX0、BRLYT 的 mat1 以及 TPL。模型和材质的 Display List 经现有 GX 命令处理器拆包。模型偏移相对 BRRES，材质和网格偏移相对模型，包偏移相对网格。目录扫描只选择对应的扩展名，未覆盖 BGST3、粒子文件等其他格式。零解析错误不表示所有游戏路径均已检查。
- **状态** 由[功能判定代码](../../tools/gx_audit/audit.cpp)维护。缺失表示当前渲染器会拒绝对应配置，不完整表示存在效果差异的风险，动态参数需要实测。已测试表示对应功能有合成用例，不保证每种组合都正确。修改渲染器能力时同步更新状态和[合成测试](../../tools/gx_audit/test.cpp)。报告中的零只表示本次未发现，未提供的输入也计零。
- **间接纹理** 分开统计启用级数、矩阵偏移、坐标回绕、坐标累加和凹凸透明度。MDL0 读取活动 TEV 级的 BP 命令，BRLYT 解码每级的间接参数。FIFO 只统计被引用的偏移纹理，单点与双顶点线段也参与状态统计。寄存器组合表只按普通 TEV 公式和表头列出的状态分组。

## 本地核对

美版 Rev 0 扫描读到 2,342 个 GFA、8,657 条 MDL0 材质和 5,407 条 BRLYT 材质。暂停界面 `GamePauseInfo.brlyt` 的 `T00_PicGray` 使用七级 TEV 和纹理交换。仅检查 DOL 的 50 个 `GXSetTevSwapMode` 直调位置时，有两处参数无法静态确定。该材质可用来交叉检查[暂停菜单回归](README.md#关卡暂停菜单)。

资源布局参考 [MDL0 的分组结构](https://mkwiiki.org/wiki/MDL0)和 [BRLYT 的材质字段](https://mkwiiki.org/wiki/BRLYT)。交换表选择位和 TEV 运算字段另与本地翻译代码 `0x8077C840` 所在循环核对。
