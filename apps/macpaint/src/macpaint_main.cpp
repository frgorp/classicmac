#include "macpaint_core.h"
#include "../../../src/app_icon.h"
#include <SDL.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

int main(int argc, char* argv[]) {
    macpaint_app::MacPaintEngine engine;
    engine.populateDemoArtwork();

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--demo-screenshot") == 0 && i + 1 < argc) {
            std::string outPath = argv[++i];
            bool ok = engine.exportUIScreenshotPNG(outPath);
            std::printf("%s: %s\n", ok ? "Wrote" : "Failed to write", outPath.c_str());
            return ok ? 0 : 1;
        }
    }

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    int winW = engine.uiWidth();
    int winH = engine.uiHeight();
    SDL_Window* win = SDL_CreateWindow(
        "Classic MacPaint 2.0",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        winW, winH, SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
    if (!win) {
        SDL_Quit();
        return 1;
    }

    // Apply clean-room Classic Mac window icon
    SDL_Surface* icon = SDL_CreateRGBSurfaceFrom(
        const_cast<uint8_t*>(classicmac_icon::kRGBA),
        classicmac_icon::kWidth, classicmac_icon::kHeight, 32,
        classicmac_icon::kWidth * 4,
        0x000000FFu, 0x0000FF00u, 0x00FF0000u, 0xFF000000u);
    if (icon) {
        SDL_SetWindowIcon(win, icon);
        SDL_FreeSurface(icon);
    }

    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, winW, winH);

    std::vector<uint8_t> rgba;
    int uw = 0, uh = 0;
    bool dirty = true;
    bool running = true;
    bool painting = false;

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            } else if (ev.type == SDL_KEYDOWN) {
                bool cmd = (ev.key.keysym.mod & (KMOD_CTRL | KMOD_GUI)) != 0;
                bool shift = (ev.key.keysym.mod & KMOD_SHIFT) != 0;
                if (cmd && ev.key.keysym.sym == SDLK_q) running = false;
                else if (cmd && ev.key.keysym.sym == SDLK_z) {
                    if (shift) engine.redo();
                    else engine.undo();
                    dirty = true;
                } else if (cmd && ev.key.keysym.sym == SDLK_y) {
                    engine.redo(); dirty = true;
                } else if (cmd && ev.key.keysym.sym == SDLK_n) {
                    engine.clear(0); dirty = true;
                } else if (cmd && ev.key.keysym.sym == SDLK_s) {
                    engine.exportPNG("macpaint_out.png");
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                int x = ev.button.x, y = ev.button.y;
                if (engine.handleUIClick(x, y)) {
                    dirty = true;
                } else {
                    int cx = x - engine.canvasX();
                    int cy = y - engine.canvasY();
                    if (cx >= 0 && cy >= 0 && cx < engine.width() && cy < engine.height()) {
                        engine.beginStroke(cx, cy);
                        painting = true;
                        dirty = true;
                    }
                }
            } else if (ev.type == SDL_MOUSEMOTION && painting) {
                engine.moveStroke(ev.motion.x - engine.canvasX(), ev.motion.y - engine.canvasY());
                dirty = true;
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT && painting) {
                engine.endStroke(ev.button.x - engine.canvasX(), ev.button.y - engine.canvasY());
                painting = false;
                dirty = true;
            }
        }
        if (dirty) {
            engine.renderUI(rgba, uw, uh);
            SDL_UpdateTexture(tex, nullptr, rgba.data(), uw * 4);
            dirty = false;
        }
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, nullptr, nullptr);
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }

    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
