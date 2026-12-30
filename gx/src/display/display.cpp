// SPDX-License-Identifier: GPL-3.0-only
#include "gx/display.h"
#include "gx/texture.h"
#include "fields.h"
#include "../profile_timer.h"
#include <algorithm>
#include <bit>
#include <format>
#include <stdexcept>
#include <utility>

namespace key::gx {
namespace {
using Bytes = std::span<const uint8_t>;
}

Bytes Display::Array(unsigned slot, unsigned index, unsigned size) const {
    const auto base = cp_[0xA0+slot] & 0x1FFFFFFF;
    const auto offset = index * (cp_[0xB0+slot] & 255);
    auto data = callbacks_.read(base + offset, size);
    if (data.size() != size)
        throw std::runtime_error(std::format("GX array {} index {} outside RAM",slot,index));
    return data;
}

std::shared_ptr<GpuTexture> Display::Texture(unsigned slot) {
    auto* profile = renderer_.Profile();
    detail::ProfileTimer timer(profile, &DrawProfile::texture, &DrawProfile::state);
    if (profile) ++profile->textureRequests;
    const auto image = bp_[0x88+slot], address = bp_[0x94+slot] << 5;
    const auto desc = TextureImage::Decode(image);
    const auto pending = pendingTexture_.lock();
    if (pending) {
        const auto& copy = pending->copy;
        if (address == copy.address && desc.format == copy.format &&
            desc.width == copy.width && desc.height == copy.height) {
            if (profile) ++profile->snapshotHits;
            return pending->image;
        }
    }
    const bool half = pending && pending->copy.address == address && desc.format == 6 &&
        desc.width == pending->copy.sourceWidth && desc.height == pending->copy.sourceHeight &&
        desc.width == 2*pending->copy.width && desc.height == 2*pending->copy.height &&
        !((pending->copy.width | pending->copy.height) & 3);
    const auto compose = [&](auto& result, const GpuTexture& background) {
        if (!result) {
            const auto submitted = profile ? profile->submit : DrawProfile::Duration{};
            result = renderer_.ComposePrefix(*pending->image, background);
            if (profile) {
                profile->texture -= profile->submit - submitted;
                ++profile->composites;
            }
        }
        if (profile) ++profile->compositeHits;
        return result;
    };
    // The older full producer remains in the RAM queue until its bytes
    // become visible. Its untouched tiles need no guest read or upload.
    if (desc.format == 6 && desc.width == renderer_.Width() && desc.height == renderer_.Height()) {
        if (const auto full = fullTexture_.lock(); full && full->copy.address == address) {
            if (!full->prefixOverwritten) {
                if (profile) ++profile->snapshotHits;
                return D3D11Renderer::NativeView(full->image);
            }
            if (half) {
                if (profile && !full->composite) ++profile->gpuBaseComposites;
                return compose(full->composite, *D3D11Renderer::NativeView(full->image));
            }
        }
    }
    Bytes colors;
    uint32_t tlut = 0;
    if (desc.format == 8 || desc.format == 9) {
        tlut = bp_[0x98+slot];
        const auto offset = (tlut & 1023) * 512;
        const auto size = desc.format == 8 ? 32u : 512u;
        if (offset + size > palette_.size() ||
            std::find(valid_.begin()+offset/32,valid_.begin()+(offset+size)/32,0) != valid_.begin()+(offset+size)/32)
            throw std::runtime_error("Unloaded GX palette");
        colors = Bytes(palette_).subspan(offset, size);
    }
    // A single FIFO burst can expand hundreds of draws sharing one image.
    // Palette loads may occur between them even when guest RAM is stable.
    const auto epoch = callbacks_.textureEpoch ? callbacks_.textureEpoch() : 0;
    const bool stable = epoch && epoch != copyEpoch_;
    const auto read = [&](uint32_t at, uint32_t size) {
        const auto bytes = callbacks_.read(at, size);
        if (profile) {
            ++profile->sourceReads;
            profile->sourceBytes += bytes.size();
        }
        if (bytes.size() != size) throw std::runtime_error("GX texture outside RAM");
        return bytes;
    };
    auto it = images_.find(address);
    bool compatible = false;
    if (it != images_.end()) {
        const auto& item = it->second;
        recentImages_.splice(recentImages_.begin(), recentImages_, item.recency);
        compatible = item.texture && image == item.image && item.palette == tlut &&
                     std::ranges::equal(colors,item.colors);
        if (compatible && half) {
            // The pending copy owns the prefix. Reading only the uncovered
            // tiles leaves it on the GPU and still observes guest tail writes.
            const auto prefix = pending->copy.bytes;
            if ((stable && pending->tailEpoch == epoch) ||
                std::ranges::equal(read(address+prefix, desc.bytes-prefix), Bytes(item.source).subspan(prefix))) {
                pending->tailEpoch = epoch;
                return compose(pending->composite, *item.texture);
            }
            if (profile) ++profile->tailChanges;
            // Materialize the prefix and refresh the complete cache entry.
        } else if (compatible && stable && item.verifiedEpoch == epoch)
            return item.texture;
    }
    const auto source = read(address, desc.bytes);
    if (compatible && std::ranges::equal(source,it->second.source)) {
        it->second.verifiedEpoch = epoch;
        return it->second.texture;
    }
    timer.Next(&DrawProfile::decode);
    const auto pixels = desc.Rgba(source, colors, (tlut >> 10) & 3);
    timer.Next(&DrawProfile::upload);
    auto texture = renderer_.Upload(desc.width, desc.height, pixels);
    timer.Next(&DrawProfile::texture);
    if (it == images_.end()) {
        it = images_.try_emplace(address).first;
        recentImages_.push_front(address);
        it->second.recency = recentImages_.begin();
    }
    auto& item = it->second;
    cachedBytes_ -= item.bytes;
    item.image = image;
    item.palette = tlut;
    item.verifiedEpoch = epoch;
    item.texture = texture;
    item.source.assign(source.begin(), source.end());
    item.colors.assign(colors.begin(), colors.end());
    item.bytes = pixels.size() + source.size() + colors.size();
    cachedBytes_ += item.bytes;
    // One GX image is at most 1024x1024 and always fits on its own.
    while (images_.size() > 2048 || cachedBytes_ > 128 * 1024 * 1024) {
        const auto victim = images_.find(recentImages_.back());
        cachedBytes_ -= victim->second.bytes;
        images_.erase(victim);
        recentImages_.pop_back();
    }
    return texture;
}

Display::Display(D3D11Renderer& renderer, Callbacks callbacks)
    : renderer_(renderer), callbacks_(std::move(callbacks)) {
    bp_[0xFE] = 0xFFFFFF;
    bp_[0x22] = 0x0606; // One pixel for both lines and points.
    // Preserve RGBA for streams that don't initialize the TEV swap tables.
    for (unsigned i=0; i<4; ++i) {
        bp_[0xF6+2*i] = 0x4;
        bp_[0xF7+2*i] = 0xE;
    }
    renderer_.Clear({0,0,0,1});
}

std::string Display::DescribeState() const {
    const auto generators = bp_[0] & 15;
    const auto stages = 1 + ((bp_[0] >> 10) & 15);
    std::string out = std::format(
        "BP genmode={:06X} depth={:06X} blend={:06X} alpha_test={:06X} pixel_format={:06X} copy={:06X}\n"
        "CP vcd={:08X}/{:08X} XF projection={:08X} matrix_index={:08X}/{:08X} dual={} texgens={} stages={}\n",
        bp_[0], bp_[0x40], bp_[0x41], bp_[0xF3], bp_[0x43], bp_[0x52],
        cp_[0x50], cp_[0x60], xf_[0x1026], xf_[0x1018], xf_[0x1019], xf_[0x1012], generators, stages);
    out += "XF ortho";
    for (unsigned i=0; i<6; ++i) out += std::format(" {}", std::bit_cast<float>(xf_[0x1020+i]));
    out += "\n";
    for (unsigned i=0; i<2; ++i)
        out += std::format("XF color{} ambient={:08X} material={:08X} rgb={:04X} alpha={:04X}\n",
                           i,xf_[0x100A+i],xf_[0x100C+i],xf_[0x100E + i],xf_[0x1010+i]);
    // Report raw copy parameters even if decoding the target format failed.
    out += std::format("EFB copy target={} origin=({},{}) source={}x{} address=0x{:08X} stride={} half_scale={}\n",
        bp_[0x52] & 0x4000 ? "XFB" : "texture", bp_[0x49] & 1023, (bp_[0x49] >> 10) & 1023,
        (bp_[0x4A] & 1023) + 1, ((bp_[0x4A] >> 10) & 1023) + 1, bp_[0x4B] << 5,
        (bp_[0x4D] & 1023) * 32, (bp_[0x52] >> 9) & 1);
    for (unsigned i = 0; i < std::min(generators, 8u); ++i) {
        const auto gen = xf_[0x1040+i];
        const auto matrix = detail::TextureMatrix(xf_[0x1018],xf_[0x1019],i);
        out += std::format("texgen[{}] XF[0x{:04X}]=0x{:08X} type={} source={} matrix={} post=0x{:08X}\n",
            i, 0x1040+i, gen, (gen>>4)&7, (gen>>7)&31, matrix, xf_[0x1050+i]);
        for (unsigned k = 0; k < 3; ++k) {
            const auto base = (matrix+k)*4;
            out += std::format("  row[{}]={:08X} {:08X} {:08X} {:08X}", k, xf_[base], xf_[base+1],
                               xf_[base+2], xf_[base+3]);
            if (xf_[0x1012]) {
                const auto post = 0x500 + ((xf_[0x1050+i]+k)&63)*4;
                out += std::format(" post={:08X} {:08X} {:08X} {:08X}", xf_[post], xf_[post+1],
                                   xf_[post+2], xf_[post+3]);
            }
            out += '\n';
        }
    }
    out+=std::format("BP line_point={:06X} ind_order={:06X} ind_scales={:06X}/{:06X}\n",
                     bp_[0x22],bp_[0x27],bp_[0x25],bp_[0x26]);
    for (unsigned i = 0; i < stages; ++i) {
        const auto order = (bp_[0x28+i/2] >> (12*(i%2))) & 0xFFF;
        out += std::format("tev[{}] color={:06X} alpha={:06X} order={:03X}", i, bp_[0xC0+2*i], bp_[0xC1+2*i], order);
        out += std::format(" raster={}",(order >> 7) & 7);
        if (bp_[0x10+i]) out+=std::format(" indirect={:06X}",bp_[0x10+i]);
        if (order & 64) {
            const auto unit = (order & 3) + (order & 4 ? 0x20 : 0);
            out += std::format(" map={} coord={} image={:06X} address=0x{:08X} mode={:06X}",
                               order&7, (order>>3)&7, bp_[0x88+unit], bp_[0x94+unit]<<5, bp_[0x80+unit]);
        }
        out += '\n';
    }
    return out;
}

void Display::Submit(Bytes packet, const VertexLayout& layout) {
    if (packet.empty()) throw std::invalid_argument("Missing GX command");
    const auto op = packet[0];
    if ((op == 0 || op == 0x48) && packet.size() == 1) return;
    if (op == 0x08 && packet.size() == 6) {
        const auto value = GxBig32(packet.data()+2);
        if (auto* profile = renderer_.Profile()) {
            ++profile->cpWrites;
            profile->cpChanges += cp_[packet[1]] != value;
        }
        cp_[packet[1]] = value;
        return;
    }
    if (op >= 0x20 && op <= 0x38 && !(op & 7) && packet.size() == 5) {
        const auto header = detail::Word(packet.data()+3);
        const auto start = header & 0xFFF, count = 1 + (header >> 12);
        if (start + count > 0x1000) throw std::runtime_error("Invalid indexed XF destination");
        auto data = Array(12+(op-0x20)/8,detail::Word(packet.data()+1),count*4);
        WriteXf(start, data, count);
        return;
    }
    if (op == 0x61 && packet.size() == 5) return WriteBp(GxBig32(packet.data() + 1));
    if (op == 0x10 && packet.size() >= 5) {
        const auto header = GxBig32(packet.data() + 1);
        const auto start = header & 0xFFFF, count = (header >> 16) + 1;
        if (start + count > xf_.size() || packet.size() != 5 + count * 4)
            throw std::runtime_error("Invalid GX XF write");
        WriteXf(start, packet.subspan(5), count);
        return;
    }
    const auto primitive = op & 0xF8;
    if ((primitive == 0x80 || (primitive >= 0x90 && primitive <= 0xB8)) &&
        packet.size() >= 3) return Draw(packet, layout);
    throw std::runtime_error(std::format("Unsupported display opcode 0x{:02X}", op));
}

void Display::WriteXf(unsigned start, Bytes data, unsigned count) {
    auto* profile = renderer_.Profile();
    if (profile) profile->xfWords += count;
    for (unsigned i = 0; i < count; ++i) {
        const auto value = GxBig32(data.data()+i*4);
        if (profile) profile->xfChanges += xf_[start+i] != value;
        xf_[start+i] = value;
    }
}

void Display::WriteBp(uint32_t word) {
    const auto reg = word >> 24;
    const auto mask = reg == 0xFE ? 0xFFFFFF : bp_[0xFE];
    const auto value = (bp_[reg] & ~mask) | (word & mask);
    if (auto* profile = renderer_.Profile()) {
        ++profile->bpWrites;
        profile->bpChanges += bp_[reg] != value;
    }
    bp_[reg] = value;
    if (reg != 0xFE) bp_[0xFE] = 0xFFFFFF;
    if (reg >= 0xE0 && reg < 0xE8) tev_[reg - 0xE0 + (value >> 23)*8] = value;
    if (reg == 0x65) {
        const auto offset = (value & 1023) * 512, size = ((value>>10)&2047)*32;
        if (!size || offset + size > 0x80000) throw std::runtime_error("Invalid GX palette load");
        const auto data = callbacks_.read(bp_[0x64] << 5, size);
        if (data.size() != size) throw std::runtime_error("GX palette exceeds RAM");
        palette_.resize(0x80000);
        valid_.resize(0x80000/32);
        std::ranges::copy(data,palette_.begin()+offset);
        std::fill_n(valid_.begin()+offset/32,size/32,1);
    }
    if (reg == 0x47 || reg == 0x48) callbacks_.token(value & 0xFFFF, reg == 0x48);
    if (reg == 0x45 && (value & 0xFF) == 2) callbacks_.finish();
    if (reg == 0x52) CopyEfb(value);
}

std::vector<uint8_t> Display::TakeLastFrame() {
    if (lastSnapshot_) {
        auto frame = D3D11Renderer::ReadSnapshot(*lastSnapshot_);
        lastSnapshot_.reset();
        return frame;
    }
    return std::move(lastFrame_);
}

void Display::InvalidateCopies(uint32_t address, uint32_t bytes, bool half) {
    const auto overlaps = [&](const TextureCopy& old) {
        return address < old.address + old.bytes && old.address < address + bytes;
    };
    if (const auto pending = pendingTexture_.lock(); pending && overlaps(pending->copy))
        pendingTexture_.reset();
    if (const auto full = fullTexture_.lock(); full && overlaps(full->copy)) {
        if (half && address == full->copy.address) {
            full->prefixOverwritten = true;
            full->composite.reset();
        } else {
            fullTexture_.reset();
        }
    }
}

void Display::CopyEfb(uint32_t control) {
    const auto width = renderer_.Width(), height = renderer_.Height();
    // A copy can change RAM inside a burst, including through a deferred
    // writeback. Revalidate ordinary textures for the rest of this burst.
    if (callbacks_.textureEpoch) copyEpoch_ = callbacks_.textureEpoch();
    if (control & 0x4000) {
        const auto copy = XfbCopy::Decode(bp_, control);
        // A disjoint XFB often separates the texture copy from its consumer.
        // A partial overwrite of the prefix makes the snapshot unsafe even
        // when the RAM queue still owns its producer.
        InvalidateCopies(copy.address, copy.bytes, false);
        if (bp_[0x49] || copy.width != width || copy.height != height)
            throw std::runtime_error("Display copy must cover the render target");
        auto snapshot = callbacks_.defer ? renderer_.Snapshot(false, false) : nullptr;
        if (snapshot && callbacks_.defer(copy.address, copy.bytes, true, [copy,snapshot](auto dst) {
                auto pixels = EncodeLinearXfb(copy, D3D11Renderer::ReadSnapshot(*snapshot));
                std::ranges::copy(pixels, dst.begin());
            })) {
            callbacks_.copy(copy, {});
            renderer_.Present();
            lastSnapshot_ = std::move(snapshot);
            lastFrame_.clear();
        } else {
            auto frame = renderer_.ReadRgba8();
            callbacks_.copy(copy, frame);
            renderer_.Present();
            lastSnapshot_.reset();
            lastFrame_ = std::move(frame);
        }
    } else {
        pendingTexture_.reset();
        const auto pixelFormat = bp_[0x43] & 7;
        const auto copy = TextureCopy::Decode(bp_, control, pixelFormat == 3);
        if ((copy.format != 4 && copy.format != 6) || pixelFormat > 1)
            throw std::runtime_error(std::format("Unsupported GX texture copy: EFB {} format 0x{:X} control 0x{:X}",
                                                 pixelFormat, copy.format, control));
        bool deferred = false;
        if (callbacks_.defer && copy.format == 6 && pixelFormat == 0 && !copy.x && !copy.y &&
            copy.sourceWidth == width && copy.sourceHeight == height && !((width | height) & 1) &&
            copy.stride == copy.rowBytes) {
            const bool half = copy.width != width;
            InvalidateCopies(copy.address, copy.bytes, half && !((copy.width | copy.height) & 3));
            auto pending = std::make_shared<PendingTexture>(copy, renderer_.Snapshot(half, true));
            deferred = callbacks_.defer(copy.address, copy.bytes, false, [pending](auto dst) {
                auto packed = pending->copy;
                // The GPU has already averaged and forced alpha to 255.
                packed.sourceWidth = packed.width;
                packed.sourceHeight = packed.height;
                packed.WriteColor(D3D11Renderer::ReadSnapshot(*pending->image),
                                  packed.width, packed.height, true, dst);
            });
            if (deferred) {
                pendingTexture_ = pending;
                if (!half) fullTexture_ = pending;
            }
        }
        if (!deferred) {
            InvalidateCopies(copy.address, copy.bytes, false);
            if (!callbacks_.textureDestination) throw std::runtime_error("No GX texture destination");
            auto dst = callbacks_.textureDestination(copy.address, copy.bytes);
            if (dst.size() != copy.bytes) throw std::runtime_error("GX texture copy outside RAM");
            copy.WriteColor(renderer_.ReadRgba8(), width, height, pixelFormat == 1, dst);
        }
    }
    if (control & 0x800) {
        const auto ar = bp_[0x4F], gb = bp_[0x50];
        renderer_.Clear({(ar & 255)/255.f, ((gb >> 8)&255)/255.f, (gb & 255)/255.f, ((ar >> 8)&255)/255.f});
    }
}
}
