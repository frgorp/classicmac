// Standalone SDL2 Host Application for Iron Crusade: Sector 40K
// Supports Linux x64, Win64 MinGW-w64, and --headless-screenshot <out.ppm> --frames <N>

#include "iron_crusade_core.h"

#include <SDL.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "app_icon.h"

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
    bool singleSelectDread = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--headless-screenshot" && i + 1 < argc) {
            headlessPath = argv[++i];
        } else if (arg == "--frames" && i + 1 < argc) {
            headlessFrames = std::max(1, std::atoi(argv[++i]));
        } else if (arg == "--single-select") {
            singleSelectDread = true;
        }
    }

    auto st = std::make_unique<iron_crusade::GameState>();
    iron_crusade::initGame(st.get(), 0x40C01998u, true);

    if (!headlessPath.empty()) {
        iron_crusade::InputState empty{};
        for (int f = 0; f < headlessFrames; ++f) {
            iron_crusade::stepGame(st.get(), empty);
        }
        if (singleSelectDread) {
            iron_crusade::selectSingleUnitKind(st.get(), iron_crusade::kDreadMech);
        }
        iron_crusade::renderGame(st.get());
        if (!writePPM(headlessPath, st->framebuffer, iron_crusade::kScreenW, iron_crusade::kScreenH)) {
            std::fprintf(stderr, "Failed to write screenshot: %s\n", headlessPath.c_str());
            return 1;
        }
        std::printf("Saved %dx%d screenshot: %s (tick=%u ore=%d ko=%d)\n",
                    iron_crusade::kScreenW, iron_crusade::kScreenH, headlessPath.c_str(),
                    st->tick, static_cast<int>(st->ore), static_cast<int>(st->enemyKills));
        return 0;
    }

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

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
        iron_crusade::renderGame(st.get());
        SDL_UpdateTexture(tex, nullptr, st->framebuffer, iron_crusade::kScreenW * 4);
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, nullptr, nullptr);
        SDL_RenderPresent(ren);

        uint32_t now = SDL_GetTicks();
        if (now - lastMs < 33u) SDL_Delay(33u - (now - lastMs));
        lastMs = SDL_GetTicks();
    }

    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
