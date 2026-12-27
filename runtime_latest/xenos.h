// NCAA 14 recompiled runtime: Xenos (Xbox 360 GPU) state tracking, texture decoding and frame capture.
// Personal project; not for redistribution.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace xenos
{
    // Register file access (the command processor owns the registers; values are host-order)
    uint32_t Reg(uint32_t index);

    // Command-stream events, called by the command processor
    void LoadShader(uint32_t type /*0 vertex, 1 pixel*/, const uint32_t* dwords, uint32_t count);
    void Draw(uint32_t initiator, uint32_t indexBase, uint32_t indexSize, bool immediate, const uint32_t* immData = nullptr, uint32_t immCount = 0);
    void FrameEnd(uint32_t frontBufferPhys, uint32_t width, uint32_t height);

    // Request a capture of the next frame (F12 in the game window, or NCAA_CAPTURE=<frame>[,<frame>...])
    void RequestCapture();

    // Texture fetch constant (6 dwords at register 0x4800 + slot * 6)
    struct TextureInfo
    {
        bool valid = false;
        uint32_t address = 0;   // physical
        uint32_t format = 0, endian = 0, width = 0, height = 0, pitch = 0, swizzle = 0, dimension = 0, depth = 1;
        bool tiled = false;
        bool packedMips = false; // fetch constant dword 5 bit 11: small mips (and a base level of 16 or less) share one tile
    };
    TextureInfo ParseTextureFetch(const uint32_t fetch[6]);

    // Decodes a 2D texture to RGBA8 (top-left origin). Returns false for unsupported formats.
    // applySwizzle: apply the fetch constant's channel swizzle (captures) or leave raw X/Y/Z/W (the renderer)
    bool DecodeTexture(const TextureInfo& t, std::vector<uint8_t>& rgba, bool applySwizzle = true);
    // runs fn(0..count-1) on several threads, returns when all are done
    void ParallelRows(uint32_t count, const std::function<void(uint32_t)>& fn);
    const char* FormatName(uint32_t format);
    uint32_t FormatBlockWidth(uint32_t format);
    uint32_t TiledIndex2D(uint32_t x, uint32_t y, uint32_t width, uint32_t bpb); // block index in a tiled 2D surface
    void SwapBytes(uint8_t* b, uint32_t n, uint32_t endian);
    uint32_t FormatBytesPerBlock(uint32_t format);
    // bytes of guest memory a 2D texture occupies (for change detection)
    uint32_t TextureByteSize(const TextureInfo& t);

    bool WritePng(const std::string& path, uint32_t width, uint32_t height, const uint8_t* rgba);
}
