// SPDX-License-Identifier: GPL-3.0-only
#include "guest_abi/guest_abi.h"
#include "runtime/cpu.h"
#include "runtime/gx_fifo.h"
#include <bit>
#include <chrono>
#include <format>
#include <map>
#include <stdexcept>
#include <vector>

// These entry points implement the global WiiCompiled ABI. Registration is
// single-threaded at startup. Published entries must outlive the inline caches.
static_assert(sizeof(CpuContext) == 464 && offsetof(CpuContext, fpr) == 152);
namespace {
const StaticIndirectDispatchTable* generated = nullptr;

uint64_t SteadyNanoseconds() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}

// Machine registers survive guest context switches. Keep the ABI v6 layout intact.
struct CpuHardware {
    key::runtime::CpuClock clock = SteadyNanoseconds;
    uint64_t origin = clock();
    uint32_t pm[7]{};
    uint32_t spr1011 = 0;
    uint32_t l2cr = 0;
    uint32_t decDeadline = 0;
};
thread_local CpuHardware hardware;

auto& Functions() {
    static std::map<uint32_t, TranslatedFunctionInfo> functions;
    return functions;
}

uint32_t& SpecialRegister(CpuContext& cpu, uint32_t spr) {
    if (spr >= 912 && spr <= 919) return cpu.gqr[spr - 912];
    switch (spr) {
    case 1: return cpu.xer;
    case 8: return cpu.lr;
    case 9: return cpu.ctr;
    case 26: return cpu.srr0;
    case 27: return cpu.srr1;
    case 920: return cpu.hid2;
    case 952: case 953: case 954:
    case 956: case 957: case 958: return hardware.pm[spr - 952];
    case 1008: return cpu.hid0;
    case 1009: return cpu.hid1;
    case 1011: return hardware.spr1011;
    case 1017: return hardware.l2cr;
    default: throw std::runtime_error(std::format("Unsupported PPC SPR {}", spr));
    }
}
}

CpuContext& GetPersistentCpuContext() {
    static thread_local CpuContext cpu{};
    return cpu;
}

CpuContext& key::runtime::ActiveCpu() {
    if (auto* cpu = TryGetCpuContext()) return *cpu;
    throw std::logic_error("Register access outside a guest call");
}

void key::runtime::ResetCpu(CpuClock clock) {
    if (TryGetCpuContext()) throw std::logic_error("CPU reset during a guest call");
    hardware = CpuHardware{clock ? clock : SteadyNanoseconds};
    GetPersistentCpuContext() = {};
}

extern "C" uint64_t PPC_ReadTimeBase() {
    // 243 MHz bus / 4. Divide before multiplying to avoid overflowing at long uptimes.
    const auto ns = hardware.clock() - hardware.origin;
    return (ns / 4000) * 243 + (ns % 4000) * 243 / 4000;
}

extern "C" uint32_t PPC_Mftb() { return static_cast<uint32_t>(PPC_ReadTimeBase()); }
extern "C" uint32_t PPC_Mftbu() { return static_cast<uint32_t>(PPC_ReadTimeBase() >> 32); }

void TranslatedFunctionRegistry::Register(TranslatedFunctionInfo info) {
    if (IsLookupPublished()) throw std::logic_error("Guest registry already finalized");
    if (!info.address || (info.address & 3) || !info.rawCpuInvoker ||
        (info.kind != FunctionKind::BaseTranslated && info.kind != FunctionKind::Native))
        throw std::invalid_argument("Expected an aligned guest function");
    if (!Functions().emplace(info.address, info).second)
        throw std::invalid_argument(std::format("Duplicate guest target 0x{:08X}", info.address));
}

void RegisterBulkTranslatedFunctions(const BulkTranslatedFunctionRecord* records, size_t count) {
    if (!records && count) throw std::invalid_argument("Missing guest function records");
    for (size_t i = 0; i < count; ++i) {
        const auto& r = records[i];
        TranslatedFunctionRegistry::Register({
            .address = r.address, .name = r.name, .moduleId = r.moduleId, .priority = r.priority,
            .nonvolatileFprWriteMask = r.preservesNonvolatileFprs ? 0u : r.nonvolatileFprWriteMask,
            .entryPoint = r.body ? reinterpret_cast<void*>(r.body) : reinterpret_cast<void*>(r.entry),
            .rawCpuInvoker = r.entry,
            .mustRemainDynamicallyDispatchable = r.mustRemainDynamicallyDispatchable,
            .kind = r.kind
        });
    }
}

