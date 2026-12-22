# 双构建与访存基线

基线 `d64a8a2`，实现 `07759b2`。旧[原型](05-fastmem.md)在同一程序内切换后端，Checked 也要判断映射状态。现由[预设](../build/README.md#独立访存构建)在编译期选择。两版保留 `WIICOMPILED_CHECKED_HOST=1` 以使用 KEY 的分发、设备异常和回退入口，独立目标另定义 `WIICOMPILED_FASTMEM=1`。先验证隔离，映射接入前不计 Fastmem 性能。

2026-12-22 在 Windows x64 上分别执行 `verify` 与 `verify-fastmem` 工作流，各通过 33 项测试。两份合成 `base_common` 分片 SHA-256 均为 `7080fef984f261e2ac95b06e54ac54ffc44a921daec62c43a21e54b60ef33bf3`。Checked 的 `runtime_cpu_test.exe` 为 1,918,464 字节，`game` 构建的 `key_recomp.exe` 为 119,221,248 字节，32,709 个函数。用 `llvm-nm -C` 检查 Checked 的 `libruntime.a`，无固定映射或向量异常处理器引用。

用 LLVM-MinGW Clang 23，沿用[标量汇编检查](04-displaced-stores.md)的 Release 选项和动态参数。以下是 `-S` 输出的关键指令，省略符号修饰和寄存器分配。四个独立函数的命中路径均无调用或栈溢出存取。

| 入口 | Checked 命中路径 | 未命中 |
| --- | --- | --- |
| `FlatRead32D<12>` | `addl $12`，右移 20 位查可读偏移，`movl -1(base,bias)`，`bswapl` | `Read32Slow` |
| `FlatWriteRam32D<12>` | `addl $12`，页内偏移与 1048572 比较，查可写偏移，`bswapl` 后写入 | `WriteGuestScalarOutlined` |
| `WriteStack32` | 查完整页偏移，`bswapl` 后写入 | `WriteStackScalarOutlined` |
| `ReadStack32` | 同普通读取，无位移 | `Read32Slow` |
