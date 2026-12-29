# ClassicMac Implementer's Opcode & ABI Reference (Motorola 68000/68020 & PowerPC 32-Bit)

> **Goal of this document:** A human engineer should be able to open a blank C/C++/Rust file and write a working **Classic Macintosh (Mac OS 7.5.5) Motorola 68000/68020 + PowerPC G3/G4/G5 emulator** from this document alone — including exact bit-level instruction encodings, ALU flag formulas, addressing-mode decoding, real-world compiler/game quirks, executable loaders (`CODE 0` & PEF/CFM), Mixed Mode, and golden bring-up tests.
>
> Every encoding, formula, and real-world quirk below is verified directly against ClassicMac's production CPU cores ([src/m68k.cpp](../src/m68k.cpp), [src/ppc.cpp](../src/ppc.cpp), [src/pef_loader.cpp](../src/pef_loader.cpp)) running commercial & shareware Classic Mac software (**DinoPark Tycoon 1.1**, **Wolfenstein 3D 1.0.2 Fat**, **Speedometer 4.02 Fat**, **Shufflepuck Café 1.0**, **MacPaint 2.0**, and **MacWeb**).

---

## 0. Practical Emulation Tiers (What Actually Matters)

| Tier | Scope | Required for User-Space Mac OS HLE? | Required for Bare-Metal / Full System? |
| :--- | :--- | :---: | :---: |
| **Tier 1 — Core User ISA** | ~85–95% of dynamic instructions emitted by MPW, THINK C, CodeWarrior, MrC, GCC | **Yes** | **Yes** |
| **Tier 2 — Real-Life Compiler & Mac Quirk Ops** | 68020 scaled/indirect EAs, `MULS.L`/`DIVS.L`, 68020 bitfields, 32-bit `Bcc.L`; PPC `lmw`/`stmw`, `addc`/`adde`, `stfiwx`, `dcbz`, unaligned access, self-modifying code | **Yes** (commercial apps fail without these!) | **Yes** |
| **Tier 3 — Legacy / Optional / Hint Ops** | 68k `ABCD`/`SBCD`/`NBCD`/`PACK`/`UNPK`/`CAS`/`MOVEP`; PPC 601 `MQ`/`RTC`/`mcrxr`, optional `fsqrt`/`fsel`/`fres`/`frsqrte`, AltiVec prefetch hints (`dst`/`dss`/`VRSAVE`) | **Recommended** (hit by benchmarks & 1994–96 Fat binaries) | **Recommended** |
| **Tier 4 — Supervisor / MMU / Exception ISA** | 68k `MOVEC`/`PMOVE`/`PFLUSH`/`RTE`; PPC `mfmsr`/`mtmsr`/`rfi`/`DEC`/`DAR`/`DSISR`/`BAT` | **Stub only** (plus `A-Line` / `sc` HLE hooks) | **Yes** (see `baremetal/platform/ofw_ppc/`) |

---

# Part 1: Motorola 68000 / 68020 Emulator Blueprint

## 1.1 Architectural State & Memory Map

- **Endianness**: **Big-Endian** (MSB at lowest byte address).
- **Registers**:
  - `uint32_t D[8]` (`D0..D7`): Data registers. **Critical rule**: `.B` writes modify bits `7..0` only and preserve `31..8`; `.W` writes modify bits `15..0` only and preserve `31..16`.
  - `uint32_t A[8]` (`A0..A7`): Address registers (`A7` is active Stack Pointer `SP`; `A6` is frame pointer; `A5` is Classic Mac application globals / Jump Table base). **Critical rule**: writing `.W` to `An` **sign-extends bit 15 to bits `31..16`** and writes to `An` **NEVER alter CCR** (except `CMPA`).
  - `uint32_t USP`: User Stack Pointer (used by `MOVE USP`).
  - `uint32_t PC`: Program Counter (always even on 68000; mask with `& 0x00FFFFFF` in 24-bit Mac mode).
  - `uint16_t SR`: Status Register:

```text
Bit:  15  14  13  12  11  10   9   8   7   6   5   4   3   2   1   0
     [ T | 0 | S | 0 | 0 | I2| I1| I0| 0 | 0 | 0 | X | N | Z | V | C ]
      └── Supervisor Byte (0xFF00) ───────────┘   └── CCR (0x001F) ──┘
```
  - Reset state for user-space Mac apps: `SR = 0x0000` (or `0x2000` if supervisor-tolerant), `A7` at top of stack, `A5` pointing to the `A5` world.
- **24-Bit Classic Mac Address Masking**:
  - Classic Mac OS Memory Manager stores Handle flags in bits `31..24` (`0x80` locked, `0x40` purgeable, `0x20` resource). In 24-bit mode, mask every memory address and branch target with `addr & 0x00FFFFFFu`.
- **Unaligned Memory Accesses**:
  - Real 68000 hardware faults on odd-address `.W`/`.L` accesses; **68020+ allows unaligned accesses transparently**. Always allow unaligned `.W`/`.L` reads/writes so 1990s apps work cleanly.
- **Essential Classic Mac Low-Memory Globals** (accessed via absolute short `xxx.W`):
  - `$0108` `MemTop` (end of RAM), `$0118` `TheZone`, `$016A` `Ticks` (60 Hz counter), `$02A6` `SysZone`, `$02AA` `ApplZone`, `$0824` `ScrnBase`, `$0904` `CurrentA5`, `$0910` `CurApName` (Pascal string), `$0938` `AppParmHandle`.

---

## 1.2 Effective Address (EA) Encoding & 68020 Full-Format Decoder

Every EA is encoded as 6 bits: `mode = (op >> 3) & 7`, `reg = op & 7` (for `MOVE` destination, `mode = (op >> 6) & 7`, `reg = (op >> 9) & 7` — **swapped!**).

| `mode` | `reg` | Syntax | Byte Size / Behavior |
| :---: | :---: | :--- | :--- |
| `0` | `0..7` | `Dn` | Data register `D[reg]` |
| `1` | `0..7` | `An` | Address register `A[reg]` (`.B` illegal) |
| `2` | `0..7` | `(An)` | Memory at `A[reg]` |
| `3` | `0..7` | `(An)+` | Memory at `A[reg]`, then `A[reg] += (size == 1 && reg == 7) ? 2 : size` (**A7 byte quirk!**) |
| `4` | `0..7` | `-(An)` | `A[reg] -= (size == 1 && reg == 7) ? 2 : size`, then memory at `A[reg]` (**A7 byte quirk!**) |
| `5` | `0..7` | `(d16, An)` | `A[reg] + (int32_t)(int16_t)fetch16()` |
| `6` | `0..7` | `(An, Xn)` / 68020 Full | See extension word decoder below (`base = A[reg]`) |
| `7` | `0` | `xxx.W` | `(uint32_t)(int32_t)(int16_t)fetch16()` (sign-extended! `$8000..$FFFF` → `$FFFF8000..$FFFFFFFF`) |
| `7` | `1` | `xxx.L` | `fetch32()` |
| `7` | `2` | `(d16, PC)` | `basePC = PC; disp = (int16_t)fetch16(); return basePC + disp;` (**`basePC` is the address of the extension word!**) |
| `7` | `3` | `(PC, Xn)` / 68020 Full | Same extension word decoder as mode `6`, with `base = PC` (at the extension word!) |
| `7` | `4` | `#imm` | `.B`: `fetch16() & 0xFF` (consumes 2 bytes!); `.W`: `fetch16()`; `.L`: `fetch32()` |

