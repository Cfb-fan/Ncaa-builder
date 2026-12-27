// NCAA 14 recompiled runtime: Xenos (Xbox 360 GPU) state tracking, texture decoding and frame capture.
// Personal project; not for redistribution.
//
// The command processor (gpu.cpp) reports shader loads, draws and frame ends here. A capture (F12 in the game
// window, or NCAA_CAPTURE=<frame,...>) writes the next frame's draw list and every texture it references, decoded to
// PNG, to ncaa14_data/capture/frame_<n>/. That is the ground truth the renderer is being built against.
#include "xenos.h"
#include "render.h"
#include "host.h"

#include <thread>
#include <functional>
#include <condition_variable>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>

using namespace host;
namespace fsys = std::filesystem;
using xenos::TextureInfo;

namespace
{
    inline uint32_t PhysToVirt(uint32_t phys) { return 0xA0000000u | (phys & 0x1FFFFFFF); }

    uint64_t Hash(const uint32_t* d, uint32_t n)
    {
        uint64_t h = 1469598103934665603ull;
        for (uint32_t i = 0; i < n; i++) { h ^= d[i]; h *= 1099511628211ull; }
        return h;
    }

    struct Shader { uint64_t hash; std::vector<uint32_t> code; };
    std::mutex g_lock;
    std::map<uint64_t, Shader> g_shaders;
    uint64_t g_vs = 0, g_ps = 0;

    struct DrawRecord
    {
        uint32_t initiator, indexBase, indexSize;
        bool immediate;
        uint64_t vs, ps;
        uint32_t modeControl, surfaceInfo, colorInfo[4], depthInfo, copyControl, copyDestBase, copyDestPitch, copyDestInfo;
        std::vector<std::pair<uint32_t, TextureInfo>> textures; // fetch slot, texture
    };

    std::vector<DrawRecord> g_frame;        // draws of the frame being captured
    std::atomic<bool> g_captureNext{ false };
    bool g_capturing = false;
    uint64_t g_frameNumber = 0;
    std::set<uint64_t> g_captureFrames;
    // statistics
    uint64_t g_statDraws = 0, g_statResolves = 0, g_statFrames = 0;

    // ---------------------------------------------------------------- shader microcode: which fetch constants it uses

    // Control-flow instructions are 48 bits, packed two per three dwords. Exec instructions name a run of
    // ALU/fetch instructions (3 dwords each); the sequence bits say which are fetches.
    void FetchSlots(const std::vector<uint32_t>& code, std::set<uint32_t>& textures)
    {
        uint32_t n = uint32_t(code.size());
        for (uint32_t cfi = 0; cfi * 3 + 2 < n; cfi++)
        {
            uint32_t d0 = code[cfi * 3], d1 = code[cfi * 3 + 1], d2 = code[cfi * 3 + 2];
            uint64_t cf[2] = { uint64_t(d0) | (uint64_t(d1 & 0xFFFF) << 32), uint64_t(d1 >> 16) | (uint64_t(d2) << 16) };
            bool end = false;
            for (uint64_t c : cf)
            {
                uint32_t op = uint32_t(c >> 44) & 0xF;
                if (op == 1 || op == 2 || op == 3 || op == 4 || op == 5 || op == 6 || op == 13 || op == 14)
                {
                    uint32_t address = uint32_t(c) & 0xFFF, count = uint32_t(c >> 12) & 7, seq = uint32_t(c >> 16) & 0xFFF;
                    if (op >= 3 && op != 13 && op != 14) { seq = uint32_t(c >> 16) & 0xFFF; }
                    for (uint32_t k = 0; k < count; k++)
                    {
                        if (!((seq >> (k * 2)) & 1)) continue; // ALU
                        uint32_t at = (address + k) * 3;
                        if (at + 2 >= n) continue;
                        uint32_t f0 = code[at];
                        uint32_t fop = f0 & 0x1F;
                        if (fop == 1) textures.insert((f0 >> 20) & 0x1F); // texture fetch: constant index
                    }
                    if (op == 2 || op == 4 || op == 6 || op == 14) end = true;
                }
            }
            if (end) break;
            if (cfi > 512) break;
        }
    }

    // ---------------------------------------------------------------- textures

