# gx

Windows x64 · C++20 · D3D11 · HLSL SM5。用 `key::gx` 命名空间，公开头放 `include/gx/`，库可独立构建。

- 从 FIFO 开始。按顺序处理分片和 Display List，访存经调用方回调。库不依赖 `runtime`、WiiCompiled 或 Aurora。
- 拆包、状态和 DX11 资源分层。新增命令用合成字节覆盖边界，未支持的绘制状态明确报错。
- SDK 快速路径和 FIFO 共用图形状态。先验证顺序、内存可见性与像素，再优化。
- 从仓库根目录运行 `cmake --workflow --preset verify`。只改本库也可单独运行 CMake 和 CTest。
