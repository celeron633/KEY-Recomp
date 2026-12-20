# 架构

| 仓库 | 职责 |
| --- | --- |
| WiiCompiled | PowerPC 翻译器和通用运行时。当前构建只引用独立 FIFO ABI 头 |
| KEYRuntime | 总构建、FIFO 导出、内存环形队列、CP/PI 寄存器和 PE 中断 |
| KEYGX | 命令拆包、Display List、顶点布局、图像格式和 D3D11 渲染 |
| KEYDoc | 架构、编译、测试和计划 |

```text
GX_HLE_FIFO_Write* → KEYRuntime::GxFifo → 32 字节数据块
  → KEYGX::GxStream → CommandProcessor → D3D11Renderer
```

KEYRuntime 提供访存回调。KEYGX 在解析过程中按顺序更新顶点描述和格式，支持跨块命令。当前 DX11 路径只绘制裁剪空间 XY/F32、RGBA8 的直接三角形。

窗口与输入（SDL3）、音频（AX + SDL3）、线程（Windows Fiber）、菜单（ImGui DX11）后续归入 KEYRuntime。第三方库按依赖管理。