    struct FormatDesc { const char* name; uint32_t blockW, bytes; };
    const FormatDesc kFormats[64] = {
        { "1_REVERSE", 1, 0 }, { "1", 1, 0 }, { "8", 1, 1 }, { "1_5_5_5", 1, 2 }, { "5_6_5", 1, 2 }, { "6_5_5", 1, 2 },
        { "8_8_8_8", 1, 4 }, { "2_10_10_10", 1, 4 }, { "8_A", 1, 1 }, { "8_B", 1, 1 }, { "8_8", 1, 2 },
        { "Cr_Y1_Cb_Y0", 1, 4 }, { "Y1_Cr_Y0_Cb", 1, 4 }, { "16_16_EDRAM", 1, 4 }, { "8_8_8_8_A", 1, 4 }, { "4_4_4_4", 1, 2 },
        { "10_11_11", 1, 4 }, { "11_11_10", 1, 4 }, { "DXT1", 4, 8 }, { "DXT2_3", 4, 16 }, { "DXT4_5", 4, 16 },
        { "16_16_16_16_EDRAM", 1, 8 }, { "24_8", 1, 4 }, { "24_8_FLOAT", 1, 4 }, { "16", 1, 2 }, { "16_16", 1, 4 },
        { "16_16_16_16", 1, 8 }, { "16_EXPAND", 1, 2 }, { "16_16_EXPAND", 1, 4 }, { "16_16_16_16_EXPAND", 1, 8 },
        { "16_FLOAT", 1, 2 }, { "16_16_FLOAT", 1, 4 }, { "16_16_16_16_FLOAT", 1, 8 }, { "32", 1, 4 }, { "32_32", 1, 8 },
        { "32_32_32_32", 1, 16 }, { "32_FLOAT", 1, 4 }, { "32_32_FLOAT", 1, 8 }, { "32_32_32_32_FLOAT", 1, 16 },
        { "32_AS_8", 1, 4 }, { "32_AS_8_8", 1, 4 }, { "16_MPEG", 1, 2 }, { "16_16_MPEG", 1, 4 }, { "8_INTERLACED", 1, 1 },
        { "32_AS_8_INTERLACED", 1, 4 }, { "32_AS_8_8_INTERLACED", 1, 4 }, { "16_INTERLACED", 1, 2 },
        { "16_MPEG_INTERLACED", 1, 2 }, { "16_16_MPEG_INTERLACED", 1, 4 }, { "DXN", 4, 16 },
        { "8_8_8_8_AS_16_16_16_16", 1, 4 }, { "DXT1_AS_16_16_16_16", 4, 8 }, { "DXT2_3_AS_16_16_16_16", 4, 16 },
        { "DXT4_5_AS_16_16_16_16", 4, 16 }, { "2_10_10_10_AS_16_16_16_16", 1, 4 }, { "10_11_11_AS_16_16_16_16", 1, 4 },
        { "11_11_10_AS_16_16_16_16", 1, 4 }, { "32_32_32_FLOAT", 1, 12 }, { "DXT3A", 4, 8 }, { "DXT5A", 4, 8 },
        { "CTX1", 4, 8 }, { "DXT3A_AS_1_1_1_1", 4, 8 }, { "8_8_8_8_GAMMA_EDRAM", 1, 4 }, { "2_10_10_10_FLOAT_EDRAM", 1, 4 },
    };

    // Xbox 360 2D tiling: element index of block (x, y) in a surface whose pitch is `width` blocks
    uint32_t TiledOffset2D(uint32_t x, uint32_t y, uint32_t width, uint32_t bytesPerBlock)
    {
        uint32_t alignedWidth = (width + 31) & ~31u;
        uint32_t logBpp = (bytesPerBlock >> 2) + ((bytesPerBlock >> 1) >> (bytesPerBlock >> 2));
        uint32_t macro = ((x >> 5) + (y >> 5) * (alignedWidth >> 5)) << (logBpp + 7);
        uint32_t micro = ((x & 7) + ((y & 6) << 2)) << logBpp;
        uint32_t offset = macro + ((micro & ~15u) << 1) + (micro & 15) + ((y & 8) << (3 + logBpp)) + ((y & 1) << 4);
        return (((offset & ~511u) << 3) + ((offset & 448) << 2) + (offset & 63) + ((y & 16) << 7) +
                (((((y & 8) >> 2) + (x >> 3)) & 3) << 6)) >> logBpp;
    }

