# 测试

先运行[一键构建](../build/README.md)。自动测试使用合成数据，27 项均应通过。

| CTest | 检查内容 |
| --- | --- |
| runtime.cpu | 嵌套分发、原生入口回退、寄存器和浮点环境恢复、RAM 别名、跨页边界、MMIO 宽度和写管道 |
| runtime.crash_report | 符号与地址偏移、损坏栈回链、FIFO 最近八块、异常现场保留、日志文件互不覆盖 |
| runtime.boot_memory | DOL 逐段装载、低内存与 IOS56 布局、非法输入拒绝、重置后再装载 |
| runtime.startup | 三段翻译入口及直接 ABI 调用覆盖启动阶段的 13 个主机符号、SPR、时基回绕和量化访存 |
| runtime.clock、runtime.audio_dma、runtime.ax_mailbox、runtime.dsp_boot | Hollywood 时钟写掩码、音频 DMA、AX 消息和截断列表、DSP 初始化与任务上传 |
| runtime.ave_gpio、runtime.video_si、runtime.interrupts、runtime.exi_dma、runtime.ipl | AV 编码器应答、VI 扫描、SI 端口、PI 掩码、EXI 传输与 SRAM |
| runtime.wpad | 连接与断开、未连接通道、横握方向、短按和释放、回调与自动采样环、越界保护 |
| runtime.disc、runtime.es_metadata、runtime.ios_service、runtime.ios_nand、runtime.nand | 合成光盘范围、标题元数据、IOS 请求、独立临时存储及重解析点拒绝 |
| gx.display | WARP 上的直接与索引绘制、纹理、TEV、PE、面剔除、透明度比较、XF 光照、投影纹理坐标、顶点缓冲区回绕和扩容 |
| runtime.fifo | 六个写入接口、大端序、环形队列、PE 中断 |
| runtime.capture | 嵌套列表、同址多次读取、展开失败、错误差异与样本截断 |
| gx.stream | 分片、嵌套列表、边界和失败处理 |
| gx.command_processor | 顶点布局、格式切换、命令统计 |
| gx.xfb | 复制尺寸、分块布局、YUYV 转换、半尺寸 RGBA8 回写、边缘和行间填充、越界时不写入 |
| runtime.dx11_warp | 软件渲染、像素回读、清空内存后回放与 BP 失败定位 |
| runtime.translated | 通过生成的两张注册表调用绘制样本，检查寄存器与访存，逐字节比较 FIFO 样本和像素 |

## 本地游戏启动

