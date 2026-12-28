#include "ppc_demo_common.h"

namespace mac::ppc_demos {

bool packageSimplePPCApp(const std::string& fragName,
                         const std::vector<uint32_t>& codeInsns,
                         const std::vector<uint8_t>& dataBytes,
                         const std::vector<std::pair<const char*, uint8_t>>& imps,
                         std::vector<uint8_t>& outDataFork,
                         ResourceFork& outRsrc) {
    std::vector<uint8_t> codeRaw;
    codeRaw.reserve(codeInsns.size() * 4u);
    for (uint32_t w : codeInsns) pushPEFBE32(codeRaw, w);

    std::string strTbl;
    auto addStr = [&](const std::string& s) -> uint32_t {
        uint32_t off = static_cast<uint32_t>(strTbl.size());
        strTbl.append(s); strTbl.push_back('\0');
        return off;
    };
    uint32_t libNameOff = addStr("InterfaceLib");
    std::vector<uint32_t> symOffs;
    for (const auto& imp : imps) symOffs.push_back(addStr(imp.first));

    std::vector<uint16_t> relocs = {0x4600u, static_cast<uint16_t>(0x4A00u | ((imps.size() - 1u) & 0x01FFu))};
    uint32_t relocInstrOff = 56u + 24u + static_cast<uint32_t>(imps.size()) * 4u + 12u;
    uint32_t loaderStrOff  = relocInstrOff + static_cast<uint32_t>(relocs.size()) * 2u;

    std::vector<uint8_t> ldr;
    pushPEFBE32(ldr, 1u); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 0xFFFFFFFFu); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 0xFFFFFFFFu); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, 1u); pushPEFBE32(ldr, static_cast<uint32_t>(imps.size()));
    pushPEFBE32(ldr, 1u); pushPEFBE32(ldr, relocInstrOff); pushPEFBE32(ldr, loaderStrOff);
    pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, libNameOff); pushPEFBE32(ldr, 0u); pushPEFBE32(ldr, 0u);
    pushPEFBE32(ldr, static_cast<uint32_t>(imps.size())); pushPEFBE32(ldr, 0u);
    ldr.push_back(0); ldr.push_back(0); pushPEFBE16(ldr, 0);
    for (size_t i = 0; i < imps.size(); ++i) {
        pushPEFBE32(ldr, (static_cast<uint32_t>(imps[i].second) << 24) | (symOffs[i] & 0x00FFFFFFu));
    }
    pushPEFBE16(ldr, 1u); pushPEFBE16(ldr, 0u);
    pushPEFBE32(ldr, static_cast<uint32_t>(relocs.size())); pushPEFBE32(ldr, 0u);
    for (uint16_t r : relocs) pushPEFBE16(ldr, r);
    ldr.insert(ldr.end(), strTbl.begin(), strTbl.end());

    uint32_t codeOff = 128u;
    uint32_t dataOff = codeOff + ((static_cast<uint32_t>(codeRaw.size()) + 15u) & ~15u);
    uint32_t ldrOff  = dataOff + ((static_cast<uint32_t>(dataBytes.size()) + 15u) & ~15u);

    outDataFork.clear();
    pushPEFBE32(outDataFork, PEFLoader::PEF_TAG1);
    pushPEFBE32(outDataFork, PEFLoader::PEF_TAG2);
    pushPEFBE32(outDataFork, PEFLoader::ARCH_PWPC);
    pushPEFBE32(outDataFork, 1u);
    pushPEFBE32(outDataFork, 0u); pushPEFBE32(outDataFork, 0u);
    pushPEFBE32(outDataFork, 0u); pushPEFBE32(outDataFork, 0u);
    pushPEFBE16(outDataFork, 3u); pushPEFBE16(outDataFork, 2u); pushPEFBE32(outDataFork, 0u);
    auto pushSec = [&](uint32_t sz, uint32_t off, uint8_t kind) {
        pushPEFBE32(outDataFork, 0xFFFFFFFFu); pushPEFBE32(outDataFork, 0u);
        pushPEFBE32(outDataFork, sz); pushPEFBE32(outDataFork, sz); pushPEFBE32(outDataFork, sz);
        pushPEFBE32(outDataFork, off);
        outDataFork.push_back(kind); outDataFork.push_back(1); outDataFork.push_back(4); outDataFork.push_back(0);
    };
    pushSec(static_cast<uint32_t>(codeRaw.size()),   codeOff, kPEFCodeSection);
    pushSec(static_cast<uint32_t>(dataBytes.size()), dataOff, kPEFUnpackedDataSection);
    pushSec(static_cast<uint32_t>(ldr.size()),       ldrOff,  kPEFLoaderSection);
    outDataFork.resize(codeOff, 0); outDataFork.insert(outDataFork.end(), codeRaw.begin(), codeRaw.end());
    outDataFork.resize(dataOff, 0); outDataFork.insert(outDataFork.end(), dataBytes.begin(), dataBytes.end());
    outDataFork.resize(ldrOff,  0); outDataFork.insert(outDataFork.end(), ldr.begin(), ldr.end());

    outRsrc = ResourceFork{};
    std::vector<uint8_t> cfrg;
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 1);
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 1);
    uint16_t mSz = static_cast<uint16_t>((43u + fragName.size() + 3u) & ~3u);
    pushPEFBE32(cfrg, PEFLoader::ARCH_PWPC);
    pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0); pushPEFBE32(cfrg, 0);
    pushPEFBE32(cfrg, 65536u); pushPEFBE16(cfrg, 0);
    cfrg.push_back(1); cfrg.push_back(1);
    pushPEFBE32(cfrg, 0u); pushPEFBE32(cfrg, static_cast<uint32_t>(outDataFork.size()));
    pushPEFBE32(cfrg, 0u); pushPEFBE16(cfrg, 0u); pushPEFBE16(cfrg, 0u);
    pushPEFBE16(cfrg, mSz);
    cfrg.push_back(static_cast<uint8_t>(fragName.size()));
    cfrg.insert(cfrg.end(), fragName.begin(), fragName.end());
    while (cfrg.size() < 32u + mSz) cfrg.push_back(0);
    outRsrc.addResource(fourCC("cfrg"), 0, cfrg, fragName);
    outRsrc.addResource(fourCC("HRES"), 0, {0x00, 0x01}, "HiRes");
    std::vector<uint8_t> sizeRes;
    pushPEFBE16(sizeRes, 0x5880u); pushPEFBE32(sizeRes, 4u * 1024u * 1024u); pushPEFBE32(sizeRes, 2u * 1024u * 1024u);
    outRsrc.addResource(fourCC("SIZE"), -1, sizeRes, "SIZE");
    return true;
}

} // namespace mac::ppc_demos
