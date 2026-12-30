// SPDX-License-Identifier: GPL-3.0-only
#include "renderer_impl.h"
#include "../profile_timer.h"
#include <algorithm>
#include <bit>
#include <cstring>
#include <numeric>
#include <sstream>
#include <stdexcept>

namespace key::gx {
using dx11::Check;

ID3D11SamplerState* D3D11Renderer::Impl::Sampler(unsigned mode) {
    auto& sampler = samplers[mode & 31];
    if (!sampler) {
        const D3D11_TEXTURE_ADDRESS_MODE wrap[]{D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_WRAP,
            D3D11_TEXTURE_ADDRESS_MIRROR};
        if ((mode & 3) == 3 || ((mode >> 2) & 3) == 3) throw std::runtime_error("Invalid GX wrap mode");
        D3D11_SAMPLER_DESC s{};
        s.AddressU = wrap[mode & 3];
        s.AddressV = wrap[(mode >> 2) & 3];
        s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        s.Filter = mode & 16 ? D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_POINT;
        Check(device->CreateSamplerState(&s, &sampler), "Create sampler");
    }
    return sampler.Get();
}

void D3D11Renderer::Impl::Bind(const GxDrawState& state) {
    if (profile) {
        ++profile->binds;
        profile->indirectBinds += bool(state.indirect);
    }
    const auto b = state.blend;
    // The six-stage screen filter samples one EFB copy at four offsets,
    // then composites two masks. The quad itself is stationary.
    const auto& stages = state.tev.stages;
    const bool filter = motionTarget && stages[5][3] && !stages[6][3] &&
        stages[0][0] == 0x08FFF8 && stages[1][0] == 0x0808EF && stages[2][0] == 0x0808EF &&
        stages[3][0] == 0x0808EF && stages[4][0] == 0x08FFF0 && stages[5][0] == 0x08F80F &&
        state.images[0] && state.images[0] == state.images[1] && state.images[0] == state.images[2] &&
        state.images[0] == state.images[3];
    auto& blend = blends[(b & 0xFFF) | (filter << 12) | (bool(motionTarget) << 13)];
    if (!blend) {
        const D3D11_BLEND factors[]{D3D11_BLEND_ZERO,D3D11_BLEND_ONE,D3D11_BLEND_SRC_COLOR,
            D3D11_BLEND_INV_SRC_COLOR,D3D11_BLEND_SRC_ALPHA,D3D11_BLEND_INV_SRC_ALPHA,
            D3D11_BLEND_DEST_ALPHA,D3D11_BLEND_INV_DEST_ALPHA};
        const unsigned src = b>>8 & 7, dst = b>>5 & 7;
        D3D11_BLEND_DESC desc{};
        auto& rt = desc.RenderTarget[0];
        rt.BlendEnable = b & 1;
        rt.SrcBlend = src == 2 ? D3D11_BLEND_DEST_COLOR : src == 3 ? D3D11_BLEND_INV_DEST_COLOR : factors[src];
        rt.DestBlend = factors[dst];
        rt.BlendOp = D3D11_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D11_BLEND_ONE;
        rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask = ((b & 8) ? 7 : 0) | ((b & 16) ? 8 : 0);
        if (motionTarget) {
            desc.IndependentBlendEnable = TRUE;
            auto& mv = desc.RenderTarget[1];
            mv = rt;
            // Fragment alpha selects either the new motion or the previous
            // layer. Never blend two group IDs together.
            mv.BlendEnable = rt.BlendEnable && src == 4 && dst == 5;
            mv.RenderTargetWriteMask = (b & 8) && !filter ? D3D11_COLOR_WRITE_ENABLE_ALL : 0;
        }
        Check(device->CreateBlendState(&desc, &blend), "Create blend state");
    }
    auto& depth = depths[state.depth & 31];
    if (!depth) {
        D3D11_DEPTH_STENCIL_DESC desc{};
        desc.DepthEnable = state.depth & 1;
        desc.DepthWriteMask = (state.depth & 16) ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        desc.DepthFunc = D3D11_COMPARISON_FUNC(1 + ((state.depth >> 1) & 7));
        Check(device->CreateDepthStencilState(&desc, &depth), "Create depth state");
    }
    context->OMSetDepthStencilState(depth.Get(), 0);
    context->OMSetBlendState(blend.Get(), nullptr, 0xFFFFFFFF);
    context->UpdateSubresource(uniforms.Get(), 0, nullptr, &state.tev, 0, 0);
    ID3D11ShaderResourceView* srvs[TextureSlots]{};
    ID3D11SamplerState* filters[TextureSlots]{};
    for (unsigned i=0; i<MaxTevStages; ++i) {
        if (!state.tev.stages[i][3]) break;
        if (state.images[i]) srvs[i] = state.images[i]->view.Get();
        filters[i] = Sampler(state.modes[i]);
    }
    if (const auto& ind=state.indirect) {
        context->PSSetShader(current->indirect.Get(),nullptr,0);
        context->UpdateSubresource(indirectUniforms.Get(),0,nullptr,&ind->params,0,0);
        for (unsigned i=0; i<MaxIndirectStages; ++i) {
            if (!ind->images[i]) continue;
            srvs[MaxTevStages+i]=ind->images[i]->view.Get();
            filters[MaxTevStages+i]=Sampler(ind->modes[i]);
        }
    } else {
        const auto variant = !stages[1][3] ? 0 : !stages[2][3] ? 1 : 2;
        context->PSSetShader(current->modulate[variant].Get(), nullptr, 0);
    }
    context->PSSetShaderResources(0, TextureSlots, srvs);
    context->PSSetSamplers(0, TextureSlots, filters);
}

template<class T>
UINT D3D11Renderer::Impl::Stream(StreamBuffer& stream, std::span<const T> data, D3D11_BIND_FLAG bind) {
    auto& [buffer, capacity, cursor] = stream;
    const UINT count = data.size();
    if (count > capacity) {
        D3D11_BUFFER_DESC desc{};
        // Reserve room for many small GX packets. Do not rename a large
        // dynamic resource for every subsequent three-vertex draw.
        desc.ByteWidth = UINT(sizeof(T)) * std::bit_ceil(std::max(count, 32768u));
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.BindFlags = bind;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ComPtr<ID3D11Buffer> next;
        Check(device->CreateBuffer(&desc, nullptr, &next), "Create geometry buffer");
        buffer = std::move(next);
        capacity = desc.ByteWidth / sizeof(T);
        cursor = 0;
        if (bind == D3D11_BIND_INDEX_BUFFER) {
            context->IASetIndexBuffer(buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
        } else {
            const UINT stride = sizeof(T), offset = 0;
            context->IASetVertexBuffers(&stream == &motionStream ? 1 : 0, 1, buffer.GetAddressOf(), &stride, &offset);
        }
    }
    // Only append to unused storage. At wrap, DISCARD allows the driver
    // to keep the old contents alive for draws still in flight.
    if (count > capacity - cursor) cursor = 0;
    const auto mode = cursor ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD;
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(context->Map(buffer.Get(), 0, mode, 0, &mapped), "Map geometry buffer");
    std::memcpy(static_cast<T*>(mapped.pData) + cursor, data.data(), data.size_bytes());
    context->Unmap(buffer.Get(), 0);
    const UINT start = cursor;
    cursor += count;
    return start;
}

void D3D11Renderer::Impl::Draw(std::span<const ScreenVertex> vertices, std::span<const uint16_t> elements) {
    detail::ProfileTimer timer(profile, &DrawProfile::submit);
    if (vertices.empty()) return;
    const auto base = Stream(vertexStream, vertices, D3D11_BIND_VERTEX_BUFFER);
    if (motionTarget) {
        // Identical allocation sizes and wrap points keep both IA slots
        // aligned even across indexed batches and oversized packets.
        if (motionBatch.empty()) motionBatch.resize(vertices.size()); // Direct Submit has no history.
        if (motionBatch.size() != vertices.size()) throw std::logic_error("Mismatched GX motion batch");
        const auto start = Stream(motionStream, std::span<const MotionVertex>(motionBatch), D3D11_BIND_VERTEX_BUFFER);
        if (start != base) throw std::logic_error("Misaligned GX motion stream");
        motionBatch.clear();
    }
    if (elements.empty()) {
        context->Draw(vertices.size(), base);
    } else {
        const auto start = Stream(indexStream, elements, D3D11_BIND_INDEX_BUFFER);
        context->DrawIndexed(elements.size(), start, base);
    }
    resolveDirty = nativeDirty = true;
    ++stats.draws;
    if (profile) {
        profile->vertexBytes += vertices.size_bytes();
        profile->indexBytes += elements.size_bytes();
    }
}

bool D3D11Renderer::Impl::Matches(const GxDrawState& state) const {
    // Compare float bit patterns and exclude the constant buffer's tail padding.
    constexpr auto bytes = offsetof(TevParameters, swapTables) + sizeof(uint32_t);
    return state.cull == batchState.cull && state.clipX == batchState.clipX && state.blend == batchState.blend &&
           state.depth == batchState.depth && state.images == batchState.images &&
           state.modes == batchState.modes && !std::memcmp(&state.tev, &batchState.tev, bytes) &&
           (state.indirect==batchState.indirect || (state.indirect && batchState.indirect &&
                                                    *state.indirect==*batchState.indirect));
}

void D3D11Renderer::Impl::Flush() {
    if (batch.empty()) return;
    Draw(batch, indices);
    batch.clear();
    indices.clear();
    batchState.images = {};
    batchState.indirect.reset();
}

namespace {
void AppendIndices(std::vector<uint16_t>& indices, unsigned base, unsigned count, TriangleTopology topology) {
    // A batch stays non-indexed until a packet actually shares vertices.
    if (topology == TriangleTopology::List) {
        if (indices.empty()) return;
        const auto start = indices.size();
        indices.resize(start + count);
        std::iota(indices.begin() + start, indices.end(), base);
        return;
    }
    if (indices.empty() && base) {
        indices.resize(base);
        std::iota(indices.begin(), indices.end(), 0u);
    }
    for (unsigned i = 2; i < count; ++i) {
        const auto last = base + i;
        if (topology == TriangleTopology::Fan) {
            indices.push_back(base);
            indices.push_back(last - 1);
        } else {
            indices.push_back(last - 2 + (i & 1));
            indices.push_back(last - 1 - (i & 1));
        }
        indices.push_back(last);
    }
}
}

void D3D11Renderer::Impl::Append(std::span<const ScreenVertex> vertices, const GxDrawState& state,
                                TriangleTopology topology, std::span<const MotionVertex> motion) {
    if (vertices.empty() || state.cull == CullMode::All) return;
    if (topology == TriangleTopology::List) {
        if (vertices.size() % 3) throw std::invalid_argument("Incomplete GX triangle");
    } else {
        if (vertices.size() < 3) return;
        if (vertices.size() > UINT16_MAX) throw std::invalid_argument("GX vertex count exceeds 16 bits");
        if (vertices.size() == 3) topology = TriangleTopology::List;
    }
    // Flush before rebasing. Larger GX packets use their own zero-based draw.
    constexpr size_t limit = 8192;
    static_assert(limit <= UINT16_MAX);
    if (!batch.empty() && (batch.size() + vertices.size() > limit || !Matches(state))) Flush();
    if (motionTarget) {
        const auto blend = state.blend;
        const unsigned src = (blend >> 8) & 7, dst = (blend >> 5) & 7;
        const bool opaque = !(blend & 1) || (src == 1 && dst == 0);
        const bool alpha = src == 4 && dst == 5;
        if (motion.empty() || (!opaque && !alpha)) {
            motionBatch.resize(motionBatch.size() + vertices.size());
        } else {
            for (auto m : motion) {
                if (!opaque) m.group = -m.group;
                motionBatch.push_back(m);
            }
        }
    }
    if (batch.empty()) {
        detail::ProfileTimer timer(profile, &DrawProfile::bind, &DrawProfile::batch);
        // Bind while the originating FIFO command still owns diagnostics.
        const auto cull = static_cast<size_t>(state.cull);
        if (state.clipX < 1) {
            const LONG w = width * quality.scale, h = height * quality.scale;
            const LONG margin = LONG((1 - std::max(0.f,state.clipX)) * .5f * w + .5f);
            const D3D11_RECT clip{margin,0,w-margin,h};
            context->RSSetScissorRects(1,&clip);
            context->RSSetState(clippedRasterizers.at(cull).Get());
        } else {
            context->RSSetState(rasterizers.at(cull).Get());
        }
        Bind(state);
        timer.Next(nullptr);
        if (vertices.size() >= limit) {
            AppendIndices(indices, 0, vertices.size(), topology);
            Draw(vertices, indices);
            indices.clear();
            return;
        }
        batchState = state;
    }
    AppendIndices(indices, batch.size(), vertices.size(), topology);
    batch.insert(batch.end(), vertices.begin(), vertices.end());
}

void D3D11Renderer::Submit(std::span<const uint8_t> packet, const VertexLayout& layout) {
    if (packet.empty()) throw std::invalid_argument("Empty GX packet");
    const uint8_t op = packet[0];
    if ((op == 0 || op == 0x48) && packet.size() == 1) return;
    if (op == 8 && packet.size() == 6) {
        const auto reg = packet[1];
        if (reg == 0x50 || reg == 0x60 || (reg >= 0x70 && reg <= 0x97 && (reg & 15) < 8)) return;
    }
    if ((op & 0xF8) != 0x90 || packet.size() < 3) {
        std::ostringstream message;
        // Version 1 FIFO captures compare this diagnostic verbatim.
        message << "Unsupported KEYGX DX11 packet 0x" << std::hex << unsigned(op);
        throw std::runtime_error(message.str());
    }
    constexpr UINT DirectStride = 12;
    // VCD direct POS + CLR0, VAT XY/F32 + RGBA/RGBA8.
    if (layout.low != 0x2200 || layout.high || (layout.a & 0x1E00F) != 0x16008)
        throw std::runtime_error("DX11 requires direct XY/F32 and RGBA8");
    const UINT count = (UINT(packet[1]) << 8) | packet[2];
    if (count % 3 || packet.size() != 3 + count * DirectStride)
        throw std::runtime_error("Invalid triangle list");
    std::vector<ScreenVertex> vertices(count);
    for (UINT i = 0; i < count; ++i) {
        const auto* p = packet.data() + 3 + i * DirectStride;
        vertices[i].x = std::bit_cast<float>(GxBig32(p));
        vertices[i].y = std::bit_cast<float>(GxBig32(p + 4));
        std::memcpy(vertices[i].rgba.data(), p + 8, 4);
    }
    impl_->Flush();
    impl_->context->RSSetState(impl_->rasterizers[0].Get());
    impl_->context->PSSetShader(impl_->current->pixel.Get(), nullptr, 0);
    impl_->context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    impl_->context->OMSetDepthStencilState(nullptr, 0);
    impl_->Draw(vertices);
}

std::shared_ptr<GpuTexture> D3D11Renderer::Upload(uint32_t w, uint32_t h, std::span<const uint8_t> rgba) {
    if (!w || !h || w > 1024 || h > 1024 || rgba.size() != w * h * 4)
        throw std::runtime_error("Invalid GX quad texture extent");
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const D3D11_SUBRESOURCE_DATA data{rgba.data(), w * 4, 0};
    ComPtr<ID3D11Texture2D> image;
    auto texture = std::make_shared<GpuTexture>();
    Check(impl_->device->CreateTexture2D(&desc, &data, &image), "Upload GX texture");
    Check(impl_->device->CreateShaderResourceView(image.Get(), nullptr, &texture->view), "Bind GX texture");
    ++impl_->stats.uploads;
    impl_->stats.uploadBytes += rgba.size();
    return texture;
}

void D3D11Renderer::DrawTriangles(std::span<const ScreenVertex> vertices, const GxDrawState& state,
                                 TriangleTopology topology, std::span<const MotionVertex> motion) {
    if (!motion.empty() && motion.size() != vertices.size())
        throw std::invalid_argument("GX motion vertex count mismatch");
    auto* profile = impl_->profile;
    detail::ProfileTimer timer(profile, &DrawProfile::batch);
    // Draw also runs outside Append, e.g. the last flush before an EFB copy.
    const auto submitted = profile ? profile->submit : DrawProfile::Duration{};
    impl_->Append(vertices, state, topology, motion);
    if (profile) profile->batch -= profile->submit - submitted;
}
}
