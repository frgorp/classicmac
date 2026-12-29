// Standalone SDL2 Host Application for Iron Crusade: Sector 40K
// Supports Linux x64, Win64 MinGW-w64, and --headless-screenshot <out.ppm> --frames <N>

#include "iron_crusade_core.h"
#include "iron_crusade_sfx.h"

#include <SDL.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "app_icon.h"

namespace {

constexpr int kNumVoices = 8;

struct SfxVoice {
    uint8_t active;
    uint8_t clipId;
    uint32_t pos;
    uint32_t len;
};

struct SdlAudioEngine {
    uint8_t clips[iron_crusade::kSfxCount][iron_crusade::kSfxMaxSamples];
    uint32_t lens[iron_crusade::kSfxCount];
    SfxVoice voices[kNumVoices];
    uint8_t cooldown[iron_crusade::kSfxCount];
    SDL_AudioDeviceID dev = 0;
    uint32_t totalTriggers = 0;
    uint32_t seenMask = 0;

    void initClips() {
        std::memset(voices, 0, sizeof(voices));
        std::memset(cooldown, 0, sizeof(cooldown));
        for (uint8_t i = 0; i < iron_crusade::kSfxCount; ++i) {
            lens[i] = iron_crusade::sfxClipLen(i);
            iron_crusade::synthesizeSfxPcm8(i, clips[i], lens[i]);
        }
    }

    static void SDLCALL callback(void* userdata, Uint8* stream, int lenBytes) {
        auto* self = static_cast<SdlAudioEngine*>(userdata);
        int16_t* out = reinterpret_cast<int16_t*>(stream);
        int samples = lenBytes / static_cast<int>(sizeof(int16_t));
        for (int s = 0; s < samples; ++s) {
            int32_t mix = 0;
            for (int v = 0; v < kNumVoices; ++v) {
                SfxVoice& voice = self->voices[v];
                if (!voice.active) continue;
                int32_t pcm = static_cast<int32_t>(self->clips[voice.clipId][voice.pos]) - 128;
                mix += pcm * 96;
                ++voice.pos;
                if (voice.pos >= voice.len) voice.active = 0;
            }
            if (mix > 32767) mix = 32767;
            if (mix < -32768) mix = -32768;
            out[s] = static_cast<int16_t>(mix);
        }
    }

    void openDevice() {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            std::fprintf(stderr, "Audio disabled (SDL_INIT_AUDIO failed): %s\n", SDL_GetError());
            return;
        }
        SDL_AudioSpec want{};
        want.freq = static_cast<int>(iron_crusade::kSfxSampleRate);
        want.format = AUDIO_S16SYS;
        want.channels = 1;
        want.samples = 512;
        want.callback = &SdlAudioEngine::callback;
        want.userdata = this;
        dev = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
        if (dev == 0) {
            std::fprintf(stderr, "Audio disabled (SDL_OpenAudioDevice failed): %s\n", SDL_GetError());
            return;
        }
        SDL_PauseAudioDevice(dev, 0);
    }

    void triggerFlags(uint32_t sfxFlags) {
        if (dev != 0) SDL_LockAudioDevice(dev);
        for (uint8_t i = 0; i < iron_crusade::kSfxCount; ++i) {
            if (cooldown[i] > 0u) --cooldown[i];
            if ((sfxFlags & (1u << i)) == 0u || cooldown[i] != 0u) continue;
            cooldown[i] = iron_crusade::sfxCooldownTicks(i);
            ++totalTriggers;
            seenMask |= (1u << i);
            if (dev == 0) continue;
            int slot = 0;
            uint32_t maxPos = 0;
            for (int v = 0; v < kNumVoices; ++v) {
                if (!voices[v].active) { slot = v; break; }
                if (voices[v].pos >= maxPos) { maxPos = voices[v].pos; slot = v; }
            }
            voices[slot].active = 1;
            voices[slot].clipId = i;
            voices[slot].pos = 0;
            voices[slot].len = lens[i];
        }
        if (dev != 0) SDL_UnlockAudioDevice(dev);
    }

    void closeDevice() {
        if (dev != 0) {
            SDL_CloseAudioDevice(dev);
            dev = 0;
        }
    }
};

uint8_t parseFaction(const std::string& s) {
    if (s == "guard") return iron_crusade::kArmyGuard;
    if (s == "crusade") return iron_crusade::kArmyCrusade;
    return iron_crusade::kArmyAllied;
}

uint8_t parseSelectKind(const std::string& s) {
    if (s == "trooper") return iron_crusade::kIronTrooper;
    if (s == "dread") return iron_crusade::kDreadMech;
    if (s == "tank") return iron_crusade::kBattleTank;
    if (s == "officer") return iron_crusade::kOfficer;
    if (s == "arty") return iron_crusade::kArtillery;
    if (s == "rifle") return iron_crusade::kGuardRifle;
    return iron_crusade::kUnitNone;
}

} // namespace

static bool writePPM(const std::string& path, const uint32_t* fb, int w, int h) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; ++i) {
        uint8_t rgb[3] = {
            static_cast<uint8_t>((fb[i] >> 16) & 0xFFu),
            static_cast<uint8_t>((fb[i] >> 8) & 0xFFu),
            static_cast<uint8_t>(fb[i] & 0xFFu)
        };
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
    return true;
}

