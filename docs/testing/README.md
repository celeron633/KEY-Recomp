# 测试

先运行[一键构建](../build/README.md)。自动测试使用合成数据，六项均应通过。

| CTest | 检查内容 |
| --- | --- |
| KEYRuntime.fifo | 六个写入接口、大端序、环形队列、PE 中断 |
| KEYRuntime.capture | 嵌套列表、同址多次读取、展开失败、错误差异与样本截断 |
| KEYGX.gx_stream | 分片、嵌套列表、边界和失败处理 |
| KEYGX.command_processor | 顶点布局、格式切换、命令统计 |
| KEYGX.xfb | 复制尺寸、分块布局和 YUYV 转换 |
| KEYRuntime.dx11_warp | 软件渲染、像素回读、清空内存后回放与 BP 失败定位 |

## 显卡验证

在 KEYRuntime 目录单独验证硬件显卡。

```powershell
.\build\Release\keyruntime_dx11_test.exe --hardware
```

两次 32 字节传输引用一个显示列表，绘制橙色三角形。测试先检查中心和背景颜色，再清空模拟内存、清屏、回放，比对全部 65 × 63 像素。第二组在绘制后加入 BP 写入，要求采集与回放在同一条命令报错，失败前的像素仍须一致。两组符合预期时程序返回 0。

## 保存和独立回放

在 KEYRuntime 目录运行。`--capture` 将两份合成样本写入已忽略的 `captures/`，再次运行会覆盖同名文件。默认使用 WARP。

```powershell
.\build\Release\keyruntime_dx11_test.exe --capture
.\build\Release\keyruntime_dx11_test.exe --replay .\captures\triangle.keyfifo
.\build\Release\keyruntime_dx11_test.exe --replay .\captures\bp.keyfifo
```

- `triangle.keyfifo` 应返回 0，报告展开后 87 字节、1 次绘制。
- `bp.keyfifo` 应返回 1，报告 `GX burst #2: command #24 opcode 0x61`。显示列表含 2 次 CP 写入和 20 条 NOP，第 23 条是绘制，第 24 条写 BP 寄存器 `0x52`。

独立回放按[样本格式](../architecture/README.md)检查命令和错误，像素对比由双组测试完成。目前快照仅覆盖显示列表，尚未接入纹理和索引数组。
