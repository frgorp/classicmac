#include "calculator_core.h"
#include "../../../src/app_icon.h"
#include <SDL.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

int main(int argc, char* argv[]) {
    calculator_app::CalculatorEngine calc;
    calc.populateDemoSession();

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--demo-screenshot") == 0 && i + 1 < argc) {
            std::string outPath = argv[++i];
            bool ok = calc.exportUIScreenshotPNG(outPath);
            std::printf("%s: %s\n", ok ? "Wrote" : "Failed to write", outPath.c_str());
            return ok ? 0 : 1;
        }
    }

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    int winW = calculator_app::CalculatorEngine::kWinW;
    int winH = calculator_app::CalculatorEngine::kWinH;
    SDL_Window* win = SDL_CreateWindow(
        "Classic Calculator",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        winW, winH, SDL_WINDOW_SHOWN);
    if (!win) { SDL_Quit(); return 1; }

    SDL_Surface* icon = SDL_CreateRGBSurfaceFrom(
        const_cast<uint8_t*>(classicmac_icon::kRGBA),
        classicmac_icon::kWidth, classicmac_icon::kHeight, 32,
        classicmac_icon::kWidth * 4,
        0x000000FFu, 0x0000FF00u, 0x00FF0000u, 0xFF000000u);
    if (icon) { SDL_SetWindowIcon(win, icon); SDL_FreeSurface(icon); }

    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, winW, winH);

    std::vector<uint8_t> rgba;
    int uw = 0, uh = 0;
    bool dirty = true, running = true;

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) running = false;
            else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                if (calc.handleUIClick(ev.button.x, ev.button.y)) dirty = true;
            } else if (ev.type == SDL_KEYDOWN) {
                bool cmd = (ev.key.keysym.mod & (KMOD_CTRL | KMOD_GUI)) != 0;
                SDL_Keycode k = ev.key.keysym.sym;
                if (cmd && k == SDLK_q) running = false;
                else if (k >= SDLK_0 && k <= SDLK_9) { calc.inputDigit(static_cast<char>('0' + (k - SDLK_0))); dirty = true; }
                else if (k == SDLK_PERIOD) { calc.inputDecimal(); dirty = true; }
                else if (k == SDLK_PLUS || k == SDLK_KP_PLUS) { calc.inputOp('+'); dirty = true; }
                else if (k == SDLK_MINUS || k == SDLK_KP_MINUS) { calc.inputOp('-'); dirty = true; }
                else if (k == SDLK_ASTERISK || k == SDLK_KP_MULTIPLY) { calc.inputOp('*'); dirty = true; }
                else if (k == SDLK_SLASH || k == SDLK_KP_DIVIDE) { calc.inputOp('/'); dirty = true; }
                else if (k == SDLK_RETURN || k == SDLK_EQUALS) { calc.equals(); dirty = true; }
                else if (k == SDLK_BACKSPACE) { calc.backspace(); dirty = true; }
                else if (k == SDLK_ESCAPE) { calc.resetAll(); dirty = true; }
            }
        }
        if (dirty) {
            calc.renderUI(rgba, uw, uh);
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