### Exact 68020 Extension Word Decoder (Modes `6` and `7,3`)

MPW and CodeWarrior emit 68020 scaled and memory-indirect EAs to dereference Mac Handles (`(**h).field`) in a single instruction.

```text
Brief Format (bit 8 == 0):
  15   14..12   11   10..9   8    7..0
 [D/A | Xreg | W/L | Scale | 0 | disp8 (signed) ]

Full Format (bit 8 == 1, 68020+):
  15   14..12   11   10..9   8    7    6    5..4    3    2..0
 [D/A | Xreg | W/L | Scale | 1 | BS | IS | BDSize | 0 | I/IS ]
```

```c
uint32_t decodeIndexedEA(uint32_t baseRegVal) {
    uint16_t ext = fetch16();
    uint8_t  xreg   = (ext >> 12) & 7;
    bool     isA    = (ext & 0x8000) != 0;
    bool     isLong = (ext & 0x0800) != 0;
    int      scale  = (ext >> 9) & 3;               // *1, *2, *4, *8 (68020)
    uint32_t xval   = isA ? A[xreg] : D[xreg];
    int32_t  idx    = (isLong ? (int32_t)xval : (int16_t)(xval & 0xFFFF)) << scale;

    if ((ext & 0x0100) == 0) {                      // Brief format
        return baseRegVal + (int32_t)(int8_t)(ext & 0xFF) + (uint32_t)idx;
    }
    // 68020 Full format
    bool bs     = (ext & 0x0080) != 0;              // Base Suppress
    bool is     = (ext & 0x0040) != 0;              // Index Suppress
    int  bdSize = (ext >> 4) & 3;                   // 1=null, 2=word, 3=long
    int  iis    = ext & 7;                          // Indirection & outer disp
    int32_t bd = (bdSize == 2) ? (int16_t)fetch16() : (bdSize == 3 ? (int32_t)fetch32() : 0);
    int32_t od = ((iis & 3) == 2) ? (int16_t)fetch16() : (((iis & 3) == 3) ? (int32_t)fetch32() : 0);
    uint32_t base  = bs ? 0u : baseRegVal;
    uint32_t index = is ? 0u : (uint32_t)idx;

    if (iis == 0)       return base + (uint32_t)bd + index;                      // No indirection
    else if (iis <= 3)  return read32(base + (uint32_t)bd + index) + (uint32_t)od; // Pre-indexed ([bd,An,Xn],od)
    else                return read32(base + (uint32_t)bd) + index + (uint32_t)od; // Post-indexed ([bd,An],Xn,od)
}
```

---

## 1.3 Exact Condition Codes & ALU Flag Formulas

### Condition Codes (`cc = (op >> 8) & 0xF` for `Bcc`, `DBcc`, `Scc`, `TRAPcc`)

| `cc` | Mnemonic | Formula | `cc` | Mnemonic | Formula |
| :---: | :--- | :--- | :---: | :--- | :--- |
| `0x0` | `T` (True / `BRA`) | `true` | `0x8` | `VC` (Overflow Clear) | `!V` |
| `0x1` | `F` (False / `BSR` in `Bcc`) | `false` | `0x9` | `VS` (Overflow Set) | `V` |
| `0x2` | `HI` (Unsigned `>`) | `!C && !Z` | `0xA` | `PL` (Plus) | `!N` |
| `0x3` | `LS` (Unsigned `<=`) | `C || Z` | `0xB` | `MI` (Minus) | `N` |
| `0x4` | `CC` / `HS` (Unsigned `>=`) | `!C` | `0xC` | `GE` (Signed `>=`) | `N == V` |
| `0x5` | `CS` / `LO` (Unsigned `<`) | `C` | `0xD` | `LT` (Signed `<`) | `N != V` |
| `0x6` | `NE` (`!=`) | `!Z` | `0xE` | `GT` (Signed `>`) | `!Z && (N == V)` |
| `0x7` | `EQ` (`==`) | `Z` | `0xF` | `LE` (Signed `<=`) | `Z || (N != V)` |

### Exact Arithmetic Flag Formulas (`sz` = 1, 2, or 4 bytes; `msb = 1u << (sz*8 - 1)`, `mask = (sz==4 ? 0xFFFFFFFF : (1u<<(sz*8))-1)`)

- **`ADD` / `ADDX`** (`dst + src + (withX ? X : 0)`):
  - `res64 = (uint64_t)(dst & mask) + (uint64_t)(src & mask) + (withX && X ? 1 : 0)`
  - `res = (uint32_t)res64 & mask`
  - `C = X = (res64 > mask)`
  - `V = (((~(dst ^ src)) & (dst ^ res)) & msb) != 0`
  - `N = (res & msb) != 0`
  - `Z`: for `ADD`: `Z = (res == 0)`; for **`ADDX` (sticky Z!)**: `if (res != 0) Z = 0;` (NEVER sets `Z = 1`!)
- **`SUB` / `CMP` / `SUBX` / `NEG` / `NEGX`** (`dst - src - (withX ? X : 0)`):
  - `res64 = (uint64_t)(dst & mask) - (uint64_t)(src & mask) - (withX && X ? 1 : 0)`
  - `res = (uint32_t)res64 & mask`
  - `C = (res64 > mask)` (unsigned borrow); `X = C` **except `CMP`/`CMPA`/`CMPI`/`CMPM` MUST NOT modify `X`!**
  - `V = (((dst ^ src) & (dst ^ res)) & msb) != 0`
  - `N = (res & msb) != 0`
  - `Z`: normal `Z = (res == 0)`, except **`SUBX` / `NEGX` (sticky Z!)**: `if (res != 0) Z = 0;`
- **`MOVE` / `AND` / `OR` / `EOR` / `NOT` / `TST` / `MOVEQ` / `SWAP` / `EXT`**:
  - `N = (res & msb) != 0`, `Z = (res == 0)`, `V = 0`, `C = 0`, **`X` unchanged**. (`CLR` forces `N=0, Z=1, V=0, C=0`, `X` unchanged.)
- **Shifts & Rotates (`ASL`/`ASR`/`LSL`/`LSR`/`ROXL`/`ROXR`/`ROL`/`ROR`)**:
  - Register count is `D[cntReg] & 63` (mod 64, NOT mod 32!). Immediate count `0` encodes **`8`**. Memory shift is always `.W` by `1` bit.
  - **When `count == 0`**: `N/Z` set from value, `V = 0`, **`C = 0`** (for `ROXL`/`ROXR`: **`C = X`**!), and **`X` is ALWAYS unchanged!**
  - **`ASL` overflow (`V`)**: `V = 1` if the **MSB changed at ANY intermediate step** during the shift (not just comparing start vs end!).
  - **`ROL`/`ROR`**: `X` is **never modified**; `C` gets the last bit rotated around.
  - **`ASL`/`ASR`/`LSL`/`LSR`/`ROXL`/`ROXR` (`count > 0`)**: `C = X = last bit shifted out`. For `count >= bits`: `LSL`/`LSR`/`ASL` yield `0`, `ASR` fills with sign bit (`0` or `mask`).

---

## 1.4 Complete 68000 / 68020 Bit-Pattern Decode Table (Groups `0x0`–`0xF`)

Decode by top nibble `grp = (op >> 12) & 0xF`, plus `dreg = (op >> 9) & 7`, `opm = (op >> 6) & 7`, `mode = (op >> 3) & 7`, `reg = op & 7`, `sz = {0:1, 1:2, 2:4}[(op >> 6) & 3]`:

