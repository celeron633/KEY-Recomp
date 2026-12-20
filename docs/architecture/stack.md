# 技术选型

范围限定为 Windows x64 和 RK5E01。优先实现游戏实际使用的 GX 行为，保留 FIFO 作为正确性对照。

## 已采用

| 环节 | 选择 | 原因 |
| --- | --- | --- |
| 主机构建 | C++20、LLVM-MinGW、Ninja、CMake、CTest | 沿用 WiiCompiled 的 Windows x64 编译器和调用约定，使用一个验证预设 |
| 翻译与 ABI | [WiiCompiled 源码子集](../../third_party/wiicompiled/README.md)、.NET 8 SDK | 配置时翻译合成指令，验证生成的注册表、直接与间接调用、访存和 GX 设备接线。[RK5E01 本地产物](rk5e01.md)已通过完整链接，运行待验证 |
| 渲染 | `gx`、Direct3D 11、功能级别 11_0 | GX 的顶点布局、混合、深度和纹理可映射到 D3D11 状态。当前用即时上下文顺序提交 |
| 着色器 | HLSL Shader Model 5.0、D3DCompile | 直接编译顶点和像素着色器。当前只有固定颜色传递，TEV 纹理合成待实现 |
| 验证 | WARP 软件设备和硬件显卡 | 自动测试用 WARP，显卡另跑同一组像素回读与回放检查 |

## 已选定，待接入

| 环节 | 选择 | 归属和目的 |
| --- | --- | --- |
| 系统与调度 | Win32、Windows Fiber | `runtime` 管理主机栈切换，保留游戏线程和中断语义 |
| 窗口与输入 | SDL3 | `runtime` 处理事件、键鼠、手柄和体感，生成游戏需要的 WPAD 报告 |
| 音频 | AX 混音、SDL3 输出 | `runtime` 维护音频 DMA 和中断节奏，将 PCM 交给主机播放 |
| 画面显示 | DXGI 交换链 | `gx` 负责呈现，`runtime` 提供窗口和 VI 显示时序 |
| 游戏内设置 | Dear ImGui、SDL3 与 DX11 后端 | `runtime` 管理设置与输入焦点，复用现有图形设备 |

## 依赖约束

KEY 构建直接使用 D3D11。Aurora 仅供行为对照，主构建不引入 WebGPU、Dawn 或 Vulkan。`wiicompiled_abi` 提供 guest 头文件及编译选项，`runtime/src/gx_bridge.cpp` 是 `GX_HLE_FIFO_Write*` 的唯一实现。

SDL3 和 Dear ImGui 计划作为第三方依赖管理。
