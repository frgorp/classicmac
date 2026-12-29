#include "mac_audio.h"
#if !defined(__EMSCRIPTEN__)
#include <SDL.h>
#endif
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <dlfcn.h>
#endif

namespace mac {

namespace {

constexpr float kTwoPi = 6.28318530717958647692f;

uint16_t rd16be(const uint8_t* p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

uint32_t rd32be(const uint8_t* p) {
    return (static_cast<uint32_t>(rd16be(p)) << 16) | rd16be(p + 2);
}

// Clean-room Apple MACE 3:1 & 6:1 codec parameters and state serialization.
// All-zero state matches fresh initialization so zero-filled Apple StateBlocks work seamlessly.
struct MaceState {
    int32_t index = 0;      // Adaptive step-size index (>= 0, lookup uses (index >> 4) & 0x7F)
    float level = 0.0f;     // Leaky predictor state (MAC3) / previous output sample (MAC6)
    float prevDelta = 0.0f; // Previous quantized delta for MAC6 2-tap zero (d[n] + d[n-1])
    float factor = 0.0f;    // Adaptive 1-pole predictor coefficient in [-1.0, +0.985] (MAC6)
};
static_assert(sizeof(MaceState) <= MacAudio::MACE_STATE_BLOCK_SIZE, "MaceState fits in 128-byte StateBlock");

constexpr int32_t kMaceStep3[8] = {-13, 8, 76, 222, 222, 76, 8, -13};
constexpr int32_t kMaceStep2[4] = {-18, 140, 140, -18};
constexpr float   kMaceMag3[4]  = {0.11f, 0.34f, 0.64f, 1.00f};
constexpr float   kMaceMag2[2]  = {0.27f, 0.72f};

const float* maceScaleTable3() {
    static const struct Init {
        float t[128];
        Init() {
            for (int i = 0; i < 128; ++i) {
                t[i] = 1.25f * std::pow(2.0f, static_cast<float>(i) / 16.0f);
            }
        }
    } tbl;
    return tbl.t;
}

inline uint8_t floatToPcm8(float v) {
    int s = static_cast<int>(std::lround(v)) + 128;
    return static_cast<uint8_t>(std::clamp(s, 0, 255));
}

inline void decodeMaceCode(uint8_t code, bool is3Bit, float scale, float& outDelta, int32_t& outStep) {
    if (is3Bit) {
        outDelta = (code < 4u) ? (kMaceMag3[code] * scale) : (-kMaceMag3[7u - code] * scale);
        outStep  = kMaceStep3[code & 7u];
    } else {
        outDelta = (code < 2u) ? (kMaceMag2[code] * scale) : (-kMaceMag2[3u - code] * scale);
        outStep  = kMaceStep2[code & 3u];
    }
}

} // namespace

MacAudio::~MacAudio() {
    shutdown();
}

void MacAudio::setVolume(float vol) {
    volume_.store(std::clamp(vol, 0.0f, 1.0f));
}

bool MacAudio::init() {
    if (initialized_) return true;

#if defined(__EMSCRIPTEN__)
    driverName_ = "webaudio";
    initialized_ = true;
    return true;
#else
    if (SDL_WasInit(SDL_INIT_AUDIO) == 0) {
        SDL_InitSubSystem(SDL_INIT_AUDIO);
    }

    const char* drv = SDL_GetCurrentAudioDriver();
    std::string sdlDrv = drv ? drv : "";

    // On minimal Linux builds without ALSA/Pulse dev headers, SDL2 may only have "dummy".
    // Try runtime PulseAudio (works with both PulseAudio and PipeWire!) before falling back to dummy.
    if (sdlDrv.empty() || sdlDrv == "dummy") {
        if (tryStartLinuxPulseFallback()) {
            initialized_ = true;
            return true;
        }
    }

    SDL_AudioSpec want{}, have{};
    want.freq = SAMPLE_RATE;
    want.format = AUDIO_F32SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = &MacAudio::sdlAudioCallback;
    want.userdata = this;

    sdlDeviceId_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (sdlDeviceId_ != 0) {
        SDL_PauseAudioDevice(sdlDeviceId_, 0);
        driverName_ = sdlDrv.empty() ? "sdl2" : ("sdl2:" + sdlDrv);
        initialized_ = true;
        return true;
    }

    driverName_ = "unavailable";
    return false;
#endif
}

void MacAudio::shutdown() {
#if !defined(__EMSCRIPTEN__)
    if (pulseRunning_.exchange(false)) {
        if (pulseThread_.joinable()) pulseThread_.join();
    }
    if (sdlDeviceId_ != 0) {
        SDL_CloseAudioDevice(sdlDeviceId_);
        sdlDeviceId_ = 0;
    }
#endif
    initialized_ = false;
}

bool MacAudio::tryStartLinuxPulseFallback() {
#if defined(_WIN32) || defined(__EMSCRIPTEN__)
    return false;
#else
    void* lib = dlopen("libpulse-simple.so.0", RTLD_LAZY);
    if (!lib) return false;

    struct pa_sample_spec {
        int format; // PA_SAMPLE_FLOAT32LE = 5
        uint32_t rate;
        uint8_t channels;
    };
    using FnNew   = void* (*)(const char*, const char*, int, const char*, const char*,
                              const pa_sample_spec*, const void*, const void*, int*);
    using FnWrite = int   (*)(void*, const void*, size_t, int*);
    using FnFree  = void  (*)(void*);

    auto pNew   = reinterpret_cast<FnNew>(dlsym(lib, "pa_simple_new"));
    auto pWrite = reinterpret_cast<FnWrite>(dlsym(lib, "pa_simple_write"));
    auto pFree  = reinterpret_cast<FnFree>(dlsym(lib, "pa_simple_free"));
    if (!pNew || !pWrite || !pFree) {
        dlclose(lib);
        return false;
    }

    pa_sample_spec ss{5, static_cast<uint32_t>(SAMPLE_RATE), 1};
    int err = 0;
    void* handle = pNew(nullptr, "ClassicMac", 1 /*PA_STREAM_PLAYBACK*/, nullptr, "Mac OS 7.5.5 Audio",
                        &ss, nullptr, nullptr, &err);
    if (!handle) {
        dlclose(lib);
        return false;
    }

    driverName_ = "pulseaudio (dlopen)";
    pulseRunning_.store(true);
    pulseThread_ = std::thread([this, lib, handle, pWrite, pFree]() {
        float buf[512];
        int werr = 0;
        while (pulseRunning_.load()) {
            mixSamples(buf, 512);
            if (pWrite(handle, buf, sizeof(buf), &werr) < 0) break;
        }
        pFree(handle);
        dlclose(lib);
    });
    return true;
#endif
}

void MacAudio::playStartupChime() {
    // Iconic warm Macintosh F-major / Quadra startup chord with subtle chorus detuning!
    struct Note { float freq; float gain; float decay; };
    static const Note kChord[] = {
        { 87.31f, 0.16f, 1.3f}, // F2
        {130.81f, 0.15f, 1.4f}, // C3
        {174.61f, 0.17f, 1.5f}, // F3
        {175.15f, 0.10f, 1.5f}, // F3 chorus
        {220.00f, 0.14f, 1.7f}, // A3
        {261.63f, 0.14f, 1.8f}, // C4
        {349.23f, 0.15f, 1.9f}, // F4
        {348.50f, 0.08f, 1.9f}, // F4 chorus
        {440.00f, 0.11f, 2.2f}, // A4
        {523.25f, 0.10f, 2.4f}, // C5
        {698.46f, 0.08f, 2.8f}, // F5
    };
    std::lock_guard<std::mutex> lk(voiceMutex_);
    for (const auto& n : kChord) {
        Voice v;
        v.freq = n.freq;
        v.duration = 2.3f;
        v.attack = 0.015f;
        v.decayRate = n.decay;
        v.gain = n.gain;
        v.wave = 1; // warm harmonic organ/chime
        voices_.push_back(v);
    }
}

void MacAudio::playBeep() {
    // Classic Macintosh clean SysBeep / Sosumi-inspired double harmonic chime
    std::lock_guard<std::mutex> lk(voiceMutex_);
    Voice v1;
    v1.freq = 880.0f;
    v1.duration = 0.14f;
    v1.attack = 0.004f;
    v1.decayRate = 12.0f;
    v1.gain = 0.28f;
    v1.wave = 2;
    voices_.push_back(v1);

    Voice v2;
    v2.freq = 1318.51f; // E6 harmonic shimmer
    v2.duration = 0.16f;
    v2.attack = 0.004f;
    v2.decayRate = 16.0f;
    v2.gain = 0.14f;
    v2.wave = 0;
    voices_.push_back(v2);
}

void MacAudio::playTone(float freqHz, float durationSec, float gain) {
    std::lock_guard<std::mutex> lk(voiceMutex_);
    Voice v;
    v.freq = std::clamp(freqHz, 40.0f, 12000.0f);
    v.duration = std::clamp(durationSec, 0.01f, 5.0f);
    v.attack = 0.005f;
    v.decayRate = 4.0f;
    v.gain = std::clamp(gain, 0.0f, 0.8f);
    v.wave = 0;
    voices_.push_back(v);
}

bool MacAudio::decodeSoundHeader(const uint8_t* hdr, size_t maxLen,
                                 std::vector<float>& outSamples, double& outSampleRate) {
    outSamples.clear();
    outSampleRate = 22254.54545;
    if (!hdr || maxLen < 22) return false;

    uint32_t fieldLen   = rd32be(hdr + 4);
    uint32_t fixedRate  = rd32be(hdr + 8);
    uint8_t  encode     = hdr[20];

    double rate = static_cast<double>(fixedRate) / 65536.0;
    if (rate < 1000.0 || rate > 96000.0) {
        rate = 22254.54545; // Authentic Mac 22 kHz fallback
    }
    outSampleRate = rate;

    if (encode == 0x00) {
        // Standard SoundHeader (stdSH): 22-byte header followed by 8-bit unsigned mono PCM
        size_t avail = maxLen - 22;
        size_t count = std::min<size_t>(fieldLen, avail);
        if (count == 0) return false;
        outSamples.resize(count);
        const uint8_t* pcm = hdr + 22;
        for (size_t i = 0; i < count; ++i) {
            outSamples[i] = (static_cast<float>(pcm[i]) - 128.0f) * (1.0f / 128.0f);
        }
        return true;
    }

    if (encode == 0xFF) {
        // Extended SoundHeader (extSH): 64-byte header
        if (maxLen < 64) return false;
        uint32_t numChannels = std::max<uint32_t>(1u, std::min<uint32_t>(fieldLen, 2u));
        uint32_t numFrames   = rd32be(hdr + 22);
        uint16_t sampleSize  = rd16be(hdr + 48);
        if (sampleSize == 0) sampleSize = 8;

        size_t bytesPerSample = (sampleSize == 16) ? 2u : 1u;
        size_t frameBytes = static_cast<size_t>(numChannels) * bytesPerSample;
        size_t maxFrames = (maxLen - 64) / frameBytes;
        size_t frames = std::min<size_t>(numFrames, maxFrames);
        if (frames == 0) return false;

        outSamples.resize(frames);
        const uint8_t* pcm = hdr + 64;
        for (size_t f = 0; f < frames; ++f) {
            float acc = 0.0f;
            for (uint32_t ch = 0; ch < numChannels; ++ch) {
                size_t off = f * frameBytes + ch * bytesPerSample;
                if (sampleSize == 16) {
                    int16_t s = static_cast<int16_t>(rd16be(pcm + off));
                    acc += static_cast<float>(s) * (1.0f / 32768.0f);
                } else {
                    acc += (static_cast<float>(pcm[off]) - 128.0f) * (1.0f / 128.0f);
                }
            }
            outSamples[f] = acc / static_cast<float>(numChannels);
        }
        return true;
    }

    if (encode == 0xFE) {
        // Compressed SoundHeader (cmpSH): 64-byte header
        if (maxLen < 64) return false;
        uint32_t numChannels = std::max<uint32_t>(1u, std::min<uint32_t>(fieldLen, 2u));
        uint32_t numFrames   = rd32be(hdr + 22);
        uint32_t fmt         = rd32be(hdr + 40);
        int16_t  compID      = static_cast<int16_t>(rd16be(hdr + 56));
        uint16_t sampleSize  = rd16be(hdr + 62);
        if (sampleSize == 0) sampleSize = 8;

        constexpr uint32_t kRaw  = 0x72617720u; // 'raw '
        constexpr uint32_t kNone = 0x4E4F4E45u; // 'NONE'
        constexpr uint32_t kTwos = 0x74776F73u; // 'twos'

        if (compID == 0 || fmt == kRaw || fmt == kNone || fmt == kTwos) {
            bool isSigned = (fmt == kTwos) || (sampleSize == 16);
            size_t bytesPerSample = (sampleSize == 16) ? 2u : 1u;
            size_t frameBytes = static_cast<size_t>(numChannels) * bytesPerSample;
            size_t maxFrames = (maxLen - 64) / frameBytes;
            size_t frames = std::min<size_t>(numFrames, maxFrames);
            if (frames == 0) return false;

            outSamples.resize(frames);
            const uint8_t* pcm = hdr + 64;
            for (size_t f = 0; f < frames; ++f) {
                float acc = 0.0f;
                for (uint32_t ch = 0; ch < numChannels; ++ch) {
                    size_t off = f * frameBytes + ch * bytesPerSample;
                    if (sampleSize == 16) {
                        int16_t s = static_cast<int16_t>(rd16be(pcm + off));
                        acc += static_cast<float>(s) * (1.0f / 32768.0f);
                    } else if (isSigned) {
                        int8_t s = static_cast<int8_t>(pcm[off]);
                        acc += static_cast<float>(s) * (1.0f / 128.0f);
                    } else {
                        acc += (static_cast<float>(pcm[off]) - 128.0f) * (1.0f / 128.0f);
                    }
                }
                outSamples[f] = acc / static_cast<float>(numChannels);
            }
            return true;
        }

        constexpr uint32_t kMac3 = 0x4D414333u; // 'MAC3'
        constexpr uint32_t kMac6 = 0x4D414336u; // 'MAC6'
        bool isMac3 = (compID == 3 || fmt == kMac3);
        bool isMac6 = (compID == 4 || fmt == kMac6);
        if (isMac3 || isMac6) {
            size_t pktBytes = static_cast<size_t>(numChannels) * (isMac3 ? 2u : 1u);
            size_t maxPkts = (maxLen - 64) / pktBytes;
            size_t packets = std::min<size_t>(numFrames, maxPkts);
            if (packets == 0) return false;

            size_t totalSamples = packets * 6u;
            outSamples.assign(totalSamples, 0.0f);
            std::vector<uint8_t> chPcm(totalSamples);
            const uint8_t* payload = hdr + 64;
            float invCh = 1.0f / static_cast<float>(numChannels);

            for (uint32_t ch = 1; ch <= numChannels; ++ch) {
                if (isMac3) {
                    exp1to3(payload, chPcm.data(), packets, nullptr, nullptr, numChannels, ch);
                } else {
                    exp1to6(payload, chPcm.data(), packets, nullptr, nullptr, numChannels, ch);
                }
                for (size_t i = 0; i < totalSamples; ++i) {
                    outSamples[i] += ((static_cast<float>(chPcm[i]) - 128.0f) * (1.0f / 128.0f)) * invCh;
                }
            }
            return true;
        }

        constexpr uint32_t kIma4 = 0x696D6134u; // 'ima4'
        if (fmt == kIma4) {
            std::vector<int16_t> pcm16;
            size_t packets = decodeIMA4(hdr + 64, maxLen - 64, numFrames, numChannels, pcm16);
            if (packets == 0) return false;
            size_t frames = packets * IMA4_SAMPLES_PER_PACKET;
            outSamples.assign(frames, 0.0f);
            for (size_t f = 0; f < frames; ++f) {
                float acc = 0.0f;
                for (uint32_t ch = 0; ch < numChannels; ++ch) acc += pcm16[f * numChannels + ch] * (1.0f / 32768.0f);
                outSamples[f] = acc / static_cast<float>(numChannels);
            }
            return true;
        }

        // Unsupported compressed codec: graceful silent stub of matching short duration
        size_t stubFrames = std::min<size_t>(numFrames, static_cast<size_t>(rate * 0.25));
        if (stubFrames == 0) stubFrames = 256;
        outSamples.assign(stubFrames, 0.0f);
        return true;
    }

    return false;
}

// ---------------------------------------------------------------------------
// Clean-room Apple IMA4 (IMA ADPCM, QuickTime 'ima4') decoder & SoundConverter engine
// ---------------------------------------------------------------------------
namespace {
constexpr int16_t kImaStepTable[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
    4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
    22385, 24623, 27086, 29794, 32767};
constexpr int8_t kImaIndexTable[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};
constexpr uint32_t kFmtRaw = 0x72617720u, kFmtTwos = 0x74776F73u, kFmtMac3 = 0x4D414333u, kFmtMac6 = 0x4D414336u,
                   kFmtIma4 = 0x696D6134u, kFmtNone = 0x4E4F4E45u;
} // namespace

size_t MacAudio::decodeIMA4(const uint8_t* in, size_t inBytes, size_t packetCount, uint32_t numChannels,
                            std::vector<int16_t>& outInterleaved) {
    numChannels = std::max<uint32_t>(1u, std::min<uint32_t>(numChannels, 2u));
    size_t maxPackets = in ? inBytes / (IMA4_PACKET_BYTES * numChannels) : 0;
    packetCount = std::min(packetCount, maxPackets);
    outInterleaved.assign(packetCount * IMA4_SAMPLES_PER_PACKET * numChannels, 0);
    for (size_t p = 0; p < packetCount; ++p) {
        for (uint32_t ch = 0; ch < numChannels; ++ch) {
            const uint8_t* pkt = in + (p * numChannels + ch) * IMA4_PACKET_BYTES;
            uint16_t hdr = static_cast<uint16_t>((pkt[0] << 8) | pkt[1]);
            int predictor = static_cast<int16_t>(hdr & 0xFF80u);
            int index = std::min<int>(hdr & 0x7F, 88);
            for (size_t i = 0; i < IMA4_SAMPLES_PER_PACKET; ++i) {
                uint8_t byte = pkt[2 + i / 2];
                int nib = (i & 1) ? (byte >> 4) : (byte & 0x0F);
                int step = kImaStepTable[index];
                int diff = step >> 3;
                if (nib & 1) diff += step >> 2;
                if (nib & 2) diff += step >> 1;
                if (nib & 4) diff += step;
                predictor += (nib & 8) ? -diff : diff;
                predictor = std::clamp(predictor, -32768, 32767);
                index = std::clamp(index + kImaIndexTable[nib], 0, 88);
                outInterleaved[(p * IMA4_SAMPLES_PER_PACKET + i) * numChannels + ch] = static_cast<int16_t>(predictor);
            }
        }
    }
    return packetCount;
}

void MacAudio::soundFormatPacketInfo(const SoundFormat& f, size_t& samplesPerFrame, size_t& bytesPerFrame) {
    size_t ch = std::max<size_t>(1, f.numChannels);
    if (f.format == kFmtMac3) { samplesPerFrame = 6; bytesPerFrame = 2 * ch; }
    else if (f.format == kFmtMac6) { samplesPerFrame = 6; bytesPerFrame = 1 * ch; }
    else if (f.format == kFmtIma4) { samplesPerFrame = IMA4_SAMPLES_PER_PACKET; bytesPerFrame = IMA4_PACKET_BYTES * ch; }
    else { samplesPerFrame = 1; bytesPerFrame = ch * (f.sampleSize == 16 ? 2u : 1u); }
}

bool MacAudio::soundConverterSupports(const SoundFormat& in, const SoundFormat& out) {
    auto okIn = [](uint32_t f) { return f == kFmtRaw || f == kFmtTwos || f == kFmtNone || f == kFmtMac3 || f == kFmtMac6 || f == kFmtIma4; };
    auto okOut = [](uint32_t f) { return f == kFmtRaw || f == kFmtTwos || f == kFmtNone; };
    return okIn(in.format) && okOut(out.format) && in.numChannels >= 1 && in.numChannels <= 2 &&
           out.numChannels >= 1 && out.numChannels <= 2 && (out.sampleSize == 8 || out.sampleSize == 16);
}

bool MacAudio::soundConvertBuffer(SoundConverterState& st, const uint8_t* in, size_t inFrames,
                                  std::vector<uint8_t>& out, size_t& outFrames) {
    out.clear();
    outFrames = 0;
    if (!soundConverterSupports(st.in, st.out)) return false;
    uint32_t inCh = st.in.numChannels;
    // 1) Decode input into interleaved 16-bit PCM
    std::vector<int16_t> pcm;
    size_t spf = 1, bpf = 1;
    soundFormatPacketInfo(st.in, spf, bpf);
    if (st.in.format == kFmtIma4) {
        decodeIMA4(in, inFrames * bpf, inFrames, inCh, pcm);
    } else if (st.in.format == kFmtMac3 || st.in.format == kFmtMac6) {
        if (st.maceState.size() != MACE_STATE_BLOCK_SIZE * inCh) st.maceState.assign(MACE_STATE_BLOCK_SIZE * inCh, 0);
        pcm.assign(inFrames * 6 * inCh, 0);
        std::vector<uint8_t> chPcm(inFrames * 6);
        for (uint32_t ch = 1; ch <= inCh; ++ch) {
            uint8_t* state = st.maceState.data() + (ch - 1) * MACE_STATE_BLOCK_SIZE;
            if (st.in.format == kFmtMac3) exp1to3(in, chPcm.data(), inFrames, state, state, inCh, ch);
            else exp1to6(in, chPcm.data(), inFrames, state, state, inCh, ch);
            for (size_t i = 0; i < chPcm.size(); ++i) pcm[i * inCh + (ch - 1)] = static_cast<int16_t>((chPcm[i] - 128) << 8);
        }
    } else {
        size_t n = inFrames * inCh;
        pcm.resize(n);
        for (size_t i = 0; i < n; ++i) {
            if (st.in.sampleSize == 16) pcm[i] = static_cast<int16_t>((in[2 * i] << 8) | in[2 * i + 1]);
            else if (st.in.format == kFmtTwos) pcm[i] = static_cast<int16_t>(static_cast<int8_t>(in[i]) * 256);
            else pcm[i] = static_cast<int16_t>((static_cast<int>(in[i]) - 128) * 256);
        }
    }
    size_t frames = inCh ? pcm.size() / inCh : 0;
    // 2) Sample-rate mapping (linear interpolation with phase carried across buffers)
    double inRate = st.in.sampleRate / 65536.0, outRate = st.out.sampleRate / 65536.0;
    std::vector<int16_t> rs;
    size_t rsFrames = frames;
    if (inRate > 0.0 && outRate > 0.0 && std::fabs(inRate - outRate) > 0.01 && frames > 0) {
        double stepIn = inRate / outRate;
        rs.clear();
        double pos = st.ratePhase;
        while (pos < static_cast<double>(frames)) {
            size_t i0 = static_cast<size_t>(pos);
            size_t i1 = std::min(i0 + 1, frames - 1);
            double t = pos - static_cast<double>(i0);
            for (uint32_t ch = 0; ch < inCh; ++ch) {
                double v = pcm[i0 * inCh + ch] * (1.0 - t) + pcm[i1 * inCh + ch] * t;
                rs.push_back(static_cast<int16_t>(std::lround(std::clamp(v, -32768.0, 32767.0))));
            }
            pos += stepIn;
        }
        st.ratePhase = pos - static_cast<double>(frames);
        pcm.swap(rs);
        rsFrames = pcm.size() / inCh;
    }
    // 3) Channel mapping + output encoding
    uint32_t outCh = st.out.numChannels;
    bool out16 = st.out.sampleSize == 16;
    out.reserve(rsFrames * outCh * (out16 ? 2 : 1));
    for (size_t f = 0; f < rsFrames; ++f) {
        for (uint32_t ch = 0; ch < outCh; ++ch) {
            int v;
            if (outCh == inCh) v = pcm[f * inCh + ch];
            else if (inCh == 1) v = pcm[f];
            else v = (pcm[f * 2] + pcm[f * 2 + 1]) / 2;
            if (out16) { out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF)); out.push_back(static_cast<uint8_t>(v & 0xFF)); }
            else if (st.out.format == kFmtTwos) out.push_back(static_cast<uint8_t>(static_cast<int8_t>(v >> 8)));
            else out.push_back(static_cast<uint8_t>((v >> 8) + 128));
        }
    }
    outFrames = rsFrames;
    return true;
}

