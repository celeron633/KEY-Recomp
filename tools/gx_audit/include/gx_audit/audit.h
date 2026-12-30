// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "gx/command_processor.h"
#include "gx/texture.h"
#include <filesystem>
#include <map>
#include <string>
#include <string_view>

namespace key::gx::audit {
// Decode the requested single-texture BRRES entry using the GX texture decoder.
std::vector<uint8_t> ReadGfaTexture(std::span<const uint8_t> archive, std::string_view entry,
                                    const TextureImage& expected);
enum class Status { Missing, Partial, Dynamic, Untested, Tested };
enum class Source { Dol, Resource, Fifo };

struct Evidence {
    uint64_t count{};
    std::string example;
};
struct Row {
    std::array<Evidence,3> sources;
    uint64_t last{};
};
struct Report {
    // GENMODE, blend, alpha test and up to 16 pairs of TEV equations.
    using Pipeline = std::array<uint32_t,35>;
    std::map<Pipeline,uint64_t> pipelines;
    uint64_t untracked{};
    std::map<std::pair<Status,std::string>,Row> rows;
    std::map<std::string,uint64_t> totals;
    std::vector<std::string> inputs;
    std::string captureStop;
    std::vector<std::string> risks;
    std::vector<std::string> errors;
    uint64_t serial{};
    void Write(const std::filesystem::path& path) const;
};

// Count a feature at most once per call site, material, texture, draw or copy.
struct Sample {
    Report& report;
    Source source;
    std::string location;
    uint64_t id = ++report.serial;
    void Hit(Status status, std::string feature) const;
    void Primitive(unsigned op) const;
    void Texture(unsigned format) const;
    void Stages(unsigned count) const;
    void Tev(unsigned op, unsigned bias) const;
    void Swap(unsigned raster, unsigned texture) const;
    void Indirect(unsigned count) const;
    void IndirectOp(uint32_t word, unsigned count) const;
    void Blend(unsigned mode) const;
    void TexGen(unsigned type, unsigned sourceRow) const;
    void Vertex(const VertexLayout& layout) const;
};

class Fifo {
public:
    explicit Fifo(Report& report);
    // Receives complete, expanded packets from CommandProcessor.
    void Submit(std::span<const uint8_t> packet, const VertexLayout& layout);
private:
    Report& report_;
    std::array<uint32_t,256> bp_{};
    std::array<uint32_t,0x60> xf_{};
    uint64_t packets_{}, frames_{};
};
}
