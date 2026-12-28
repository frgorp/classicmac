#include "ppc_demo_apps.h"
#include "ppc_toolbox.h"

namespace mac {

bool launchModularPPCDemo(PPCToolbox& tb, const std::string& name, std::string& errorMsg) {
    std::vector<uint8_t> dataFork;
    ResourceFork rsrc;
    std::string appLabel;
    bool built = false;
    if (name == "graphcalc-ppc" || name == "graphcalc" || name == "graphing-calculator") {
        built = buildGraphingCalcPPCApp(dataFork, rsrc);
        appLabel = "Graphing Calculator (PPC)";
    } else if (name == "browser-ppc" || name == "macweb-ppc") {
        built = buildMacWebPPCApp(dataFork, rsrc);
        appLabel = "MacWeb (PPC)";
    } else if (name == "mandelbrot-ppc" || name == "mandelbrot") {
        built = buildMandelbrotPPCApp(dataFork, rsrc);
        appLabel = "Mandelbrot (PPC)";
    } else if (name == "quickdraw-ppc" || name == "qd-ppc") {
        built = buildQuickDrawPPCApp(dataFork, rsrc);
        appLabel = "QuickDraw (PPC)";
    } else if (name == "bounce-ppc") {
        built = buildBouncePPCApp(dataFork, rsrc);
        appLabel = "Bounce (PPC)";
    } else if (name == "raytrace-ppc" || name == "raytracer-ppc" || name == "raytracer") {
        built = buildRaytracerPPCApp(dataFork, rsrc);
        appLabel = "Raytracer (PPC)";
    } else if (name == "synth-ppc" || name == "synth") {
        built = buildSynthPPCApp(dataFork, rsrc);
        appLabel = "Synth & Oscilloscope (PPC)";
    } else if (name == "life-ppc" || name == "life") {
        built = buildLifePPCApp(dataFork, rsrc);
        appLabel = "Conway's Life Lab (PPC)";
    } else if (name == "cube3d-ppc" || name == "3d-ppc" || name == "cube3d") {
        built = buildCube3DPPCApp(dataFork, rsrc);
        appLabel = "3D Solid Renderer (PPC)";
    } else if (name == "plasma-ppc" || name == "plasma" || name == "fire-ppc") {
        built = buildPlasmaPPCApp(dataFork, rsrc);
        appLabel = "Plasma & Fire Lab (PPC)";
    } else if (name == "particles-ppc" || name == "particles") {
        built = buildParticlesPPCApp(dataFork, rsrc);
        appLabel = "Particle Physics Lab (PPC)";
    } else if (name == "maze3d-ppc" || name == "maze-ppc" || name == "maze3d") {
        built = buildMaze3DPPCApp(dataFork, rsrc);
        appLabel = "3D Maze Explorer (PPC)";
    } else if (name == "breakout-ppc" || name == "breakout") {
        built = buildBreakoutPPCApp(dataFork, rsrc);
        appLabel = "Brick Breaker Arcade (PPC)";
    } else if (name == "blocks-ppc" || name == "blocks") {
        built = buildBlocksPPCApp(dataFork, rsrc);
        appLabel = "Falling Blocks Arcade (PPC)";
    } else if (name == "asteroids-ppc" || name == "asteroids") {
        built = buildAsteroidsPPCApp(dataFork, rsrc);
        appLabel = "Space Rocks Vector Arcade (PPC)";
    } else if (name == "reversi-ppc" || name == "reversi") {
        built = buildReversiPPCApp(dataFork, rsrc);
        appLabel = "Classic Reversi AI (PPC)";
    } else if (name == "snake-ppc" || name == "snake" || name == "nibbles-ppc") {
        built = buildSnakePPCApp(dataFork, rsrc);
        appLabel = "Neon Snake & Maze Nibbles (PPC)";
    } else {
        errorMsg = "Unknown PowerPC demo: " + name;
        return false;
    }
    if (!built) {
        errorMsg = "Failed to build PowerPC demo: " + appLabel;
        return false;
    }
    return tb.launchApplication(appLabel, dataFork, rsrc, errorMsg, nullptr);
}

} // namespace mac
