# runtime

Windows x64 运行时。接入 [WiiCompiled CPU 分发、访存和 MMIO](../docs/architecture/cpu.md)，将 FIFO 写入送到 [gx](../gx/README.md)，支持采集和独立回放。[游戏目标](game/main.cpp)将键鼠和 SDL3 手柄合并为一只 [Wii Remote](../docs/architecture/rk5e01.md#横握手柄与指针)，已用键盘通过选档和开场转场，进入 Patch Castle。

公开接口见 [include/runtime](include/runtime)，命名空间为 `key::runtime`。从仓库根目录运行 `cmake --workflow --preset verify`，参见[构建说明](../docs/build/cmake.md#一键验证)。
