// Packages compiled freestanding 32-bit BE PowerPC code (.text bytes) for
// Iron Crusade: Sector 40K into:
//   - <outDir>/IronCrusade_40K.pef  (raw Apple 'Joy!peff' PowerPC PEF binary)
//   - <outDir>/IronCrusade_40K.bin  (MacBinary II PowerPC PEF app)
//   - <outDir>/IronCrusade_40K.dsk  (1.44 MB mountable HFS volume!)
// Reuses ClassicMac's clean-room ResourceFork + MacBinary II + HFS writers in tools/macpkg!

#include "macpkg.h"
#include "resource_mgr.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace {

inline void pushBE16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

inline void pushBE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

std::vector<uint8_t> readBinFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
}

bool writeBinFile(const std::string& path, const std::vector<uint8_t>& data) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(out);
}

std::vector<uint8_t> buildHelmetICNHash() {
    // Clean-room 32x32 grimdark gothic visor helmet icon + mask (256 bytes)
    static const uint32_t kIcon[32] = {
        0x00000000u, 0x003FFC00u, 0x00FFFF00u, 0x01C00380u, 0x0387E1C0u, 0x071FF8E0u, 0x0E3FFC70u, 0x0E7FFE70u,
        0x1C700E38u, 0x1C67E638u, 0x1C7FFE38u, 0x1C3C3C38u, 0x1C181838u, 0x1C000038u, 0x0E0FF070u, 0x0E181870u,
        0x073BDCE0u, 0x03A5A5C0u, 0x01C00380u, 0x03E007C0u, 0x07F81FE0u, 0x0FE7E7F0u, 0x1FCFF3F8u, 0x3F9FF9FCu,
        0x3F3FFCFCu, 0x3E7FFE7Cu, 0x3E7FFE7Cu, 0x3C3FFC3Cu, 0x381FF81Cu, 0x10000008u, 0x00000000u, 0x00000000u
    };
    static const uint32_t kMask[32] = {
        0x00000000u, 0x003FFC00u, 0x00FFFF00u, 0x01FFFF80u, 0x03FFFFC0u, 0x07FFFFE0u, 0x0FFFFFF0u, 0x0FFFFFF0u,
        0x1FFFFFF8u, 0x1FFFFFF8u, 0x1FFFFFF8u, 0x1FFFFFF8u, 0x1FFFFFF8u, 0x1FFFFFF8u, 0x0FFFFFF0u, 0x0FFFFFF0u,
        0x07FFFFE0u, 0x03FFFFC0u, 0x01FFFF80u, 0x03FFFFC0u, 0x07FFFFE0u, 0x0FFFFFF0u, 0x1FFFFFF8u, 0x3FFFFFFCu,
        0x3FFFFFFCu, 0x3FFFFFFCu, 0x3FFFFFFCu, 0x3FFFFFFCu, 0x3FFFFFFCu, 0x1FFFFFF8u, 0x00000000u, 0x00000000u
    };
    std::vector<uint8_t> out;
    out.reserve(256);
    for (uint32_t r : kIcon) pushBE32(out, r);
    for (uint32_t r : kMask) pushBE32(out, r);
    return out;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "Usage: %s <guest_text.bin> <out_dir> [got2_off] [got2_words]\n", argv[0]);
        return 1;
    }
    std::vector<uint8_t> codeRaw = readBinFile(argv[1]);
    if (codeRaw.empty() || (codeRaw.size() & 3u) != 0u) {
        std::fprintf(stderr, "Invalid guest code binary: %s (%zu bytes)\n", argv[1], codeRaw.size());
        return 1;
    }
    std::string outDir = argv[2];
    uint32_t got2Off = (argc >= 4) ? static_cast<uint32_t>(std::strtoul(argv[3], nullptr, 0)) : 0u;
    uint32_t got2Words = (argc >= 5) ? static_cast<uint32_t>(std::strtoul(argv[4], nullptr, 0)) : 0u;

    // Exact InterfaceLib import order matching ImportSlotTable in iron_crusade_ppc_guest.cpp!
    static const char* kImports[] = {
        "InitGraf", "InitWindows", "InitCursor", "NewCWindow", "SetPort",
        "NewPtr", "DisposePtr", "WaitNextEvent", "GetMouse", "Button",
        "GetKeys", "TickCount", "CopyBits", "ExitToShell",
        "NewHandle", "DisposeHandle", "SndNewChannel", "SndPlay"
    };
    constexpr size_t kNumImps = sizeof(kImports) / sizeof(kImports[0]);

    // Data section = [main TVector (8B)] + [kNumImps * 4B import TVector pointers]
    std::vector<uint8_t> dataSec(8u + kNumImps * 4u, 0u);

    std::string strTbl;
    auto addStr = [&](const char* s) -> uint32_t {
        uint32_t off = static_cast<uint32_t>(strTbl.size());
        strTbl.append(s);
        strTbl.push_back('\0');
        return off;
    };
    uint32_t libNameOff = addStr("InterfaceLib");
    std::vector<uint32_t> symOffs;
    for (const char* s : kImports) symOffs.push_back(addStr(s));

    // Section 0 relocs (optional .got2 pointers into section 0 .rodata):
    //   0xA000|hi, lo = RelocSetPosition(got2Off)
    //   0x4000|(n-1)  = RelocBySectC run
    std::vector<uint16_t> relocs0;
    if (got2Words > 0u) {
        relocs0.push_back(static_cast<uint16_t>(0xA000u | ((got2Off >> 16) & 0x03FFu)));
        relocs0.push_back(static_cast<uint16_t>(got2Off & 0xFFFFu));
        uint32_t rem = got2Words;
        while (rem > 0u) {
            uint32_t chunk = (rem > 512u) ? 512u : rem;
            relocs0.push_back(static_cast<uint16_t>(0x4000u | ((chunk - 1u) & 0x01FFu)));
            rem -= chunk;
        }
    }
    // Section 1 relocs:
    //   0x4600 = RelocTVector8 (data[0]=codeBase, data[4]=dataBase)
    //   0x4A00 | (N-1) = RelocImportRun (data[8..8+4*N-1] = InterfaceLib TVectors)
    std::vector<uint16_t> relocs1 = {0x4600u, static_cast<uint16_t>(0x4A00u | ((kNumImps - 1u) & 0x01FFu))};

    uint32_t relocSecCount = relocs0.empty() ? 1u : 2u;
    uint32_t relocInstrOff = 56u + 24u + static_cast<uint32_t>(kNumImps) * 4u + relocSecCount * 12u;
    uint32_t loaderStrOff  = relocInstrOff + static_cast<uint32_t>(relocs0.size() + relocs1.size()) * 2u;

    std::vector<uint8_t> ldr;
    pushBE32(ldr, 1u); pushBE32(ldr, 0u);              // mainSection = 1, mainOffset = 0
    pushBE32(ldr, 0xFFFFFFFFu); pushBE32(ldr, 0u);     // init = none
    pushBE32(ldr, 0xFFFFFFFFu); pushBE32(ldr, 0u);     // term = none
    pushBE32(ldr, 1u); pushBE32(ldr, static_cast<uint32_t>(kNumImps));
    pushBE32(ldr, relocSecCount); pushBE32(ldr, relocInstrOff); pushBE32(ldr, loaderStrOff);
    pushBE32(ldr, 0u); pushBE32(ldr, 0u); pushBE32(ldr, 0u);
    // Import library descriptor (24 bytes)
    pushBE32(ldr, libNameOff); pushBE32(ldr, 0u); pushBE32(ldr, 0u);
    pushBE32(ldr, static_cast<uint32_t>(kNumImps)); pushBE32(ldr, 0u);
    ldr.push_back(0u); ldr.push_back(0u); pushBE16(ldr, 0u);
    // Import symbol entries (4 bytes each, class 2 = kPEFTVectorSymbol)
    for (size_t i = 0; i < kNumImps; ++i) {
        pushBE32(ldr, (2u << 24) | (symOffs[i] & 0x00FFFFFFu));
    }
    // Reloc headers (12 bytes each)
    if (!relocs0.empty()) {
        pushBE16(ldr, 0u); pushBE16(ldr, 0u);
        pushBE32(ldr, static_cast<uint32_t>(relocs0.size())); pushBE32(ldr, 0u);
    }
    pushBE16(ldr, 1u); pushBE16(ldr, 0u);
    pushBE32(ldr, static_cast<uint32_t>(relocs1.size()));
    pushBE32(ldr, static_cast<uint32_t>(relocs0.size()) * 2u);
    for (uint16_t r : relocs0) pushBE16(ldr, r);
    for (uint16_t r : relocs1) pushBE16(ldr, r);
    ldr.insert(ldr.end(), strTbl.begin(), strTbl.end());

    uint32_t codeOff = 128u;
    uint32_t dataOff = codeOff + ((static_cast<uint32_t>(codeRaw.size()) + 15u) & ~15u);
    uint32_t ldrOff  = dataOff + ((static_cast<uint32_t>(dataSec.size()) + 15u) & ~15u);

    std::vector<uint8_t> dataFork;
    pushBE32(dataFork, mac::macpkg::fourCC('J', 'o', 'y', '!'));
    pushBE32(dataFork, mac::macpkg::fourCC('p', 'e', 'f', 'f'));
    pushBE32(dataFork, mac::macpkg::fourCC('p', 'w', 'p', 'c'));
    pushBE32(dataFork, 1u);
    pushBE32(dataFork, 0u); pushBE32(dataFork, 0u);
    pushBE32(dataFork, 0u); pushBE32(dataFork, 0u);
    pushBE16(dataFork, 3u); pushBE16(dataFork, 2u); pushBE32(dataFork, 0u);
    auto pushSec = [&](uint32_t sz, uint32_t off, uint8_t kind) {
        pushBE32(dataFork, 0xFFFFFFFFu); pushBE32(dataFork, 0u);
        pushBE32(dataFork, sz); pushBE32(dataFork, sz); pushBE32(dataFork, sz);
        pushBE32(dataFork, off);
        dataFork.push_back(kind); dataFork.push_back(1u); dataFork.push_back(4u); dataFork.push_back(0u);
    };
    pushSec(static_cast<uint32_t>(codeRaw.size()), codeOff, 0u /* code */);
    pushSec(static_cast<uint32_t>(dataSec.size()), dataOff, 1u /* unpacked data */);
    pushSec(static_cast<uint32_t>(ldr.size()),     ldrOff,  4u /* loader */);
    dataFork.resize(codeOff, 0u); dataFork.insert(dataFork.end(), codeRaw.begin(), codeRaw.end());
    dataFork.resize(dataOff, 0u); dataFork.insert(dataFork.end(), dataSec.begin(), dataSec.end());
    dataFork.resize(ldrOff,  0u); dataFork.insert(dataFork.end(), ldr.begin(), ldr.end());

    const std::string fragName = "IronCrusade40K";
    const uint32_t creator = mac::macpkg::fourCC('I', 'R', '4', '0');

    mac::ResourceFork rf;
    std::vector<uint8_t> cfrg;
    pushBE32(cfrg, 0u); pushBE32(cfrg, 0u); pushBE32(cfrg, 1u);
    pushBE32(cfrg, 0u); pushBE32(cfrg, 0u); pushBE32(cfrg, 0u); pushBE32(cfrg, 0u);
    pushBE32(cfrg, 1u);
    uint16_t mSz = static_cast<uint16_t>((43u + fragName.size() + 3u) & ~3u);
    pushBE32(cfrg, mac::macpkg::fourCC('p', 'w', 'p', 'c'));
    pushBE32(cfrg, 0u); pushBE32(cfrg, 0u); pushBE32(cfrg, 0u);
    pushBE32(cfrg, 65536u); pushBE16(cfrg, 0u);
    cfrg.push_back(1u); cfrg.push_back(1u);
    pushBE32(cfrg, 0u); pushBE32(cfrg, static_cast<uint32_t>(dataFork.size()));
    pushBE32(cfrg, 0u); pushBE16(cfrg, 0u); pushBE16(cfrg, 0u);
    pushBE16(cfrg, mSz);
    cfrg.push_back(static_cast<uint8_t>(fragName.size()));
    cfrg.insert(cfrg.end(), fragName.begin(), fragName.end());
    while (cfrg.size() < 32u + mSz) cfrg.push_back(0u);
    rf.addResource(mac::macpkg::fourCC('c', 'f', 'r', 'g'), 0, cfrg, fragName);
    rf.addResource(mac::macpkg::fourCC('H', 'R', 'E', 'S'), 0, {0x00u, 0x01u}, "HiRes");

    std::vector<uint8_t> sizeRes;
    pushBE16(sizeRes, 0x5880u);
    pushBE32(sizeRes, 4u * 1024u * 1024u);
    pushBE32(sizeRes, 3u * 1024u * 1024u);
    rf.addResource(mac::macpkg::fourCC('S', 'I', 'Z', 'E'), -1, sizeRes, "SIZE");

    std::vector<uint8_t> bndl;
    pushBE32(bndl, creator); pushBE16(bndl, 0u); pushBE16(bndl, 1u);
    pushBE32(bndl, mac::macpkg::fourCC('F', 'R', 'E', 'F')); pushBE16(bndl, 0u); pushBE16(bndl, 0u); pushBE16(bndl, 128u);
    pushBE32(bndl, mac::macpkg::fourCC('I', 'C', 'N', '#')); pushBE16(bndl, 0u); pushBE16(bndl, 0u); pushBE16(bndl, 128u);
    rf.addResource(mac::macpkg::fourCC('B', 'N', 'D', 'L'), 128, bndl, "");

    std::vector<uint8_t> fref;
    pushBE32(fref, mac::macpkg::fourCC('A', 'P', 'P', 'L')); pushBE16(fref, 0u); fref.push_back(0u);
    rf.addResource(mac::macpkg::fourCC('F', 'R', 'E', 'F'), 128, fref, "");
    rf.addResource(mac::macpkg::fourCC('I', 'C', 'N', '#'), 128, buildHelmetICNHash(), fragName);

    std::vector<uint8_t> vers = {0x01u, 0x00u, 0x80u, 0x00u, 0x00u, 0x00u};
    const std::string sVer = "1.0";
    const std::string lVer = "Iron Crusade: Sector 40K (Native PPC)";
    vers.push_back(static_cast<uint8_t>(sVer.size())); vers.insert(vers.end(), sVer.begin(), sVer.end());
    vers.push_back(static_cast<uint8_t>(lVer.size())); vers.insert(vers.end(), lVer.begin(), lVer.end());
    rf.addResource(mac::macpkg::fourCC('v', 'e', 'r', 's'), 1, vers, "");

    mac::macpkg::PackagedFile app;
    app.name = "Iron Crusade 40K";
    app.fileType = mac::macpkg::fourCC('A', 'P', 'P', 'L');
    app.creator  = creator;
    app.finderFlags = 0x2000u;
    app.iconY = 80;
    app.iconX = 96;
    app.dataFork = std::move(dataFork);
    app.resourceFork = rf.serialize();

    const std::string pefPath = outDir + "/IronCrusade_40K.pef";
    if (!writeBinFile(pefPath, app.dataFork)) {
        std::fprintf(stderr, "Failed writing %s\n", pefPath.c_str());
        return 1;
    }

    const std::string binPath = outDir + "/IronCrusade_40K.bin";
    if (!writeBinFile(binPath, mac::macpkg::writeMacBinaryII(app))) {
        std::fprintf(stderr, "Failed writing %s\n", binPath.c_str());
        return 1;
    }

    const std::string readmeText =
        "Iron Crusade: Sector 40K\r"
        "========================\r"
        "Clean-room 1998 grimdark gothic sci-fi RTS compiled natively to\r"
        "32-bit Big-Endian PowerPC (Apple 'Joy!peff' CFM/PEF) with\r"
        "synthesized Sound Manager ('snd ') SFX.\r"
        "\r"
        "Controls:\r"
        "  1 / 2 / 3         : Allied / Solar Guard / Iron Crusade mode\r"
        "  Left-click / drag : Select unit or squad (up to 12)\r"
        "  Right-click / Opt : Smart Move / Attack\r"
        "  Arrows / WASD     : Pan camera (or click minimap)\r"
        "  M/A/H/S           : Move / Attack-Move / Hold / Stop\r"
        "  B/T/D/V           : Drop Chapel or Motor Pool / Trooper / Dread / Servitor\r"
        "  R/C/K/E           : Solar Guard Rifle / Officer / Battle Tank / Artillery\r"
        "  O                 : Orbital Strike\r";
    mac::macpkg::PackagedFile readme;
    readme.name = "ReadMe.txt";
    readme.fileType = mac::macpkg::fourCC('T', 'E', 'X', 'T');
    readme.creator  = mac::macpkg::fourCC('t', 't', 'x', 't');
    readme.iconY = 80;
    readme.iconX = 210;
    readme.dataFork.assign(readmeText.begin(), readmeText.end());

    std::vector<uint8_t> hfsImg;
    std::string err;
    if (!mac::macpkg::buildHFSDiskImage("Iron Crusade 40K", {app, readme}, hfsImg, err, 1474560u)) {
        std::fprintf(stderr, "HFS build failed: %s\n", err.c_str());
        return 1;
    }
    const std::string dskPath = outDir + "/IronCrusade_40K.dsk";
    if (!writeBinFile(dskPath, hfsImg)) {
        std::fprintf(stderr, "Failed writing %s\n", dskPath.c_str());
        return 1;
    }

    std::printf("Packaged %s (%zu B PEF) -> %s, %s & %s (%zu B HFS)\n",
                app.name.c_str(), app.dataFork.size(), pefPath.c_str(),
                binPath.c_str(), dskPath.c_str(), hfsImg.size());
    return 0;
}