bool MacAudio::decodeSndResource(const uint8_t* data, size_t len,
                                 std::vector<float>& outSamples, double& outSampleRate) {
    outSamples.clear();
    outSampleRate = 22254.54545;
    if (!data || len < 6) return false;

    uint16_t format = rd16be(data);
    size_t pos = 2;

    if (format == 1) {
        if (pos + 2 > len) return false;
        uint16_t numDataTypes = rd16be(data + pos);
        pos += 2;
        if (pos + static_cast<size_t>(numDataTypes) * 6 + 2 > len) return false;
        pos += static_cast<size_t>(numDataTypes) * 6;
    } else if (format == 2) {
        if (pos + 4 > len) return false;
        pos += 2; // refCount
    } else {
        return false;
    }

    if (pos + 2 > len) return false;
    uint16_t numCommands = rd16be(data + pos);
    pos += 2;

    float ampScale = 1.0f;
    for (uint16_t i = 0; i < numCommands; ++i) {
        if (pos + 8 > len) break;
        uint16_t rawCmd = rd16be(data + pos);
        uint16_t param1 = rd16be(data + pos + 2);
        uint32_t param2 = rd32be(data + pos + 4);
        pos += 8;

        bool hasDataOffset = (rawCmd & 0x8000u) != 0;
        uint16_t cmd = rawCmd & 0x7FFFu;

        if (cmd == 43 /* ampCmd */) {
            ampScale = std::clamp(static_cast<float>(param1) / 255.0f, 0.0f, 1.0f);
        } else if ((cmd == 80 /* soundCmd */ || cmd == 81 /* bufferCmd */) && hasDataOffset) {
            if (param2 < len) {
                if (decodeSoundHeader(data + param2, len - param2, outSamples, outSampleRate)) {
                    if (ampScale != 1.0f) {
                        for (float& s : outSamples) s *= ampScale;
                    }
                    return true;
                }
            }
        }
    }
    return false;
}

