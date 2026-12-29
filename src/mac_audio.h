#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#if !defined(__EMSCRIPTEN__)
#include <thread>
#endif
#include <unordered_map>
#include <vector>

namespace mac {

// Classic Macintosh Audio Engine powered by SDL2 Audio (with runtime PulseAudio fallback on minimal Linux builds).
// Synthesizes the iconic warm Macintosh startup chime chord, Classic Mac SysBeep, and mixes multi-channel
// PCM audio from Macintosh 'snd ' (Format 1 / Format 2) resources, SoundHeader buffers, and continuous
// SndPlayDoubleBuffer PCM streams (e.g., MDRV MIDI wavetable synthesizers) in real time.
class MacAudio {
public:
    MacAudio() = default;
    ~MacAudio();

    bool init();
    void shutdown();

    void playStartupChime();
    void playBeep();
    void playTone(float freqHz, float durationSec, float gain = 0.25f);

    // Classic Mac Sound Manager One-Shot PCM Playback ('snd ' Format 1 & 2, stdSH / extSH / cmpSH)
    bool playSndResource(const uint8_t* data, size_t len, int channelId = 0);
    bool playSoundHeader(const uint8_t* hdrData, size_t maxLen, int channelId = 0);
    bool playPcm8(const uint8_t* samples, size_t count, double sampleRate, int channelId = 0);

    // Classic Mac Sound Driver (.Sound, ioRefNum = -4) buffer playback:
    // Dedicated positive MacAudio channel ID (negative channelIds are "all channels" wildcards).
    static constexpr int SOUND_DRIVER_CHANNEL = 4000;
    // Supports Free-Form Synthesizer (mode == 0, FFSynthRec: 16.16 Fixed rate ratio @ 22254.545 Hz + 8-bit PCM at +6)
    // and Square-Wave Synthesizer (mode == -1, SWSynthRec: Tone triplets {count, amp, duration}).
    bool playSoundDriverBuffer(const uint8_t* synthRec, size_t byteCount,
                               int channelId = SOUND_DRIVER_CHANNEL);

    // Clean-room Apple MACE 3:1 (Exp1to3) and 6:1 (Exp1to6) audio decompression.
    // Expands `packetCount` MACE packets into `6 * packetCount` 8-bit unsigned PCM samples (0x80 = silence)
    // for `whichChannel` (1-based: 1..numChannels; 0 defaults to channel 1).
    // Input packet stride: 2 * numChannels bytes (Exp1to3), 1 * numChannels bytes (Exp1to6).
    // Optional `inState` / `outState` point to 128-byte Apple StateBlock buffers (null or all-zeros = fresh state;
    // inState == outState aliasing is supported safely).
    static constexpr size_t MACE_STATE_BLOCK_SIZE = 128;
    static void exp1to3(const uint8_t* inBuf, uint8_t* outBuf, size_t packetCount,
                        const uint8_t* inState = nullptr, uint8_t* outState = nullptr,
                        uint32_t numChannels = 1, uint32_t whichChannel = 1);
    static void exp1to6(const uint8_t* inBuf, uint8_t* outBuf, size_t packetCount,
                        const uint8_t* inState = nullptr, uint8_t* outState = nullptr,
                        uint32_t numChannels = 1, uint32_t whichChannel = 1);

    // Clean-room Apple IMA4 (QuickTime 4:1 IMA ADPCM): 34-byte packets per channel = 2-byte big-endian header
    // (top 9 bits predictor, low 7 bits step index) + 32 bytes of nibbles (low nibble first) = 64 samples.
    // Stereo streams interleave one packet per channel. Writes packetCount * 64 interleaved 16-bit frames.
    static constexpr size_t IMA4_PACKET_BYTES = 34;
    static constexpr size_t IMA4_SAMPLES_PER_PACKET = 64;
    static size_t decodeIMA4(const uint8_t* in, size_t inBytes, size_t packetCount, uint32_t numChannels,
                             std::vector<int16_t>& outInterleaved);

    // Sound Manager 3.x SoundConverter engine (raw/twos/MAC3/MAC6/ima4 -> raw/twos PCM, channel & rate mapping)
    struct SoundFormat {
        uint32_t format = 0x72617720u; // 'raw '
        uint16_t numChannels = 1;
        uint16_t sampleSize = 8;
        uint32_t sampleRate = 0x56EE8BA3u; // 22254.5454 Hz (UnsignedFixed)
    };
    struct SoundConverterState {
        SoundFormat in, out;
        bool begun = false;
        std::vector<uint8_t> maceState; // per-channel 128-byte MACE StateBlocks
        double ratePhase = 0.0;
    };
    static bool soundConverterSupports(const SoundFormat& in, const SoundFormat& out);
    // Input "frames" are packets for compressed formats (MAC3: 6 samples / 2 bytes, MAC6: 6 / 1, ima4: 64 / 34).
    static void soundFormatPacketInfo(const SoundFormat& f, size_t& samplesPerFrame, size_t& bytesPerFrame);
    static bool soundConvertBuffer(SoundConverterState& st, const uint8_t* in, size_t inFrames,
                                   std::vector<uint8_t>& out, size_t& outFrames);

