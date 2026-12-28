#pragma once
#include "pef_loader.h"
#include "ppc_demo_apps.h"
#include "ppc_toolbox.h"
#include "resource_mgr.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mac::ppc_demos {

inline void pushPEFBE16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

inline void pushPEFBE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

// Minimal 32-bit Big-Endian PowerPC Assembler with symbolic forward/backward branches
struct PPCAsm {
    std::vector<uint32_t> code;
    std::unordered_map<std::string, size_t> labels;
    struct Fixup { size_t idx; std::string target; bool isCond; uint32_t bo; uint32_t bi; };
    std::vector<Fixup> fixups;

    void emit(uint32_t w) { code.push_back(w); }
    void label(const std::string& name) { labels[name] = code.size(); }

    void addi(uint32_t d, uint32_t a, int16_t simm)  { emit((14u << 26) | (d << 21) | (a << 16) | (static_cast<uint16_t>(simm))); }
    void addis(uint32_t d, uint32_t a, int16_t simm) { emit((15u << 26) | (d << 21) | (a << 16) | (static_cast<uint16_t>(simm))); }
    void li(uint32_t d, int16_t v)                   { addi(d, 0, v); }
    void lis(uint32_t d, int16_t v)                  { addis(d, 0, v); }
    void ori(uint32_t a, uint32_t s, uint16_t uimm)  { emit((24u << 26) | (s << 21) | (a << 16) | uimm); }
    void xoris(uint32_t a, uint32_t s, uint16_t u)   { emit((27u << 26) | (s << 21) | (a << 16) | u); }
    void andi_(uint32_t a, uint32_t s, uint16_t m)   { emit((28u << 26) | (s << 21) | (a << 16) | m); }
    void mulli(uint32_t d, uint32_t a, int16_t imm)  { emit((7u  << 26) | (d << 21) | (a << 16) | static_cast<uint16_t>(imm)); }
    void mr(uint32_t a, uint32_t s)                  { emit((31u << 26) | (s << 21) | (a << 16) | (s << 11) | (444u << 1)); }
    void add(uint32_t d, uint32_t a, uint32_t b)     { emit((31u << 26) | (d << 21) | (a << 16) | (b << 11) | (266u << 1)); }
    void subf(uint32_t d, uint32_t a, uint32_t b)    { emit((31u << 26) | (d << 21) | (a << 16) | (b << 11) | (40u << 1)); }
    void neg(uint32_t d, uint32_t a)                 { emit((8u  << 26) | (d << 21) | (a << 16)); } // subfic d, a, 0
    void divw(uint32_t d, uint32_t a, uint32_t b)    { emit((31u << 26) | (d << 21) | (a << 16) | (b << 11) | (491u << 1)); }
    void slwi(uint32_t a, uint32_t s, uint32_t n)    { emit((21u << 26) | (s << 21) | (a << 16) | (n << 11) | (0u << 6) | ((31u - n) << 1)); }
    void srwi(uint32_t a, uint32_t s, uint32_t n)    { emit((21u << 26) | (s << 21) | (a << 16) | ((32u - n) << 11) | (n << 6) | (31u << 1)); }
    void srwi16(uint32_t a, uint32_t s)              { emit((21u << 26) | (s << 21) | (a << 16) | (16u << 11) | (16u << 6) | (31u << 1)); }
    void lwz(uint32_t d, int16_t off, uint32_t a)    { emit((32u << 26) | (d << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void lwzx(uint32_t d, uint32_t a, uint32_t b)    { emit((31u << 26) | (d << 21) | (a << 16) | (b << 11) | (23u << 1)); }
    void lbz(uint32_t d, int16_t off, uint32_t a)    { emit((34u << 26) | (d << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void lhz(uint32_t d, int16_t off, uint32_t a)    { emit((40u << 26) | (d << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void lha(uint32_t d, int16_t off, uint32_t a)    { emit((42u << 26) | (d << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void stw(uint32_t s, int16_t off, uint32_t a)    { emit((36u << 26) | (s << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void stwu(uint32_t s, int16_t off, uint32_t a)   { emit((37u << 26) | (s << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void sth(uint32_t s, int16_t off, uint32_t a)    { emit((44u << 26) | (s << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void stb(uint32_t s, int16_t off, uint32_t a)    { emit((38u << 26) | (s << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void stbx(uint32_t s, uint32_t a, uint32_t b)    { emit((31u << 26) | (s << 21) | (a << 16) | (b << 11) | (215u << 1)); }
    void lfd(uint32_t d, int16_t off, uint32_t a)    { emit((50u << 26) | (d << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void stfd(uint32_t s, int16_t off, uint32_t a)   { emit((54u << 26) | (s << 21) | (a << 16) | static_cast<uint16_t>(off)); }
    void fadd(uint32_t d, uint32_t a, uint32_t b)    { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (21u << 1)); }
    void fsub(uint32_t d, uint32_t a, uint32_t b)    { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (20u << 1)); }
    void fmul(uint32_t d, uint32_t a, uint32_t c)    { emit((63u << 26) | (d << 21) | (a << 16) | (c << 6)  | (25u << 1)); }
    void fdiv(uint32_t d, uint32_t a, uint32_t b)    { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (18u << 1)); }
    void fmadd(uint32_t d, uint32_t a, uint32_t c, uint32_t b) { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (c << 6) | (29u << 1)); }
    void fmsub(uint32_t d, uint32_t a, uint32_t c, uint32_t b)  { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (c << 6) | (28u << 1)); }
    void fnmsub(uint32_t d, uint32_t a, uint32_t c, uint32_t b) { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (c << 6) | (30u << 1)); }
    void fsel(uint32_t d, uint32_t a, uint32_t c, uint32_t b)   { emit((63u << 26) | (d << 21) | (a << 16) | (b << 11) | (c << 6) | (23u << 1)); }
    void fsqrt(uint32_t d, uint32_t b)               { emit((63u << 26) | (d << 21) | (b << 11) | (22u << 1)); }
    void fsqrts(uint32_t d, uint32_t b)              { emit((59u << 26) | (d << 21) | (b << 11) | (22u << 1)); }
    void fmr(uint32_t d, uint32_t b)                 { emit((63u << 26) | (d << 21) | (b << 11) | (72u << 1)); }
    void fneg(uint32_t d, uint32_t b)                { emit((63u << 26) | (d << 21) | (b << 11) | (40u << 1)); }
    void fctiwz(uint32_t d, uint32_t b)              { emit((63u << 26) | (d << 21) | (b << 11) | (15u << 1)); }
    void fcmpu(uint32_t crfD, uint32_t a, uint32_t b){ emit((63u << 26) | (crfD << 23) | (a << 16) | (b << 11) | (0u << 1)); }
    void cmpwi(uint32_t a, int16_t simm)             { emit((11u << 26) | (a << 16) | static_cast<uint16_t>(simm)); }
    void cmpw(uint32_t a, uint32_t b)                { emit((31u << 26) | (a << 16) | (b << 11)); }
    void mflr(uint32_t d)                            { emit((31u << 26) | (d << 21) | (8u << 16) | (339u << 1)); }
    void mtctr(uint32_t s)                           { emit((31u << 26) | (s << 21) | (9u << 16) | (467u << 1)); }
    void bctrl()                                     { emit(0x4E800421u); }
    void blr()                                       { emit(0x4E800020u); }

    void b(const std::string& t)    { fixups.push_back({code.size(), t, false, 0, 0}); emit(0x60000000u); }
    void beq(const std::string& t)  { fixups.push_back({code.size(), t, true, 12, 2}); emit(0x60000000u); }
    void bne(const std::string& t)  { fixups.push_back({code.size(), t, true,  4, 2}); emit(0x60000000u); }
    void blt(const std::string& t)  { fixups.push_back({code.size(), t, true, 12, 0}); emit(0x60000000u); }
    void bge(const std::string& t)  { fixups.push_back({code.size(), t, true,  4, 0}); emit(0x60000000u); }
    void bgt(const std::string& t)  { fixups.push_back({code.size(), t, true, 12, 1}); emit(0x60000000u); }
    void ble(const std::string& t)  { fixups.push_back({code.size(), t, true,  4, 1}); emit(0x60000000u); }
    void bdnz(const std::string& t) { fixups.push_back({code.size(), t, true, 16, 0}); emit(0x60000000u); }
    // Local subroutine call (bl label) -- LK bit patched in resolve()
    std::vector<size_t> linkFixups;
    void bl(const std::string& t)   { linkFixups.push_back(code.size()); b(t); }

    // Genuine Apple CFM TVector call through RTOC (r2) slot offset
    void callTVector(int16_t tocOff) {
        lwz(12, tocOff, 2);
        lwz(0, 0, 12);
        mtctr(0);
        stw(2, 20, 1);
        lwz(2, 4, 12);
        bctrl();
        lwz(2, 20, 1);
    }

    bool resolve() {
        for (const auto& f : fixups) {
            auto it = labels.find(f.target);
            if (it == labels.end()) return false;
            int32_t delta = (static_cast<int32_t>(it->second) - static_cast<int32_t>(f.idx)) * 4;
            if (!f.isCond) {
                code[f.idx] = (18u << 26) | (static_cast<uint32_t>(delta) & 0x03FFFFFCu);
            } else {
                code[f.idx] = (16u << 26) | (f.bo << 21) | (f.bi << 16) | (static_cast<uint32_t>(delta) & 0xFFFCu);
            }
        }
        for (size_t idx : linkFixups) code[idx] |= 1u; // bl (LK = 1)
        return true;
    }
};


bool packageSimplePPCApp(const std::string& fragName,
                         const std::vector<uint32_t>& codeInsns,
                         const std::vector<uint8_t>& dataBytes,
                         const std::vector<std::pair<const char*, uint8_t>>& imps,
                         std::vector<uint8_t>& outDataFork,
                         ResourceFork& outRsrc);

} // namespace mac::ppc_demos