    // tiled address of a block in a 3D texture (from Xenia's texture_address.h, Tiled3D), in bytes
    uint64_t TiledOffset3DBytes(int32_t x, int32_t y, int32_t z, uint32_t pitchAligned, uint32_t heightAligned, uint32_t logBpb)
    {
        int32_t outer = ((((z >> 2) * int32_t(heightAligned >> 4) + (y >> 4)) * int32_t(pitchAligned >> 5)) + (x >> 5)) << 7;
        int32_t inner = ((z & 3) << 5) | (((y >> 1) & 3) << 3) | (x & 7);
        int64_t oi = int64_t(outer | inner) << logBpb;
        uint32_t bank = ((y >> 3) ^ (z >> 2)) & 1;
        uint32_t pipe = ((x >> 3) & 3) ^ (bank << 1);
        return uint64_t(int64_t((y & 1) << 4 | pipe << 6 | bank << 11) | (oi & 15) | (((oi >> 4) & 1) << 5) | (((oi >> 5) & 7) << 8) | (oi >> 8 << 12));
    }

    void SwapBlock(uint8_t* b, uint32_t n, uint32_t endian)
    {
        switch (endian)
        {
        case 1: for (uint32_t i = 0; i + 1 < n; i += 2) std::swap(b[i], b[i + 1]); break;
        case 2: for (uint32_t i = 0; i + 3 < n; i += 4) { std::swap(b[i], b[i + 3]); std::swap(b[i + 1], b[i + 2]); } break;
        case 3: for (uint32_t i = 0; i + 3 < n; i += 4) { std::swap(b[i], b[i + 2]); std::swap(b[i + 1], b[i + 3]); } break;
        }
    }

    void Rgb565(uint16_t c, uint8_t out[4])
    {
        out[0] = uint8_t(((c >> 11) & 31) * 255 / 31);
        out[1] = uint8_t(((c >> 5) & 63) * 255 / 63);
        out[2] = uint8_t((c & 31) * 255 / 31);
        out[3] = 255;
    }

    // BC1 color block -> 16 RGBA texels
    void DecodeBc1(const uint8_t* b, uint8_t out[16][4], bool forceOpaque)
    {
        uint16_t c0 = uint16_t(b[0] | b[1] << 8), c1 = uint16_t(b[2] | b[3] << 8);
        uint8_t p[4][4];
        Rgb565(c0, p[0]); Rgb565(c1, p[1]);
        if (c0 > c1 || forceOpaque)
            for (int k = 0; k < 4; k++) { p[2][k] = uint8_t((2 * p[0][k] + p[1][k]) / 3); p[3][k] = uint8_t((p[0][k] + 2 * p[1][k]) / 3); }
        else
        {
            for (int k = 0; k < 4; k++) p[2][k] = uint8_t((p[0][k] + p[1][k]) / 2);
            p[3][0] = p[3][1] = p[3][2] = 0; p[3][3] = 0;
        }
        uint32_t idx = uint32_t(b[4] | b[5] << 8 | b[6] << 16 | uint32_t(b[7]) << 24);
        for (int i = 0; i < 16; i++) memcpy(out[i], p[(idx >> (i * 2)) & 3], 4);
    }

    // BC4-style 8-byte alpha block -> 16 values
    void DecodeBc4(const uint8_t* b, uint8_t out[16])
    {
        uint8_t a0 = b[0], a1 = b[1], v[8] = { a0, a1 };
        if (a0 > a1) for (int k = 1; k < 7; k++) v[k + 1] = uint8_t(((7 - k) * a0 + k * a1) / 7);
        else { for (int k = 1; k < 5; k++) v[k + 1] = uint8_t(((5 - k) * a0 + k * a1) / 5); v[6] = 0; v[7] = 255; }
        uint64_t bits = 0;
        for (int k = 0; k < 6; k++) bits |= uint64_t(b[2 + k]) << (8 * k);
        for (int i = 0; i < 16; i++) out[i] = v[(bits >> (3 * i)) & 7];
    }
}

uint32_t xenos::Reg(uint32_t index) { return Load32(0x7FC80000 + index * 4); }

const char* xenos::FormatName(uint32_t format) { return kFormats[format & 63].name; }
uint32_t xenos::TiledIndex2D(uint32_t x, uint32_t y, uint32_t width, uint32_t bpb) { return TiledOffset2D(x, y, width, bpb); }
void xenos::SwapBytes(uint8_t* b, uint32_t n, uint32_t endian) { SwapBlock(b, n, endian); }
uint32_t xenos::FormatBlockWidth(uint32_t format) { return kFormats[format & 63].blockW; }
uint32_t xenos::FormatBytesPerBlock(uint32_t format) { return kFormats[format & 63].bytes; }

uint32_t xenos::TextureByteSize(const TextureInfo& t)
{
    const auto& f = kFormats[t.format & 63];
    uint32_t bw = f.blockW;
    uint32_t cols = (std::max(t.pitch, t.width) + bw - 1) / bw, rows = (t.height + bw - 1) / bw;
    cols = (cols + 31) & ~31u; rows = (rows + 31) & ~31u;
    uint32_t slices = t.depth;
    if (t.dimension == 2 && t.tiled) slices = (slices + 3) & ~3u;
    return cols * rows * f.bytes * std::max(1u, slices);
}

