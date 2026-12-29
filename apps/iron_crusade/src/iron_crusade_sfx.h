#pragma once
// Zero-dependency pure-integer 1998 RTS PCM SFX synthesizer for Iron Crusade: Sector 40K
// Produces 9 crisp unsigned 8-bit 11025 Hz mono clips shared by:
//   - PowerPC PEF guest & Real Mac OS (Classic Mac Format 1 'snd ' + InterfaceLib::SndPlay)
//   - Standalone SDL2 host (8-voice SDL audio callback)

#include <stdint.h>

namespace iron_crusade {

enum SfxId : uint8_t {
    kSfxBolter = 0,
    kSfxLasgun = 1,
    kSfxCannon = 2,
    kSfxPlasma = 3,
    kSfxAcid = 4,
    kSfxExplosion = 5,
    kSfxOrder = 6,
    kSfxOrbital = 7,
    kSfxTrainReady = 8,
    kSfxCount = 9
};

enum SfxFlag : uint32_t {
    kSfxBitBolter     = 1u << kSfxBolter,
    kSfxBitLasgun     = 1u << kSfxLasgun,
    kSfxBitCannon     = 1u << kSfxCannon,
    kSfxBitPlasma     = 1u << kSfxPlasma,
    kSfxBitAcid       = 1u << kSfxAcid,
    kSfxBitExplosion  = 1u << kSfxExplosion,
    kSfxBitOrder      = 1u << kSfxOrder,
    kSfxBitOrbital    = 1u << kSfxOrbital,
    kSfxBitTrainReady = 1u << kSfxTrainReady
};

constexpr uint32_t kSfxSampleRate = 11025u;
constexpr uint32_t kSfxMaxSamples = 5600u; // ~0.51 s for Orbital thunder

inline uint32_t sfxClipLen(uint8_t id) {
    switch (id) {
        case kSfxBolter:     return 1250u;
        case kSfxLasgun:     return 1100u;
        case kSfxCannon:     return 3400u;
        case kSfxPlasma:     return 2200u;
        case kSfxAcid:       return 1900u;
        case kSfxExplosion:  return 4400u;
        case kSfxOrder:      return 1200u;
        case kSfxOrbital:    return 5500u;
        case kSfxTrainReady: return 2600u;
        default:             return 0u;
    }
}

inline uint8_t sfxCooldownTicks(uint8_t id) {
    switch (id) {
        case kSfxBolter:     return 4u;
        case kSfxLasgun:     return 3u;
        case kSfxCannon:     return 9u;
        case kSfxPlasma:     return 7u;
        case kSfxAcid:       return 8u;
        case kSfxExplosion:  return 10u;
        case kSfxOrder:      return 5u;
        case kSfxOrbital:    return 24u;
        case kSfxTrainReady: return 12u;
        default:             return 6u;
    }
}

inline void synthesizeSfxPcm8(uint8_t id, uint8_t* out, uint32_t len) {
    uint32_t rng = 0x13579BDFu ^ (static_cast<uint32_t>(id) * 0x9E3779B9u);
    auto noise = [&]() -> int32_t {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<int32_t>(rng & 0xFFu) - 128;
    };
    uint32_t phase = 0u;
    uint32_t phase2 = 0u;
    int32_t lp = 0;
    for (uint32_t i = 0; i < len; ++i) {
        int32_t s = 0;
        int32_t inv = static_cast<int32_t>(len - i);
        int32_t env = (len > 0u) ? (inv * 255) / static_cast<int32_t>(len) : 0;
        switch (id) {
            case kSfxBolter: {
                // Punchy metallic crack + short low thump
                uint32_t freq = 220u - (i * 150u) / len;
                phase += freq * 59u;
                int32_t sq = (phase & 0x80000u) ? 90 : -90;
                int32_t n = noise();
                int32_t snap = (i < 160u) ? n : (n / 3);
                s = ((sq + snap) * env) / 280;
                break;
            }
            case kSfxLasgun: {
                // Crisp high-to-mid sci-fi laser zap
                uint32_t freq = 2100u - (i * 1650u) / len;
                phase += freq * 59u;
                int32_t saw = static_cast<int32_t>((phase >> 12) & 0xFFu) - 128;
                s = (saw * env) / 290;
                break;
            }
            case kSfxCannon: {
                // Deep booming tank/artillery thump + lowpass grit
                uint32_t freq = 145u - (i * 105u) / len;
                phase += freq * 59u;
                int32_t thump = (phase & 0x80000u) ? 120 : -120;
                int32_t n = noise();
                lp = (lp * 6 + n * 2) >> 3;
                s = ((thump + lp) * env) / 220;
                break;
            }
            case kSfxPlasma: {
                // Sizzling harmonic pulse
                uint32_t f1 = 760u - (i * 420u) / len;
                uint32_t f2 = 1140u - (i * 680u) / len;
                phase += f1 * 59u;
                phase2 += f2 * 59u;
                int32_t w = ((phase & 0x80000u) ? 70 : -70) + ((phase2 & 0x80000u) ? 45 : -45);
                s = ((w + noise() / 3) * env) / 250;
                break;
            }
            case kSfxAcid: {
                // Wet hissing filtered noise burst
                int32_t n = noise();
                int32_t hp = n - lp;
                lp = (lp * 3 + n) >> 2;
                int32_t aenv = (i < 120u) ? static_cast<int32_t>((i * 255u) / 120u) : env;
                s = (hp * aenv) / 340;
                break;
            }
            case kSfxExplosion: {
                // Heavy rolling filtered noise + sub rumble
                uint32_t freq = 90u - (i * 55u) / len;
                phase += freq * 59u;
                int32_t n = noise();
                lp = (lp * 5 + n * 3) >> 3;
                int32_t sub = (phase & 0x80000u) ? 72 : -72;
                s = ((lp + sub) * env) / 195;
                break;
            }
            case kSfxOrder: {
                // Crisp 2-tone military comm confirm beep
                uint32_t freq = (i < len / 2u) ? 740u : 1040u;
                phase += freq * 59u;
                int32_t w = (phase & 0x80000u) ? 80 : -80;
                s = (w * env) / 300;
                break;
            }
            case kSfxOrbital: {
                // Descending beam whine + rolling thunder shockwave
                uint32_t freq = (i < 1400u) ? (1200u - (i * 1050u) / 1400u) : (72u - ((i - 1400u) * 40u) / (len - 1400u));
                phase += freq * 59u;
                int32_t n = noise();
                lp = (lp * 7 + n) >> 3;
                int32_t beam = (phase & 0x80000u) ? 95 : -95;
                s = ((beam + lp) * env) / 185;
                break;
            }
            case kSfxTrainReady: {
                // 3-note upbeat brass/chime triad
                uint32_t third = len / 3u;
                uint32_t freq = (i < third) ? 523u : ((i < third * 2u) ? 659u : 784u);
                phase += freq * 59u;
                int32_t w = (phase & 0x80000u) ? 76 : -76;
                s = (w * env) / 290;
                break;
            }
            default:
                break;
        }
        int32_t u = 128 + s;
        if (u < 0) u = 0;
        if (u > 255) u = 255;
        out[i] = static_cast<uint8_t>(u);
    }
}

// Writes a Classic Mac OS Format 1 'snd ' resource (42-byte header + len bytes 8-bit 11025 Hz PCM)
// matching src/mac_audio.cpp decodeSndResource() / decodeSoundHeader().
inline uint32_t writeMacSndFormat1(uint8_t id, uint8_t* dst) {
    uint32_t pcmLen = sfxClipLen(id);
    auto wr16 = [&](uint32_t off, uint16_t v) {
        dst[off + 0] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        dst[off + 1] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto wr32 = [&](uint32_t off, uint32_t v) {
        dst[off + 0] = static_cast<uint8_t>((v >> 24) & 0xFFu);
        dst[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        dst[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        dst[off + 3] = static_cast<uint8_t>(v & 0xFFu);
    };
    wr16(0u, 1u);                         // Format 1 'snd '
    wr16(2u, 1u);                         // 1 data type
    wr16(4u, 5u);                         // sampledSynth
    wr32(6u, 0x00000080u);                // initMono
    wr16(10u, 1u);                        // 1 command
    wr16(12u, 0x8051u);                   // bufferCmd | dataOffsetFlag
    wr16(14u, 0u);                        // param1
    wr32(16u, 20u);                       // param2: offset to stdSH
    wr32(20u, 0u);                        // samplePtr (inline)
    wr32(24u, pcmLen);                    // length
    wr32(28u, kSfxSampleRate << 16);      // Fixed 16.16 sampleRate
    wr32(32u, 0u);                        // loopStart
    wr32(36u, 0u);                        // loopEnd
    dst[40] = 0x00u;                      // stdSH
    dst[41] = 0x3Cu;                      // baseFrequency (middle C)
    synthesizeSfxPcm8(id, dst + 42u, pcmLen);
    return 42u + pcmLen;
}

} // namespace iron_crusade