void MacAudio::enqueuePcm(std::vector<float>&& samples, double srcRate, int channelId) {
    if (samples.empty() || srcRate <= 0.0) return;

    double durSec = static_cast<double>(samples.size()) / srcRate;
    auto durUs = static_cast<int64_t>(std::max(1000.0, durSec * 1000000.0));
    auto deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(durUs);

    std::lock_guard<std::mutex> lk(voiceMutex_);
    float chVol = 1.0f;
    auto it = channelVolumes_.find(channelId);
    if (it != channelVolumes_.end()) chVol = it->second;

    // Limit total concurrent voices to keep mixing crisp and bounded
    if (pcmVoices_.size() >= 32) {
        pcmVoices_.erase(pcmVoices_.begin());
    }

    PcmVoice pv;
    pv.channelId = channelId;
    pv.samples = std::move(samples);
    pv.srcRate = srcRate;
    pv.readPos = 0.0;
    pv.step = srcRate / static_cast<double>(SAMPLE_RATE);
    pv.volume = chVol;
    pv.endTime = deadline;
    pcmVoices_.push_back(std::move(pv));
}

bool MacAudio::playSndResource(const uint8_t* data, size_t len, int channelId) {
    std::vector<float> samples;
    double srcRate = 22254.54545;
    if (!decodeSndResource(data, len, samples, srcRate)) {
        return false;
    }
    enqueuePcm(std::move(samples), srcRate, channelId);
    return true;
}