xenos::TextureInfo xenos::ParseTextureFetch(const uint32_t f[6])
{
    TextureInfo t;
    if ((f[0] & 3) != 2) return t; // not a texture fetch constant
    t.pitch = ((f[0] >> 22) & 0x1FF) * 32;
    t.tiled = (f[0] >> 31) & 1;
    t.format = f[1] & 0x3F;
    t.endian = (f[1] >> 6) & 3;
    t.address = f[1] & 0xFFFFF000;
    t.swizzle = (f[3] >> 1) & 0xFFF;
    t.dimension = (f[5] >> 9) & 3;
    t.packedMips = (f[5] >> 11) & 1;
    if (t.dimension == 2) // 3D: 11/11/10-bit sizes
    {
        t.width = (f[2] & 0x7FF) + 1;
        t.height = ((f[2] >> 11) & 0x7FF) + 1;
        t.depth = ((f[2] >> 22) & 0x3FF) + 1;
    }
    else
    {
        t.width = (f[2] & 0x1FFF) + 1;
        t.height = ((f[2] >> 13) & 0x1FFF) + 1;
        if (t.dimension == 3) t.depth = 6;
    }
    t.valid = t.address != 0 && kFormats[t.format].bytes != 0;
    return t;
}

// Runs fn(0..count-1) on this thread and a few helpers; returns when all are done. One caller at a time.
namespace
{
    struct RowPool
    {
        std::mutex callLock, lock;
        std::condition_variable wake, finished;
        const std::function<void(uint32_t)>* fn = nullptr;
        std::atomic<uint32_t> next{ 0 };
        uint32_t count = 0, chunk = 1, active = 0;
        uint64_t job = 0;
        RowPool()
        {
            uint32_t n = std::clamp(std::thread::hardware_concurrency() / 2, 2u, 6u) - 1;
            for (uint32_t i = 0; i < n; i++) std::thread([this] { Helper(); }).detach();
        }
        void Work(const std::function<void(uint32_t)>& f, uint32_t total, uint32_t step)
        {
            for (uint32_t a; (a = next.fetch_add(step)) < total;)
                for (uint32_t i = a; i < std::min(a + step, total); i++) f(i);
        }
        void Helper()
        {
            uint64_t seen = 0;
            std::unique_lock l(lock);
            for (;;)
            {
                wake.wait(l, [&] { return fn && job != seen; });
                seen = job;
                auto* f = fn; uint32_t total = count, step = chunk;
                active++;
                l.unlock(); Work(*f, total, step); l.lock();
                if (--active == 0) finished.notify_one();
            }
        }
        void Run(uint32_t total, const std::function<void(uint32_t)>& f)
        {
            std::lock_guard call(callLock);
            { std::lock_guard l(lock); fn = &f; count = total; chunk = std::max(1u, total / 32); next = 0; job++; }
            wake.notify_all();
            Work(f, total, chunk);
            std::unique_lock l(lock);
            fn = nullptr; // helpers that have not started skip this job
            finished.wait(l, [&] { return active == 0; });
        }
    };
}

void xenos::ParallelRows(uint32_t count, const std::function<void(uint32_t)>& fn) { static RowPool pool; pool.Run(count, fn); }

