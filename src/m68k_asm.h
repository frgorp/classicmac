#pragma once

#include "resource_mgr.h"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace mac {

// Lightweight Motorola 68000 macro-assembler for generating genuine 68k Macintosh CODE resources
class M68kAsm {
public:
    void emit16(uint16_t w);
    void emit32(uint32_t l);
    void emitBytes(const void* data, size_t len);
    void emitPString(const std::string& s);
    void align2();

    uint32_t pos() const { return static_cast<uint32_t>(code_.size()); }
    void label(const std::string& name);

    // 68000 Instructions
    void nop() { emit16(0x4E71); }
    void rts() { emit16(0x4E75); }
    void trap(uint16_t aline) { emit16(aline); }

    void link(int areg, int16_t disp) { emit16(0x4E50 | (areg & 7)); emit16(static_cast<uint16_t>(disp)); }
    void unlk(int areg) { emit16(0x4E58 | (areg & 7)); }

    void moveq(int8_t imm, int dreg) { emit16(0x7000 | ((dreg & 7) << 9) | static_cast<uint8_t>(imm)); }
    void moveW_imm_to_sp(int16_t imm) { emit16(0x3F3C); emit16(static_cast<uint16_t>(imm)); } // MOVE.W #imm,-(SP)
    void moveL_imm_to_sp(uint32_t imm) { emit16(0x2F3C); emit32(imm); }                      // MOVE.L #imm,-(SP)
    void clrW_to_sp() { emit16(0x4267); }  // CLR.W -(SP) (reserve 2-byte Pascal return)
    void clrL_to_sp() { emit16(0x42A7); }  // CLR.L -(SP) (reserve 4-byte Pascal return)
    void tstW_from_sp() { emit16(0x4A5F); } // TST.W (SP)+
    void moveW_from_sp(int dreg) { emit16(0x301F | ((dreg & 7) << 9)); } // MOVE.W (SP)+,Dn
    void moveL_from_sp(int dreg) { emit16(0x201F | ((dreg & 7) << 9)); } // MOVE.L (SP)+,Dn
    void moveL_from_sp_a(int areg) { emit16(0x205F | ((areg & 7) << 9)); } // MOVEA.L (SP)+,An
    void moveW_d_to_sp(int dreg) { emit16(0x3F00 | (dreg & 7)); }        // MOVE.W Dn,-(SP)
    void moveL_d_to_sp(int dreg) { emit16(0x2F00 | (dreg & 7)); }        // MOVE.L Dn,-(SP)
    void moveL_a_to_sp(int areg) { emit16(0x2F08 | (areg & 7)); }        // MOVE.L An,-(SP)

    void moveW_imm_d(int16_t imm, int dreg) { emit16(0x303C | ((dreg & 7) << 9)); emit16(static_cast<uint16_t>(imm)); }
    void moveL_imm_d(uint32_t imm, int dreg) { emit16(0x203C | ((dreg & 7) << 9)); emit32(imm); }
    void moveW_d_d(int src, int dst) { emit16(0x3000 | ((dst & 7) << 9) | (src & 7)); }
    void moveL_d_d(int src, int dst) { emit16(0x2000 | ((dst & 7) << 9) | (src & 7)); }

    void moveW_a5_d(int16_t disp, int dreg) { emit16(0x302D | ((dreg & 7) << 9)); emit16(static_cast<uint16_t>(disp)); }
    void moveL_a5_d(int16_t disp, int dreg) { emit16(0x202D | ((dreg & 7) << 9)); emit16(static_cast<uint16_t>(disp)); }
    void moveL_a5_a(int16_t disp, int areg) { emit16(0x206D | ((areg & 7) << 9)); emit16(static_cast<uint16_t>(disp)); }
    void moveW_d_a5(int dreg, int16_t disp) { emit16(0x3B40 | (dreg & 7)); emit16(static_cast<uint16_t>(disp)); }
    void moveL_d_a5(int dreg, int16_t disp) { emit16(0x2B40 | (dreg & 7)); emit16(static_cast<uint16_t>(disp)); }
    void moveL_a_a5(int areg, int16_t disp) { emit16(0x2B48 | (areg & 7)); emit16(static_cast<uint16_t>(disp)); }
    void moveW_imm_a5(int16_t imm, int16_t disp) { emit16(0x3B7C); emit16(static_cast<uint16_t>(imm)); emit16(static_cast<uint16_t>(disp)); }
    void moveW_a5_to_sp(int16_t disp) { emit16(0x3F2D); emit16(static_cast<uint16_t>(disp)); }
    void moveL_a5_to_sp(int16_t disp) { emit16(0x2F2D); emit16(static_cast<uint16_t>(disp)); }
    void pea_a5(int16_t disp) { emit16(0x486D); emit16(static_cast<uint16_t>(disp)); }
    void lea_a5(int16_t disp, int areg) { emit16(0x41ED | ((areg & 7) << 9)); emit16(static_cast<uint16_t>(disp)); }

