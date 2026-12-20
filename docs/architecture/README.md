# 架构

目标是让 RK5E01 在 Windows x64 原生运行。WiiCompiled 在构建时把 PowerPC 游戏代码翻译成 C++。下图展示目标架构。

```text
                 KEY 重编译游戏代码
                          │
                   WiiCompiled Runtime
             CPU 上下文、访存、函数分发
                          │
                      runtime
        ┌───────────┬─────┴─────┬───────────┐
    系统服务   窗口与输入     音频         gx
        │           │           │           │
      Win32       SDL3      AX + SDL3     D3D11
        └───────────┴─────┬─────┴───────────┘
                     Windows x64
```

## 当前跑通的路径

```text
合成 PowerPC 指令 → WiiCompiled → C++ 函数与注册表
        → InvokeDirectCpu / InvokeIndirectCpu → CpuContext
        → Memory / MemoryInline → CP、PI、PE 寄存器或 GX 写管道
        → GX_HLE_FIFO_Write* → GxFifo::Gather / Drain
        → GxRecorder::Feed → CommandProcessor::Feed → GxStream::Feed
        → CommandProcessor::Dispatch → D3D11Renderer::Submit
        → ReadRgba8 → 逐像素对比
```

合成测试和[游戏入口](../../runtime/game/main.cpp)共用[CPU 上下文、函数分发和访存接口](cpu.md)。原有 `D3D11Renderer::Submit` 保留为直接三角形与失败回放的基线。游戏在命令处理器之后接入 [Display](../../gx/src/display.cpp)。

## 游戏显示复制

- 命令处理器展开显示列表并提供 VCD/VAT。[启动绘制](rk5e01.md#游戏启动配置)处理 BP 掩码、直接 XF 写入、正交投影、直接四边形和实测的单级或双级 TEV 组合。每次绘制通过 RAM 回调读取 I4 或 RGBA8 分块纹理。颜色绘制关闭深度测试，当前只识别不影响颜色的深度清除，未实现通用深度缓冲。
- BP 令牌与完成事件回送 PE。显示复制时读回 640 × 480 RGBA8，编码为 YUYV 写入 guest XFB。窗口通过 DXGI 呈现同一份渲染目标，随后按复制控制位清屏。VI 寄存器驱动计时与中断，尚未根据 VI 当前场地址重新扫描 XFB。
- 该路径已显示腕带安全提示。后续状态、索引顶点、调色板、纹理复制和通用 TEV 仍待验证和扩展。

## FIFO 采集与回放

`runtime` 的 `GxRecorder` 可选接在 FIFO 消费端。每份样本从全新的命令处理器开始。采集器先保存 32 字节原始块，再交给 `gx` 解析。每次读取显示列表时单独保存地址、请求长度和当时的字节，同一地址可对应多份快照。展开命令在提交前保存，提交失败也会留下完整命令。成功计数仍由 `gx` 在提交后更新。

`.keyfifo` 第一版以 `KEYFIFO` 和版本字节 `0x01` 开头。多字节整数按大端序保存，记录按执行顺序交错排列。

| 标记 | 内容 |
| --- | --- |
| `B` | 32 字节原始 FIFO 块 |
| `M` | 地址、请求长度、快照长度（各 32 位）及快照字节。未映射时快照长度为零 |
| `C` | 从 1 开始的 64 位序号、32 位长度、含操作码的完整命令。NOP 计入序号，列表调用本身只出现在原始块或快照中 |
| `E` / `F` | 正常结束或失败。失败时后接原始错误文本直至文件末尾 |

`Finish()` 要求没有半包。解析或提交失败后采集器自动结束，禁止续写。`ReplayGxCapture` 用新的命令处理器重新解析原始块，依次核对访存请求、展开命令和结束状态。复现失败时仍抛出原错误，错误文本不一致会报告回放差异。样本不含 GPU 初始状态，调用方负责设定渲染目标和清屏色。操作示例见[测试](../testing/README.md)。

## 模块边界

根目录的 CMake 工程组织构建。C++ 代码通过 `gx/command_processor.h`、`runtime/gx_fifo.h` 等路径引用公开头文件，命名空间分别为 `key::gx` 和 `key::runtime`。翻译代码通过 C ABI 调用运行时。

| 目录 | 负责 | 边界 |
| --- | --- | --- |
| `third_party/wiicompiled/` | 翻译器源码、guest ABI 和指令辅助头 | 固定[来源和版本](../../third_party/wiicompiled/README.md)，游戏地址和设备适配放在 `runtime/` |
| `runtime/` | 游戏接入、内存映射、系统服务和主机设备 | 提供六个 FIFO 导出、内存回调和中断，调用 `gx` 公开接口 |
| `gx/` | GX 命令、顶点布局、图像格式和 D3D11 | 独立构建，通过回调访问游戏内存，不依赖 `runtime` 或 WiiCompiled |
| `docs/` | 架构、选型、编译、测试和计划 | 实现与测试程序放在对应模块 |

## 修改时要保持的行为

- **传输有序。** `runtime` 按大端序写入，每次交付 32 字节。`gx` 保留跨块命令，按执行顺序展开显示列表。列表里的顶点格式更新会影响后续绘制。
- **记录时复制数据。** 命令中的字节只在回调期间有效。回放索引和纹理还需保存读取时的内存内容。
- **失败后从已知状态重放。** 渲染器对未支持的状态报错。流失败后重建处理器，避免重复执行已经提交的命令。

参见[技术选型](stack.md)和[代码入口](../development/README.md#代码入口)。