bool xenos::DecodeTexture(const TextureInfo& t, std::vector<uint8_t>& rgba, bool applySwizzle)
{
    const FormatDesc& fd = kFormats[t.format & 63];
    uint32_t f = t.format & 63;
    bool supported = f == 2 || f == 4 || f == 6 || f == 8 || f == 10 || f == 14 || f == 15 || f == 18 || f == 19 ||
                     f == 20 || f == 49 || f == 50 || f == 51 || f == 52 || f == 53 || f == 58 || f == 59 || f == 62;
    if (!supported || t.width > 4096 || t.height > 4096 || t.depth > 1024) return false;
    uint32_t bw = fd.blockW, bpb = fd.bytes;
    uint32_t blocksX = (t.width + bw - 1) / bw, blocksY = (t.height + bw - 1) / bw;
    uint32_t pitchBlocks = std::max<uint32_t>(t.pitch ? t.pitch / bw : blocksX, blocksX);
    uint32_t base = PhysToVirt(t.address);
    uint32_t slices = t.dimension == 2 || t.dimension == 3 ? t.depth : 1;
    rgba.resize(size_t(t.width) * t.height * slices * 4); // not cleared: every texel is written below
    uint32_t pitchAligned = (pitchBlocks + 31) & ~31u, heightAligned = (blocksY + 31) & ~31u;
    uint32_t logBpb = bpb == 1 ? 0 : bpb == 2 ? 1 : bpb == 4 ? 2 : bpb == 8 ? 3 : 4;
    // Packed mip tail (as in Xenia's GetPackedMipOffset): with packed mips, once the shorter side is 16 texels or less
    // the level lives inside a shared 32x32 tile at an offset, the base level included. Level 0 of such a texture sits
    // 16 texels right of the tile origin (square or tall) or 16 below it (wide). Without this, small packed textures
    // (8x8 masks, 16x16 ramps) read the empty start of the tile: e.g. the 8x8 alpha mask NCAA bakes team helmets with
    // decoded as alpha 0, leaving the sideline players' helmets blank white.
    uint32_t packX = 0, packY = 0;
    if (t.packedMips && t.dimension <= 1)
    {
        auto log2c = [](uint32_t v) { uint32_t l = 0; while ((1u << l) < v) l++; return l; };
        uint32_t lw = log2c(t.width), lh = log2c(t.height);
        if (std::min(lw, lh) <= 4)
        {
            if (lw > lh) packY = 16 / bw; else packX = 16 / bw;
        }
    }

    // one row of blocks; rows write separate parts of rgba
    auto decodeRow = [&](uint32_t row) {
        const uint32_t z = row / blocksY, by = row % blocksY;
        auto put = [&](uint32_t x, uint32_t y, const uint8_t c[4]) {
            if (x >= t.width || y >= t.height) return;
            // apply the fetch swizzle: per output channel, 0-3 select X/Y/Z/W, 4 = 0, 5 = 1
            uint8_t* o = &rgba[((size_t(z) * t.height + y) * t.width + x) * 4];
            for (int k = 0; k < 4; k++)
            {
                uint32_t s = applySwizzle ? (t.swizzle >> (k * 3)) & 7 : uint32_t(k);
                o[k] = s < 4 ? c[s] : (s == 5 ? 255 : 0);
            }
        };
        uint8_t block[16];
        bool outside = false;
        for (uint32_t bx = 0; bx < blocksX; bx++)
        {
            uint64_t byteOffset;
            if (t.dimension == 2)
                byteOffset = t.tiled ? TiledOffset3DBytes(int32_t(bx), int32_t(by), int32_t(z), pitchAligned, heightAligned, logBpb)
                                     : (uint64_t(z) * heightAligned + by) * pitchBlocks * bpb + uint64_t(bx) * bpb;
            else
            {
                uint64_t sliceBytes = uint64_t(pitchAligned) * heightAligned * bpb; // cube faces follow each other
                uint32_t index = t.tiled ? TiledOffset2D(bx + packX, by + packY, pitchBlocks, bpb) : (by + packY) * pitchBlocks + bx + packX;
                byteOffset = z * sliceBytes + uint64_t(index) * bpb;
            }
            if (byteOffset + bpb > 0x20000000u) outside = true;
            else { memcpy(block, Ptr(base + uint32_t(byteOffset)), bpb); outside = false; }
            if (outside)
            {
                const uint8_t none[4] = {};
                for (uint32_t y = 0; y < bw; y++) for (uint32_t x = 0; x < bw; x++) put(bx * bw + x, by * bw + y, none);
                continue;
            }
            SwapBlock(block, bpb, t.endian);
            if (bw == 1 && !applySwizzle && bpb == 4)
            {
                memcpy(&rgba[((size_t(z) * t.height + by) * t.width + bx) * 4], block, 4);
                continue;
            }
            if (bw == 1)
            {
                uint8_t c[4] = { 0, 0, 0, 255 };
                switch (f)
                {
                case 2: case 8: c[0] = c[1] = c[2] = c[3] = block[0]; break;
                case 4: { uint16_t v = uint16_t(block[0] | block[1] << 8); c[0] = uint8_t((v & 31) * 255 / 31); c[1] = uint8_t(((v >> 5) & 63) * 255 / 63); c[2] = uint8_t((v >> 11) * 255 / 31); break; }
                case 10: c[0] = block[0]; c[1] = block[1]; c[2] = 0; c[3] = 255; break;
                case 15: { uint16_t v = uint16_t(block[0] | block[1] << 8); for (int k = 0; k < 4; k++) c[k] = uint8_t(((v >> (4 * k)) & 15) * 17); break; }
                default: memcpy(c, block, 4); break; // 8_8_8_8 variants
                }
                put(bx, by, c);
                continue;
            }
            uint8_t texels[16][4];
            switch (f)
            {
            case 18: case 51: DecodeBc1(block, texels, false); break;
            case 19: case 52: // DXT2/3: explicit 4-bit alpha, then a BC1 color block
                DecodeBc1(block + 8, texels, true);
                for (int i = 0; i < 16; i++) texels[i][3] = uint8_t(((block[i / 2] >> ((i & 1) * 4)) & 15) * 17);
                break;
            case 20: case 53: // DXT4/5: interpolated alpha, then BC1 color
            {
                uint8_t a[16];
                DecodeBc4(block, a);
                DecodeBc1(block + 8, texels, true);
                for (int i = 0; i < 16; i++) texels[i][3] = a[i];
                break;
            }
            case 49: // DXN: two BC4 channels
            {
                uint8_t x[16], y[16];
                DecodeBc4(block, x); DecodeBc4(block + 8, y);
                for (int i = 0; i < 16; i++) { texels[i][0] = x[i]; texels[i][1] = y[i]; texels[i][2] = 0; texels[i][3] = 255; }
                break;
            }
            case 59: // DXT5A: one BC4 channel
            {
                uint8_t x[16];
                DecodeBc4(block, x);
                for (int i = 0; i < 16; i++) texels[i][0] = texels[i][1] = texels[i][2] = texels[i][3] = x[i];
                break;
            }
            case 58: // DXT3A: 4-bit values
                for (int i = 0; i < 16; i++) texels[i][0] = texels[i][1] = texels[i][2] = texels[i][3] = uint8_t(((block[i / 2] >> ((i & 1) * 4)) & 15) * 17);
                break;
            }
            if (!applySwizzle && bx * 4 + 4 <= t.width && by * 4 + 4 <= t.height) // a whole block: four rows at once
            {
                uint8_t* o = &rgba[((size_t(z) * t.height + by * 4) * t.width + bx * 4) * 4];
                for (int y = 0; y < 4; y++) memcpy(o + size_t(y) * t.width * 4, texels[y * 4], 16);
                continue;
            }
            for (int i = 0; i < 16; i++) put(bx * 4 + (i & 3), by * 4 + (i >> 2), texels[i]);
        }
    };
    if (uint64_t(t.width) * t.height * slices >= 16384) ParallelRows(slices * blocksY, decodeRow);
    else for (uint32_t row = 0; row < slices * blocksY; row++) decodeRow(row);
    return true;
}

