# 测试

先运行[一键构建](../build/README.md)。自动测试使用合成数据，七项均应通过。

| CTest | 检查内容 |
| --- | --- |
| runtime.cpu | 嵌套分发、寄存器和浮点环境恢复、RAM 别名、跨页边界、MMIO 宽度和写管道 |
| runtime.fifo | 六个写入接口、大端序、环形队列、PE 中断 |
| runtime.capture | 嵌套列表、同址多次读取、展开失败、错误差异与样本截断 |
| gx.stream | 分片、嵌套列表、边界和失败处理 |
| gx.command_processor | 顶点布局、格式切换、命令统计 |
| gx.xfb | 复制尺寸、分块布局和 YUYV 转换 |
| runtime.dx11_warp | 软件渲染、像素回读、清空内存后回放与 BP 失败定位 |

## CPU 与设备验证

`runtime.cpu` 使用合成函数和两张注册表。表项不一致必须阻止发布，未注册的目标和越界读写必须报错。MEM1 和 MEM2 各自的三个地址窗口共享字节。跨页读写、错误写入后原字节保持不变、PE 令牌应答和两种 FIFO 写入方式拼成同一块均须通过。

`runtime.dx11_warp` 通过直接调用配置寄存器、写显示列表并开始绘制，再通过间接调用补齐第二个数据块。回放前释放模拟内存。详细边界见[CPU 与访存](../architecture/cpu.md)。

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