    // PC-relative addressing to labels (resolved at finalize!)
    void pea_pc(const std::string& target);
    void lea_pc(const std::string& target, int areg);
    void bra(const std::string& target);
    void bsr(const std::string& target);
    void beq(const std::string& target);
    void bne(const std::string& target);
    void blt(const std::string& target);
    void bgt(const std::string& target);
    void bge(const std::string& target);
    void ble(const std::string& target);
    void dbra(int dreg, const std::string& target);

    // Arithmetic / Logic
    void addW_d_d(int src, int dst) { emit16(0xD040 | ((dst & 7) << 9) | (src & 7)); }
    void subW_d_d(int src, int dst) { emit16(0x9040 | ((dst & 7) << 9) | (src & 7)); }
    void addW_imm_d(int16_t imm, int dreg) { emit16(0x0640 | (dreg & 7)); emit16(static_cast<uint16_t>(imm)); }
    void subW_imm_d(int16_t imm, int dreg) { emit16(0x0440 | (dreg & 7)); emit16(static_cast<uint16_t>(imm)); }
    void addW_d_a5(int dreg, int16_t disp) { emit16(0xD16D | ((dreg & 7) << 9)); emit16(static_cast<uint16_t>(disp)); }
    void addqW_a5(uint8_t imm, int16_t disp) { emit16(0x506D | ((imm & 7) << 9)); emit16(static_cast<uint16_t>(disp)); }
    void negW_d(int dreg) { emit16(0x4440 | (dreg & 7)); }
    void negW_a5(int16_t disp) { emit16(0x446D); emit16(static_cast<uint16_t>(disp)); }
    void cmpW_imm_d(int16_t imm, int dreg) { emit16(0x0C40 | (dreg & 7)); emit16(static_cast<uint16_t>(imm)); }
    void cmpW_imm_a5(int16_t imm, int16_t disp) { emit16(0x0C6D); emit16(static_cast<uint16_t>(imm)); emit16(static_cast<uint16_t>(disp)); }
    void cmpW_d_d(int src, int dst) { emit16(0xB040 | ((dst & 7) << 9) | (src & 7)); }
    void andW_imm_d(uint16_t imm, int dreg) { emit16(0x0240 | (dreg & 7)); emit16(imm); }
    void tstW_d(int dreg) { emit16(0x4A40 | (dreg & 7)); }
    void tstL_d(int dreg) { emit16(0x4A80 | (dreg & 7)); }
    void lsrW_imm_d(uint8_t cnt, int dreg) { emit16(0xE048 | ((cnt & 7) << 9) | (dreg & 7)); }
    void lslW_imm_d(uint8_t cnt, int dreg) { emit16(0xE148 | ((cnt & 7) << 9) | (dreg & 7)); }
    void swap(int dreg) { emit16(0x4840 | (dreg & 7)); }
    void extL(int dreg) { emit16(0x48C0 | (dreg & 7)); }

    // Package assembled 68000 machine code into a genuine Macintosh ResourceFork (CODE 0 + CODE 1)
    // Optionally embeds the hidden ClassicMac 'HRES' capability resource so the app utilizes 1024x684 mode!
    ResourceFork buildMacApp(uint32_t globalsBelowA5 = 1024, bool includeHiResHeader = false);

private:
    struct Fixup {
        uint32_t patchPos; // Where the 16-bit signed displacement lives
        uint32_t basePos;  // PC base for displacement
        std::string target;
    };

    std::vector<uint8_t> code_;
    std::unordered_map<std::string, uint32_t> labels_;
    std::vector<Fixup> fixups_;

    void emitBranch16(uint16_t opWord, const std::string& target);
};

// Built-in genuine Motorola 68000 Macintosh applications (all execute on our M68kCPU via A-line Traps!)
class Builtin68kApps {
public:
    static ResourceFork buildQuickDrawDemo();
    static ResourceFork buildBounceDemo();
    static ResourceFork buildMoireDemo();
    static ResourceFork buildHelloMacDemo();
    static ResourceFork buildWebBrowserApp();
};

} // namespace mac
