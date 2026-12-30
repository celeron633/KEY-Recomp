// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>

// RK5E01 USA Rev 0 only. See docs/architecture/rk5e01.md.
// Guest addresses are checked against the local DOL and SDK symbol map.
namespace key::runtime::rk5e01 {
inline constexpr uint64_t DiscCapacity = 0x118240000ull;
inline constexpr uint32_t SortedModel = 0x800217B8;
inline constexpr uint32_t WoolViewBounds = 0x80021810;
inline constexpr uint32_t RenderObjectVisible = 0x80647C40;
inline constexpr uint32_t SortedMesh = 0x8002F130;
inline constexpr uint32_t ModelG3dProc = 0x807709A0;
inline constexpr uint32_t CustomG3dProc = 0x8065D3A0;
inline constexpr uint32_t GetScreenBounds = 0x800548AC;
inline constexpr uint32_t ViewExtents = 0x80054880;
inline constexpr uint32_t DemoCamera = 0x802BB0B4;
inline constexpr uint32_t AlarmCallback = 0x80662EE0;
inline constexpr uint32_t SetCurrentContext = 0x80664360;
inline constexpr uint32_t SaveContext = 0x806643D0;
inline constexpr uint32_t LoadContext = 0x80664450;
inline constexpr uint32_t ClearContext = 0x806645A0;
inline constexpr uint32_t RestoreInterrupts = 0x806681C0;
inline constexpr uint32_t DispatchInterrupt = 0x80668650;
inline constexpr uint32_t SelectThread = 0x8066B220;
inline constexpr uint32_t ExitThread = 0x8066B720;
inline constexpr uint32_t DspBootTask = 0x80684770;
inline constexpr uint32_t GXLoadPosMtxImm = 0x8068BD70;
inline constexpr uint32_t IosTransport = 0x806A8FA0;
inline constexpr uint32_t IosFree = 0x806AA7B0;
inline constexpr uint32_t WPADInit = 0x806B4360;
inline constexpr uint32_t WPADGetStatus = 0x806B4410;
inline constexpr uint32_t WPADGetAccGravityUnit = 0x806B5520;
inline constexpr uint32_t WPADDisconnect = 0x806B5630;
inline constexpr uint32_t WPADProbe = 0x806B56F0;
inline constexpr uint32_t WPADSetSamplingCallback = 0x806B5780;
inline constexpr uint32_t WPADSetConnectCallback = 0x806B5810;
inline constexpr uint32_t WPADSetExtensionCallback = 0x806B58A0;
inline constexpr uint32_t WPADGetDataFormat = 0x806B5900;
inline constexpr uint32_t WPADSetDataFormat = 0x806B5950;
inline constexpr uint32_t WPADGetInfoAsync = 0x806B5A70;
inline constexpr uint32_t WPADControlMotor = 0x806B5C90;
inline constexpr uint32_t WPADRead = 0x806B6080;
inline constexpr uint32_t WPADSetAutoSamplingBuf = 0x806B6120;
inline constexpr uint32_t WPADIsSpeakerEnabled = 0x806B64A0;
inline constexpr uint32_t WPADControlSpeaker = 0x806B64F0;
inline constexpr uint32_t WPADGetDpdSensitivity = 0x806B7F60;
inline constexpr uint32_t WPADIsDpdEnabled = 0x806B7FA0;
inline constexpr uint32_t WPADControlDpd = 0x806B8030;
inline constexpr uint32_t WPADiGetMplsStatus = 0x806B92E0;
inline constexpr uint32_t DspInitCode = 0x808B8E20;
inline constexpr uint32_t AxMicrocode = 0x808CA200;
inline constexpr uint32_t SwitchThreadCallback = 0x808E4590;
inline constexpr uint32_t IpcHeapId = 0x808E4734;
inline constexpr uint32_t AlarmQueue = 0x808E5EC0;
inline constexpr uint32_t SchedulerDisableCount = 0x808E5F38;
inline constexpr uint32_t RunQueueHint = 0x808E5F3C;
inline constexpr uint32_t RunQueueBits = 0x808E5F40;
inline constexpr uint32_t RunQueue = 0x808FE410;
inline constexpr uint32_t IdleContext = 0x808FE510;
}
