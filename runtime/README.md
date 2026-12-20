# runtime

Windows x64 运行时。接入 [WiiCompiled CPU 分发、访存和 MMIO](../docs/architecture/cpu.md)，将 FIFO 写入送到 [gx](../gx/README.md)，支持采集和独立回放。[游戏目标](game/main.cpp)使用键盘模拟一个 Wii Remote，已通过选档和开场转场，进入 Patch Castle。

公开接口见 [include/runtime](include/runtime)，命名空间为 `key::runtime`。从仓库根目录运行 `cmake --workflow --preset verify`，参见[构建说明](../docs/build/README.md)。
