# 技术选型

范围限定为 Windows x64 和 RK5E01。优先实现游戏实际使用的 GX 行为，保留 FIFO 作为正确性对照。

## 已采用

| 环节 | 选择 | 原因 |
| --- | --- | --- |
| 主机构建 | C++20、LLVM-MinGW、Ninja、CMake、CTest | 沿用 WiiCompiled 的 Windows x64 编译器和调用约定，使用一个验证预设 |
| 翻译与 ABI | [WiiCompiled 源码子集](../../third_party/wiicompiled/README.md)、.NET 8 SDK | 配置时翻译合成指令，验证生成的注册表、直接与间接调用、访存和 GX 设备接线。[RK5E01 本地产物](rk5e01.md)已进入 Patch Castle |
| 渲染 | `gx`、Direct3D 11、功能级别 11_0 | GX 的顶点布局、混合、深度和纹理可映射到 D3D11 状态。当前支持启动所需的有限状态，使用即时上下文顺序提交 |
| 着色器 | HLSL Shader Model 5.0、D3DCompile | 直接编译顶点和像素着色器。支持多级 TEV 插值、加减、偏移和缩放，见 [GX 实现进度](../roadmap/gx.md) |
| 验证 | WARP 软件设备和硬件显卡 | 自动测试用 WARP，显卡另跑同一组像素回读与回放检查 |
| 输入 | Win32 键鼠、SDL3 手柄 | 合并按键和[倾斜与指针](rk5e01.md#横握手柄与指针)，共用 WPAD 采样环和回调 |
| 系统与调度 | Win32、Windows Fiber | 在同一主机线程切换 SDK 线程栈，保存 CPU、浮点和中断状态 |
| 画面显示 | Win32 窗口、DXGI 交换链 | 在显示复制时呈现，VI 负责计时和中断 |
| 音频 | [AX 混音、XAudio2 2.9](rk5e01.md#ax-混音与播放) | Windows 10 已提供播放后端。LLVM-MinGW 自带导入库，游戏无需额外部署 SDL3 |
| 游戏界面 | Dear ImGui、DX11 后端、nlohmann/json | [设置菜单](../../runtime/game/osd/)复用 Win32 消息和 SDL3 采样，设置保存在本地 JSON 文件。[HUD](../../runtime/game/hud/)独立统计和绘制帧率 |

## 依赖约束

KEY 构建直接使用 D3D11。Aurora 仅供行为对照，主构建不引入 WebGPU、Dawn 或 Vulkan。`wiicompiled_abi` 提供 guest 头文件及编译选项，`runtime/src/gx_bridge.cpp` 是 `GX_HLE_FIFO_Write*` 的唯一实现。

[SDL3](../../runtime/game/input/CMakeLists.txt) 固定版本和源码摘要，静态链接到游戏和可选虚拟手柄测试。窗口、音频、图形仍由 Win32、XAudio2、DX11 负责。[Dear ImGui](../../runtime/game/ui/CMakeLists.txt) 和 [nlohmann/json](../../runtime/game/osd/CMakeLists.txt) 同样固定版本和源码摘要，仅构建游戏或可选输入与界面测试时下载。
