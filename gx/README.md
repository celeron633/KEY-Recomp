# gx

Windows x64 的 GX 命令处理与 Direct3D 11 渲染库。独立构建入口为 CMakeLists.txt。

公开接口见 [include/gx](include/gx)，命名空间为 `key::gx`。实现分为 [FIFO](src/fifo/)、[绘制与复制](src/display/) 和 [DX11](src/dx11/)，职责见[源码分层](../docs/architecture/README.md#gx-源码分层)。参见[单独验证 gx](../docs/build/cmake.md#单独验证-gx)和[测试](../docs/testing/README.md)。
