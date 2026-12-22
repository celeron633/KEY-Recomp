# 固定映射与标量访存

基线 `07759b2`，实现 `6710690`。旧[原型](05-fastmem.md)即使没有保护异常，MEM1 也有额外开销。本次让编译器直接生成带权限判断的访存，不使用内联汇编或异常接管。实现见[普通内存](../architecture/cpu.md#普通内存)。

## 汇编与体积

沿用[四个独立函数](06-memory-backends.md)和编译选项，Fastmem 增加 `-DWIICOMPILED_FASTMEM=1`。普通读取和栈恢复用 `testb $1`，普通数据写入和栈保存用 `testb $2`。命中后各装载一次 `movabsq $0x100000000000`，直接用基址加零扩展地址。D 型位移的 `addl` 在查表前，写入省去页内偏移比较。四个样本均无模式分支、无寄存器溢出到栈，只有未命中时跳到原回退函数。独立函数无法验证大型分片内的基址复用。

同一次翻译产生 32,709 个函数。Checked 和 Fastmem 的 `key_recomp.exe` 分别为 119,221,248 与 107,250,176 字节。该数值包含静态库和资源。

## 合成 MEM1

2026-12-22，Windows x64，Ryzen 5 9600X，LLVM-MinGW Clang 23 Release。从仓库根目录完成两版[验证构建](../build/README.md#独立访存构建)后运行。

```powershell
cmake --build --preset release --target runtime_mem1_bench
cmake --build --preset release-fastmem --target runtime_mem1_bench
foreach ($round in 1..5) {
    foreach ($dir in 'llvm','llvm-fastmem','llvm-fastmem','llvm') {
        & "./build/$dir/runtime_mem1_bench.exe"
    }
}
```

[测试程序](../../runtime/tests/mem1_bench.cpp)以 73 个字为步长循环访问缓存 MEM1 中的 4096 个字，预热后用 `QueryThreadCycleTime` 计量 8,388,608 次 `FlatRead32D<12>`、加一和 `FlatWriteRam32D<12>`，最后核对全部结果。没有挂起写回、MMIO 或页边界回退。

[原始结果](data/fastmem/mem1-scalar.csv)每版十轮。Checked 线程周期中位数为 15,076,810.5，Fastmem 为 12,600,668，减少 16.4%。工作集仅 16 KiB，不能据此推断游戏线程或整帧加速，也不能与旧原型的游戏采样直接比较。

## 关卡与正确性

两版各通过 33 项合成测试，含 WARP 确定性回放。使用相同的 RK5E01 Rev 0 解包数据和 1 号档副本，硬件 DX11 离屏运行 `--stage 22 --frames 1050 --sync-copies`。均完成 1,050 次 XFB 复制，确认 `StageInfo 22/122/1`。Checked 与 Fastmem 分别在第 535 和 527 帧进入阶段 5。两次加载时序和负载有差异，帧号仅作进入关卡的证据。尚未做静止和游动的游戏线程交叉复测，继续默认使用 Checked。
