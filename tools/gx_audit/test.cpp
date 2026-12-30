// SPDX-License-Identifier: GPL-3.0-only
#include "scan.h"
#include "gx_audit/probe.h"
#include "runtime/gx_capture.h"
#include <algorithm>
#include <iostream>
#include <sstream>

namespace {
using namespace key::gx::audit;
using Data = std::vector<uint8_t>;
void Check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}
void Reject(auto action) {
    try { action(); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error("Invalid input accepted");
}
void Put(Data& bytes, size_t at, uint32_t word, bool little=false) {
    for (unsigned i=0; i<4; ++i)
        bytes.at(at+i) = uint8_t(word >> (8*(little ? i : 3-i)));
}
uint64_t Count(const Report& report, Status status, const std::string& name, Source source) {
    const auto it=report.rows.find({status,name});
    return it==report.rows.end() ? 0 : it->second.sources[size_t(source)].count;
}
void Dol() {
    Data bytes(0x120);
    Put(bytes,0,256); Put(bytes,0x48,0x80001000); Put(bytes,0x90,32);
    Put(bytes,256,0x386000A8); // li r3, GX_LINES
    Put(bytes,260,0x4BFFEFFD); // bl 0x80000000
    Put(bytes,264,0x48000008); // skip the following li
    Put(bytes,268,0x386000B8);
    Put(bytes,272,0x4BFFEFF1);
    Put(bytes,276,0x38600009);
    Put(bytes,280,0x48000FE9); // bl 0x80002000
    std::istringstream names("80000000 GXBegin\n80002000 GXSetNumTevStages\n");
    Report report;
    ScanDol(report,bytes,names);
    Check(report.risks.size()==2 && report.risks.front().find("GXBegin")!=std::string::npos &&
          report.risks.front().find("0x80001010")!=std::string::npos,"Missing diagnostic detail");
    Check(Count(report,Status::Tested,"GX_LINES",Source::Dol)==1 &&
          Count(report,Status::Dynamic,"GXBegin",Source::Dol)==1 &&
          Count(report,Status::Tested,"GX_POINTS",Source::Dol)==0 &&
          Count(report,Status::Missing,"TEV 9 级",Source::Dol)==1,"DOL call target or block boundary");
    bytes.pop_back();
    names.clear(); names.seekg(0);
    Reject([&] { ScanDol(report,bytes,names); });
}

void Archives() {
    // Synthetic U8 with one BRLYT mat1. Two TEV stages share a swap table.
    Data arc(0x40+16+16+64+32);
    Put(arc,0,0x55AA382D); Put(arc,4,0x20); Put(arc,8,32);
    Put(arc,0x28,2); Put(arc,0x30,0x40); Put(arc,0x34,arc.size()-0x40);
    std::copy_n("x.brlyt",7,arc.begin()+0x38);
    Put(arc,0x40,0x524C5954); Put(arc,0x4C,0x00100001);
    Put(arc,0x50,0x6D617431); Put(arc,0x54,112); Put(arc,0x58,0x10000);
    Put(arc,0x5C,16); Put(arc,0x9C,2<<18);
    arc[0xA3]=8; arc[0xB3]=16; arc[0xAA]=1; arc[0xB6]=16;
    // GFAC with a real BPE pair, symbol 127 expands to 0x55 0xAA.
    Data file(0x80+20);
    Put(file,0,0x47464143); Put(file,12,44,true); Put(file,16,32,true);
    Put(file,20,128,true); Put(file,44,1,true); Put(file,52,64,true);
    Put(file,56,arc.size(),true); Put(file,60,128,true);
    std::copy_n("x.arc",5,file.begin()+64);
    Put(file,128,0x47464350); Put(file,132,1,true); Put(file,136,1,true);
    Put(file,140,arc.size(),true);
    file.insert(file.end(),{254,0x55,0xAA,255,0,uint8_t(arc.size()-1),127});
    file.insert(file.end(),arc.begin()+2,arc.end());
    Put(file,24,file.size()-128,true); Put(file,144,file.size()-148,true);
    Report report;
    ScanResource(report,file,"sample.gfa");
    Check(Count(report,Status::Tested,"TEV 2 级",Source::Resource)==1 &&
          Count(report,Status::Tested,"TEV 纹理通道交换",Source::Resource)==1 &&
          Count(report,Status::Tested,"TEV 减法",Source::Resource)==1 &&
          Count(report,Status::Tested,"TEV 偏移",Source::Resource)==1,"BRLYT counts or BPE decoding");
    file[149]=128;
    file[151]=0;
    file.insert(file.begin()+152,{127,0,254}); // 127 -> 128 -> 127
    Put(file,24,file.size()-128,true); Put(file,144,file.size()-148,true);
    Reject([&] { ScanResource(report,file,"cycle.gfa"); });
    file.pop_back();
    Reject([&] { ScanResource(report,file,"short.gfa"); });

    // Literal GFCP block with one BRRES texture (8x8 I4).
    Data image(224);
    Put(image,0,0x62726573); Put(image,12,0x00100002);
    for (unsigned pos : {24,64}) {
        Put(image,pos,40); Put(image,pos+4,1);
        Put(image,pos+36,(pos==24 ? 64 : 128)-pos);
    }
    Put(image,128,0x54455830); Put(image,132,96); Put(image,136,3); Put(image,144,64);
    Put(image,156,0x00080008);
    image[192]=0xF0;
    file.resize(148);
    Put(file,56,image.size(),true); Put(file,140,image.size(),true);
    std::copy_n("x.brtex",8,file.begin()+64);
    file.insert(file.end(),{255,128,254,0,uint8_t(image.size())});
    file.insert(file.end(),image.begin(),image.end());
    Put(file,24,file.size()-128,true); Put(file,144,file.size()-148,true);
    const auto tex=key::gx::TextureImage::Decode(7|(7<<10));
    const auto rgba=ReadGfaTexture(file,"x.brtex",tex);
    Check(rgba.size()==256 && rgba[0]==255 && rgba[4]==0,"BRRES tile decode");
    Reject([&] { ReadGfaTexture(file,"other.brtex",tex); });
    file.pop_back();
    Reject([&] { ReadGfaTexture(file,"x.brtex",tex); });
}

void Model() {
    Data file(0x80+0x380);
    const auto group=[&](size_t offset, size_t target) {
        Put(file,offset,40); Put(file,offset+4,1); Put(file,offset+36,target-offset);
    };
    Put(file,0,0x62726573); Put(file,12,0x00100002);
    group(24,64); group(64,128);
    constexpr unsigned mdl=128, mat=mdl+160, shader=mat+448;
    Put(file,mdl,0x4D444C30); Put(file,mdl+4,0x380); Put(file,mdl+8,11);
    Put(file,mdl+0x30,96); group(mdl+96,mat);
    Put(file,mat,448); file[mat+22]=1; file[mat+23]=1;
    Put(file,mat+40,448); Put(file,mat+60,64);
    Put(file,shader,96); file[shader+32]=0x61; Put(file,shader+33,0xC0040000);
    file[shader+37]=0x61; Put(file,shader+38,0xC2010000); // Inactive second stage.
    file[shader+42]=0x61; Put(file,shader+43,0x1006C270);
    Report report;
    ScanResource(report,file,"model.brres");
    Check(Count(report,Status::Tested,"TEV 减法",Source::Resource)==1 &&
          Count(report,Status::Tested,"TEV 偏移",Source::Resource)==0 &&
          Count(report,Status::Tested,"间接纹理级已启用",Source::Resource)==1 &&
          Count(report,Status::Tested,"间接纹理矩阵偏移",Source::Resource)==1 &&
          Count(report,Status::Tested,"间接纹理坐标回绕",Source::Resource)==1,"MDL0 active stages");
    Put(file,mat+40,0xFFFFFFFC);
    Reject([&] { ScanResource(report,file,"invalid.brres"); });
}

void Capture() {
    std::stringstream stream;
    key::runtime::GxRecorder recorder(stream,{},[](auto,const auto&){});
    std::array<uint8_t,32> burst{8,0x50,0,0,2,0, 0x61,0xFE,0,0,15, 0x61,0xC1,4,0,4,
                                0x90,0,3, 0,0,0,0,0,0};
    recorder.Feed(burst);
    recorder.Finish();
    Report report;
    ScanCapture(report,stream);
    Check(Count(report,Status::Tested,"TEV 纹理通道交换",Source::Fifo)==1 &&
          Count(report,Status::Tested,"TEV 减法",Source::Fifo)==0 &&
          report.pipelines.size()==1 && report.pipelines.begin()->first[4]==4,"Masked FIFO state");
    std::istringstream truncated(stream.str().substr(0,30));
    Reject([&] { ScanCapture(report,truncated); });
}

void Descriptor() {
    Report report;
    const key::gx::VertexLayout cloth{0x1405,2,0x41377009};
    Check(cloth.Stride()==5 && cloth.TextureMatrixMask()==2,"Cloth vertex stride");
    Sample sample{report,Source::Resource,"cloth"};
    sample.Vertex(cloth);
    sample.Tev(0,3);
    Check(Count(report,Status::Tested,"逐顶点纹理矩阵索引",Source::Resource)==1 &&
          Count(report,Status::Missing,"TEV 比较",Source::Resource)==1 &&
          report.risks.size()==1,"Descriptor or TEV compare status");
    sample.Vertex({0x8200,0,0});
    Check(report.risks.size()==2,"Second color descriptor silently accepted");
}

void Probe() {
    std::array<key::gx::ScreenVertex,7> vertices{};
    vertices.front().x = -0.5f;
    vertices.front().y = 1;
    vertices.front().rgba1 = {1,2,3,4};
    vertices.front().stq[0] = {0.25f,0.5f,1};
    vertices.back().x = 1;
    vertices.back().y = -0.5f;
    std::ostringstream out;
    WriteDraw(out,3,0x98,vertices,1,640,480);
    const auto text = out.str();
    Check(text.starts_with("draw 3 160 0 640 360 primitive=0x98 vertices=7\n") &&
          text.find("rgba1=01020304 stq[0]=0.25,0.5,1") != std::string::npos &&
          std::ranges::count(text,'\n') == 7,"Native bounds or probe samples");
    Reject([&]{ WriteDraw(out,1,0x98,{},1,640,480); });
    Reject([&]{ WriteDraw(out,1,0x98,vertices,9,640,480); });
}

void SmallDraws() {
    Report report;
    Fifo fifo(report);
    const auto feed=[&](std::initializer_list<uint8_t> bytes) {
        fifo.Submit({bytes.begin(),bytes.size()},{0x200,0,0});
    };
    feed({0x61,0,1,0xC0,0}); // CullAll applies to triangle faces only.
    feed({0x61,0x27,0,0,2});
    feed({0x61,0x8A,0x60,0,0});
    feed({0xB8,0,1,0,0});
    feed({0x61,0x10,0,2,0x70});
    feed({0xB0,0,2,0,0,0,0});
    Check(Count(report,Status::Tested,"GX_POINTS",Source::Fifo)==1 &&
          Count(report,Status::Tested,"GX_LINESTRIP",Source::Fifo)==1 &&
          Count(report,Status::Tested,"间接纹理级已启用",Source::Fifo)==2 &&
          Count(report,Status::Tested,"间接纹理矩阵偏移",Source::Fifo)==1 &&
          Count(report,Status::Tested,"纹理 RGBA8 (6)",Source::Fifo)==1,"Small draws or indirect map count");
}
}

int main() {
    try { Dol(); Archives(); Model(); Capture(); Descriptor(); SmallDraws(); Probe(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
