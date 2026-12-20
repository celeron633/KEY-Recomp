# runtime

维护 WiiCompiled ABI 接入、内存和 MMIO、CP/PI FIFO、PE 中断及游戏服务。

- 使用 `key::runtime` 命名空间。公开头放 `include/runtime/`，导出符号保持 WiiCompiled 约定。
- 访存沿用 WiiCompiled 的检查路径。只有普通 RAM 可交给 FIFO 和显示列表解析器，未接入的设备访问要明确报错。见[CPU 与访存](../docs/architecture/cpu.md)。
- 写管道按大端序聚集 32 字节。处理命令、顶点和 DX11 资源交给 `gx`。跨模块只引用公开头。
- 原生替换须核对 RK5E01 地址和调用约定，先做 FIFO 等价测试。不要把 SDK 调用频次和 FIFO 指令数混用。
- 从仓库根目录运行 `cmake --workflow --preset verify`。更新相关的 `docs/` 页面。
