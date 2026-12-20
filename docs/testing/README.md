# 测试

先运行[一键构建](../build/README.md)。自动测试使用合成数据，五项均应通过。

| CTest | 检查内容 |
| --- | --- |
| KEYRuntime.fifo | 六个写入接口、大端序、环形队列、PE 中断 |
| KEYGX.gx_stream | 分片、嵌套列表、边界和失败处理 |
| KEYGX.command_processor | 顶点布局、格式切换、命令统计 |
| KEYGX.xfb | 复制尺寸、分块布局和 YUYV 转换 |
| KEYRuntime.dx11_warp | 软件渲染、像素回读与回放一致性 |

在 KEYRuntime 目录单独验证硬件显卡。

```powershell
.\build\Release\keyruntime_dx11_test.exe --hardware
```

两次 32 字节传输引用一个显示列表，绘制橙色三角形。检查中心和背景颜色，逐字节回放后比对全部 65 × 63 像素。这里只回放已展开的直接顶点命令，不包含纹理和索引数组快照。
