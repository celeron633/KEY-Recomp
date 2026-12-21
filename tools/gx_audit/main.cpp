// SPDX-License-Identifier: GPL-3.0-only
#include "scan.h"
#include <algorithm>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
using namespace key::gx::audit;

namespace {
std::vector<uint8_t> Read(const fs::path& path) {
    const auto size=fs::file_size(path);
    if (size>128*1024*1024) throw std::runtime_error("Input exceeds 128 MiB");
    std::vector<uint8_t> data(size);
    if (!std::ifstream(path,std::ios::binary).read(reinterpret_cast<char*>(data.data()),size))
        throw std::runtime_error("Cannot read "+path.string());
    return data;
}

void Resources(Report& report, const fs::path& root) {
    std::vector<fs::path> paths;
    if (fs::is_regular_file(root)) paths.push_back(root);
    else for (const auto& file : fs::recursive_directory_iterator(root)) {
        if (!file.is_regular_file()) continue;
        const auto ext=file.path().extension();
        if (ext==".gfa" || ext==".arc" || ext==".tpl" || ext==".brres" || ext==".brtex" || ext==".brlyt")
            paths.push_back(file.path());
    }
    if (paths.empty()) throw std::runtime_error("No supported resources in "+root.string());
    std::ranges::sort(paths);
    for (const auto& path : paths) {
        const auto name=(root==path ? path.filename() : path.lexically_relative(root)).generic_string();
        try { ScanResource(report,Read(path),name); }
        catch (const std::exception& e) { report.errors.push_back(name+"  "+e.what()); }
    }
}
}

int main(int argc,char** argv) try {
    fs::path dol, resources, capture, symbols="prebuilt/RK5E01-functions.txt", output="local/gx-audit.md";
    for (int i=1; i<argc; ++i) {
        const std::string_view arg=argv[i];
        if (arg=="--help") {
            std::cout << "gx_audit [--dol file [--symbols file]] [--resources directory|file] "
                         "[--capture file.keyfifo] [--out report.md]\n"
                         "Default inputs: disc/DATA/sys/main.dol, " << symbols.generic_string()
                      << " and disc/DATA/files\n";
            return 0;
        }
        if (++i>=argc) throw std::runtime_error("Missing option value");
        if (arg=="--dol") dol=argv[i];
        else if (arg=="--symbols") symbols=argv[i];
        else if (arg=="--resources") resources=argv[i];
        else if (arg=="--capture") capture=argv[i];
        else if (arg=="--out") output=argv[i];
        else throw std::runtime_error("Unknown option "+std::string(arg));
    }
    if (dol.empty() && resources.empty() && capture.empty()) {
        dol="disc/DATA/sys/main.dol";
        resources="disc/DATA/files";
    }
    if (output.extension()!=".md") throw std::runtime_error("Output must be a .md report");
    Report report;
    if (!dol.empty()) {
        report.inputs.push_back(dol.generic_string());
        report.inputs.push_back(symbols.generic_string());
        std::ifstream names(symbols);
        if (!names) throw std::runtime_error("Cannot open "+symbols.string());
        ScanDol(report,Read(dol),names);
    }
    if (!resources.empty()) {
        report.inputs.push_back(resources.generic_string());
        Resources(report,resources);
    }
    if (!capture.empty()) {
        report.inputs.push_back(capture.generic_string());
        std::ifstream input(capture,std::ios::binary);
        if (!input) throw std::runtime_error("Cannot open "+capture.string());
        try { ScanCapture(report,input); }
        catch (const std::exception& e) { report.errors.push_back(capture.string()+"  "+e.what()); }
    }
    report.Write(output);
    std::cout << output << "  features=" << report.rows.size() << " errors=" << report.errors.size() << '\n';
    if (!report.errors.empty()) std::cerr << report.errors.front() << '\n';
    return report.errors.empty() ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << "gx_audit: " << e.what() << '\n';
    return 2;
}
