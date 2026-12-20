# KEYRuntime

Windows x64 总构建入口。维护 WiiCompiled ABI 接入、内存和 MMIO、CP/PI FIFO、PE 中断及游戏服务。

- 使用 KEYRuntime 命名空间。公开头放 include/KEYRuntime，导出符号保持 WiiCompiled 约定。
- 写管道按大端序聚集 32 字节。处理命令、顶点和 DX11 资源交给 KEYGX。跨仓库只引用公开头。
- 原生替换须核对 RK5E01 地址和调用约定，先做 FIFO 等价测试。不要把 SDK 调用频次和 FIFO 指令数混用。
- 运行 `cmake --workflow --preset verify`。更新相关的 ../KEYDoc 页面。
