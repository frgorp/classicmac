#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace mac {

// Classic Macintosh Audio Engine powered by SDL2 Audio (with runtime PulseAudio fallback on minimal Linux builds).
// Synthesizes the iconic warm Macintosh startup chime chord and Classic Mac SysBeep in real time.
class MacAudio {
public:
    MacAudio() = default;
    ~MacAudio();

    bool init();
    void shutdown();

    void playStartupChime();
    void playBeep();
    void playTone(float freqHz, float durationSec, float gain = 0.25f);

    void setMuted(bool muted) { muted_.store(muted); }
    bool isMuted() const { return muted_.load(); }
    void setVolume(float vol); // 0.0 .. 1.0
    float volume() const { return volume_.load(); }

    const std::string& driverName() const { return driverName_; }
    bool isInitialized() const { return initialized_; }

    // Deterministic PCM mixer (also callable directly by unit tests!)
    void mixSamples(float* out, int numSamples);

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

    static constexpr int SAMPLE_RATE = 44100;

    bool initialized_ = false;
    uint32_t sdlDeviceId_ = 0;
    std::string driverName_ = "none";

    std::atomic<bool> muted_{false};
    std::atomic<float> volume_{0.65f};
    std::mutex voiceMutex_;
    std::vector<Voice> voices_;

    // Optional runtime dlopen("libpulse-simple.so.0") fallback on Linux containers without ALSA/Pulse dev headers
    std::atomic<bool> pulseRunning_{false};
    std::thread pulseThread_;

    static void sdlAudioCallback(void* userdata, uint8_t* stream, int len);
    bool tryStartLinuxPulseFallback();
};

} // namespace mac
