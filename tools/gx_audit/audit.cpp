// SPDX-License-Identifier: GPL-3.0-only
#include "gx_audit/audit.h"
#include "gx/display.h"
#include "gx/indirect.h"
#include "gx/texture.h"
#include "gx/xfb.h"
#include <algorithm>
#include <bit>
#include <format>
#include <fstream>

namespace key::gx::audit {
using enum Status;

void Sample::Hit(Status status, std::string feature) const {
    auto& row = report.rows[{status,feature}];
    if (row.last == id) return;
    row.last = id;
    auto& entry = row.sources[size_t(source)];
    if (!entry.count++) entry.example = location;
    if (source!=Source::Fifo && (status==Missing || status==Partial || (source==Source::Dol && status==Dynamic)))
        report.risks.push_back(std::format("- {}　`{}`",feature,location));
}

void Sample::Primitive(unsigned op) const {
    switch (op) {
    case 0x80: Hit(Tested,"GX_QUADS"); break;
    case 0x90: Hit(Tested,"GX_TRIANGLES"); break;
    case 0x98: Hit(Tested,"GX_TRIANGLESTRIP"); break;
    case 0xA0: Hit(Tested,"GX_TRIANGLEFAN"); break;
    case 0xA8: Hit(Tested,"GX_LINES"); break;
    case 0xB0: Hit(Tested,"GX_LINESTRIP"); break;
    case 0xB8: Hit(Tested,"GX_POINTS"); break;
    default: Hit(Missing,std::format("图元 0x{:02X}",op));
    }
}

void Sample::Texture(unsigned format) const {
    constexpr const char* names[]{"I4","I8","IA4","IA8","RGB565","RGB5A3","RGBA8","?","C4","C8","C14X2",
                                   "?","?","?","CMPR"};
    auto name = std::format("纹理 {} ({})",format < std::size(names) ? names[format] : "?",format);
    if (format > 15) return Hit(Missing,name);
    try { TextureImage::Decode(format << 20); }
    catch (const std::runtime_error&) { return Hit(Missing,name); }
    Hit(format==0 || format==4 || format==6 || format==8 || format==14 ? Tested : Untested,name);
}

void Sample::Stages(unsigned count) const {
    Hit(count>MaxTevStages ? Missing : count==1 || count==2 || count==6 || count==7 ? Tested : Untested,
        std::format("TEV {} 级",count));
}

void Sample::Tev(unsigned op, unsigned bias) const {
    if (op >= 8 || bias == 3) Hit(Missing,"TEV 比较");
    else {
        Hit(Tested,op ? "TEV 减法" : "TEV 加法");
        if (bias) Hit(Tested,"TEV 偏移");
    }
}

void Sample::Swap(unsigned raster, unsigned texture) const {
    if (raster) Hit(Tested,"TEV 光栅通道交换");
    if (texture) Hit(Tested,"TEV 纹理通道交换");
}

void Sample::Indirect(unsigned count) const {
    if (count>MaxIndirectStages) Hit(Missing,"间接纹理超过 4 级");
    else if (count) Hit(Tested,"间接纹理级已启用");
}

void Sample::IndirectOp(uint32_t word, unsigned count) const {
    const IndirectCommand cmd{word};
    if (!cmd.Samples(count) && !cmd.Wrap() && !cmd.AddPrevious()) return;
    if (cmd.Reserved()) return Hit(Missing,"保留的间接纹理配置");
    if (cmd.Samples(count)) {
        if (cmd.Matrix()) Hit(Tested,"间接纹理矩阵偏移");
        if (cmd.Bump()) Hit(Tested,"间接纹理凹凸透明度");
    }
    if (cmd.Wrap()) Hit(Tested,"间接纹理坐标回绕");
    if (cmd.AddPrevious()) Hit(Tested,"间接纹理坐标累加");
}

void Sample::Blend(unsigned mode) const {
    if (mode>=2) Hit(Missing,mode==2 ? "逻辑混合" : "减法混合");
    else if (mode) Hit(Tested,"加法混合");
}

void Sample::TexGen(unsigned type, unsigned row) const {
    if (type || (row>1 && (row<5 || row>12)))
        Hit(Missing,std::format("XF 纹理坐标 type={} source={}",type,row));
    else Hit(row==1 ? Untested : Tested,row==0 ? "位置纹理坐标" : row==1 ? "法线纹理坐标" : "顶点纹理坐标");
}

void Sample::Vertex(const VertexLayout& layout) const {
    if (!Display::SupportsDescriptor(layout))
        Hit(Missing,std::format("顶点描述 VCD {:08X}/{:08X}",layout.low,layout.high));
    else if (layout.TextureMatrixMask()) Hit(Tested,"逐顶点纹理矩阵索引");
    if ((layout.low & 0x1800) && (layout.a & 0x200)) Hit(Missing,"NBT 法线");
    if ((layout.low & 0x6000) && ((layout.a>>14)&7)!=5) Hit(Missing,"非 RGBA8 顶点颜色");
}

Fifo::Fifo(Report& report) : report_(report) {
    bp_[0xFE] = 0xFFFFFF;
}

void Fifo::Submit(std::span<const uint8_t> packet, const VertexLayout& layout) {
    ++packets_;
    const auto op = packet[0];
    if (op == 0x10) {
        const auto start = GxBig32(packet.data()+1) & 0xFFFF;
        for (size_t i=0; i<(packet.size()-5)/4; ++i) {
            const auto index = start+i;
            if (index>=0x1000 && index<0x1060) xf_[index-0x1000] = GxBig32(packet.data()+5+4*i);
        }
        return;
    }
    if (op == 0x61) {
        const auto word = GxBig32(packet.data()+1), reg = word>>24;
        const auto mask = reg==0xFE ? 0xFFFFFF : bp_[0xFE];
        const auto value = bp_[reg] = (bp_[reg] & ~mask) | (word & mask);
        if (reg==0xFE) return;
        bp_[0xFE] = 0xFFFFFF;
        if (reg!=0x52) return;
        Sample sample{report_,Source::Fifo,std::format("包 #{} BP 52={:06X}",packets_,value)};
        try {
            if (value & 0x4000) {
                ++frames_;
                const auto copy = XfbCopy::Decode(bp_,value);
                sample.Hit(!bp_[0x49] && copy.width==640 && copy.height==480 ? Tested : Missing,"XFB 复制");
            } else {
                const auto efb = bp_[0x43]&7;
                const auto copy = TextureCopy::Decode(bp_,value,efb==3);
                sample.Hit(efb<=1 && (copy.format==4 || copy.format==6) ? Tested : Missing,
                           std::format("EFB {} → 纹理 0x{:X}",efb,copy.format));
            }
        } catch (const std::runtime_error& e) { sample.Hit(Missing,e.what()); }
        return;
    }
    if (op<0x80 || op>0xBF) return;
    ++report_.totals["FIFO 绘制包"];
    const auto mode = bp_[0];
    Sample draw{report_,Source::Fifo,std::format("XFB #{} 包 #{} GENMODE={:06X}",frames_+1,packets_,mode)};
    draw.Primitive(op&0xF8);
    const unsigned count=(packet[1]<<8) | packet[2];
    if (op<0xA8 ? ((mode>>14 & 3)==3 || count<3) : count<(op>=0xB8 ? 1u : 2u)) return;
    draw.Vertex(layout);
    for (auto channel : {xf_[0x0E],xf_[0x10]}) {
        if ((channel&2) && (channel&0x783C) && (channel>>9&3)==1)
            draw.Hit(Missing,"镜面衰减");
    }
    if (xf_[0x26]!=1) draw.Hit(Missing,"非正交投影");
    const auto left = (bp_[0x59]&1023)*2, top = (bp_[0x59]>>10&1023)*2;
    if (xf_[0x1A]!=std::bit_cast<uint32_t>(320.f) || xf_[0x1B]!=std::bit_cast<uint32_t>(-240.f) ||
        xf_[0x1D]!=std::bit_cast<uint32_t>(662.f) || xf_[0x1E]!=std::bit_cast<uint32_t>(582.f) ||
        bp_[0x20]!=(left<<12 | top) || bp_[0x21]!=((left+639)<<12 | (top+479)))
        draw.Hit(Missing,"局部视口或裁剪");
    draw.Blend(bp_[0x41]&0x800 ? 3 : bp_[0x41]&3);
    const auto indirectCount=mode>>16 & 7;
    draw.Indirect(indirectCount);
    if ((mode&15)>8) draw.Hit(Missing,"纹理生成器超过 8 个");
    for (unsigned j=0; j<std::min(mode&15,8u); ++j)
        draw.TexGen(xf_[0x40+j]>>4 & 7,xf_[0x40+j]>>7 & 31);
    const auto stages = 1+(mode>>10 & 15);
    draw.Stages(stages);
    Report::Pipeline pipeline{mode,bp_[0x41],bp_[0xF3]};
    std::copy_n(bp_.begin()+0xC0,stages*2,pipeline.begin()+3);
    if (report_.pipelines.size()<4096 || report_.pipelines.contains(pipeline))
        ++report_.pipelines[pipeline];
    else ++report_.untracked;
    const auto texture=[&](unsigned map) {
        const auto unit = (map&3) + (map&4 ? 0x20 : 0);
        draw.Texture(bp_[0x88+unit]>>20);
        const auto mode0 = bp_[0x80+unit];
        if (mode0 & 0x60) draw.Hit(Partial,"多级纹理过滤");
        if (((mode0>>7)^(mode0>>4))&1) draw.Hit(Partial,"缩小与放大滤镜不同");
    };
    for (unsigned i=0; i<stages; ++i) {
        const auto color = bp_[0xC0+2*i], alpha = bp_[0xC1+2*i];
        for (auto eq : {color,alpha}) draw.Tev(eq>>18&1,eq>>16&3);
        draw.Swap(alpha&3,alpha>>2&3);
        const IndirectCommand cmd{bp_[0x10+i]};
        draw.IndirectOp(cmd.word,indirectCount);
        if (cmd.Samples(indirectCount)) texture(bp_[0x27]>>(6*cmd.Source()));
        const auto order = bp_[0x28+i/2] >> (12*(i%2));
        if (order&64) texture(order);
    }
}

void Report::Write(const std::filesystem::path& path) const {
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out << "# RK5E01 · GX 覆盖报告\n\n";
    if (inputs.empty()) out << "本次游戏运行的 FIFO 统计。\n\n";
    else {
        out << "输入";
        for (const auto& input : inputs) out << "　`" << input << "`";
        out << "\n\n";
    }
    if (!errors.empty()) out << "**扫描不完整，见文末 " << errors.size() << " 条诊断。**\n\n";
    if (!captureStop.empty()) out << "采集提前结束，已核对到记录的停止位置。原因为 `" << captureStop << "`。\n\n";
    out << "每行分别统计直接调用位置、资源记录和 FIFO 绘制或复制命令。同一记录内去重。"
           "静态命中不代表可达，FIFO 命中也不证明像素正确。已测试表示有对应的合成用例。\n\n"
           "| 状态 | 功能 | DOL | 资源 | FIFO |\n| --- | --- | ---: | ---: | ---: |\n";
    constexpr const char* labels[]{"缺失","不完整","动态参数","已实现待验证","已测试"};
    for (const auto& [key,row] : rows) {
        out << "| " << labels[size_t(key.first)] << " | " << key.second;
        for (const auto& entry : row.sources) out << " | " << entry.count;
        out << " |\n";
    }
    if (!totals.empty()) out << "\n## 输入统计\n\n";
    for (const auto& [name,total] : totals) out << "- " << name << "　" << total << '\n';
    if (!pipelines.empty()) {
        out << "\n## FIFO 常用寄存器组合\n\n记录 " << pipelines.size() << " 种，列出次数最多的 20 种。"
               "超出容量后未归类的绘制包共 " << untracked << " 个。\n\n"
               "| 绘制包 | GENMODE | 混合 | 透明度测试 | 各级 TEV 颜色/透明度 |\n| ---: | --- | --- | --- | --- |\n";
        std::vector<std::pair<Pipeline,uint64_t>> sorted(pipelines.begin(),pipelines.end());
        std::stable_sort(sorted.begin(),sorted.end(),[](auto& a,auto& b) { return a.second>b.second; });
        for (size_t i=0; i<std::min<size_t>(20,sorted.size()); ++i) {
            const auto& [p,hits]=sorted[i];
            out << std::format("| {} | {:06X} | {:06X} | {:06X} |",hits,p[0],p[1],p[2]);
            for (unsigned j=0; j<1+(p[0]>>10&15); ++j)
                out << std::format(" {:06X}/{:06X}",p[3+2*j],p[4+2*j]);
            out << " |\n";
        }
    }
    if (!rows.empty()) out << "\n## 首次命中位置\n\n";
    for (const auto& [key,row] : rows) {
        out << "- " << key.second;
        for (const auto& entry : row.sources)
            if (entry.count) out << "　`" << entry.example << "`";
        out << '\n';
    }
    if (!risks.empty()) out << "\n## 静态缺口与待跟踪调用\n\n";
    for (const auto& risk : risks) out << risk << '\n';
    if (!errors.empty()) out << "\n## 未完成的输入\n\n";
    for (const auto& error : errors) out << "- " << error << '\n';
    out.close();
}
}