bool MacAudio::playSoundHeader(const uint8_t* hdrData, size_t maxLen, int channelId) {
    std::vector<float> samples;
    double srcRate = 22254.54545;
    if (!decodeSoundHeader(hdrData, maxLen, samples, srcRate)) {
        return false;
    }
    enqueuePcm(std::move(samples), srcRate, channelId);
    return true;
}

bool MacAudio::playPcm8(const uint8_t* samples, size_t count, double sampleRate, int channelId) {
    if (!samples || count == 0 || sampleRate <= 0.0) return false;
    std::vector<float> pcm(count);
    for (size_t i = 0; i < count; ++i) {
        pcm[i] = (static_cast<float>(samples[i]) - 128.0f) * (1.0f / 128.0f);
    }
    enqueuePcm(std::move(pcm), sampleRate, channelId);
    return true;
}

bool MacAudio::playSoundDriverBuffer(const uint8_t* synthRec, size_t byteCount, int channelId) {
    if (!synthRec || byteCount < 6) return false;
    // Guard against negative wildcard channelId accidentally clearing Sound Manager channels
    int ch = (channelId >= 0) ? channelId : SOUND_DRIVER_CHANNEL;

    int16_t mode = static_cast<int16_t>(rd16be(synthRec));
    if (mode == 0) {
        // Free-Form Synthesizer (FFSynthRec):
        //   +0: int16 mode = 0 (ffMode)
        //   +2: Fixed count (16.16 ratio relative to 22254.54545 Hz; e.g. 0x00008000 = 11127.27 Hz)
        //   +6: raw 8-bit unsigned PCM samples (0x80 = center)
        uint32_t fixedCount = rd32be(synthRec + 2);
        double rate = (static_cast<double>(fixedCount) / 65536.0) * 22254.54545;
        if (fixedCount == 0 || rate < 1000.0 || rate > 96000.0) {
            rate = 22254.54545;
        }
        size_t sampleCount = byteCount - 6;
        if (sampleCount == 0) return false;

        std::vector<float> pcm(sampleCount);
        const uint8_t* wave = synthRec + 6;
        for (size_t i = 0; i < sampleCount; ++i) {
            pcm[i] = (static_cast<float>(wave[i]) - 128.0f) * (1.0f / 128.0f);
        }
        // Classic .Sound driver is monophonic: a new StartSound replaces any active .Sound buffer
        stopChannel(ch);
        enqueuePcm(std::move(pcm), rate, ch);
        return true;
    }

    if (mode == -1) {
        // Square-Wave Synthesizer (SWSynthRec):
        //   +0: int16 mode = -1 (swMode)
        //   +2: array of Tone triplets { uint16 count, uint16 amplitude (0..255), uint16 duration (ticks) }
        //       terminated by {0, 0, 0}. Frequency = 783360.0 / count Hz.
        constexpr double kSwRate = 22254.54545;
        constexpr size_t kMaxSwSamples = 222545; // Cap at 10 seconds
        std::vector<float> pcm;
        double phase = 0.0;

        for (size_t off = 2; off + 6 <= byteCount && pcm.size() < kMaxSwSamples; off += 6) {
            uint16_t count = rd16be(synthRec + off);
            uint16_t amp   = rd16be(synthRec + off + 2);
            uint16_t dur   = rd16be(synthRec + off + 4);
            if (count == 0 && amp == 0 && dur == 0) break;
            if (dur == 0) continue;

            size_t nSamp = static_cast<size_t>(std::lround((static_cast<double>(dur) / 60.0) * kSwRate));
            nSamp = std::min(nSamp, kMaxSwSamples - pcm.size());
            double freq = (count > 0) ? std::clamp(783360.0 / static_cast<double>(count), 30.0, 10000.0) : 0.0;
            float gain = std::clamp(static_cast<float>(amp) / 255.0f, 0.0f, 1.0f) * 0.45f;
            double dPhase = freq / kSwRate;

            size_t base = pcm.size();
            pcm.resize(base + nSamp, 0.0f);
            if (freq > 0.0 && gain > 0.0f) {
                for (size_t i = 0; i < nSamp; ++i) {
                    pcm[base + i] = (phase < 0.5) ? gain : -gain;
                    phase += dPhase;
                    if (phase >= 1.0) phase -= std::floor(phase);
                }
            }
        }
        if (pcm.empty()) return false;
        stopChannel(ch);
        enqueuePcm(std::move(pcm), kSwRate, ch);
        return true;
    }

    return false;
}