### Group `0x0` — Immediate ALU, Bit Ops, MOVEP, 68020 CAS/CMP2/MOVES
| Pattern (`op`) | Instruction | Exact Semantics & Quirks |
| :--- | :--- | :--- |
| `0x003C` / `0x007C` | `ORI #imm, CCR` / `SR` | `mode==7 && reg==4`; `.B` updates CCR (`& 0x1F`), `.W` updates full `SR` |
| `0x023C` / `0x027C` | `ANDI #imm, CCR` / `SR` | Same (`AND`) |
| `0x0A3C` / `0x0A7C` | `EORI #imm, CCR` / `SR` | Same (`XOR`) |
| `0000 sss0 zz mmm rrr` (`sss=0,1,2,3,5,6`, `zz!=3`) | `ORI`/`ANDI`/`SUBI`/`ADDI`/`EORI`/`CMPI #imm, <ea>` | `subop = (op>>8)&0xF`: `0=ORI, 2=ANDI, 4=SUBI, 6=ADDI, A=EORI, C=CMPI`. **Pitfall**: `0x0000` is `ORI.B #0, D0` — fault after 32 consecutive `0x0000` fetches to catch wild jumps into zeroed RAM! |
| `0000 1000 bb mmm rrr` | `BTST`/`BCHG`/`BCLR`/`BSET #imm, <ea>` | `bb=(op>>6)&3`: `0=BTST, 1=BCHG, 2=BCLR, 3=BSET`. Size is **`.L` (bit mod 32) if `mode==0`, else `.B` (bit mod 8)**! `Z = ((val & mask) == 0)`. |
| `0000 rrr1 bb mmm rrr` (`mode != 1`) | `BTST`/`BCHG`/`BCLR`/`BSET Dn, <ea>` | Bit index from `D[dreg]`; same `.L`/`.B` size rule. |
| `0000 rrr1 1dd 001 rrr` (`mode == 1`) | `MOVEP.W/L` | Alternating byte-strided (`+2`) memory-to-reg or reg-to-mem at `(d16, An)`. |
| `0000 1110 zz mmm rrr` (`zz != 3`) | `MOVES` (68010/020) | Extension word `[D/A:1][R:3][dr:1][0:11]`: transfers `Rn ↔ <ea>`. |
| `0000 0zz0 11 mmm rrr` (`zz=0,1,2`) | `CMP2` / `CHK2` (68020) | Extension word `[D/A:1][R:3][chk:1]`; reads `[lo, hi]` pair at `<ea>`; sets `Z = (v==lo || v==hi)`, `C = (v<lo || v>hi)`. |
| `0000 1zz0 11 mmm rrr` (`zz=1,2,3`) | `CAS.B/W/L Dc, Du, <ea>` (68020) | Extension word `[0:7][Du:3][0:3][Dc:3]`. Compares `<ea>` vs `D[Dc]` (sets flags); if equal writes `D[Du]`, else loads `<ea>` into `D[Dc]`. |
| `0x0CFC` / `0x0EFC` | `CAS2.W/L` (68020) | Dual atomic compare-and-swap with two extension words `[D/A:1][Rn:3][0:3][Du:3][0:3][Dc:3]`. |

### Groups `0x1`, `0x2`, `0x3` — `MOVE` & `MOVEA`
- `grp == 1` → `.B` (1B), `grp == 3` → `.W` (2B), `grp == 2` → `.L` (4B).
- Source EA is `(mode, reg)` = bits `5..0`. Destination EA is `(dstMode=(op>>6)&7, dstReg=(op>>9)&7)`.
- If `dstMode == 1` (`MOVEA`): sign-extend `.W` to 32 bits, write `A[dstReg]`, **do NOT change CCR**.
- Otherwise: read source first (applying src post-inc/pre-dec!), then decode & write dest, then set `N/Z`, clear `V/C`.

### Group `0x4` — Miscellaneous, Control Flow, Frames, MOVEM, 68020 32-bit MUL/DIV
| Pattern (`op`) | Instruction | Exact Semantics & Quirks |
| :--- | :--- | :--- |
| `0100 rrr1 11 mmm rrr` | `LEA <ea>, An` | `A[dreg] = calcEffectiveAddr(mode, reg)` (no CCR change). |
| `0100 rrr1 s0 mmm rrr` | `CHK.W/L <ea>, Dn` | `s=1` → `.W`, `s=0` → `.L` (68020). Sets `N=1` if `Dn<0`, `N=0` if `Dn>bound`. |
| `0x40C0..0x40FF` | `MOVE SR, <ea>` | Writes 16-bit `SR`. **Mac quirk**: allow in user mode (68000 behavior)! |
| `0x42C0..0x42FF` | `MOVE CCR, <ea>` | Writes `SR & 0x00FF` (68010/020). |
| `0x44C0..0x44FF` | `MOVE <ea>, CCR` | `SR = (SR & 0xFF00) | (read16 & 0x1F)`. |
| `0x46C0..0x46FF` | `MOVE <ea>, SR` | `SR = read16`. |
| `0x40xx`/`0x42xx`/`0x44xx`/`0x46xx`/`0x4Axx` (`zz != 3`) | `NEGX`/`CLR`/`NEG`/`NOT`/`TST` | `sub=(op>>8)&0xF`: `0=NEGX, 2=CLR, 4=NEG, 6=NOT, A=TST`. |
| `0x4800..0x483F` | `NBCD <ea>` | `0 - val - X` in packed BCD (sticky `Z`, sets `C=X`). |
| `0x4808..0x480F` | `LINK.L An, #d32` (68020) | `push32(A[reg]); A[reg] = A[7]; A[7] += (int32_t)fetch32();` |
| `0x4840..0x4847` | `SWAP Dn` | `D[reg] = (D[reg] >> 16) | (D[reg] << 16)`; sets `N/Z` on 32-bit result, clears `V/C`. |
| `0x4848..0x484F` | `BKPT #n` (68020) | No-op / debugger break. |
| `0x4840..0x487F` (`mode != 0,1`) | `PEA <ea>` | `push32(calcEffectiveAddr(mode, reg))` — ubiquitous for pushing string/rect pointers to Mac Toolbox! |
| `0x4880..0x4887` / `0x48C0..0x48C7` / `0x49C0..0x49C7` | `EXT.W` / `EXT.L` / **`EXTB.L` (020)** | Sign-extend 8→16 (`EXT.W`), 16→32 (`EXT.L`), or 8→32 (`EXTB.L`). |
| `0100 1d00 1s mmm rrr` (`mode != 0`) | `MOVEM.W/L` | `d=0` reg→mem, `d=1` mem→reg; `s=0` `.W`, `s=1` `.L`; followed by 16-bit `mask`. **CRITICAL**: (1) If `d=0 && mode==4` (`-(An)`), mask bits are **REVERSED** (`bit i` maps to register `15 - i`, i.e., `bit 0 = A7`, `bit 15 = D0`)! (2) If `d=1 && s=0`, each 16-bit word is **sign-extended to 32 bits** into BOTH `Dn` and `An`! |
| `0x4AC0..0x4AFF` (`op != 0x4AFC`) | `TAS <ea>` | Sets `N/Z` from byte, then sets bit 7 (`val | 0x80`). `0x4AFC` is `ILLEGAL`. |
| `0x4C00..0x4C3F` | **`MULU.L` / `MULS.L` (68020)** | Ext word: `dl=(ext>>12)&7, isSigned=(ext>>11)&1, is64=(ext>>10)&1, dh=ext&7`. Computes `D[dl] * src`: low 32 → `D[dl]`, if `is64` high 32 → `D[dh]`. Sets `V=1` if `!is64` and product overflows 32 bits! |
| `0x4C40..0x4C7F` | **`DIVU.L` / `DIVS.L` / `DIVUL.L` / `DIVSL.L` (68020)** | Ext word: `dq=(ext>>12)&7, isSigned=(ext>>11)&1, is64=(ext>>10)&1, dr=ext&7`. Dividend is `(D[dr]<<32)|D[dq]` if `is64` else 32-bit `D[dq]`. Quotient → `D[dq]`; if `dr != dq` remainder → `D[dr]`. On div-by-0 or overflow: `V=1`, regs unchanged. |
| `0x4E40..0x4E4F` | `TRAP #vector` | Software trap 0..15. |
| `0x4E50..0x4E57` / `0x4E58..0x4E5F` | `LINK.W An, #d16` / `UNLK An` | `LINK`: `push32(A[r]); A[r]=A[7]; A[7]+=(int16_t)fetch16();`. `UNLK`: `A[7]=A[r]; A[r]=pop32();`. |
| `0x4E60..0x4E6F` | `MOVE An, USP` / `MOVE USP, An` | `bit 3 == 0`: `USP = A[r]`; `bit 3 == 1`: `A[r] = USP`. |
| `0x4E70..0x4E77` | `RESET`(70), `NOP`(71), `STOP #imm`(72), `RTE`(73), **`RTD #d16`(74)**, `RTS`(75), `TRAPV`(76), `RTR`(77) | `RTD` (68010/020): pops 32-bit `PC`, then adds signed `d16` to `A[7]` (Pascal callee cleanup!). `RTE`: pops 16-bit `SR`, then 32-bit `PC`. `RTR`: pops 16-bit `CCR`, then 32-bit `PC`. |
| `0x4E7A` / `0x4E7B` | `MOVEC` (68010/020) | Consumes 16-bit extension word (`VBR`, `CACR`, etc.; safe stub in HLE). |
| `0x4E80..0x4EBF` / `0x4EC0..0x4EFF` | `JSR <ea>` / `JMP <ea>` | `JSR`: compute target EA *first* (note `PC` advances across ext words!), `push32(PC)`, `PC = target & 0x00FFFFFF`. |

