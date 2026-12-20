// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/gx_fifo.h"
#include <bit>
#include "guest_abi/gx_fifo.h"

// Both translated constant-address stores and the checked memory slow paths
// use these exports. Link exactly one provider of these symbols.
extern "C" void GX_HLE_FIFO_WriteBurst(const uint8_t* data, uint32_t length) {
    key::runtime::GraphicsFifo().Gather({data, length});
}
extern "C" void GX_HLE_FIFO_Write8(uint8_t value) {
    const uint8_t bytes[]{value};
    key::runtime::GraphicsFifo().GatherScalar(bytes);
}
extern "C" void GX_HLE_FIFO_Write16(uint16_t value) {
    const uint8_t bytes[]{uint8_t(value >> 8), uint8_t(value)};
    key::runtime::GraphicsFifo().GatherScalar(bytes);
}
extern "C" void GX_HLE_FIFO_Write32(uint32_t value) {
    const uint8_t bytes[]{uint8_t(value >> 24), uint8_t(value >> 16), uint8_t(value >> 8), uint8_t(value)};
    key::runtime::GraphicsFifo().GatherScalar(bytes);
}
extern "C" void GX_HLE_FIFO_WriteCommand(uint8_t command, uint32_t first, uint32_t second) {
    GX_HLE_FIFO_Write8(command);
    GX_HLE_FIFO_Write32(first);
    GX_HLE_FIFO_Write32(second);
}
extern "C" void GX_HLE_FIFO_WriteFloat(float value) {
    GX_HLE_FIFO_Write32(std::bit_cast<uint32_t>(value));
}