这是单独的本机验证。完成[本地游戏构建](../build/README.md#本地游戏构建)后，从仓库根目录运行以下命令。它会覆盖 `captures/boot.bmp`。

```powershell
.\build\rk5\key_recomp.exe --frames 120
```

- 从 `__start` 进入 `main`，主机日志应出现 `entered main 0x80647640`，栈为 `0x809E4270`。检查 DSP 初始化、IOS 回调、中断和线程切换均实际发生。
- `--frames` 按 XFB 显示复制次数结束。第 120 次读回为 640 × 480 的 DX11 彩色图像，应能看清英文腕带提示、手柄和安全距离插图。截图来自写入 YUYV 前的渲染目标。程序应返回 0。
- Release 样本记录了 195 次光盘读取、12,121,408 字节、404 次 IOS 回调和 690 条绘制命令。设备按主机时间推进，帧内时序和计数可能变化。
- 窗口模式下核对 DXGI 呈现和 Esc 正常退出。AX 只处理邮箱与 DMA 时序，尚无声音输出。

## 标题与跳过开场动画

从仓库根目录运行 `.\build\rk5\key_recomp.exe --test-profile`。此参数将测试 NAND 与 SRAM 隔离在 `local/test-profile/RK5E01/`。再次运行会读回同一份测试存档。按键见[键盘与存档](../build/README.md#键盘与存档)。

1. 经过腕带和横握说明。首次进入时确认创建存档，等游戏写入完成。实测生成 `FLF.bin`、30 份 `GF_*.jpg` 和 `banner.bin`。首次查询文件时 `-106` 表示文件不存在，重复创建目录时 `-105` 表示目录已存在。检查随后的文件创建和重命名结果。
2. 在标题按 ↓ 选中 TWO PLAYERS，按 ↑ 回到 ONE PLAYER。空格进入选档，Ctrl 返回标题。重新进入，选择标有 New Game 的空档并确认。
3. 等开场动画出现跳过提示，按 Enter 打开 “Stop watching?”，选中 OK 后按空格。应看到红幕转场、城堡和角色对话。不要只以第一条复制命令返回作为通过条件。
4. 检查退出日志中 `texture copies` 和 `XFB copies` 都在增加。首次纹理复制是 BP `0x52 = 0x010263`，样本目标为 `0x10AE8EA0`，共 307,200 字节。地址和 FIFO 块号受运行状态影响。

本机已用窗口核对建档、标题和选档。跳过动画的回归使用隔离存档副本，在本地离屏测试程序中将方向键、空格、Ctrl 和 Enter 的虚拟键码交给同一 `WpadKey` 入口。两次运行均完成 1,750 次显示复制并正常退出，其中一次完成 434 次纹理复制，读回画面显示城堡前的对话。常规游戏程序不自动发送按键。

## 进入 Patch Castle

1. 从城堡对话开始时，观察蓝色王子的眼睛。两只眼睛周围应透出背景，眉毛、眼白和瞳孔仍可见，不应有矩形暗块。
2. 在 Quilty Square 读入位于 Patch Castle 门口的存档，等上方向提示出现。按 ↑，再用空格确认进入。看到关卡名片或红幕时继续等待，检查 READY?、宝石计数、场地和可操控角色。
3. 本机用独立存档副本和离屏按键序列复现了 `pc=806B02E0 lr=8077679C` 的退出点，修复后同一路径完成 2,150 次显示复制并正常退出。另一轮完成 2,250 次显示复制，能看到角色向右跳跃、背景滚动和前方的宝石。使用新档另行复测了对话画面。存档数据、按键序列与截图只保存在本机。
4. 自动测试 [gx.display](../../gx/tests/display_test.cpp) 通过 WARP 检查透明度 127、128、129 的边界，覆盖八种比较、四种逻辑组合、颜色与透明度独立缩放和四种面剔除模式。全部剔除时，检查 FIFO 绘制计数前进且渲染目标逐字节不变。
5. 向右移动到第一块教学牌，确认能辨认角色轮廓与圆圈中的 2。合成测试用法线矩阵、背向灯光、距离衰减和环境光叠加核对像素，另在一次读回前连续提交小批和大批顶点，验证追加、回绕与扩容后的图形位置。实测方法见[帧耗时](performance.md)。

## 星星砖块与投影纹理

在 Patch Castle 第一块教学牌后，按住 Ctrl 卷起蓝色水滴怪，站到星星下方，按住 ↑ 再按 Ctrl 向上投掷。检查砖块消失、星星收集、HUD 更新以及能否继续向右进入水池。

- 故障窗口记录了一条 55 字节四边形命令，`VCD = 0x200/0x2`、`VAT A = 0x40377009`、`XF[0x1040] = 0x00000006`。第一路坐标来自顶点 XYZ。此前只允许法线与纹理属性，遇到位置输入就抛出异常。
- [WARP 测试](../../gx/tests/display_test.cpp)使用相同顶点描述和生成器设置，构造变化的 Q 和后变换矩阵，检查纹理的红蓝分界位于正确像素行。另验证不支持的输入会报告生成器序号、寄存器地址、原值、类型和来源。
- 修复后的离屏测试用独立存档完成向上砸砖，宝石数由 20 变为 120，随后进入水池。该轮没有记录到同一条 `XF[0x1040] = 6` 绘制，具体寄存器路径由上述合成用例单独验证。

## 运行时错误报告

游戏目标捕获到运行时异常时，自动在仓库的 `captures/crashes/` 下保存以时间和进程号命名的 `.log`。已有完整画面时还会生成同名 `.bmp`。正常退出不生成报告，无需启用 `--frame-log`。遇到问题请保留同一组文件，并记下当时的关卡、动作和按键。

- 先看 `error`、`[Failing GX packet]` 和 `[GX]`。GX 命令提交失败时记录操作码、长度、VCD/VAT、最多 64 字节的命令前缀、活动纹理生成器、矩阵与 TEV 参数。解码未完成时可能只有原始 FIFO 块。
- `[PowerPC]` 和 `[Guest backchain]` 记录寄存器与可恢复的调用帧。`[Session]` 包含启动选项和设备计数。报告只用于诊断，不能作为完整的 FIFO 回放文件。
- 本机另用隔离程序注入不支持的纹理坐标来源，确认控制台保留原始异常，日志包含出错命令和调用栈，截图为上一张完整画面。文件写入失败时查看控制台。系统强制终止或原生访问冲突等绕过 C++ 异常处理的退出不保证生成报告。

## CPU 与设备验证

`runtime.cpu` 使用合成函数和两张注册表。表项不一致必须阻止发布，未注册的目标和越界读写必须报错。MEM1 和 MEM2 各自的三个地址窗口共享字节。跨页读写、错误写入后原字节保持不变、PE 令牌应答和两种 FIFO 写入方式拼成同一块均须通过。

`runtime.dx11_warp` 通过直接调用配置寄存器、写显示列表并开始绘制，再通过间接调用补齐第二个数据块。回放前释放模拟内存。详细边界见[CPU 与访存](../architecture/cpu.md)。

## 启动内存验证

在仓库根目录运行 `ctest --preset release -R '^runtime\.boot_memory$'`。[测试](../../runtime/tests/boot_memory_test.cpp)在内存中构造 DOL、盘头、BI2、FST、TMD 和 apploader。只使用[已核对的地址和长度](../architecture/rk5e01.md#mem1-的装载顺序)，不读取游戏文件或调用 DOL 入口。

- 逐字节比对 10 个段。位于 BSS 范围内的 `_sdata2` 必须保留全部 31,040 字节，两侧空隙和预留栈均为零。
- 盘头和低内存指针按大端序读回。32 字节 FST 预留 82,312 字节容量，对齐后起点应为 `0x817EBE60`，BI2 和 arena 上界均为 `0x817E9E60`。检查时钟、IOS56 工作区、两组 RAM 的三种别名和边界。合成 apploader 写入的最低版本应为 `0x0038007B`，与主机提供的 `0x0038161E` 分开核对。
- 改写低内存、代码、BSS、`_sdata2`、栈、BI2、FST 和 MEM2。传入截断、重叠、地址回绕、侵入保留区或元数据不符的输入，必须报出对应错误，原映射与抽查的字节保持不变。
- 调用 `Memory::Reset()` 后两组映射均应消失。用同一份输入重新初始化，重复全部装载检查。

## 合成启动验证

在仓库根目录运行 `ctest --preset release -R '^runtime\.startup$'`。[启动测试](../../runtime/tests/startup_test.cpp)使用 128 字节 MEM1 和三个[合成入口](../../runtime/tests/translation/Program.cs)。CTest 的 10 秒超时用于发现轮询无法退出。

| 入口 | 输入与通过条件 |
| --- | --- |
| `0x80001300` | 写 FPSCR、置 NI 并读回 `0xC0000006`。向 SPR 1017 写 `0x80201235`，轮询后读到 `0x80201234`，反序写入 `34 12` 并执行 `sc`。将目标改到 RAM 末字节时，应报告入口且不留下部分写入 |
| `0x80001400` | 按高、低、高读取时基。合成时钟在第三次读取时从 tick `0xFFFFFFFF` 跨到 `0x100000001`，必须重试一次并返回后一值。另核对 SPR 22 递减和回绕、SPR 268、269、每秒 tick 数和大时间跨度 |
| `0x80001500` | 双元素 S16 输入 -5、64，加载为 -2.5、32，存成 S8 字节 `F6 7F`。单元素栈输入 U8 201，加载为 402、1，存成 U16 201 |

直接调用补测两个 `<1u, true>` 回退模板、浮点栈保存和恢复、NaN 和次正规数、GQR 假设不符、保留类型、越界和未支持的 MMIO。另检查 FPSCR 字段掩码、嵌套异常退出时的 NI 恢复、五种陷阱条件、启动寄存器独立读回和复位。对应[主机实现边界](../architecture/cpu.md)。

## 绘制翻译验证

`runtime.translated` 以 `SyntheticDraw` 和 `SyntheticFlush` 为手写对照。[合成指令](../../runtime/tests/translation/Program.cs)使用以下三个入口，这些地址仅用于测试。

| 入口 | 通过条件 |
| --- | --- |
| `0x80001000` | 配置 SPR 921、CP 和 PI，写显示列表并调用顶点函数。返回时栈指针和 LR 恢复，CP 控制值加 7 后，r3 和栈上结果都为 `0x18` |
| `0x80001100` | 从缓存地址读取经非缓存地址写入的坐标和颜色，最后一次加载的 f1 等于 `0.8f`。首块中绘制命令已收到 23 字节，还缺 16 字节 |
| `0x80001200` | 通过生成的间接分发表调用，根据 r4 选择补零或写入 BP。正常路径检查 CR0 和 PI 写指针回绕，错误路径检查失败位置和上下文恢复 |

两组都逐字节比较完整 `.keyfifo` 内容及全部 RGBA8 像素。采集数据包含原始块、列表快照、展开命令和结束状态。从仓库根目录单独运行软件验证或硬件对照。

```powershell
ctest --preset release -R '^runtime\.translated$'
.\build\llvm\runtime_dx11_test.exe --hardware --translated
```

## 显卡验证

在仓库根目录单独验证硬件显卡。

```powershell
.\build\llvm\runtime_dx11_test.exe --hardware
```

两次 32 字节传输引用一个显示列表，绘制橙色三角形。测试先检查中心和背景颜色，再清空模拟内存、清屏、回放，比对全部 65 × 63 像素。第二组在绘制后加入 BP 写入，要求采集与回放在同一条命令报错，失败前的像素仍须一致。两组符合预期时程序返回 0。

## 保存和独立回放

在仓库根目录运行。`--capture` 将两份合成样本写入已忽略的 `captures/`，再次运行会覆盖同名文件。默认使用 WARP。

```powershell
.\build\llvm\runtime_dx11_test.exe --capture
.\build\llvm\runtime_dx11_test.exe --replay .\captures\triangle.keyfifo
.\build\llvm\runtime_dx11_test.exe --replay .\captures\bp.keyfifo
```

- `triangle.keyfifo` 应返回 0，报告展开后 87 字节、1 次绘制。
- `bp.keyfifo` 应返回 1，报告 `GX burst #2: command #24 opcode 0x61`。显示列表含 2 次 CP 写入和 20 条 NOP，第 23 条是绘制，第 24 条写 BP 寄存器 `0x52`。

独立回放按[样本格式](../architecture/README.md)检查命令和错误，像素对比由双组测试完成。目前快照仅覆盖显示列表，尚未接入纹理和索引数组。
