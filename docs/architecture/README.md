# 架构

目标是让 RK5E01 在 Windows x64 原生运行。WiiCompiled 在构建时把 PowerPC 游戏代码翻译成 C++。下图展示目标架构。

```text
                 KEY 重编译游戏代码
                          │
                   WiiCompiled Runtime
             CPU 上下文、访存、函数分发
                          │
                     KEYRuntime
        ┌───────────┬─────┴─────┬───────────┐
    系统服务   窗口与输入     音频        KEYGX
        │           │           │           │
      Win32       SDL3      AX + SDL3     D3D11
        └───────────┴─────┬─────┴───────────┘
                     Windows x64
```

## 当前跑通的路径

```text
合成测试 → GX_HLE_FIFO_Write* → GxFifo::Gather / Drain
        → CommandProcessor::Feed → GxStream::Feed
        → CommandProcessor::Dispatch → D3D11Renderer::Submit
        → ReadRgba8 → 逐像素对比
```

测试程序负责接线。构建只引用 WiiCompiled 的 FIFO 声明，尚未链接完整 CPU 运行时或游戏代码。DX11 目前支持裁剪空间 XY/F32 和直接 RGBA8 三角形。XFB 布局与颜色转换已单测，尚未连通 GPU 帧缓冲复制和 VI 显示。

## 仓库边界

| 仓库 | 负责 | 边界 |
| --- | --- | --- |
| WiiCompiled | 翻译器、通用 CPU 运行时与 ABI | 游戏地址和设备适配放在 KEYRuntime |
| KEYRuntime | 总构建、游戏接入、内存映射、系统服务和主机设备 | 提供六个 FIFO 导出、内存回调和中断，调用 KEYGX 公开接口 |
| KEYGX | GX 命令、顶点布局、图像格式和 D3D11 | 独立构建，通过回调访问游戏内存，无需依赖另外两个代码仓库 |
| KEYDoc | 架构、选型、编译、测试和计划 | 实现与测试程序放回各自代码仓库 |

## 修改时要保持的行为

- **传输有序。** KEYRuntime 按大端序写入，每次交付 32 字节。KEYGX 保留跨块命令，按执行顺序展开显示列表。列表里的顶点格式更新会影响后续绘制。
- **记录时复制数据。** 命令中的字节只在回调期间有效。回放索引和纹理还需保存读取时的内存内容。
- **失败后从已知状态重放。** 渲染器对未支持的状态报错。流失败后重建处理器，避免重复执行已经提交的命令。

参见[技术选型](stack.md)和[代码入口](../handoff/README.md)。
