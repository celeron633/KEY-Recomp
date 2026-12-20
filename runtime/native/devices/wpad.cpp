// SPDX-License-Identifier: GPL-3.0-only
// RK5E01 WPAD boundaries. Keep the full guest context for synchronous callbacks.
#include "native.h"
#include "runtime/rk5e01.h"
#include "runtime/devices/wpad.h"

extern "C" void KirbyWPADInit(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADInit);
}
static_assert(key::runtime::rk5e01::WPADInit == 0x806B4360u);
PPC_NATIVE_OVERRIDE_VOID(806B4360, KirbyWPADInit, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADControlDpd(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADControlDpd);
}
static_assert(key::runtime::rk5e01::WPADControlDpd == 0x806B8030u);
PPC_NATIVE_OVERRIDE_VOID(806B8030, KirbyWPADControlDpd, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADIsDpdEnabled(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADIsDpdEnabled);
}
static_assert(key::runtime::rk5e01::WPADIsDpdEnabled == 0x806B7FA0u);
PPC_NATIVE_OVERRIDE_VOID(806B7FA0, KirbyWPADIsDpdEnabled, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADGetInfoAsync(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADGetInfoAsync);
}
static_assert(key::runtime::rk5e01::WPADGetInfoAsync == 0x806B5A70u);
PPC_NATIVE_OVERRIDE_VOID(806B5A70, KirbyWPADGetInfoAsync, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADGetStatus(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADGetStatus);
}
static_assert(key::runtime::rk5e01::WPADGetStatus == 0x806B4410u);
PPC_NATIVE_OVERRIDE_VOID(806B4410, KirbyWPADGetStatus, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADProbe(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADProbe);
}
static_assert(key::runtime::rk5e01::WPADProbe == 0x806B56F0u);
PPC_NATIVE_OVERRIDE_VOID(806B56F0, KirbyWPADProbe, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADRead(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADRead);
}
static_assert(key::runtime::rk5e01::WPADRead == 0x806B6080u);
PPC_NATIVE_OVERRIDE_VOID(806B6080, KirbyWPADRead, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADSetSamplingCallback(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADSetSamplingCallback);
}
static_assert(key::runtime::rk5e01::WPADSetSamplingCallback == 0x806B5780u);
PPC_NATIVE_OVERRIDE_VOID(806B5780, KirbyWPADSetSamplingCallback, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADSetConnectCallback(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADSetConnectCallback);
}
static_assert(key::runtime::rk5e01::WPADSetConnectCallback == 0x806B5810u);
PPC_NATIVE_OVERRIDE_VOID(806B5810, KirbyWPADSetConnectCallback, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADSetExtensionCallback(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADSetExtensionCallback);
}
static_assert(key::runtime::rk5e01::WPADSetExtensionCallback == 0x806B58A0u);
PPC_NATIVE_OVERRIDE_VOID(806B58A0, KirbyWPADSetExtensionCallback, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADGetDataFormat(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADGetDataFormat);
}
static_assert(key::runtime::rk5e01::WPADGetDataFormat == 0x806B5900u);
PPC_NATIVE_OVERRIDE_VOID(806B5900, KirbyWPADGetDataFormat, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADSetDataFormat(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADSetDataFormat);
}
static_assert(key::runtime::rk5e01::WPADSetDataFormat == 0x806B5950u);
PPC_NATIVE_OVERRIDE_VOID(806B5950, KirbyWPADSetDataFormat, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADSetAutoSamplingBuf(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADSetAutoSamplingBuf);
}
static_assert(key::runtime::rk5e01::WPADSetAutoSamplingBuf == 0x806B6120u);
PPC_NATIVE_OVERRIDE_VOID(806B6120, KirbyWPADSetAutoSamplingBuf, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADGetAccGravityUnit(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADGetAccGravityUnit);
}
static_assert(key::runtime::rk5e01::WPADGetAccGravityUnit == 0x806B5520u);
PPC_NATIVE_OVERRIDE_VOID(806B5520, KirbyWPADGetAccGravityUnit, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADControlMotor(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADControlMotor);
}
static_assert(key::runtime::rk5e01::WPADControlMotor == 0x806B5C90u);
PPC_NATIVE_OVERRIDE_VOID(806B5C90, KirbyWPADControlMotor, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADIsSpeakerEnabled(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADIsSpeakerEnabled);
}
static_assert(key::runtime::rk5e01::WPADIsSpeakerEnabled == 0x806B64A0u);
PPC_NATIVE_OVERRIDE_VOID(806B64A0, KirbyWPADIsSpeakerEnabled, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADControlSpeaker(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADControlSpeaker);
}
static_assert(key::runtime::rk5e01::WPADControlSpeaker == 0x806B64F0u);
PPC_NATIVE_OVERRIDE_VOID(806B64F0, KirbyWPADControlSpeaker, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADGetDpdSensitivity(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADGetDpdSensitivity);
}
static_assert(key::runtime::rk5e01::WPADGetDpdSensitivity == 0x806B7F60u);
PPC_NATIVE_OVERRIDE_VOID(806B7F60, KirbyWPADGetDpdSensitivity, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADiGetMplsStatus(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADiGetMplsStatus);
}
static_assert(key::runtime::rk5e01::WPADiGetMplsStatus == 0x806B92E0u);
PPC_NATIVE_OVERRIDE_VOID(806B92E0, KirbyWPADiGetMplsStatus, (CpuContext* cpu), (cpu));

extern "C" void KirbyWPADDisconnect(CpuContext* cpu) {
    key::runtime::WpadCall(cpu, key::runtime::rk5e01::WPADDisconnect);
}
static_assert(key::runtime::rk5e01::WPADDisconnect == 0x806B5630u);
PPC_NATIVE_OVERRIDE_VOID(806B5630, KirbyWPADDisconnect, (CpuContext* cpu), (cpu));
