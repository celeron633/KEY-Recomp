# KEY-Recomp

**English** | [简体中文](README.zh-CN.md)

KEY-Recomp is a native Windows x64 recompilation of *Kirby’s Epic Yarn* (US, RK5E01). It reads graphics commands from the Wii’s GPU FIFO and renders the game with Direct3D 11.

**Our priority is improving GX rendering performance on Windows x64.** Focusing on one platform lets us tune the Direct3D 11 renderer and makes it easier to integrate new upscaling technologies. The renderer already supports [AMD FSR 1 upscaling and sharpening](docs/testing/README.md#fsr-1-水下同帧对照). The Windows installer builds with [NVIDIA DLSS and DLAA support](docs/usage/settings.md#nvidia-dlss-与-dlaa). Select a mode in F10 → Graphics on supported hardware.

## Screenshots

<p align="center">
  <img src="docs/screenshots/title.png" width="49%" alt="Kirby’s Epic Yarn title menu with single-player mode selected">
  <img src="docs/screenshots/prince-dialogue.png" width="49%" alt="Kirby talking to Prince Fluff inside the castle">
  <br>
  <img src="docs/screenshots/patch-castle.png" width="49%" alt="A sign explaining how to jump and a red bead floating above the ground in Patch Castle">
  <img src="docs/screenshots/star-collected.png" width="49%" alt="Kirby after breaking blocks and collecting a star">
</p>

Keyboard testing covers selecting a save file, skipping the intro, entering the first stage (Patch Castle) from Quilty Square, and throwing upward to break blocks and collect a star.

The game plays [AX stereo audio](docs/architecture/rk5e01.md#ax-混音与播放) by default. Pass `--mute` to turn off sound. The keyboard, mouse, and an SDL3 gamepad can share one emulated Wii Remote held sideways. You can choose separate [input sources for tilt and pointing](docs/usage/controls.md#倾斜与指针). Gamepad support has passed tests with virtual devices. Physical controllers still need testing.

## Build and run

To use the [Windows installer](docs/installer/usage.md), open `KEY-Recomp-Setup.exe`, select your own legally dumped US RK5E01 Rev 0 disc image (`.wbfs`, `.iso`, or `.rvz`) and choose a writable NTFS folder. Setup downloads the tools and builds the game locally. Select the same folder for upgrades to keep your saves and settings.

On Windows x64, install Python 3.10 or later and run the [build script](docs/build/game.md#从光盘镜像构建) from the repository root. For the first build, replace the example path with the path to your own US RK5E01 Rev 0 disc image. The script extracts the image and sets up the toolchain automatically. The repository includes the [function map](prebuilt/README.md).

```powershell
python tools/build/build.py "D:\Games\Kirby.wbfs"
.\build\rk5\key_recomp.exe
```

If you already have the extracted files in `disc/DATA/`, omit the image path.

Use the arrow keys to navigate menus, Space to confirm, and Ctrl to go back. Enter maps to the Wii Remote’s + button. Press Insert, F10, or Back + Start on a gamepad to open [in-game settings](docs/usage/settings.md). See the [controls](docs/usage/controls.md) and [save locations](docs/usage/launch.md#存档与配置) for details. If the game crashes, check `captures/crashes/` for [diagnostic logs and screenshots](docs/testing/README.md#运行时错误报告).

### Verify the build

Verification requires a CPU with SSSE3 and SSE4.1 support. You can run it without game files or Git submodules. Follow the [toolchain guide](docs/build/cmake.md#工具链) to set up LLVM-MinGW, Ninja, CMake 3.25 or later, and the .NET 8 SDK. Then run the following command from the repository root.

```powershell
cmake --workflow --preset verify
```

This builds `libgx.a`, `libruntime.a`, and `gx_audit.exe` in `build/llvm/` and runs 33 tests with synthetic data.

## Project structure

The linked guides are in Simplified Chinese.

| Directory | Contents |
| --- | --- |
| [runtime](runtime/README.md) | Host services, memory and MMIO, FIFO transport, and sample replay |
| [gx](gx/README.md) | GX commands, vertex processing, image formats, and D3D11 rendering |
| [tools](tools/gx_audit/) | [GX coverage analysis](docs/testing/gx-audit.md) across the DOL executable, game assets, and runtime draw calls |
| [third_party/wiicompiled](third_party/wiicompiled/README.md) | Pinned version of the PowerPC translator and guest ABI |
| [docs](docs/README.md) | [Development guide](docs/development/README.md), [building](docs/build/README.md), [playing the game](docs/usage/README.md), [testing](docs/testing/README.md), and [roadmap](docs/roadmap/README.md) |

## Acknowledgments

Thanks to the authors and contributors of the following projects.

- [RivierGrullon/kirby-epic-yarn-recomp](https://github.com/RivierGrullon/kirby-epic-yarn-recomp) laid the groundwork for game startup, FIFO transport, device emulation, and input handling.
- [Swiftshine/key](https://github.com/swiftshine/key) provided RK5E01 symbols and code section information through its decompilation work. KEY-Recomp uses this data to generate the [function map](prebuilt/README.md) and check Wii SDK interfaces.
- [patchzyy/WiiCompiled](https://github.com/patchzyy/wiicompiled) provides the [PowerPC translator and shared ABI](third_party/wiicompiled/README.md).

See [LICENSE](LICENSE) for the project license. For sources and credits, see [gx/NOTICE](gx/NOTICE), [runtime/NOTICE](runtime/NOTICE), and [WiiCompiled’s third-party notices](third_party/wiicompiled/THIRD-PARTY-NOTICES.md).
