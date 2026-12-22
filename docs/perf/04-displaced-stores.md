# D 型写入内联

基线 `d50bff8`。在检查模式下，八种常规 D 型写入的条件恒为真，每次都调用 `ColdWrite`。现在先用 32 位运算求有效地址，直接复用对应标量入口。保留浮点转换、跨页处理及设备分流。上游直接映射模式继续单独处理可能命中 MMIO 的基址。

用 LLVM-MinGW Clang 23 以游戏的 Release 选项编译一个调用 `MemoryInline::FlatWrite32D<12>(base, value)` 的独立函数，两个参数均来自调用方。对照 `-O3 -DNDEBUG -std=gnu++20 -mssse3 -msse4.1 -fno-fast-math -ffp-contract=off -DWIICOMPILED_CHECKED_HOST=1 -S` 的输出。原先加上位移后无条件调用 `ColdWrite`。改后在函数内检查跨页和写偏移，命中时直接字节交换并写入，未命中才跳转至 `WriteGuestScalarOutlined`。

根目录执行 `cmake --workflow --preset verify`，33 项通过。见 [runtime.cpu 覆盖范围](../testing/README.md)。内联可能增加代码体积，尚未测量游戏帧率。
