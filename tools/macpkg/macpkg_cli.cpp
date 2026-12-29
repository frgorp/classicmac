#include "macpkg.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace {

bool readFile(const char* path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool writeFile(const char* path, const std::vector<uint8_t>& data) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    if (!data.empty()) f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return f.good();
}

uint32_t parse4CC(const char* s) {
    char c[4] = {' ', ' ', ' ', ' '};
    for (int i = 0; i < 4 && s[i]; ++i) c[i] = s[i];
    return mac::macpkg::fourCC(c[0], c[1], c[2], c[3]);
}

void usage() {
    std::fprintf(stderr,
        "Usage:\n"
        "  macpkg --build-suite <out_dir>\n"
        "  macpkg --macbin <data_file> <rsrc_file|-> <mac_name> <TYPE> <CREATOR> <out.bin>\n"
        "  macpkg --hfs <vol_name> <out.dsk> <file1> [file2 ...]\n");
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) { usage(); return 1; }
    std::string mode = argv[1];
    std::string err;

    if (mode == "--build-suite" && argc == 3) {
        if (!mac::macpkg::buildPackagedSuite(argv[2], err)) {
            std::fprintf(stderr, "macpkg error: %s\n", err.c_str());
            return 1;
        }
        std::printf("Built ClassicMac packaging suite in %s (HelloPPC.bin, ClassicMac_Apps.dsk)\n", argv[2]);
        return 0;
    }

    if (mode == "--macbin" && argc == 8) {
        mac::macpkg::PackagedFile pf;
        if (!readFile(argv[2], pf.dataFork)) { std::fprintf(stderr, "Failed to read %s\n", argv[2]); return 1; }
        if (std::string(argv[3]) != "-" && !readFile(argv[3], pf.resourceFork)) {
            std::fprintf(stderr, "Failed to read %s\n", argv[3]);
            return 1;
        }
        pf.name = argv[4];
        pf.fileType = parse4CC(argv[5]);
        pf.creator = parse4CC(argv[6]);
        auto bin = mac::macpkg::writeMacBinaryII(pf);
        if (!writeFile(argv[7], bin)) { std::fprintf(stderr, "Failed to write %s\n", argv[7]); return 1; }
        return 0;
    }

    if (mode == "--hfs" && argc >= 5) {
        std::vector<mac::macpkg::PackagedFile> files;
        for (int i = 4; i < argc; ++i) {
            mac::macpkg::PackagedFile pf;
            std::string p = argv[i];
            size_t slash = p.find_last_of("/\\");
            pf.name = (slash == std::string::npos) ? p : p.substr(slash + 1);
            if (!readFile(argv[i], pf.dataFork)) { std::fprintf(stderr, "Failed to read %s\n", argv[i]); return 1; }
            pf.iconY = 80;
            pf.iconX = static_cast<int16_t>(80 + (i - 4) * 100);
            files.push_back(std::move(pf));
        }
        std::vector<uint8_t> img;
        if (!mac::macpkg::buildHFSDiskImage(argv[2], files, img, err)) {
            std::fprintf(stderr, "macpkg error: %s\n", err.c_str());
            return 1;
        }
        if (!writeFile(argv[3], img)) { std::fprintf(stderr, "Failed to write %s\n", argv[3]); return 1; }
        return 0;
    }

    usage();
    return 1;
}
