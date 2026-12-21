// SPDX-License-Identifier: GPL-3.0-only
#include "scan.h"
#include "runtime/gx_capture.h"
#include <charconv>
#include <format>
#include <istream>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace key::gx::audit {
namespace {
using Args = std::array<std::optional<uint32_t>,32>;

void CheckCall(const Sample& call, const std::string& name, const Args& r) {
    const auto unknown = [&] { call.Hit(Status::Dynamic,name); };
    if (name=="GXBegin") {
        if (r[3]) call.Primitive(*r[3]); else unknown();
    } else if (name=="GXSetNumTevStages") {
        if (r[3]) call.Stages(*r[3]); else unknown();
    } else if (name=="GXSetTevSwapMode") {
        if (r[4] && r[5]) call.Swap(*r[4],*r[5]); else unknown();
    } else if (name=="GXSetTevColorOp" || name=="GXSetTevAlphaOp") {
        if (r[4] && r[5]) call.Tev(*r[4],*r[5]); else unknown();
    } else if (name=="GXSetNumIndStages") {
        if (r[3]) call.Indirect(*r[3]); else unknown();
    } else if (name=="GXSetBlendMode") {
        if (r[3]) call.Blend(*r[3]); else unknown();
    } else if (name=="GXInitTexObj") {
        if (r[7]) call.Texture(*r[7]); else unknown();
    } else if (name=="GXSetTexCoordGen2") {
        if (!r[4] || !r[5]) unknown();
        else if (*r[4]>1 || *r[5]==2 || *r[5]==3 || *r[5]>11)
            call.Hit(Status::Missing,"特殊纹理坐标生成");
        else call.TexGen(0,*r[5]<2 ? *r[5] : *r[5]+1);
    }
}

uint32_t Target(uint32_t pc, uint32_t instruction) {
    const auto sign = instruction>>26==18 ? 0x2000000u : 0x8000u;
    const auto delta = ((instruction & (2*sign-4)) ^ sign) - sign;
    return (instruction & 2 ? 0 : pc) + delta;
}
}

void ScanDol(Report& report, Bytes dol, std::istream& symbols) {
    std::unordered_map<uint32_t,std::string> sdk;
    std::unordered_set<uint32_t> entries;
    std::string line;
    while (std::getline(symbols,line)) {
        if (line.empty()) continue;
        uint32_t address;
        if (line.size()<10 || line[8]!=' ' ||
            std::from_chars(line.data(),line.data()+8,address,16).ptr!=line.data()+8)
            throw std::runtime_error("Invalid DOL symbol line");
        entries.insert(address);
        if (line.substr(9,2)=="GX" && line.find("__",9)==std::string::npos)
            sdk.emplace(address,line.substr(9));
    }
    if (sdk.empty() || symbols.bad()) throw std::runtime_error("Missing GX symbols");
    if (dol.size()<256) throw std::runtime_error("Truncated DOL header");
    struct Section { uint32_t base; Bytes code; };
    std::vector<Section> sections;
    for (unsigned i=0; i<7; ++i) {
        const size_t offset=GxBig32(dol.data()+4*i), size=GxBig32(dol.data()+0x90+4*i);
        if (!size) continue;
        const auto base=GxBig32(dol.data()+0x48+4*i);
        if (offset<256 || offset+size>dol.size() || (size|base|offset)&3 || uint64_t(base)+size>0x100000000ull)
            throw std::runtime_error("Invalid DOL text section");
        const auto code = dol.subspan(offset,size);
        sections.push_back({base,code});
        for (unsigned k=0; k<size; k+=4) {
            const auto w = GxBig32(code.data()+k);
            if (w>>26==16 || w>>26==18) entries.insert(Target(base+k,w));
        }
    }
    if (sections.empty()) throw std::runtime_error("Missing DOL code");
    // Only propagate constants along straight-line code. Kill unknown writes
    // and never carry values across a branch target, call or function entry.
    for (auto [base,code] : sections) {
        Args r{};
        for (unsigned k=0; k<code.size(); k+=4) {
            const auto pc=base+k, w=GxBig32(code.data()+k), op=w>>26;
            if (entries.contains(pc)) r={};
            const auto t=w>>21&31, a=w>>16&31, b=w>>11&31;
            if (op==18 && (w&1)) {
                if (auto it=sdk.find(Target(pc,w)); it!=sdk.end()) {
                    ++report.totals["DOL 直调 · "+it->second];
                    CheckCall({report,Source::Dol,std::format("{} @ 0x{:08X}",it->second,pc)},it->second,r);
                }
            }
            if (op==14 || op==15) {
                const auto imm = uint32_t(int16_t(w)) << (op==15 ? 16 : 0);
                if (!a) r[t]=imm;
                else if (r[a]) r[t]=*r[a]+imm;
                else r[t].reset();
            } else if (op==24 && r[t]) r[a]=*r[t] | (w&0xFFFF);
            else if (op==31 && (w>>1&1023)==444 && t==b) r[a]=r[t]; // mr
            else if (op==32 || op==34 || op==40 || op==42) r[t].reset();
            else if (op!=36 && op!=38 && op!=44 && op!=48 && op!=50 && op!=52 && op!=54) r={};
        }
    }
}

void ScanCapture(Report& report, std::istream& input) {
    Fifo fifo(report);
    report.captureStop = runtime::InspectGxCapture(input,[&](auto packet,const auto& layout) {
        fifo.Submit(packet,layout);
        report.totals["回放展开命令字节"] += packet.size();
    });
}
}