// ---------------------------------------------------------------- PNG (uncompressed deflate)

bool xenos::WritePng(const std::string& path, uint32_t w, uint32_t h, const uint8_t* rgba)
{
    static uint32_t crcTable[256];
    static bool init = false;
    if (!init)
    {
        for (uint32_t n = 0; n < 256; n++) { uint32_t c = n; for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; crcTable[n] = c; }
        init = true;
    }
    auto crc = [&](const uint8_t* d, size_t n, uint32_t c = 0xFFFFFFFFu) { for (size_t i = 0; i < n; i++) c = crcTable[(c ^ d[i]) & 0xFF] ^ (c >> 8); return c; };
    std::vector<uint8_t> raw;
    raw.reserve(size_t(h) * (w * 4 + 1));
    for (uint32_t y = 0; y < h; y++) { raw.push_back(0); raw.insert(raw.end(), rgba + size_t(y) * w * 4, rgba + size_t(y + 1) * w * 4); }
    std::vector<uint8_t> z = { 0x78, 0x01 };
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
    for (size_t off = 0; off < raw.size() || off == 0; )
    {
        size_t n = std::min<size_t>(65535, raw.size() - off);
        bool last = off + n >= raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back(uint8_t(n)); z.push_back(uint8_t(n >> 8)); z.push_back(uint8_t(~n)); z.push_back(uint8_t(~n >> 8));
        z.insert(z.end(), raw.begin() + off, raw.begin() + off + n);
        off += n;
        if (last) break;
    }
    uint32_t adler = (b << 16) | a;
    for (int k = 3; k >= 0; k--) z.push_back(uint8_t(adler >> (k * 8)));

    FILE* fp = fopen(path.c_str(), "wb");
    if (!fp) return false;
    auto be32 = [&](uint32_t v) { uint8_t q[4] = { uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v) }; fwrite(q, 1, 4, fp); };
    auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
        be32(uint32_t(data.size()));
        fwrite(type, 1, 4, fp);
        if (!data.empty()) fwrite(data.data(), 1, data.size(), fp);
        uint32_t c = crc((const uint8_t*)type, 4);
        c = crc(data.data(), data.size(), c);
        be32(c ^ 0xFFFFFFFFu);
    };
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    fwrite(sig, 1, 8, fp);
    std::vector<uint8_t> ihdr = { uint8_t(w >> 24), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w), uint8_t(h >> 24), uint8_t(h >> 16), uint8_t(h >> 8), uint8_t(h), 8, 6, 0, 0, 0 };
    chunk("IHDR", ihdr);
    chunk("IDAT", z);
    chunk("IEND", {});
    fclose(fp);
    return true;
}