    // Classic Mac Sound Manager Continuous Streaming PCM (SndPlayDoubleBuffer / MDRV MIDI synth)
    // Supports 8-bit unsigned & 16-bit big-endian signed mono/stereo PCM, linearly resampled to 44.1 kHz
    // with exact fractional phase continuity across chunk boundaries (zero clicks/pops).
    void enqueueStreamPcm(int channelId, const uint8_t* data, size_t numFrames,
                          int numChannels, int sampleSizeBits, double sampleRate);
    // Remaining queued output frames at 44.1 kHz for channelId (or max across all channels if < 0)
    size_t queuedStreamFrames(int channelId) const;
    void stopStream(int channelId); // channelId < 0 stops all streaming channels

    void stopChannel(int channelId); // channelId < 0 stops all PCM & streaming channels
    bool isChannelBusy(int channelId);
    void setChannelVolume(int channelId, float vol);
    float channelVolume(int channelId) const;

    // Advance PCM & stream playback clock deterministically when running headless without an audio callback thread
    void advancePlayback(float dtSec);

    // Standalone decoders for 'snd ' resources and Mac SoundHeader structures (returns mono [-1, 1] floats)
    static bool decodeSndResource(const uint8_t* data, size_t len,
                                  std::vector<float>& outSamples, double& outSampleRate);
    static bool decodeSoundHeader(const uint8_t* hdrData, size_t maxLen,
                                  std::vector<float>& outSamples, double& outSampleRate);

    void setMuted(bool muted) { muted_.store(muted); }
    bool isMuted() const { return muted_.load(); }
    void setVolume(float vol); // 0.0 .. 1.0
    float volume() const { return volume_.load(); }

    const std::string& driverName() const { return driverName_; }
    bool isInitialized() const { return initialized_; }
    bool hasActiveAudio() const {
        if (muted_.load() || volume_.load() <= 0.0f) return false;
        std::lock_guard<std::mutex> lk(voiceMutex_);
        if (!voices_.empty() || !pcmVoices_.empty()) return true;
        for (const auto& kv : streamChannels_) {
            if (kv.second.head < kv.second.buf.size()) return true;
        }
        return false;
    }

    // Deterministic PCM mixer (also callable directly by unit tests!)
    void mixSamples(float* out, int numSamples);
    void renderSamples(float* out, int numSamples) { mixSamples(out, numSamples); }

    // Retro MacinTalk-style Speech Synthesis (Mac OS 7.5.5 Speech Manager voices):
    //   voice 0 = Fred (buzzy male), 1 = Victoria (bright female + vibrato),
    //   voice 2 = Zarvox (monotone robotic ring-modulated), 3 = Trinoids (3-voice detuned chorus).
    // `wordsPerMinute` controls cadence; `pitchMidi` is the baseline pitch as a MIDI note number (60 = middle C).
    static constexpr int SPEECH_CHANNEL = 4100;
    static constexpr double SPEECH_SAMPLE_RATE = 22050.0;
    static double estimateSpeechSeconds(const std::string& text, double wordsPerMinute);
    static std::vector<float> synthesizeSpeech(const std::string& text, int voice,
                                               double wordsPerMinute, double pitchMidi);
    // Synthesizes + enqueues speech on `channelId`, returning its duration in seconds.
    double playSpeech(const std::string& text, int voice, double wordsPerMinute, double pitchMidi,
                      int channelId = SPEECH_CHANNEL);

private:
    struct Voice {
        float freq = 440.0f;
        float phase = 0.0f;
        float elapsed = 0.0f;
        float duration = 0.2f;
        float attack = 0.005f;
        float decayRate = 4.0f;
        float gain = 0.2f;
        int wave = 0; // 0=sine, 1=warm organ/chime (fundamental+2nd+3rd), 2=soft square
    };

    struct PcmVoice {
        int channelId = 0;
        std::vector<float> samples;
        double srcRate = 22254.54545;
        double readPos = 0.0;
        double step = 22254.54545 / 44100.0;
        float volume = 1.0f;
        std::chrono::steady_clock::time_point endTime{};
    };

    struct StreamChannel {
        std::vector<float> buf;
        size_t head = 0;
        double srcRate = 22254.54545;
        double readPos = 0.0; // Fractional sample position [0.0, 1.0) carried across chunks
        float volume = 1.0f;
    };

    static constexpr int SAMPLE_RATE = 44100;

    bool initialized_ = false;
#if !defined(__EMSCRIPTEN__)
    uint32_t sdlDeviceId_ = 0;
#endif
    std::string driverName_ = "none";

    std::atomic<bool> muted_{false};
    std::atomic<float> volume_{0.65f};
    mutable std::mutex voiceMutex_;
    std::vector<Voice> voices_;
    std::vector<PcmVoice> pcmVoices_;
    std::unordered_map<int, StreamChannel> streamChannels_;
    std::unordered_map<int, float> channelVolumes_;

    // Optional runtime dlopen("libpulse-simple.so.0") fallback on Linux containers without ALSA/Pulse dev headers
#if !defined(__EMSCRIPTEN__)
    std::atomic<bool> pulseRunning_{false};
    std::thread pulseThread_;
#endif

    void enqueuePcm(std::vector<float>&& samples, double srcRate, int channelId);
    static void sdlAudioCallback(void* userdata, uint8_t* stream, int len);
    bool tryStartLinuxPulseFallback();
};

} // namespace mac