### Groups `0x5`–`0xF`
- **`0x5` (`ADDQ`/`SUBQ`/`Scc`/`DBcc`/`TRAPcc`)**:
  - If `((op>>6)&3) == 3`:
    - `mode == 1`: **`DBcc Dn, d16`**: `basePC=PC; disp=(int16_t)fetch16(); if (!evalCond(cc)) { uint16_t c = (D[reg]&0xFFFF)-1; D[reg]=(D[reg]&0xFFFF0000)|c; if (c != 0xFFFF) PC = (basePC + disp) & 0x00FFFFFF; }`
    - `mode == 7 && reg in {2,3,4}`: **`TRAPcc` (68020)**: `reg=2` consumes 16-bit word, `reg=3` consumes 32-bit word, `reg=4` consumes 0.
    - Else: **`Scc <ea>`**: writes `0xFF` if `evalCond(cc)` else `0x00` (`.B`, no CCR change).
  - Else: **`ADDQ`** (`bit 8 == 0`) / **`SUBQ`** (`bit 8 == 1`), `imm = dreg ? dreg : 8`. On `An` (`mode == 1`), operates on full 32 bits with **no CCR change**.
- **`0x6` (`BRA`/`BSR`/`Bcc`)**:
  - `cc = (op>>8)&0xF`, `d8 = (int8_t)(op & 0xFF)`, `basePC = PC`.
  - Displacement: `d8 == 0` → `(int16_t)fetch16()`; **`d8 == -1` (`0xFF`, 68020!)** → `(int32_t)fetch32()`; else `(int32_t)d8`.
  - `cc == 1` (`BSR`): `push32(PC)` (the PC *after* fetching any extension words!), then `PC = (basePC + disp) & 0x00FFFFFF`.
  - `cc == 0` (`BRA`) or `evalCond(cc)`: `PC = (basePC + disp) & 0x00FFFFFF`.
