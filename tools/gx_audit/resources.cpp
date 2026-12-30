// SPDX-License-Identifier: GPL-3.0-only
#include "scan.h"
#include <algorithm>
#include <bit>
#include <format>
#include <stdexcept>

namespace key::gx::audit {
namespace {
struct View {
    Bytes data;
    View Slice(size_t pos, size_t size=std::dynamic_extent) const {
        if (pos>data.size() || (size!=std::dynamic_extent && size>data.size()-pos))
            throw std::runtime_error(std::format("Resource range at 0x{:X} exceeds 0x{:X}",pos,data.size()));
        return {data.subspan(pos,size)};
    }
    unsigned Byte(size_t pos) const { return Slice(pos,1).data[0]; }
    unsigned Half(size_t pos) const { return Byte(pos)<<8 | Byte(pos+1); }
    uint32_t Word(size_t pos) const { return GxBig32(Slice(pos,4).data.data()); }
    uint32_t Little(size_t pos) const {
        auto p=Slice(pos,4).data.data();
        return p[0] | p[1]<<8 | p[2]<<16 | uint32_t(p[3])<<24;
    }
    std::string Name(size_t pos) const {
        std::string name;
        for (auto c : Slice(pos).data) {
            if (!c || name.size()==128) break;
            name += c>=32 && c<127 && c!='`' && c!='|' ? char(c) : '_';
        }
        return name;
    }
};

// GFCP method 1. Each block has its own 256-symbol byte-pair dictionary.
// A run above 127 skips identity entries. Expand with a bounded stack.
std::vector<uint8_t> Unpack(View input) {
    if (input.Word(0)!=0x47464350 || input.Little(4)!=1 || input.Little(8)!=1)
        throw std::runtime_error("Unsupported GFCP encoding");
    const auto expected=input.Little(12);
    if (expected>64*1024*1024) throw std::runtime_error("GFCP output too large");
    const auto stream=input.Slice(20,input.Little(16));
    std::vector<uint8_t> result;
    result.reserve(expected);
    size_t pos=0;
    while (pos<stream.data.size()) {
        std::array<uint8_t,256> left{},right{},stack{};
        for (unsigned i=0; i<256; ++i) left[i]=i;
        for (unsigned i=0; i<256;) {
            unsigned count=stream.Byte(pos++);
            if (count>=128) {
                i+=count-127;
                if (i==256) break;
                count=0;
            }
            if (i+count>=256) throw std::runtime_error("Invalid BPE dictionary");
            for (unsigned k=0; k<=count; ++k,++i) {
                left[i]=stream.Byte(pos++);
                if (left[i]!=i) right[i]=stream.Byte(pos++);
            }
        }
        const auto length=stream.Half(pos);
        pos+=2;
        for (auto token : stream.Slice(pos,length).data) {
            size_t depth=0;
            for (;;) {
                while (left[token]!=token) {
                    if (depth==stack.size()) throw std::runtime_error("Cyclic BPE dictionary");
                    stack[depth++]=right[token];
                    token=left[token];
                }
                if (result.size()>=expected) throw std::runtime_error("Excess GFCP data");
                result.push_back(token);
                if (!depth) break;
                token=stack[--depth];
            }
        }
        pos+=length;
    }
    if (result.size()!=expected) throw std::runtime_error("Short GFCP data");
    return result;
}

void Layout(Report& report, View file, const std::string& path) {
    ++report.totals["BRLYT"];
    size_t pos=file.Half(12);
    for (unsigned block=0; block<file.Half(14); ++block) {
        const auto section=file.Slice(pos,file.Word(pos+4));
        pos+=section.data.size();
        if (section.Word(0)!=0x6D617431) continue; // mat1
        const unsigned count=section.Half(8);
        for (unsigned i=0; i<count; ++i) {
            const size_t start=section.Word(12+i*4);
            const size_t end=i+1<count ? section.Word(16+i*4) : section.data.size();
            const auto mat=section.Slice(start,end-start);
            Sample sample{report,Source::Resource,path+" / "+mat.Slice(0,20).Name(0)};
            ++report.totals["BRLYT 材质"];
            const auto flags=mat.Word(60), stages=flags>>18&31, ind=flags>>15&7;
            size_t offset=64+4*(flags&15)+20*(flags>>4&15);
            const auto gens=flags>>8&15;
            for (unsigned j=0; j<gens; ++j,offset+=4) {
                const auto type=mat.Byte(offset), src=mat.Byte(offset+1);
                if (type>1 || src==2 || src==3 || src>11)
                    sample.Hit(Status::Missing,"特殊纹理坐标生成");
                else sample.TexGen(0,src<2 ? src : src+1);
            }
            // Channel control, material color, swaps, indirect SRTs and stages.
            offset+=4*((flags>>25&1)+(flags>>27&1)+(flags>>12&1))+20*(flags>>13&3)+4*ind;
            sample.Indirect(ind);
            if (stages) sample.Stages(stages);
            else sample.Hit(Status::Dynamic,"BRLYT 自动生成 TEV");
            for (unsigned j=0; j<stages; ++j,offset+=16) {
                const auto stage=mat.Slice(offset,16);
                sample.Swap(stage.Byte(3)>>1&3,stage.Byte(3)>>3&3);
                for (auto op : {stage.Byte(6),stage.Byte(10)}) sample.Tev(op&15,op>>4&3);
                // BRLYT packs the GXSetTevIndirect arguments differently from BP.
                const auto matrix=stage.Byte(13), flags=stage.Byte(15);
                const auto cmd=(stage.Byte(12)&3) | ((flags&3)<<2) | ((matrix&7)<<4) |
                    ((flags>>4&3)<<7) | ((matrix>>3&15)<<9) | ((stage.Byte(14)&63)<<13) |
                    ((flags>>2&1)<<20) | ((flags>>3&1)<<19);
                sample.IndirectOp(cmd,ind);
            }
            if (flags>>23&1) offset+=4;
            if (flags>>24&1) sample.Blend(mat.Byte(offset));
        }
    }
}

template<class Visit>
void Group(View file, size_t pos, Visit visit) {
    const auto group=file.Slice(pos,file.Word(pos));
    const auto count=group.Word(4);
    if (count>65535 || group.data.size()<24+16*count) throw std::runtime_error("Invalid BRRES group");
    for (unsigned i=0; i<count; ++i) visit(pos+group.Word(36+16*i));
}

void Model(Report& report, View mdl, const std::string& path) {
    ++report.totals["MDL0"];
    if (mdl.Word(8)!=11) throw std::runtime_error("Unsupported MDL0 version");
    if (auto pos=mdl.Word(0x30)) Group(mdl,pos,[&](size_t start) {
        const auto mat=mdl.Slice(start,mdl.Word(start));
        Sample sample{report,Source::Resource,std::format("{} / 材质 +0x{:X}",path,start)};
        ++report.totals["MDL0 材质"];
        const auto stages=mat.Byte(22);
        sample.Stages(stages);
        sample.Indirect(mat.Byte(23));
        if (mat.Byte(20)>8) sample.Hit(Status::Missing,"纹理生成器超过 8 个");
        // The material DL sets blend and texgen. Its linked shader DL sets
        // the TEV registers, including BP masks and padded stage pairs.
        std::array<uint32_t,256> bp{};
        bp[0xFE]=0xFFFFFF;
        CommandProcessor cp({},[&](Bytes command,const auto&) {
            if (command[0]==0x61) {
                const auto reg=command[1];
                const auto mask=reg==0xFE ? 0xFFFFFF : bp[0xFE];
                bp[reg]=(bp[reg]&~mask) | (GxBig32(command.data()+1)&mask);
                if (reg!=0xFE) bp[0xFE]=0xFFFFFF;
            } else if (command[0]==0x10) {
                const auto xf=GxBig32(command.data()+1)&0xFFFF;
                if (xf>=0x1040 && xf<0x1040+mat.Byte(20)) {
                    const auto gen=GxBig32(command.data()+5);
                    sample.TexGen(gen>>4&7,gen>>7&31);
                }
            }
        });
        const auto shader=mdl.Slice(start+mat.Word(40));
        cp.Feed(mat.Slice(mat.Word(60),384).data);
        if (cp.Stream().PendingBytes()) throw std::runtime_error("Short material DL");
        cp.Feed(shader.Slice(0,shader.Word(0)).Slice(32).data);
        if (cp.Stream().PendingBytes() || stages>16) throw std::runtime_error("Invalid shader DL");
        sample.Blend(bp[0x41]&0x800 ? 3 : bp[0x41]&3);
        for (unsigned i=0; i<stages; ++i) {
            const auto c=bp[0xC0+2*i], a=bp[0xC1+2*i];
            for (auto eq : {c,a}) sample.Tev(eq>>18&1,eq>>16&3);
            sample.Swap(a&3,a>>2&3);
            sample.IndirectOp(bp[0x10+i],mat.Byte(23));
        }
    });
    if (auto pos=mdl.Word(0x38)) Group(mdl,pos,[&](size_t start) {
        const auto mesh=mdl.Slice(start,mdl.Word(start));
        ++report.totals["MDL0 网格"];
        size_t offset=0;
        CommandProcessor cp({},[&](Bytes packet,const VertexLayout& vat) {
            const auto packetPos=offset;
            offset+=packet.size();
            if (packet[0]<0x80) return;
            Sample draw{report,Source::Resource,std::format("{} / 网格 +0x{:X} 包 +0x{:X}",path,start,packetPos)};
            draw.Primitive(packet[0]&0xF8);
            draw.Vertex(vat);
        });
        // Both offsets are relative to the respective DL descriptor.
        for (auto desc : {24u,36u}) {
            offset=size_t(desc)+mesh.Word(desc+8);
            cp.Feed(mesh.Slice(offset,mesh.Word(desc+4)).data);
            if (cp.Stream().PendingBytes()) throw std::runtime_error("Short mesh DL");
        }
    });
}

template<class Visit>
void Archive(View file, Visit visit) {
    if (file.Word(0)!=0x47464143) throw std::runtime_error("Expected GFAC");
    const size_t base=file.Little(20);
    const auto index=file.Slice(file.Little(12),file.Little(16));
    const auto data=Unpack(file.Slice(base,file.Little(24)));
    for (unsigned i=0; i<index.Little(0); ++i) {
        const size_t entry=4+size_t(i)*16;
        const auto name=file.Name(index.Little(entry+4)&0x7FFFFFFF);
        visit(name,View{data}.Slice(index.Little(entry+12)-base,index.Little(entry+8)));
    }
}

void Resource(Report& report, View file, const std::string& path, unsigned depth) {
    if (depth>4) throw std::runtime_error("Excess archive nesting");
    switch (file.Word(0)) {
    case 0x47464143: { // GFAC
        ++report.totals["GFA"];
        Archive(file,[&](const std::string& name, View item) {
            if (name.ends_with(".brres") || name.ends_with(".brtex") || name.ends_with(".arc"))
                Resource(report,item,path+"/"+name,depth+1);
        });
        break;
    }
    case 0x55AA382D: { // U8
        ++report.totals["U8"];
        const auto index=file.Slice(file.Word(4),file.Word(8));
        const size_t count=index.Word(8);
        for (size_t i=1; i<count; ++i) {
            const auto type=index.Word(12*i);
            if (type>>24) continue;
            const auto name=index.Name(12*count+(type&0xFFFFFF));
            if (name.ends_with(".tpl") || name.ends_with(".brlyt") || name.ends_with(".brres"))
                Resource(report,file.Slice(index.Word(12*i+4),index.Word(12*i+8)),path+"/"+name,depth+1);
        }
        break;
    }
    case 0x62726573: { // bres
        ++report.totals["BRRES"];
        Group(file,file.Half(12)+8,[&](size_t group) {
            Group(file,group,[&](size_t pos) {
                const auto item=file.Slice(pos,file.Word(pos+4));
                if (item.Word(0)==0x4D444C30) Model(report,item,std::format("{} +0x{:X}",path,pos));
                if (item.Word(0)==0x54455830) {
                    ++report.totals["TEX0"];
                    Sample sample{report,Source::Resource,std::format("{} / TEX0 +0x{:X}",path,pos)};
                    sample.Texture(item.Word(32));
                    if (item.Word(36)>1) sample.Hit(Status::Partial,"多级纹理数据");
                }
            });
        });
        break;
    }
    case 0x524C5954: Layout(report,file,path); break;
    case 0x0020AF30: {
        const size_t table=file.Word(8);
        for (size_t i=0; i<file.Word(4); ++i) {
            ++report.totals["TPL 图像"];
            const auto image=file.Slice(file.Word(table+i*8));
            Sample{report,Source::Resource,std::format("{} / TPL #{}",path,i)}.Texture(image.Word(4));
        }
        break;
    }
    default: throw std::runtime_error(std::format("Unknown resource {} ({:08X})",path,file.Word(0)));
    }
}
}

std::vector<uint8_t> ReadGfaTexture(Bytes archive, std::string_view entry, const TextureImage& expected) {
    std::vector<uint8_t> rgba;
    Archive({archive},[&](const std::string& name, View file) {
        if (name!=entry || file.Word(0)!=0x62726573) return;
        Group(file,file.Half(12)+8,[&](size_t group) {
            Group(file,group,[&](size_t pos) {
                const auto tex=file.Slice(pos,file.Word(pos+4));
                if (tex.Word(0)!=0x54455830) return;
                if (!rgba.empty() || tex.Word(8)!=3 || tex.Half(28)!=expected.width ||
                    tex.Half(30)!=expected.height || tex.Word(32)!=expected.format)
                    throw std::runtime_error("Unexpected TEX0 in "+name);
                rgba=expected.Rgba(tex.Slice(tex.Word(16),expected.bytes).data);
            });
        });
    });
    if (rgba.empty()) throw std::runtime_error("Missing texture in "+std::string(entry));
    return rgba;
}

void ScanResource(Report& report, Bytes bytes, const std::string& path) {
    Resource(report,{bytes},path,0);
}
}
