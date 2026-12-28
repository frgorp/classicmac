#pragma once
#include "resource_mgr.h"
#include <cstdint>
#include <string>
#include <vector>

namespace mac {
class PPCToolbox;

// Registry for modular PowerPC showcase & arcade applications (separated from OS core ppc_toolbox.cpp).
// Returns true if demoId matched a modular app and launched cleanly.
bool launchModularPPCDemo(PPCToolbox& tb, const std::string& demoId, std::string& errorMsg);

// Individual modular PowerPC PEF/CFM application builders (also usable directly by tests/tools).
bool buildMacWebPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildMandelbrotPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildQuickDrawPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildBouncePPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildGraphingCalcPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildRaytracerPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildSynthPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildLifePPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildCube3DPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildPlasmaPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildParticlesPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildMaze3DPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildBreakoutPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildBlocksPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildAsteroidsPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildReversiPPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);
bool buildSnakePPCApp(std::vector<uint8_t>& outDataFork, ResourceFork& outRsrc);

} // namespace mac