// ---------------------------------------------------------------- command-stream events

void xenos::LoadShader(uint32_t type, const uint32_t* dwords, uint32_t count)
{
    uint64_t h = Hash(dwords, count) ^ (uint64_t(type) << 63);
    std::lock_guard lock(g_lock);
    auto& s = g_shaders[h];
    if (s.code.empty()) { s.hash = h; s.code.assign(dwords, dwords + count); }
    (type ? g_ps : g_vs) = h;
}

void xenos::Draw(uint32_t initiator, uint32_t indexBase, uint32_t indexSize, bool immediate, const uint32_t* immData, uint32_t immCount)
{
    std::lock_guard lock(g_lock);
    g_statDraws++;
    {
        static const std::vector<uint32_t> none;
        auto vs = g_shaders.find(g_vs), ps = g_shaders.find(g_ps);
        render::Draw(initiator, indexBase, indexSize, immData, immCount,
            g_vs, vs != g_shaders.end() ? vs->second.code : none, g_ps, ps != g_shaders.end() ? ps->second.code : none);
    }
    uint32_t mode = Reg(0x2208) & 7; // RB_MODECONTROL edram mode: 4 color+depth, 5 depth only, 6 copy (resolve)
    if (mode == 6) g_statResolves++;
    if (!g_capturing) return;
    DrawRecord d{};
    d.initiator = initiator; d.indexBase = indexBase; d.indexSize = indexSize; d.immediate = immediate;
    d.vs = g_vs; d.ps = g_ps;
    d.modeControl = Reg(0x2208); d.surfaceInfo = Reg(0x2000);
    d.colorInfo[0] = Reg(0x2001); d.colorInfo[1] = Reg(0x2003); d.colorInfo[2] = Reg(0x2004); d.colorInfo[3] = Reg(0x2005);
    d.depthInfo = Reg(0x2002);
    d.copyControl = Reg(0x2318); d.copyDestBase = Reg(0x2319); d.copyDestPitch = Reg(0x231A); d.copyDestInfo = Reg(0x231B);
    std::set<uint32_t> slots;
    if (auto it = g_shaders.find(g_ps); it != g_shaders.end()) FetchSlots(it->second.code, slots);
    if (auto it = g_shaders.find(g_vs); it != g_shaders.end()) FetchSlots(it->second.code, slots);
    for (uint32_t slot : slots)
    {
        uint32_t fc[6];
        for (int k = 0; k < 6; k++) fc[k] = Reg(0x4800 + slot * 6 + k);
        d.textures.emplace_back(slot, ParseTextureFetch(fc));
    }
    g_frame.push_back(std::move(d));
}

void xenos::RequestCapture() { g_captureNext = true; }