void MacAudio::exp1to3(const uint8_t* inBuf, uint8_t* outBuf, size_t packetCount,
                       const uint8_t* inState, uint8_t* outState,
                       uint32_t numChannels, uint32_t whichChannel) {
    if (!inBuf || !outBuf || packetCount == 0) return;
    uint32_t nCh = std::max<uint32_t>(1u, numChannels);
    uint32_t chIdx = (whichChannel >= 1u && whichChannel <= nCh) ? (whichChannel - 1u) : 0u;

    MaceState st{};
    if (inState) {
        std::memcpy(&st, inState, sizeof(MaceState));
        if (st.index < 0) st.index = 0;
        if (!std::isfinite(st.level)) st.level = 0.0f;
    }

    const float* scaleTbl = maceScaleTable3();
    size_t outPos = 0;

    for (size_t pkt = 0; pkt < packetCount; ++pkt) {
        const uint8_t* p = inBuf + (pkt * static_cast<size_t>(nCh) + static_cast<size_t>(chIdx)) * 2u;
        for (int b = 0; b < 2; ++b) {
            uint8_t byte = p[b];
            // MACE 3:1 packs 3 codes per byte LSB-first: bits [2:0] (3-bit), [4:3] (2-bit), [7:5] (3-bit)
            const uint8_t codes[3] = {
                static_cast<uint8_t>(byte & 0x07u),
                static_cast<uint8_t>((byte >> 3) & 0x03u),
                static_cast<uint8_t>((byte >> 5) & 0x07u)
            };
            const bool is3Bit[3] = {true, false, true};

            for (int k = 0; k < 3; ++k) {
                float sc = scaleTbl[(static_cast<uint32_t>(st.index) >> 4) & 0x7Fu];
                float delta = 0.0f;
                int32_t step = 0;
                decodeMaceCode(codes[k], is3Bit[k], sc, delta, step);
                st.index = std::max<int32_t>(0, st.index + step - (st.index >> 5));
                st.level = std::clamp(st.level * 0.875f + delta, -128.0f, 127.0f);
                outBuf[outPos++] = floatToPcm8(st.level);
            }
        }
    }

    if (outState) {
        std::memcpy(outState, &st, sizeof(MaceState));
    }
}

