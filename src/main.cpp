#include "sdl_app.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static void printUsage(const char* prog) {
    std::printf(
        "ClassicMac - Immediately Launchable ROM-Free Mac OS 7.5.5 Emulator (C++17 + SDL2 + OpenGL)\n"
        "Usage: %s [options]\n"
        "  --fast-boot                  Skip Mac OS 7.5.5 startup screen and open Desktop immediately\n"
        "  --color                      Start in Color Mac OS 7.5.5 mode (default)\n"
        "  --mono                       Start in 1-bit Monochrome Macintosh Plus mode\n"
        "  --hires                      Start in High-Resolution 1024x684 mode (default)\n"
        "  --classic-res                Start in Classic 512x342 Macintosh Plus resolution\n"
        "  --res <WxH>                  Start at custom desktop resolution (512x342 .. 3840x2160)\n"
        "  --auto-res                   Automatically fit Mac OS desktop resolution to host display\n"
        "  --immersive                  Start in fullscreen bezel-free Immersive Mac OS Mode\n"
        "  --640x480                    Force Mac II 640x480 256-color mode for launched 68k apps\n"
        "  --turbo                      Unlock 68k CPU to full host speed (default)\n"
        "  --classic-speed              Cap 68k CPU to vintage ~16 MHz speed\n"
        "  --crt                        Enable Classic CRT GPU shader preset (Curvature+Scanlines+Bloom+Vignette)\n"
        "  --shader <file.frag>         Load a custom GLSL fragment shader modifier at startup\n"
        "  --scale <1|2|3>              Display scale factor (default: 2 -> 1024x684)\n"
        "  --no-bezel                   Disable classic Platinum Mac bezel\n"
        "  --scanlines                  Enable subtle CRT scanlines\n"
        "  --mute                       Start with audio muted\n"
        "  --open <file>                Mount/launch a .sit, .hqx, .bin, HFS/MFS .dsk/.img, .rsrc, PEF, or ELF32\n"
        "  --single-app, --app          Launch directly into app without Finder/bezel chrome; exit on quit\n"
        "  --arch <auto|ppc|68k>        Architecture preference for Fat/PowerPC apps (default: auto)\n"
        "  --shared-dir <folder>        Mount a host directory as a persistent Classic Mac volume\n"
        "  --config <classicmac.ini>    Load/save emulator settings from a custom INI file\n"
        "  --run-demo <name>            Launch built-in app: snake-ppc | reversi-ppc | asteroids-ppc | blocks-ppc | breakout-ppc | maze3d-ppc | particles-ppc | plasma-ppc | cube3d-ppc | life-ppc | synth-ppc | raytrace-ppc | graphcalc-ppc | browser-ppc | mandelbrot-ppc | quickdraw-ppc | bounce-ppc | browser | bounce | qd | moire | hello\n"
        "  --headless-screenshot <ppm>  Render frames headlessly and write a PPM image (no display needed)\n"
        "  --frames <N>                 Number of frames to simulate for headless screenshot (default: 10)\n"
        "  -h, --help                   Show this help\n",
        prog);
}

int main(int argc, char** argv) {
    mac::LaunchOptions opts;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return 0;
        } else if (arg == "--fast-boot") {
            opts.fastBoot = true; opts.cliSetFastBoot = true;
        } else if (arg == "--color") {
            opts.colorMode = true; opts.cliSetColorMode = true;
        } else if (arg == "--mono") {
            opts.colorMode = false; opts.cliSetColorMode = true;
        } else if (arg == "--hires") {
            opts.hiResMode = true; opts.cliSetHiResMode = true;
        } else if (arg == "--classic-res" || arg == "--lowres") {
            opts.hiResMode = false; opts.cliSetHiResMode = true;
        } else if ((arg == "--res" && i + 1 < argc) || arg.rfind("--res=", 0) == 0) {
            std::string resVal = (arg == "--res") ? argv[++i] : arg.substr(6);
            int rw = 0, rh = 0;
            if (std::sscanf(resVal.c_str(), "%dx%d", &rw, &rh) == 2 ||
                std::sscanf(resVal.c_str(), "%dX%d", &rw, &rh) == 2) {
                if (rw >= 512 && rh >= 342) {
                    opts.displayWidth = rw;
                    opts.displayHeight = rh;
                    opts.cliSetDisplayRes = true;
                    opts.hiResMode = (rw > 512);
                    opts.cliSetHiResMode = true;
                }
            }
        } else if (arg == "--auto-res") {
            opts.autoFitResolution = true; opts.cliSetAutoFitRes = true;
        } else if (arg == "--immersive") {
            opts.immersiveMode = true; opts.cliSetImmersive = true;
        } else if (arg == "--640x480") {
            opts.force640x480 = true; opts.cliSetForce640x480 = true;
        } else if (arg == "--turbo") {
            opts.turboSpeed = true; opts.cliSetTurboSpeed = true;
        } else if (arg == "--classic-speed") {
            opts.turboSpeed = false; opts.cliSetTurboSpeed = true;
        } else if (arg == "--crt") {
            opts.crtPreset = true; opts.cliSetCrtPreset = true;
        } else if (arg == "--shader" && i + 1 < argc) {
            opts.customShaderFile = argv[++i];
        } else if (arg == "--no-bezel") {
            opts.bezel = false; opts.cliSetBezel = true;
        } else if (arg == "--scanlines") {
            opts.scanlines = true; opts.cliSetScanlines = true;
        } else if (arg == "--mute") {
            opts.muteAudio = true; opts.cliSetMuteAudio = true;
        } else if (arg == "--scale" && i + 1 < argc) {
            opts.scale = std::atoi(argv[++i]); opts.cliSetScale = true;
        } else if (arg == "--single-app" || arg == "--app") {
            opts.singleAppMode = true;
            opts.fastBoot = true; opts.cliSetFastBoot = true;
            opts.bezel = false; opts.cliSetBezel = true;
        } else if (arg == "--open" && i + 1 < argc) {
            opts.openFile = argv[++i];
        } else if ((arg == "--arch" && i + 1 < argc) || arg.rfind("--arch=", 0) == 0) {
            std::string archVal = (arg == "--arch") ? argv[++i] : arg.substr(7);
            if (archVal == "ppc" || archVal == "PPC" || archVal == "powerpc") {
                mac::MacDesktop::setDefaultArchPref(mac::ArchPref::PPC);
            } else if (archVal == "68k" || archVal == "68K" || archVal == "m68k") {
                mac::MacDesktop::setDefaultArchPref(mac::ArchPref::M68k);
            } else {
                mac::MacDesktop::setDefaultArchPref(mac::ArchPref::Auto);
            }
            mac::MacDesktop::setDefaultArchPrefFromCli(true);
        } else if (arg == "--shared-dir" && i + 1 < argc) {
            opts.sharedDir = argv[++i];
        } else if (arg == "--config" && i + 1 < argc) {
            opts.configFile = argv[++i];
        } else if (arg == "--run-demo" && i + 1 < argc) {
            opts.runDemo = argv[++i];
        } else if (arg == "--headless-screenshot" && i + 1 < argc) {
            opts.headlessScreenshot = argv[++i];
        } else if (arg == "--frames" && i + 1 < argc) {
            opts.headlessFrames = std::atoi(argv[++i]);
        } else if (!arg.empty() && arg[0] != '-') {
            opts.openFile = arg;
            opts.fastBoot = true; opts.cliSetFastBoot = true;
        }
    }

    mac::ClassicMacApp app(opts);
    return app.run();
}
