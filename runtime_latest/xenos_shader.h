// NCAA 14 recompiled runtime: Xenos shader microcode -> HLSL (Shader Model 5) translator.
// Personal project; not for redistribution.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace xenos
{
    struct TranslatedShader
    {
        bool ok = false;
        std::string hlsl;
        std::string error;
        std::vector<uint32_t> textureSlots;      // texture fetch constants sampled (0-31)
        std::vector<uint32_t> texture3dSlots;    // of those, the ones sampled as 3D textures
        std::vector<uint32_t> textureCubeSlots;  // of those, the cube maps (sampled with a direction)
        int32_t firstFetchSlot = -1;             // the first vertex fetch (usually the position): slot, stride and
        uint32_t firstFetchStride = 0, firstFetchOffset = 0, firstFetchFormat = 0; // offset in dwords, format
        std::vector<uint32_t> vertexFetchSlots;  // vertex fetch constants read (0-95)
        bool writesDepth = false;
        bool usesKill = false;
        uint32_t colorTargets = 0;               // pixel shaders: bit per exported color target
        bool memexport = false;                  // writes eA/eM (memory export): needs the export buffer bound at u4
        uint32_t constantBlocks = 0;             // float constants read: bit n = C[n * 16 .. n * 16 + 15] (pixel shaders: from bit 16)
    };

    // type: 0 = vertex, 1 = pixel
    TranslatedShader TranslateShader(const std::vector<uint32_t>& code, uint32_t type);
    void SetLegacyMultiply(bool on); // Xenos 0 * anything = 0 (default on; flags.txt "ieeemul" turns it off)
    void SetComputedLod(bool on); // pixel shader fetches pick their mip level (default on; flags.txt "lod0" turns it off)
}