void MacAudio::exp1to6(const uint8_t* inBuf, uint8_t* outBuf, size_t packetCount,
                       const uint8_t* inState, uint8_t* outState,
                       uint32_t numChannels, uint32_t whichChannel) {
    if (!inBuf || !outBuf || packetCount == 0) return;
    uint32_t nCh = std::max<uint32_t>(1u, numChannels);
    uint32_t chIdx = (whichChannel >= 1u && whichChannel <= nCh) ? (whichChannel - 1u) : 0u;

    MaceState st{};
    if (inState) {
        std::memcpy(&st, inState, sizeof(MaceState));
        if (st.index < 0) st.index = 0;
        if (!std::isfinite(st.level)) st.level = 0.0f;
        if (!std::isfinite(st.prevDelta)) st.prevDelta = 0.0f;
        if (!std::isfinite(st.factor)) st.factor = 0.0f;
        st.factor = std::clamp(st.factor, -1.0f, 0.985f);
    }

    const float* scaleTbl = maceScaleTable3();
    size_t outPos = 0;

    for (size_t pkt = 0; pkt < packetCount; ++pkt) {
        uint8_t byte = inBuf[pkt * static_cast<size_t>(nCh) + static_cast<size_t>(chIdx)];
        // MACE 6:1 packs 3 codes per byte MSB-first: bits [7:5] (3-bit), [4:3] (2-bit), [2:0] (3-bit)
        const uint8_t codes[3] = {
            static_cast<uint8_t>((byte >> 5) & 0x07u),
            static_cast<uint8_t>((byte >> 3) & 0x03u),
            static_cast<uint8_t>(byte & 0x07u)
        };
        const bool is3Bit[3] = {true, false, true};

        for (int k = 0; k < 3; ++k) {
            float sc = 0.5f * scaleTbl[(static_cast<uint32_t>(st.index) >> 4) & 0x7Fu];
            float delta = 0.0f;
            int32_t step = 0;
            decodeMaceCode(codes[k], is3Bit[k], sc, delta, step);
            st.index = std::max<int32_t>(0, st.index + step - (st.index >> 5));

            // 1-pole adaptive predictor + 2-tap zero (d[n] + d[n-1])
            float rawCur = st.factor * st.level + delta + st.prevDelta;
            float cur = std::clamp(rawCur, -128.0f, 127.0f);

            float prod = rawCur * st.level;
            float sgn = (prod > 0.0f) ? 1.0f : ((prod < 0.0f) ? -1.0f : 0.0f);
            st.factor = std::clamp(st.factor * (255.0f / 256.0f) + (1.0f / 128.0f) * sgn, -1.0f, 0.985f);

            // Quarter-sample linear 2x upsampling: (3*prev + cur)/4 and (prev + 3*cur)/4
            outBuf[outPos++] = floatToPcm8((3.0f * st.level + cur) * 0.25f);
            outBuf[outPos++] = floatToPcm8((st.level + 3.0f * cur) * 0.25f);

            st.prevDelta = delta;
            st.level = cur;
        }
    }

    if (outState) {
        std::memcpy(outState, &st, sizeof(MaceState));
    }
}

void MacAudio::enqueueStreamPcm(int channelId, const uint8_t* data, size_t numFrames,
                                int numChannels, int sampleSizeBits, double sampleRate) {
    if (!data || numFrames == 0) return;
    int chCount = std::clamp(numChannels, 1, 2);
    int bits = (sampleSizeBits == 16) ? 16 : 8;
    double rate = (sampleRate >= 1000.0 && sampleRate <= 96000.0) ? sampleRate : 22254.54545;

    std::vector<float> decoded(numFrames);
    size_t bytesPerSample = (bits == 16) ? 2u : 1u;
    size_t frameBytes = static_cast<size_t>(chCount) * bytesPerSample;
    for (size_t f = 0; f < numFrames; ++f) {
        float acc = 0.0f;
        for (int c = 0; c < chCount; ++c) {
            size_t off = f * frameBytes + static_cast<size_t>(c) * bytesPerSample;
            if (bits == 16) {
                int16_t s = static_cast<int16_t>(rd16be(data + off));
                acc += static_cast<float>(s) * (1.0f / 32768.0f);
            } else {
                acc += (static_cast<float>(data[off]) - 128.0f) * (1.0f / 128.0f);
            }
        }
        decoded[f] = acc / static_cast<float>(chCount);
    }

    std::lock_guard<std::mutex> lk(voiceMutex_);
    auto& st = streamChannels_[channelId];
    if (st.buf.size() <= st.head) {
        st.buf.clear();
        st.head = 0;
        st.readPos = 0.0;
    } else if (st.head >= 4096) {
        st.buf.erase(st.buf.begin(), st.buf.begin() + static_cast<ptrdiff_t>(st.head));
        st.head = 0;
    }

    // Bound total queued streaming samples (~6 seconds max) to guard against runaway callers
    constexpr size_t kMaxQueuedSrc = 262144;
    if (st.buf.size() - st.head > kMaxQueuedSrc) {
        size_t drop = (st.buf.size() - st.head) - kMaxQueuedSrc;
        st.head += drop;
    }

    st.srcRate = rate;
    auto vit = channelVolumes_.find(channelId);
    st.volume = (vit != channelVolumes_.end()) ? vit->second : 1.0f;
    st.buf.insert(st.buf.end(), decoded.begin(), decoded.end());
}

size_t MacAudio::queuedStreamFrames(int channelId) const {
    std::lock_guard<std::mutex> lk(voiceMutex_);
    auto calcOutFrames = [](const StreamChannel& st) -> size_t {
        if (st.head >= st.buf.size() || st.srcRate <= 0.0) return 0;
        double remSrc = static_cast<double>(st.buf.size() - st.head) - st.readPos;
        if (remSrc <= 0.0) return 0;
        double step = st.srcRate / static_cast<double>(SAMPLE_RATE);
        return static_cast<size_t>(std::ceil(remSrc / step));
    };

    if (channelId < 0) {
        size_t best = 0;
        for (const auto& [id, st] : streamChannels_) {
            best = std::max(best, calcOutFrames(st));
        }
        return best;
    }
    auto it = streamChannels_.find(channelId);
    return (it != streamChannels_.end()) ? calcOutFrames(it->second) : 0;
}

void MacAudio::stopStream(int channelId) {
    std::lock_guard<std::mutex> lk(voiceMutex_);
    if (channelId < 0) {
        streamChannels_.clear();
        return;
    }
    streamChannels_.erase(channelId);
}

void MacAudio::stopChannel(int channelId) {
    std::lock_guard<std::mutex> lk(voiceMutex_);
    if (channelId < 0) {
        pcmVoices_.clear();
        streamChannels_.clear();
        return;
    }
    pcmVoices_.erase(
        std::remove_if(pcmVoices_.begin(), pcmVoices_.end(),
                       [channelId](const PcmVoice& pv) { return pv.channelId == channelId; }),
        pcmVoices_.end());
    streamChannels_.erase(channelId);
}

bool MacAudio::isChannelBusy(int channelId) {
    std::lock_guard<std::mutex> lk(voiceMutex_);
    auto now = std::chrono::steady_clock::now();

    // Expire finished voices — including wall-clock fallback when no audio thread is active
    // so apps polling SndChannelStatus (scChannelBusy) in headless mode never hang!
    pcmVoices_.erase(
        std::remove_if(pcmVoices_.begin(), pcmVoices_.end(),
                       [&](const PcmVoice& pv) {
                           if (pv.readPos >= static_cast<double>(pv.samples.size())) return true;
                           if (!initialized_ && now >= pv.endTime) return true;
                           return false;
                       }),
        pcmVoices_.end());

    for (const auto& pv : pcmVoices_) {
        if (channelId < 0 || pv.channelId == channelId) {
            return true;
        }
    }
    for (const auto& [id, st] : streamChannels_) {
        if ((channelId < 0 || id == channelId) && st.head < st.buf.size()) {
            return true;
        }
    }
    return false;
}

void MacAudio::setChannelVolume(int channelId, float vol) {
    float clamped = std::clamp(vol, 0.0f, 2.0f);
    std::lock_guard<std::mutex> lk(voiceMutex_);
    channelVolumes_[channelId] = clamped;
    for (auto& pv : pcmVoices_) {
        if (pv.channelId == channelId) pv.volume = clamped;
    }
    auto sit = streamChannels_.find(channelId);
    if (sit != streamChannels_.end()) sit->second.volume = clamped;
}