static void WriteCapture(uint64_t frame)
{
    fsys::path dir = fsys::path(DataRoot()) / "capture" / ("frame_" + std::to_string(frame));
    std::error_code ec;
    fsys::create_directories(dir, ec);
    FILE* fp = fopen((dir / "draws.txt").string().c_str(), "w");
    if (!fp) return;
    static const char* prims[] = { "none", "points", "lines", "line_strip", "triangles", "tri_fan", "tri_strip",
        "tri_with_wflags", "8", "9", "10", "11", "12", "rect_list", "14", "15", "16", "line_loop", "quads", "quad_strip", "polygon" };
    std::set<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t>> written;
    std::set<uint64_t> shadersUsed;
    uint32_t n = 0;
    for (auto& d : g_frame)
    {
        uint32_t prim = d.initiator & 0x3F, src = (d.initiator >> 6) & 3, count = d.initiator >> 16;
        uint32_t mode = d.modeControl & 7;
        fprintf(fp, "#%u %s %s count=%u%s vs=%016llX ps=%016llX mode=%u surface=%08X color0=%08X depth=%08X",
            n++, mode == 6 ? "RESOLVE" : "draw", prim < 21 ? prims[prim] : "?", count,
            src == 0 ? (d.initiator & 0x800 ? " idx32" : " idx16") : src == 1 ? " immediate" : " auto",
            (unsigned long long)d.vs, (unsigned long long)d.ps, mode, d.surfaceInfo, d.colorInfo[0], d.depthInfo);
        if (mode == 6)
            fprintf(fp, " copy_control=%08X dest=%08X pitch=%08X info=%08X", d.copyControl, d.copyDestBase, d.copyDestPitch, d.copyDestInfo);
        fprintf(fp, "\n");
        shadersUsed.insert(d.vs); shadersUsed.insert(d.ps);
        for (auto& [slot, t] : d.textures)
        {
            if (!t.valid) { fprintf(fp, "    t%u: (not a texture)\n", slot); continue; }
            fprintf(fp, "    t%u: %08X %ux%u %s %s endian=%u pitch=%u swizzle=%03X dim=%u\n", slot, t.address, t.width, t.height,
                xenos::FormatName(t.format), t.tiled ? "tiled" : "linear", t.endian, t.pitch, t.swizzle, t.dimension);
            auto key = std::make_tuple(t.address, t.format, t.width, t.height);
            if (written.count(key) || t.dimension > 1) continue;
            written.insert(key);
            std::vector<uint8_t> rgba;
            if (xenos::DecodeTexture(t, rgba))
            {
                char name[96];
                snprintf(name, sizeof(name), "tex_%08X_%ux%u_%s.png", t.address, t.width, t.height, xenos::FormatName(t.format));
                xenos::WritePng((dir / name).string(), t.width, t.height, rgba.data());
            }
        }
    }
    fclose(fp);
    for (uint64_t h : shadersUsed)
    {
        auto it = g_shaders.find(h);
        if (it == g_shaders.end()) continue;
        char name[64];
        snprintf(name, sizeof(name), "%s_%016llX.bin", (h >> 63) ? "ps" : "vs", (unsigned long long)h);
        if (FILE* s = fopen((dir / name).string().c_str(), "wb"))
        {
            for (uint32_t v : it->second.code) { uint32_t be = __builtin_bswap32(v); fwrite(&be, 4, 1, s); }
            fclose(s);
        }
    }
    fprintf(stderr, "[capture] frame %llu: %zu draws, %zu textures, %zu shaders -> %s\n", (unsigned long long)frame,
        g_frame.size(), written.size(), shadersUsed.size(), dir.string().c_str());
}

void xenos::FrameEnd(uint32_t front, uint32_t width, uint32_t height)
{
    std::lock_guard lock(g_lock);
    render::Present(front, width, height);
    g_frameNumber++;
    g_statFrames++;
    if (g_capturing)
    {
        WriteCapture(g_frameNumber);
        g_capturing = false;
        g_frame.clear();
    }
    // ncaa14_data\\shaders.txt: write the microcode of every shader seen so far to ncaa14_data\\ucode (for offline checks)
    if (g_frameNumber % 30 == 0)
    {
        std::error_code ec;
        fsys::path req = fsys::path(DataRoot()) / "shaders.txt";
        if (fsys::exists(req, ec))
        {
            fsys::remove(req, ec);
            fsys::path dir = fsys::path(DataRoot()) / "ucode";
            fsys::create_directories(dir, ec);
            size_t n = 0;
            for (auto& [h, sh] : g_shaders)
            {
                char name[64];
                snprintf(name, sizeof(name), "%s_%016llX.bin", (h >> 63) ? "ps" : "vs", (unsigned long long)h);
                if (FILE* s = fopen((dir / name).string().c_str(), "wb"))
                {
                    for (uint32_t v : sh.code) { uint32_t be = __builtin_bswap32(v); fwrite(&be, 4, 1, s); }
                    fclose(s); n++;
                }
            }
            fprintf(stderr, "[ucode] wrote %zu shaders to %s\n", n, dir.string().c_str());
        }
    }
    static bool parsed = false;
    if (!parsed)
    {
        parsed = true;
        if (const char* env = getenv("NCAA_CAPTURE"))
            for (const char* p = env; *p; )
            {
                g_captureFrames.insert(strtoull(p, (char**)&p, 10));
                while (*p == ',' || *p == ' ') p++;
            }
    }
    if (g_captureNext.exchange(false) || g_captureFrames.count(g_frameNumber + 1)) { g_capturing = true; g_frame.clear(); }
    if (g_statFrames % 600 == 0)
        fprintf(stderr, "[gpu] last 600 frames: %.1f draws and %.1f resolves per frame, %zu shaders seen\n",
            g_statDraws / 600.0, g_statResolves / 600.0, g_shaders.size()), g_statDraws = g_statResolves = 0;
}