- **`0x7` (`MOVEQ`)**: `D[dreg] = (int32_t)(int8_t)(op & 0xFF); setNZ_L; V=0; C=0;`.
- **`0x8` (`OR`, `DIVU.W`, `DIVS.W`, `SBCD`, `PACK`, `UNPK`)**:
  - `opm == 3` (`DIVU.W`) / `opm == 7` (`DIVS.W`): 32÷16 → `(rem16 << 16) | quot16` in `D[dreg]`. On div-by-0 or overflow (`q` doesn't fit in 16 bits): set `V=1`, `C=0`, **leave `D[dreg]` unchanged!**
  - `opm == 4 && mode in {0,1}`: `SBCD` (packed BCD subtract with `X`, sticky `Z`).
  - `opm == 5/6 && mode in {0,1}`: **`PACK` / `UNPK` (68020)** + 16-bit immediate adjustment word.
  - Else: `OR` (`opm < 4`: `<ea> | Dn → Dn`; `opm >= 4`: `Dn | <ea> → <ea>`).
- **`0x9` (`SUB`/`SUBA`/`SUBX`)** & **`0xD` (`ADD`/`ADDA`/`ADDX`)**:
  - `opm == 3` (`.W`, sign-extended!) / `opm == 7` (`.L`): `SUBA`/`ADDA` (no CCR change).
  - `(op & 0x0130) == 0x0100 && mode in {0,1}`: `SUBX`/`ADDX` (`mode=0` `Dy, Dx`; `mode=1` `-(Ay), -(Ax)` with A7 `.B` step-by-2 quirk, sticky `Z`!).
  - Else: `SUB`/`ADD`.
- **`0xA` (Mac OS A-Line Traps)**: See §1.5!
- **`0xB` (`CMP`/`CMPA`/`CMPM`/`EOR`)**:
  - `opm == 3` (`.W`, sign-extended!) / `opm == 7` (`.L`): `CMPA` (DOES set CCR!).
  - `opm < 3`: `CMP <ea>, Dn` (`Dn - <ea>`).
  - `opm >= 4 && mode == 1`: `CMPM (Ay)+, (Ax)+` (`*Ax - *Ay`, A7 `.B` step-by-2!).
  - `opm >= 4 && mode != 1`: `EOR Dn, <ea>`.
- **`0xC` (`AND`, `MULU.W`, `MULS.W`, `EXG`, `ABCD`)**:
  - `opm == 3` (`MULU.W`) / `opm == 7` (`MULS.W`): 16×16 → 32-bit `D[dreg]`, sets `N/Z` on 32-bit result, `V=C=0`.
  - `(op & 0x01F8) == 0x0140` (`EXG Dx, Dy`), `0x0148` (`EXG Ax, Ay`), `0x0188` (`EXG Dx, Ay`).
  - `opm == 4 && mode in {0,1}`: `ABCD` (packed BCD add with `X`, sticky `Z`).
  - Else: `AND`.
- **`0xE` (Shifts, Rotates & 68020 Bitfields)**:
  - If `opm == 3 || opm == 7` (`((op>>6)&3) == 3`):
    - If `op & 0x0800`: **68020 Bitfields (`BFTST=0, BFEXTU=1, BFCHG=2, BFEXTS=3, BFCLR=4, BFFFO=5, BFSET=6, BFINS=7`)**, `bfOp = (op >> 8) & 7`. Extension word: `[0:1][Dreg:3][Do:1][Offset:5][Dw:1][Width:5]`. If `Do=1`, `offset = (int32_t)D[Offset&7]` (**signed!** can be negative in memory!); if `Dw=1`, `width = D[Width&7] & 31`; **`width == 0` means `32`!** Bit 0 is MSB (`0x80` in memory, bit 31 in `Dn`). Register bitfields wrap modulo 32; memory bitfields compute `byteOff = floor(offset / 8)`, `bitInByte = offset - byteOff * 8`. Flags `N/Z` reflect the extracted (or inserted for `BFINS`) bitfield; `BFFFO` returns `offset + firstOneBitIndex` (or `offset + width` if all zero).
    - Else: 1-bit `.W` memory shift/rotate (`type=(op>>9)&3`: `0=AS, 1=LS, 2=ROX, 3=RO`; `isLeft=(op>>8)&1`).
  - Else: Register shift/rotate (`type=(op>>3)&3`, `isLeft=(op>>8)&1`, `isRegCount=(op>>5)&1`, `cnt = isRegCount ? (D[dreg]&63) : (dreg ? dreg : 8)`).
- **`0xF` (F-Line Coprocessor)**: 68881/68882 FPU (`0xF2xx`) / PMMU (`0xF0xx`). Almost all Classic Mac OS 7.5.5 non-FPU apps use A-Line SANE instead.

## 1.5 Booting a Real Classic Mac 68k Application (The `A5` World & A-Line ABI)

1. Load resource `CODE 0` from the app's resource fork. Its 16-byte header holds:
   `[aboveA5Size (u32), belowA5Size (u32), jtSize (u32), jtOffset (u32)]` (`jtOffset` is almost always `0x20` = 32).
2. Allocate `belowA5Size + aboveA5Size` bytes in the app heap; set `A5 = base + belowA5Size`, write `A5` into Low-Memory `CurrentA5 ($0904)`, and copy the Jump Table from `CODE 0 + 16` into `A5 + jtOffset`.
3. Each 8-byte unloaded Jump Table entry looks like `[codeOffset (u16), 0x3F3C (MOVE.W #segID, -(SP)), segID (u16), 0xA9F0 (_LoadSeg)]`.
4. Push a magic return sentinel (e.g., `0x00F00000` triggering `ExitToShell`) onto `A7`, set `PC = A5 + jtOffset + 2` (the `MOVE.W` of entry 0), and run!
5. When `0xA9F0` (`_LoadSeg`) fires: pop `segID`, load `CODE <segID>` (skipping its 4-byte `[firstJTEntry, numJTEntries]` header), and **patch every Jump Table entry belonging to `segID`** in RAM to `[segID (u16), 0x4EF9 (JMP abs.L), targetAddr (u32)]`, then jump straight to the resolved entry!
6. **A-Line Trap Convention (`0xA000–0xAFFF`)**:
   - **OS Trap (`(op & 0x0800) == 0`)**: arguments in registers (`A0`/`D0`), return error code in `D0` (and pointer in `A0` if `(op & 0x0100) == 0` for memory traps); preserve `D1–D7, A1–A6`.
   - **Toolbox Trap (`(op & 0x0800) != 0`)**: Pascal stack convention (caller reserves return slot on `A7`, pushes args left-to-right; trap pops args and writes return value into the return slot; `D0–D2/A0–A1` may be clobbered). If `(op & 0x0400) != 0` (**auto-pop**), also pop a 32-bit return address from `A7` into `PC`!
   - **`0xA9EB` (`_FP68K`) / `0xA9EC` (`_Elems68K`)**: Apple SANE 80-bit IEEE-754 extended floating point (16-bit opcode word on stack + operand pointers).
   - **`0xAAFE` (`_MixedModeMagic`)**: Routine Descriptor switching 68k ↔ PowerPC!

---

# Part 2: 32-Bit Big-Endian PowerPC Emulator Blueprint (601 / 603 / 604 / G3 / G4 / G5)

## 2.1 Architectural State & Bit-Numbering Warning

> **#1 Source of PowerPC Bugs — IBM Bit Numbering:**
> PowerPC manuals number bit **0 as the MSB (`0x80000000`)** and bit **31 as the LSB (`0x00000001`)**.
> Throughout this guide, C formulas use standard right-shifts `(insn >> shift) & mask` so you can paste them directly into code!

- **Endianness**: **Big-Endian**; **every instruction is exactly 32 bits**, 4-byte aligned (`PC & 3 == 0`).
- **Registers**:
  - `uint32_t gpr[32]` (`r0..r31`):
    - `r0`: volatile (also **means constant `0`** when used as `rA` in `addi`/`addis` and non-update load/store bases!)
    - `r1`: Stack Pointer (`SP`, 16-byte aligned, grows downward; **224-byte Red Zone** below `r1`)
    - `r2`: **`RTOC`** (Table of Contents pointer in Apple PEF/CFM ABI — every fragment has its own `r2`!)
    - `r3..r10`: Integer arguments 1–8 (`r3` = return value)
    - `r11..r12`: Volatile / CFM glue (`r12` holds TVector pointer in cross-fragment calls)
    - `r13..r31`: Callee-saved non-volatile registers
  - `double fpr[32]` (`f0..f31`): 64-bit IEEE-754 doubles (`f1..f13` = FP args, `f1` = FP return, `f14..f31` = callee-saved). Note `lfs` widens 32-bit float → 64-bit double on load!
  - `uint32_t cr`: 8 × 4-bit Condition Register fields (`CR0` = bits `31..28`, `CR7` = bits `3..0`):
    - Each 4-bit field is `[LT(8) | GT(4) | EQ(2) | SO(1)]` (for FP compare: `[FL(8) | FG(4) | FE(2) | FU(1)]`).
    - Reading bit `bi` (IBM `0..31`): `(cr >> (31u - bi)) & 1u`.
    - Writing field `crfD` (`0..7`): `shift = (7u - crfD) * 4u; cr = (cr & ~(0xFu << shift)) | (val4 << shift);`.
  - `uint32_t lr` (SPR 8), `uint32_t ctr` (SPR 9), `uint32_t xer` (SPR 1):
    - `XER` bit `31` (`0x80000000`) = `SO` (Summary Overflow — sticky until cleared by `mtspr`/`mcrxr`!)
    - `XER` bit `30` (`0x40000000`) = `OV` (Overflow)
    - `XER` bit `29` (`0x20000000`) = `CA` (Carry)
    - `XER` bits `6..0` (`0x7F`) = byte count for `lswx`/`stswx`
  - `uint32_t fpscr`: `FX=0x80000000`, `FEX=0x40000000`, `VX=0x20000000`, `OX=0x10000000`, `UX=0x08000000`, `ZX=0x04000000`, `XX=0x02000000`, `FPCC=bits 15..12`, `RN=bits 1..0` (`0=nearest-even, 1=trunc, 2=+inf, 3=-inf`).
  - `uint64_t tbr` (Timebase `TBL=268, TBU=269`), `uint32_t pvr` (`SPR 287`, e.g. `0x00080202` G3 / `0x000C0209` G4), `uint32_t mq` (`SPR 0`, PPC 601 legacy), `uint32_t vrsave` (`SPR 256`).

---

## 2.2 Core Helper Formulas (Get These Right First!)

```c
// Field extraction (standard C right-shifts)
uint32_t op   = (insn >> 26) & 63u;
uint32_t rD   = (insn >> 21) & 31u;   // also rS, frD, frS, BO, TO
uint32_t rA   = (insn >> 16) & 31u;   // also BI
uint32_t rB   = (insn >> 11) & 31u;   // also SH, frB, NB
uint32_t frC  = (insn >> 6)  & 31u;   // also MB
uint32_t me   = (insn >> 1)  & 31u;   // also xo5
uint32_t xo10 = (insn >> 1)  & 1023u;
bool     rc   = (insn & 1u) != 0;     // '.' record bit (updates CR0 for int, CR1 for FP)
int32_t  simm = (int16_t)(insn & 0xFFFFu);
uint32_t uimm = insn & 0xFFFFu;

// 10-bit SPR number (SPLIT-SWAPPED!)
uint32_t spr = ((insn >> 16) & 31u) | (((insn >> 11) & 31u) << 5);

// CR0 update after integer '.' op
static inline void updateCR0(uint32_t* cr, uint32_t res, uint32_t xer) {
    int32_t s = (int32_t)res;
    uint32_t c = (s < 0) ? 8u : ((s > 0) ? 4u : 2u);
    c |= (xer >> 31); // copy XER[SO]
    *cr = (*cr & 0x0FFFFFFFu) | (c << 28);
}

// rlwinm / rlwimi / rlwnm 32-bit mask generator (MUST handle wrap-around MB > ME!)
static inline uint32_t ppcMask(uint32_t mb, uint32_t me) {
    uint32_t m1 = 0xFFFFFFFFu >> mb;
    uint32_t m2 = 0xFFFFFFFFu << (31u - me);
    return (mb <= me) ? (m1 & m2) : (m1 | m2);
}

// 5-bit BO branch condition evaluator (for bc & bclr; for bcctr NEVER decrement CTR!)
static inline bool evalBranchCond(uint32_t bo, uint32_t bi, uint32_t cr, uint32_t* ctr) {
    if ((bo & 0x04u) == 0u) (*ctr)--;
    bool ctrOk  = ((bo & 0x04u) != 0u) || (((*ctr != 0u) ^ ((bo >> 1) & 1u)) != 0u);
    bool condOk = ((bo & 0x10u) != 0u) || ((((cr >> (31u - bi)) & 1u) == ((bo >> 3) & 1u)));
    return ctrOk && condOk;
}
```

---

## 2.3 Complete PowerPC Opcode Tables (Exact Numeric Codes & Semantics)

### A. Primary Opcodes (`op = insn >> 26`)

| `op` | Mnemonic | Exact C Semantics & Pitfalls |
| :---: | :--- | :--- |
| `3` | `twi TO, rA, simm` | Signed `<` (`TO&16`), `>` (`TO&8`), `==` (`TO&4`), unsigned `<` (`TO&2`), `>` (`TO&1`) → trap if true |
| `7` | `mulli rD, rA, simm` | `g[rD] = (uint32_t)((int32_t)g[rA] * simm)` |
| `8` | `subfic rD, rA, simm` | `sum = (uint64_t)(~g[rA]) + (uint64_t)(uint32_t)simm + 1ULL; g[rD] = sum; CA = (sum > 0xFFFFFFFFULL);` (**`simm - rA`!**) |
| `10` | `cmpli crfD, rA, uimm` | `crfD = (insn>>23)&7`; unsigned compare `g[rA]` vs `uimm`, OR in `XER[SO]` |
| `11` | `cmpi crfD, rA, simm` | Signed compare `(int32_t)g[rA]` vs `simm`, OR in `XER[SO]` |
| `12` / `13` | `addic` / `addic.` | `sum = (uint64_t)g[rA] + (uint64_t)(uint32_t)simm; g[rD]=sum; CA=(sum>0xFFFFFFFFULL);` (`13` calls `updateCR0`) |
| `14` | `addi` (`li` if `rA==0`) | `g[rD] = (rA ? g[rA] : 0u) + (uint32_t)simm` (**`rA==0` is literal `0`!**) |
| `15` | `addis` (`lis` if `rA==0`) | `g[rD] = (rA ? g[rA] : 0u) + (uimm << 16)` |
| `16` | `bc[l][a] BO, BI, BD` | If `insn&1`: `LR = nextPC`. If `evalBranchCond`: `bd = (int16_t)(insn & 0xFFFC)`; `PC = (insn&2) ? bd : (curPC + bd)`. |
| `17` | `sc` | System Call / ClassicMac CFM Import Stub dispatch (`0x44000002`) |
| `18` | `b[l][a] LI` | If `insn&1`: `LR = nextPC`. `li = ((int32_t)((insn & 0x03FFFFFCu) << 6)) >> 6`; `PC = (insn&2) ? li : (curPC + li)`. |
| `19` | Branch-Reg & CR Logic | See Table B below (`bclr`, `bcctr`, `mcrf`, `cr*`, `isync`). |
| `20` | `rlwimi[.] rA, rS, SH, MB, ME` | `m = ppcMask(mb, me); g[rA] = (rotl32(g[rS], sh) & m) | (g[rA] & ~m);` (+ `updateCR0` if `rc`) |
| `21` | `rlwinm[.] rA, rS, SH, MB, ME` | `g[rA] = rotl32(g[rS], sh) & ppcMask(mb, me);` (+ `updateCR0` if `rc`) |
| `23` | `rlwnm[.] rA, rS, rB, MB, ME` | `g[rA] = rotl32(g[rS], g[rB] & 31u) & ppcMask(mb, me);` (+ `updateCR0` if `rc`) |
| `24`–`27` | `ori`/`oris`/`xori`/`xoris` | `g[rA] = g[rS] op (uimm << (0 or 16))` (`0x60000000` = `ori r0, r0, 0` = `nop`; **never updates CR0**) |
| `28` / `29` | `andi.` / `andis.` | `g[rA] = g[rS] & (uimm << (0 or 16)); updateCR0(...)` (**ALWAYS updates CR0!**) |
| `31` | Extended Int/Mem/SPR | See Table C below. |
| `32`–`45` | `lwz`(32), `lwzu`(33), `lbz`(34), `lbzu`(35), `stw`(36), `stwu`(37), `stb`(38), `stbu`(39), `lhz`(40), `lhzu`(41), `lha`(42), `lhau`(43), `sth`(44), `sthu`(45) | Non-update: `ea = (rA ? g[rA] : 0u) + simm`. Update: `ea = g[rA] + simm; ...; g[rA] = ea;` (`lha`/`lhau` sign-extend 16→32). |
| `46` / `47` | **`lmw`** / **`stmw`** | `ea = (rA ? g[rA] : 0u) + simm; for (r = rD; r <= 31; ++r, ea += 4) ...` (for `lmw`, skip overwriting `rA` if `r == rA` per IBM spec, or note invalid). |
| `48`–`55` | `lfs`(48), `lfsu`(49), `lfd`(50), `lfdu`(51), `stfs`(52), `stfsu`(53), `stfd`(54), `stfdu`(55) | Single loads widen `float→double` into `fpr[frD]`; single stores narrow `double→float`. |
| `59` | Single-Precision FPU | See Table D below (`xo5 = (insn >> 1) & 31`). |
| `63` | Double-Precision FPU & FPSCR | See Table D below (`xo5` for A-form, `xo10` for X-form). |

### B. Primary Op `19` (`xo10 = (insn >> 1) & 1023`)
- `0` `mcrf crfD, crfS`: copies 4-bit CR field `crfS` → `crfD`.
- `16` `bclr[l]` (`blr` = `0x4E800020`): `target = LR & ~3; if (rc) LR = nextPC; if (evalBranchCond) PC = target;` (**save `target` BEFORE updating `LR`!**)
- `528` `bcctr[l]` (`bctr` = `0x4E800420`): `target = CTR & ~3; if (rc) LR = nextPC; if ((BO&0x10) || CR[bi]==((BO>>3)&1)) PC = target;` (**never decrements `CTR`!**)
- `33` `crnor`, `129` `crandc` (`a & ~b`), `193` `crxor`, `225` `crnand`, `257` `crand`, `289` `creqv` (`~(a^b)`), `417` `crorc` (`a | ~b`), `449` `cror`: `cr[rD] = op(cr[rA], cr[rB])`.
- `150` `isync`: instruction synchronization barrier (NOP in pure interpreter).

### C. Primary Op `31` (`xo10 = (insn >> 1) & 1023`)
> **Overflow `o`-form rule**: Adding `512` to `xo10` sets the `OE` bit (`addo=778`, `subfo=552`, `mullwo=747`, etc.): sets `XER[OV]` on signed 32-bit overflow and **ORs it into sticky `XER[SO]`** (`if (ov) XER |= SO;`).
> **Carry rule for subtraction (`subfc`/`subfe`/`subfze`/`subfme`)**: `XER[CA] = 1` means **NO borrow** (i.e., 64-bit unsigned sum `~rA + rB + cin > 0xFFFFFFFFULL`)!

| `xo10` | Mnemonic | Exact C Semantics |
| :---: | :--- | :--- |
| `0` / `32` | `cmp` / `cmpl` | Signed / unsigned compare `g[rA]` vs `g[rB]` → `CR[crfD]` |
| `4` | `tw TO, rA, rB` | Trap word compare `g[rA]` vs `g[rB]` |
| `8` / `520` | `subfc[o][.]` | `sum = (uint64_t)(~g[rA]) + g[rB] + 1ULL; g[rD]=sum; CA=(sum>0xFFFFFFFFULL);` (**`rB - rA`!**) |
| `10` / `522` | `addc[o][.]` | `sum = (uint64_t)g[rA] + g[rB]; g[rD]=sum; CA=(sum>0xFFFFFFFFULL);` (**Hot in Wolf3D!**) |
| `11` / `75` | `mulhwu[.]` / `mulhw[.]` | High 32 bits of unsigned / signed 32×32 → 64 product |
| `19` / `144` / `512` | `mfcr` / `mtcrf FXM` / `mcrxr` | `mfcr`: `g[rD]=CR`; `mtcrf`: writes CR fields where `((insn>>12)&0xFF)` bit `7-i` is 1; **`mcrxr`**: copies `XER[31..28]` → `CR[crfD]` and clears `XER[31..28]` (PPC 601/G3/G4!) |
| `20` / `150` | `lwarx` / `stwcx.` | Load-reserved (`resValid=1; resAddr=ea&~3`) / Store-conditional (stores iff reserved, sets `CR0 = (stored?2:0) | XER[SO]`, clears reservation) |
| `23,55,87,119,151,183,215,247,279,311,343,375,407,439` | Indexed `lwzx`/`lwzux`/`lbzx`/`lbzux`/`stwx`/`stwux`/`stbx`/`stbux`/`lhzx`/`lhzux`/`lhax`/`lhaux`/`sthx`/`sthux` | `ea = (rA ? g[rA] : 0u) + g[rB]` (update forms require `rA != 0` and store `g[rA] = ea`) |
| `24` / `536` | `slw[.]` / `srw[.]` | `sh = g[rB] & 0x3F; g[rA] = (sh < 32) ? (g[rS] << or >> sh) : 0u;` (**`rS` = bits 21..25, dest = `rA`!**) |
| `26` | `cntlzw[.] rA, rS` | Count leading zeros of `g[rS]` (`0` → `32`) |
| `28,60,124,284,316,412,444,476` | `and`/`andc`/`nor`/`eqv`/`xor`/`orc`/`or`/`nand` | Bitwise op on `g[rS]` & `g[rB]` → **`g[rA]`** (`or rA, rS, rS` = `mr rA, rS`; `nor rA, rS, rS` = `not`) |
| `40` / `552` | `subf[o][.]` | `g[rD] = g[rB] - g[rA]` (**reversed operand order!**) |
| `104` / `616` | `neg[o][.]` | `g[rD] = 0u - g[rA]` (`OV=1` iff `g[rA] == 0x80000000`) |
| `136` / `648` | `subfe[o][.]` | `sum = (uint64_t)(~g[rA]) + g[rB] + CA` |
| `138` / `650` | `adde[o][.]` | `sum = (uint64_t)g[rA] + g[rB] + CA` (**Hot in Wolf3D!**) |
| `200` / `712` | `subfze[o][.]` | `sum = (uint64_t)(~g[rA]) + CA` |
| `202` / `714` | `addze[o][.]` | `sum = (uint64_t)g[rA] + CA` (**Paired with `srawi` for signed divide by $2^k$!**) |
| `232` / `744` | `subfme[o][.]` | `sum = (uint64_t)(~g[rA]) + 0xFFFFFFFFULL + CA` |
| `234` / `746` | `addme[o][.]` | `sum = (uint64_t)g[rA] + 0xFFFFFFFFULL + CA` |
| `235` / `747` | `mullw[o][.]` | Low 32 bits of signed 32×32 multiply |
| `266` / `778` | `add[o][.]` | `g[rD] = g[rA] + g[rB]` |
| `339` / `467` / `371` | `mfspr` / `mtspr` / `mftb` | SPRs: `0=MQ(601), 1=XER, 4/5=RTCU/RTCL(601), 8=LR, 9=CTR, 256=VRSAVE, 268/269=TBL/TBU, 284/285=mttbl/mttbu, 287=PVR` |
| `459` / `971` | `divwu[o][.]` | Unsigned 32÷32 (`divisor==0` does **NOT** trap; sets `OV/SO` if `o`-form) |
| `491` / `1003` | `divw[o][.]` | Signed 32÷32 (`divisor==0` or `INT32_MIN/-1` does **NOT** trap; sets `OV/SO` if `o`-form) |
| `533,597,661,725` | `lswx`/`lswi`/`stswx`/`stswi` | Big-endian byte-string load/store across consecutive regs starting at `rD` (`NB=0` means `32` bytes for `lswi`/`stswi`; `XER[6..0]` bytes for `lswx`/`stswx`) |
| `534,662,790,918` | `lwbrx`/`stwbrx`/`lhbrx`/`sthbrx` | Byte-reversed (little-endian) 32-bit / 16-bit indexed load/store |
| `535,567,599,631,663,695,727,759` | Indexed `lfsx`/`lfsux`/`lfdx`/`lfdux`/`stfsx`/`stfsux`/`stfdx`/`stfdux` | Float indexed & indexed-update load/store |
| `792` / `824` | `sraw[.]` / `srawi[.]` | **Critical quirk**: `CA = (s < 0) && (any shifted-out bit != 0)`! For `sraw` with `sh >= 32`: `res = (s < 0) ? 0xFFFFFFFF : 0`, `CA = (s < 0)`. |
| `922` / `954` | `extsh[.]` / `extsb[.]` | Sign-extend low 16 / 8 bits of `g[rS]` → `g[rA]` |
| `983` | **`stfiwx`** | `write32(ea, (uint32_t)(fprBits(frS) & 0xFFFFFFFFu))` (stores integer word produced by `fctiwz`!) |
| `1014` | **`dcbz`** | Zeroes 32-byte aligned block `[ea & ~31 .. (ea & ~31) + 31]` (Note: 128B on G5 unless `HID5[dcbz32]`) |
| `54,86,246,278,342,374,598,822,854,982` | `dcbst`, `dcbf`, `dcbtst`, `dcbt`, `dst`, `dstst`, `sync`, `dss`, `eieio`, `icbi` | Cache/sync/AltiVec hints (`dcbf` clears `lwarx` reservation; rest are NOPs in interpreter, real barriers on bare-metal PPC!) |

### D. Floating-Point Ops (`op 59` Single & `op 63` Double)
> **Critical operand order in A-form**: `fmadd fD, fA, fC, fB` computes **`fA * fC + fB`** (`fC` is the multiplier, `fB` is the addend!).
> If `rc == 1`, copies `FPSCR[31..28]` into **`CR1`** (NOT `CR0`!).

- **A-Form (`xo5 = (insn >> 1) & 31`, both `op 59` single-rounded and `op 63` double)**:
  - `18` `fdiv[s]`, `20` `fsub[s]`, `21` `fadd[s]`, `22` `fsqrt[s]` (optional), `23` `fsel` (`op 63` only: **`(frA >= 0.0) ? frC : frB`** — NaN returns `frB`!), `24` `fres` (`op 59`: `1.0f / frB`), `25` `fmul[s]` (`frA * frC`), `26` `frsqrte` (`op 63`: `1.0 / sqrt(frB)`), `28` `fmsub[s]`, `29` `fmadd[s]`, `30` `fnmsub[s]` (`-(frA*frC - frB)`), `31` `fnmadd[s]` (`-(frA*frC + frB)`).
- **X-Form (`op 63` only, `xo10 = (insn >> 1) & 1023`)**:
  - `0` `fcmpu` / `32` `fcmpo`: compares `frA` vs `frB` → `8=FL, 4=FG, 2=FE, 1=FU(NaN)`; writes both `CR[crfD]` and `FPSCR[FPCC]`.
  - `12` `frsp`: rounds `double` to `float` precision and stores back as `double`.
  - `14` `fctiw` / `15` `fctiwz`: converts `frB` to signed 32-bit integer (clamping `NaN → INT32_MIN`, `>= 2^31-1 → INT32_MAX`, `<= -2^31 → INT32_MIN`) and stores **`0xFFF8000000000000ULL | (uint32_t)iv`** into `fpr[frD]`!
  - `40` `fneg` (XOR bit 63), `72` `fmr` (raw 64-bit copy — preserves NaN bits!), `136` `fnabs` (OR bit 63), `264` `fabs` (AND ~bit 63).
  - `38` `mtfsb1`, `64` `mcrfs`, `70` `mtfsb0`, `134` `mtfsfi`, `583` `mffs` (`0xFFF8000000000000ULL | fpscr`), `711` `mtfsf FM, frB`.

---

## 2.4 Booting a Classic Mac PowerPC PEF/CFM Binary & Mixed Mode

1. **Locate PEF Container**: Read `'cfrg' #0` resource → find entry with `architecture == 'pwpc'`, `offset` & `length` inside the file's **data fork** (or scan for `'Joy!peff'` header).
2. **Parse PEF Sections**:
   - Section `0` (`exec`, code): copy raw bytes into RAM.
   - Section `1` (`data`, pattern-initialized `pidata`): run the 3-bit PEF pattern bytecode (`0=Zero, 1=BlockCopy, 2=RepeatedBlock, 3=InterleaveRepeatBlockWithBlockCopy, 4=InterleaveRepeatBlockWithZero`) to expand initialized globals + RTOC!
   - Section `2` (`loader`): contains imported library names, imported symbols, relocation opcodes, and `mainSection`/`mainOffset` (pointing to the app's **main TVector**).
3. **Wire Imported CFM Stubs**:
   - For each imported symbol `i` (e.g., `InterfaceLib::WaitNextEvent`):
     - Emit a 16-byte stub `[0x44000002 (sc), 0x4E800020 (blr), 0x53545542 ('STUB'), i]`.
     - Create an 8-byte TVector `{stubAddr, 0}` and record its address in the loader's import table.
   - Apply PEF loader relocations (patching TVectors and RTOC slots in Section 1).
4. **Enter `main`**:
   - Read `{entryCode, entryRtoc}` from the `main` TVector.
   - Set `PC = entryCode`, `r2 = entryRtoc`, `r1 = stackTop - 64` (16-byte aligned), `LR = exitSentinel`, and run!
5. **Bi-Directional Mixed Mode (`PPC ↔ 68k`)**:
   - Classic Mac `RoutineDescriptor` starts with `0xAAFE` (`_MixedModeMagic`), `version=7`, `procInfo` (32-bit calling convention bitfield: bits `1..0` = `kPascalStackBased=0 / kCStackBased=1 / kRegisterBased=2`, bits `5..4` = return size, pairs of 2-bit arg sizes starting at bit 6), `isa` (`kM68kISA=0`, `kPowerPCISA=1`), and `procPtr`.
   - When PowerPC calls `CallUniversalProc(upp, procInfo, a1..aN)` targeting a 68k `ProcPtr` (e.g. Wolfenstein 3D PPC calling its 68k `MDRV #11` audio driver!), marshal PPC `r3..r10` onto the 68k stack/regs per `procInfo`, run `M68kCPU` until its return sentinel, and return `D0` in PPC `r3`!

---

## 2.5 Ten Golden Bring-Up Tests for a New Emulator

If your freshly written 68k and PowerPC cores pass these 10 targeted tests, you have dodged the most notorious bugs in real Classic Mac software:

1. **68k `MOVEM.L D0/A5/A6, -(A7)`**: Confirm `A6` is pushed first (highest address), `A5` middle, `D0` last (lowest address) — catching reversed pre-decrement masks.
2. **68k `ADDX.L` / `SUBX.L` Sticky-Z**: Subtract `0x00000001_00000000 - 0x00000000_00000000`: low long is `0` (`Z=1`), high long is `1` (`Z` becomes `0`); reverse case where low is `1` (`Z=0`) and high is `0` MUST keep `Z=0`!
3. **68k `MOVE.B (A7)+, D0`**: Verify `A7` advances by **2**, not 1.
4. **68k `ASL.W #2, D0` with `D0 = 0x4000`**: Result is `0x0000` (same sign bit as `0x4000`!), yet **`V` MUST be `1`** because bit 15 toggled during shift 1.
5. **68k `BFEXTS` with negative memory offset `-3`, width `5`**: Reads bits spanning the byte *before* the base address and sign-extends bit 4 to 32 bits.
6. **PPC `addi r3, r0, 42` with `r0 = 0xDEADBEEF`**: `r3` MUST be **`42`**, NOT `0xDEADBF19`.
7. **PPC `subfc r3, r4, r5` (`r4=5, r5=10`)**: `r3` MUST be **`5`** (`r5 - r4`) AND **`XER[CA]` MUST be `1`** (no borrow).
8. **PPC `rlwinm r3, r4, 0, 28, 3` (`r4 = 0xFFFFFFFF`)**: Wrap-around mask (`MB=28 > ME=3`) MUST produce **`0xF000000F`**.
9. **PPC Signed Divide by 4 (`-3 / 4 == 0`)**: `srawi r3, r4, 2` on `r4 = -3` yields `r3 = -1` AND **`XER[CA] = 1`**; following `addze r3, r3` yields **`0`**!
10. **PPC `fctiwz` + `fsel` on `NaN`**: `fctiwz(NaN)` MUST store `0xFFF80000_80000000`, and `fsel(NaN, fC, fB)` MUST select **`fB`**, NOT `fC`!