float MacAudio::channelVolume(int channelId) const {
    std::lock_guard<std::mutex> lk(voiceMutex_);
    auto it = channelVolumes_.find(channelId);
    return (it != channelVolumes_.end()) ? it->second : 1.0f;
}

void MacAudio::advancePlayback(float dtSec) {
    if (dtSec <= 0.0f) return;
    std::lock_guard<std::mutex> lk(voiceMutex_);
    double outFrames = static_cast<double>(dtSec) * static_cast<double>(SAMPLE_RATE);

    for (auto& pv : pcmVoices_) {
        pv.readPos += pv.step * outFrames;
    }
    pcmVoices_.erase(
        std::remove_if(pcmVoices_.begin(), pcmVoices_.end(),
                       [](const PcmVoice& pv) {
                           return pv.readPos >= static_cast<double>(pv.samples.size());
                       }),
        pcmVoices_.end());

    for (auto& [id, st] : streamChannels_) {
        if (st.head >= st.buf.size()) continue;
        double step = st.srcRate / static_cast<double>(SAMPLE_RATE);
        st.readPos += step * outFrames;
        if (st.readPos >= 1.0) {
            size_t adv = static_cast<size_t>(st.readPos);
            st.head = std::min(st.head + adv, st.buf.size());
            st.readPos -= static_cast<double>(adv);
        }
        if (st.head >= st.buf.size()) {
            st.buf.clear();
            st.head = 0;
            st.readPos = 0.0;
        } else if (st.head >= 4096) {
            st.buf.erase(st.buf.begin(), st.buf.begin() + static_cast<ptrdiff_t>(st.head));
            st.head = 0;
        }
    }
}

void MacAudio::mixSamples(float* out, int numSamples) {
    std::memset(out, 0, static_cast<size_t>(numSamples) * sizeof(float));
    bool muted = muted_.load();
    float masterVol = muted ? 0.0f : volume_.load();

    std::lock_guard<std::mutex> lk(voiceMutex_);
    if (voices_.empty() && pcmVoices_.empty() && streamChannels_.empty()) return;

    const float dt = 1.0f / static_cast<float>(SAMPLE_RATE);
    for (int i = 0; i < numSamples; ++i) {
        float mix = 0.0f;

        // 1. Synthesized voices (startup chime, SysBeep, tones)
        for (auto& v : voices_) {
            if (v.elapsed >= v.duration) continue;
            float env = 1.0f;
            if (v.elapsed < v.attack) {
                env = v.elapsed / std::max(0.0001f, v.attack);
            } else {
                env = std::exp(-v.decayRate * (v.elapsed - v.attack));
            }
            float rem = v.duration - v.elapsed;
            if (rem < 0.02f) env *= std::max(0.0f, rem / 0.02f);

            float s = 0.0f;
            if (v.wave == 0) {
                s = std::sin(v.phase);
            } else if (v.wave == 1) {
                // Warm rich Classic Mac chime timbre (fundamental + soft 2nd + gentle 3rd harmonic)
                s = 0.68f * std::sin(v.phase)
                  + 0.22f * std::sin(v.phase * 2.0f)
                  + 0.10f * std::sin(v.phase * 3.0f);
            } else {
                // Soft rounded square (classic Mac sound chip feel without harsh aliasing)
                s = 0.72f * std::sin(v.phase)
                  + 0.20f * std::sin(v.phase * 3.0f)
                  + 0.08f * std::sin(v.phase * 5.0f);
            }

            mix += s * env * v.gain;
            v.phase += kTwoPi * v.freq * dt;
            if (v.phase >= kTwoPi) v.phase -= kTwoPi;
            v.elapsed += dt;
        }

        // 2. Multi-channel one-shot PCM Sound Manager voices (linearly resampled to 44.1 kHz)
        for (auto& pv : pcmVoices_) {
            size_t total = pv.samples.size();
            if (pv.readPos >= static_cast<double>(total)) continue;
            size_t idx0 = static_cast<size_t>(pv.readPos);
            double frac = pv.readPos - static_cast<double>(idx0);
            float s0 = pv.samples[idx0];
            float s1 = (idx0 + 1 < total) ? pv.samples[idx0 + 1] : 0.0f;
            float sample = s0 + static_cast<float>(frac) * (s1 - s0);
            mix += sample * pv.volume * 0.65f;
            pv.readPos += pv.step;
        }

        // 3. Continuous streaming PCM channels (SndPlayDoubleBuffer / MDRV MIDI synth)
        for (auto& [id, st] : streamChannels_) {
            if (st.head >= st.buf.size()) continue;
            size_t idx0 = st.head;
            float s0 = st.buf[idx0];
            float s1 = (idx0 + 1 < st.buf.size()) ? st.buf[idx0 + 1] : s0;
            float sample = s0 + static_cast<float>(st.readPos) * (s1 - s0);
            mix += sample * st.volume * 0.70f;

            double step = st.srcRate / static_cast<double>(SAMPLE_RATE);
            st.readPos += step;
            if (st.readPos >= 1.0) {
                size_t adv = static_cast<size_t>(st.readPos);
                st.head = std::min(st.head + adv, st.buf.size());
                st.readPos -= static_cast<double>(adv);
            }
        }

        // Soft limiter prevents clipping on full chords / layered SFX + music
        out[i] = std::tanh(mix * masterVol);
    }

    voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
                                 [](const Voice& v) { return v.elapsed >= v.duration; }),
                  voices_.end());
    pcmVoices_.erase(std::remove_if(pcmVoices_.begin(), pcmVoices_.end(),
                                    [](const PcmVoice& pv) {
                                        return pv.readPos >= static_cast<double>(pv.samples.size());
                                    }),
                     pcmVoices_.end());

    // Compact or clean up drained stream buffers
    for (auto& [id, st] : streamChannels_) {
        if (st.head >= st.buf.size()) {
            st.buf.clear();
            st.head = 0;
            st.readPos = 0.0;
        } else if (st.head >= 4096) {
            st.buf.erase(st.buf.begin(), st.buf.begin() + static_cast<ptrdiff_t>(st.head));
            st.head = 0;
        }
    }
}

void MacAudio::sdlAudioCallback(void* userdata, uint8_t* stream, int len) {
    auto* self = static_cast<MacAudio*>(userdata);
    int numSamples = len / static_cast<int>(sizeof(float));
    self->mixSamples(reinterpret_cast<float*>(stream), numSamples);
}

// =========================================================================
// Retro MacinTalk-style Speech Synthesis (Speech Manager voices)
// =========================================================================