void RegisterStaticIndirectDispatchTable(const StaticIndirectDispatchTable* table) {
    if (TranslatedFunctionRegistry::IsLookupPublished() || generated)
        throw std::logic_error("Guest dispatch table already set");
    if (!table || !table->segments || !table->entries || !table->entryCount)
        throw std::invalid_argument("Missing guest dispatch table data");
    generated = table;
}

void TranslatedFunctionRegistry::BuildRawDispatchTableLocked() {
    // The translator emits both tables, in no guaranteed initialization order.
    // Check their agreement before publishing any raw function pointers.
    if (!generated) return;
    if (generated->entryCount > Functions().size() || generated->entryCount > (1u << 30))
        throw std::invalid_argument("Invalid guest dispatch table size");
    const auto capacity = std::bit_ceil(uint32_t(2 * generated->entryCount));
    static std::vector<RawDispatchHashSlot> slots;
    static RawDispatchHashTable table;
    slots.assign(capacity, {});
    table = {slots.data(), capacity - 1, uint32_t(32 - std::countr_zero(capacity))};
    uint32_t previous = 0;
    for (size_t i = 0; i < generated->entryCount; ++i) {
        const auto& entry = generated->entries[i];
        const auto* info = FindByAddressPtrSlow(entry.address);
        if (entry.address <= previous || FindStaticIndirectDispatchEntry(generated, entry.address) != &entry ||
            !info || info->kind != FunctionKind::BaseTranslated || info->rawCpuInvoker != entry.entry ||
            entry.preserveNonvolatileGprs ||
            (entry.body && reinterpret_cast<void*>(entry.body) != info->entryPoint) ||
            NonvolatileFprGuardMaskFor(info) != entry.nonvolatileFprWriteMask)
            throw std::invalid_argument(std::format("Stale guest dispatch entry 0x{:08X}", entry.address));
        previous = entry.address;
        auto slot = RawDispatchHashIndex(table, entry.address);
        while (slots[slot].record) slot = (slot + 1) & table.mask;
        slots[slot] = {entry.address, &entry};
    }
    rawDispatchTable_.store(&table, std::memory_order_release);
}

void TranslatedFunctionRegistry::Finalize() {
    if (IsLookupPublished()) return;
    BuildRawDispatchTableLocked();
    lookupPublished_.store(true, std::memory_order_release);
}

const TranslatedFunctionInfo* TranslatedFunctionRegistry::FindByAddressPtrSlow(uint32_t address) {
    const auto& functions = Functions();
    const auto it = functions.find(address);
    return it == functions.end() ? nullptr : &it->second;
}

[[noreturn]] void ReportMissingCpuTarget(uint32_t address, CpuContext*) {
    throw std::runtime_error(std::format("Unregistered guest target 0x{:08X} from 0x{:08X}",
                                         address, RecompMod::g_currentTranslatedExecutionAddress));
}

[[noreturn]] void ReportMissingIndirectJumpTarget(uint32_t address, CpuContext* cpu) {
    ReportMissingCpuTarget(address, cpu);
}

extern "C" uint32_t PPC_ReadSpr(uint32_t spr) {
    if (spr == 921) return key::runtime::GraphicsFifo().WritePipeAddress();
    auto& cpu = key::runtime::ActiveCpu();
    if (spr == 268) return PPC_Mftb();
    if (spr == 269) return PPC_Mftbu();
    if (spr == 22) return hardware.decDeadline - PPC_Mftb();
    return SpecialRegister(cpu, spr);
}

extern "C" void PPC_WriteSpr(uint32_t spr, uint32_t value) {
    if (spr == 921) return key::runtime::GraphicsFifo().SetWritePipeAddress(value);
    auto& cpu = key::runtime::ActiveCpu();
    if (spr == 22) {
        hardware.decDeadline = PPC_Mftb() + value;
        return;
    }
    // Guest cache invalidation completes synchronously. L2IP always reads idle.
    if (spr == 1017) value &= ~1u;
    SpecialRegister(cpu, spr) = value;
}