int main(int argc, char** argv) {
    std::string headlessPath;
    int headlessFrames = 60;
    uint8_t armyMode = iron_crusade::kArmyAllied;
    uint8_t selectKind = iron_crusade::kUnitNone;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--headless-screenshot" && i + 1 < argc) {
            headlessPath = argv[++i];
        } else if (arg == "--frames" && i + 1 < argc) {
            headlessFrames = std::max(1, std::atoi(argv[++i]));
        } else if (arg == "--faction" && i + 1 < argc) {
            armyMode = parseFaction(argv[++i]);
        } else if (arg == "--select" && i + 1 < argc) {
            selectKind = parseSelectKind(argv[++i]);
        } else if (arg == "--single-select") {
            selectKind = iron_crusade::kDreadMech;
        }
    }

    auto st = std::make_unique<iron_crusade::GameState>();
    iron_crusade::initGame(st.get(), 0x40C01998u, true, armyMode);
    auto audio = std::make_unique<SdlAudioEngine>();
    audio->initClips();

    if (!headlessPath.empty()) {
        iron_crusade::InputState empty{};
        for (int f = 0; f < headlessFrames; ++f) {
            iron_crusade::stepGame(st.get(), empty);
            audio->triggerFlags(st->sfxFlags);
        }
        if (selectKind != iron_crusade::kUnitNone) {
            iron_crusade::selectSingleUnitKind(st.get(), selectKind);
        }
        iron_crusade::renderGame(st.get());
        if (!writePPM(headlessPath, st->framebuffer, iron_crusade::kScreenW, iron_crusade::kScreenH)) {
            std::fprintf(stderr, "Failed to write screenshot: %s\n", headlessPath.c_str());
            return 1;
        }
        std::printf("Saved %dx%d screenshot: %s (mode=%u tick=%u ore=%d ko=%d sfx=%u mask=0x%03x)\n",
                    iron_crusade::kScreenW, iron_crusade::kScreenH, headlessPath.c_str(),
                    static_cast<unsigned>(st->armyMode), st->tick,
                    static_cast<int>(st->ore), static_cast<int>(st->enemyKills),
                    audio->totalTriggers, audio->seenMask);
        return 0;
    }

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    audio->openDevice();

    SDL_Window* win = SDL_CreateWindow("Iron Crusade: Sector 40K",
                                       SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       iron_crusade::kScreenW * 2, iron_crusade::kScreenH * 2,
                                       SDL_WINDOW_RESIZABLE);
    if (!win) {
        SDL_Quit();
        return 1;
    }
    SDL_Surface* iconSurf = SDL_CreateRGBSurfaceFrom(
        const_cast<uint8_t*>(classicmac_icon::kRGBA),
        classicmac_icon::kWidth, classicmac_icon::kHeight, 32, classicmac_icon::kWidth * 4,
        0x000000FFu, 0x0000FF00u, 0x00FF0000u, 0xFF000000u);
    if (iconSurf) {
        SDL_SetWindowIcon(win, iconSurf);
        SDL_FreeSurface(iconSurf);
    }

    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    SDL_RenderSetLogicalSize(ren, iron_crusade::kScreenW, iron_crusade::kScreenH);
    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                         iron_crusade::kScreenW, iron_crusade::kScreenH);

    bool running = true;
    uint32_t lastMs = SDL_GetTicks();
    while (running) {
        iron_crusade::InputState in{};
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) running = false;
            else if (ev.type == SDL_KEYDOWN) {
                SDL_Keycode kc = ev.key.keysym.sym;
                if (kc == SDLK_ESCAPE) running = false;
                else if (kc >= SDLK_a && kc <= SDLK_z) in.keyPressed = static_cast<uint8_t>(kc - SDLK_a + 'A');
                else if (kc == SDLK_1) in.keyPressed = '1';
                else if (kc == SDLK_2) in.keyPressed = '2';
                else if (kc == SDLK_3) in.keyPressed = '3';
            }
        }
        int mx = 0, my = 0;
        uint32_t mbtn = SDL_GetMouseState(&mx, &my);
        int ww = 1, wh = 1;
        SDL_GetWindowSize(win, &ww, &wh);
        if (ww > 0 && wh > 0) {
            in.mouseX = static_cast<int16_t>((mx * iron_crusade::kScreenW) / ww);
            in.mouseY = static_cast<int16_t>((my * iron_crusade::kScreenH) / wh);
        }
        in.mouseDown = (mbtn & SDL_BUTTON(SDL_BUTTON_LEFT)) != 0 ? 1 : 0;
        in.rightDown = (mbtn & SDL_BUTTON(SDL_BUTTON_RIGHT)) != 0 ? 1 : 0;
        const uint8_t* ks = SDL_GetKeyboardState(nullptr);
        in.keyLeft  = (ks[SDL_SCANCODE_LEFT] || ks[SDL_SCANCODE_A]) ? 1 : 0;
        in.keyRight = (ks[SDL_SCANCODE_RIGHT] || ks[SDL_SCANCODE_D]) ? 1 : 0;
        in.keyUp    = (ks[SDL_SCANCODE_UP] || ks[SDL_SCANCODE_W]) ? 1 : 0;
        in.keyDown  = (ks[SDL_SCANCODE_DOWN] || ks[SDL_SCANCODE_S]) ? 1 : 0;

        iron_crusade::stepGame(st.get(), in);
        audio->triggerFlags(st->sfxFlags);
        iron_crusade::renderGame(st.get());
        SDL_UpdateTexture(tex, nullptr, st->framebuffer, iron_crusade::kScreenW * 4);
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, nullptr, nullptr);
        SDL_RenderPresent(ren);

        uint32_t now = SDL_GetTicks();
        if (now - lastMs < 33u) SDL_Delay(33u - (now - lastMs));
        lastMs = SDL_GetTicks();
    }

    audio->closeDevice();
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