namespace {

struct SpeechSegment {
    int kind = 0;      // 0 = silence, 1 = vowel, 2 = fricative, 3 = plosive, 4 = voiced consonant
    double dur = 0.0;  // seconds
    char ch = ' ';
};

constexpr double kMaxSpeechSeconds = 30.0;

std::vector<SpeechSegment> planSpeechSegments(const std::string& text, double wordsPerMinute) {
    double wpm = std::clamp(wordsPerMinute, 40.0, 500.0);
    double charDur = 60.0 / (wpm * 6.0); // ~6 characters per spoken word (incl. space)
    std::vector<SpeechSegment> segs;
    segs.reserve(text.size());
    double total = 0.0;
    for (unsigned char raw : text) {
        char c = static_cast<char>(std::tolower(raw));
        SpeechSegment s;
        s.ch = c;
        if (c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'y') {
            s.kind = 1; s.dur = charDur * 1.35;
        } else if (c == 's' || c == 'f' || c == 'h' || c == 'z' || c == 'x' || c == 'c' || c == 'j' || c == 'v') {
            s.kind = 2; s.dur = charDur * 0.85;
        } else if (c == 'p' || c == 't' || c == 'k' || c == 'b' || c == 'd' || c == 'g' || c == 'q') {
            s.kind = 3; s.dur = charDur * 0.55;
        } else if (c >= 'a' && c <= 'z') {
            s.kind = 4; s.dur = charDur * 0.9;
        } else if (c >= '0' && c <= '9') {
            s.kind = 1; s.dur = charDur * 2.0;
        } else if (c == ',' || c == ';' || c == ':') {
            s.kind = 0; s.dur = 0.22;
        } else if (c == '.' || c == '!' || c == '?') {
            s.kind = 0; s.dur = 0.38;
        } else {
            s.kind = 0; s.dur = charDur * 0.6;
        }
        if (total + s.dur > kMaxSpeechSeconds) break;
        total += s.dur;
        segs.push_back(s);
    }
    return segs;
}

void vowelFormants(char c, double& f1, double& f2) {
    switch (c) {
        case 'a': f1 = 730.0; f2 = 1090.0; break;
        case 'e': f1 = 530.0; f2 = 1840.0; break;
        case 'i': f1 = 270.0; f2 = 2290.0; break;
        case 'o': f1 = 570.0; f2 = 840.0;  break;
        case 'u': f1 = 300.0; f2 = 870.0;  break;
        case 'y': f1 = 300.0; f2 = 2000.0; break;
        default:  f1 = 500.0; f2 = 1500.0; break;
    }
}

double formantGain(double f, double f1, double f2) {
    double a = (f - f1) / 110.0;
    double b = (f - f2) / 160.0;
    return 1.0 / (1.0 + a * a) + 0.7 / (1.0 + b * b) + 0.04;
}

} // namespace

double MacAudio::estimateSpeechSeconds(const std::string& text, double wordsPerMinute) {
    double total = 0.0;
    for (const auto& s : planSpeechSegments(text, wordsPerMinute)) total += s.dur;
    return total;
}

std::vector<float> MacAudio::synthesizeSpeech(const std::string& text, int voice,
                                              double wordsPerMinute, double pitchMidi) {
    std::vector<float> out;
    std::vector<SpeechSegment> segs = planSpeechSegments(text, wordsPerMinute);
    if (segs.empty()) return out;

    const double sr = SPEECH_SAMPLE_RATE;
    size_t totalSamples = 0;
    for (const auto& s : segs) totalSamples += static_cast<size_t>(s.dur * sr);
    if (totalSamples == 0) return out;
    out.reserve(totalSamples);

    voice = std::clamp(voice, 0, 3);
    double f0Base = 440.0 * std::pow(2.0, (std::clamp(pitchMidi, 20.0, 100.0) - 69.0) / 12.0);
    f0Base = std::clamp(f0Base, 50.0, 600.0);
    bool question = text.find('?') != std::string::npos;

    const int chorusCount = (voice == 3) ? 3 : 1;
    const double detune[3] = {1.0, 1.059, 0.944};
    double phase[3] = {0.0, 0.0, 0.0};
    uint32_t lcg = 0x2545F491u;
    float prevNoise = 0.0f;
    size_t pos = 0;

    for (const auto& seg : segs) {
        size_t len = static_cast<size_t>(seg.dur * sr);
        if (len == 0) continue;
        double f1 = 500.0, f2 = 1500.0;
        if (seg.kind == 1) vowelFormants(seg.ch, f1, f2);
        else if (seg.kind == 4) { f1 = 300.0; f2 = 1200.0; }
        double rampLen = std::max(1.0, 0.004 * sr);

        for (size_t s = 0; s < len; ++s) {
            double t = static_cast<double>(pos + s) / sr;
            double progress = static_cast<double>(pos + s) / static_cast<double>(totalSamples);
            double env = std::min({1.0, static_cast<double>(s) / rampLen,
                                   static_cast<double>(len - s) / rampLen});
            double f0 = f0Base;
            if (voice != 2) f0 *= 1.0 + 0.08 * (0.5 - progress);         // natural declination
            if (question && progress > 0.75) f0 *= 1.0 + (progress - 0.75) * 1.6; // rising question
            if (voice == 1) f0 *= 1.0 + 0.012 * std::sin(2.0 * 3.14159265358979 * 5.5 * t); // vibrato

            double sample = 0.0;
            if (seg.kind == 1 || seg.kind == 4) {
                for (int v = 0; v < chorusCount; ++v) {
                    double fv = f0 * detune[v];
                    phase[v] += fv / sr;
                    phase[v] -= std::floor(phase[v]);
                    int harmonics = std::clamp(static_cast<int>(3800.0 / fv), 1, (voice == 0) ? 16 : 12);
                    double acc = 0.0, norm = 0.0;
                    for (int k = 1; k <= harmonics; ++k) {
                        double g = formantGain(k * fv, f1, f2);
                        acc += g * std::sin(2.0 * 3.14159265358979 * k * phase[v]);
                        norm += g;
                    }
                    sample += (norm > 0.0) ? (acc / norm) * 2.2 : 0.0;
                }
                sample /= chorusCount;
                if (seg.kind == 4) sample *= 0.6;
            } else if (seg.kind == 2) {
                lcg = lcg * 1664525u + 1013904223u;
                float noise = static_cast<float>(static_cast<int32_t>(lcg >> 1) - 0x40000000) / 1073741824.0f;
                sample = 0.45 * static_cast<double>(noise - prevNoise); // high-passed hiss
                prevNoise = noise;
            } else if (seg.kind == 3) {
                size_t burstLen = std::max<size_t>(1, len * 3 / 10);
                if (s < burstLen) {
                    lcg = lcg * 1664525u + 1013904223u;
                    float noise = static_cast<float>(static_cast<int32_t>(lcg >> 1) - 0x40000000) / 1073741824.0f;
                    sample = 0.6 * static_cast<double>(noise) * (1.0 - static_cast<double>(s) / static_cast<double>(burstLen));
                }
            }
            if (voice == 2) { // Zarvox: robotic 30 Hz ring/gate modulation
                sample *= (std::sin(2.0 * 3.14159265358979 * 30.0 * t) >= 0.0) ? 1.0 : 0.35;
            }
            out.push_back(static_cast<float>(std::clamp(sample * env * 0.3, -1.0, 1.0)));
        }
        pos += len;
    }
    return out;
}

double MacAudio::playSpeech(const std::string& text, int voice, double wordsPerMinute, double pitchMidi,
                            int channelId) {
    std::vector<float> samples = synthesizeSpeech(text, voice, wordsPerMinute, pitchMidi);
    double secs = static_cast<double>(samples.size()) / SPEECH_SAMPLE_RATE;
    if (!samples.empty()) {
        enqueuePcm(std::move(samples), SPEECH_SAMPLE_RATE, channelId);
    }
    return secs;
}

} // namespace mac
