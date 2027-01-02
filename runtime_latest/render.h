// NCAA 14 recompiled runtime: host renderer for Xenos draws (Direct3D 11 on Windows; nothing elsewhere).
// Personal project; not for redistribution.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>

namespace render
{
    // true once the renderer owns the game window's contents
    bool Active();
    // Called on the command-processor thread for every draw (including resolves, RB_MODECONTROL mode 6)
    void Draw(uint32_t initiator, uint32_t indexBase, uint32_t indexSize, const uint32_t* immData, uint32_t immCount,
              uint64_t vsHash, const std::vector<uint32_t>& vs, uint64_t psHash, const std::vector<uint32_t>& ps);
    // XE_SWAP: show the front buffer (physical address)
    void Present(uint32_t frontBuffer, uint32_t width, uint32_t height);
    // F11: write every render target and resolved texture to ncaa14_data/rtdump/frame_N/ as PNG
    void RequestDump();
    // set by the command processor when a shader constant register (0x4000-0x4927) gets a new value
    inline bool g_constantsDirty = true;
    // F9: show or hide the frame-rate counter (also on at start with NCAA_FPS=1, or flags.txt "fps")
    void ToggleFps();
    void SetNotice(const std::string& text); // a line of text over the picture; empty = none
    void ToggleAntiAliasing();
    void ToggleVolumetric();
    void ToggleReflections();
    // a finished picture (BGRX) to show in place of the game's, faded in and out; null takes it away. From any thread.
    void SetOverlay(const uint32_t* pixels, uint32_t width, uint32_t height, uint32_t left = 0, uint32_t top = 0, uint32_t pageWidth = 0, uint32_t pageHeight = 0);
    // write pending resolve read-backs to guest memory: call before anything that tells the CPU how far the GPU got
    void FinishReadbacks();
    // flags.txt "lock30": the original frame pacing (hooks.cpp, sub_824A9D18)
    inline std::atomic<bool> g_lock30{ false };
    // refreshes per frame the game asked for, counted for the NCAA_PERF log
    inline std::atomic<uint32_t> g_swapIntervals[16];
    inline void CountSwapInterval(uint32_t n) { g_swapIntervals[n & 15]++; }

    // memcmp(a, b, n) == 0, 32 bytes at a time (the C library goes 8 by 8)
    inline bool Same(const void* a, const void* b, size_t n)
    {
        const uint8_t *p = (const uint8_t*)a, *q = (const uint8_t*)b;
        typedef long long V __attribute__((vector_size(32), aligned(1)));
        for (; n >= 128; n -= 128, p += 128, q += 128)
        {
            const V* x = (const V*)p; const V* y = (const V*)q;
            const V d = (x[0] ^ y[0]) | (x[1] ^ y[1]) | (x[2] ^ y[2]) | (x[3] ^ y[3]);
            if (d[0] | d[1] | d[2] | d[3]) return false;
        }
        return memcmp(p, q, n) == 0;
    }

    // One-off work on the command-processor thread, timed per frame for the NCAA_PERF slow-frame log
    enum CostKind { CostTexDecode, CostTexCreate, CostTexHash, CostVertex, CostShader, CostReadback, CostExport, CostFiles, CostSwap, CostVbCreate, CostDraw, CostTarget, CostReadWait, CostTexUpload, CostTexMips, CostMemSig, CostIndices, CostMap, CostState, CostResolve, CostKinds };
    inline const char* const g_costNames[CostKinds] = { "texture decode", "texture create", "texture check", "vertex data", "shader", "resolve readback", "memexport", "files", "window swap", "vertex buffers", "draw calls", "new targets", "of read-back: GPU wait", "of create: upload", "of create: mips", "resolve signature", "indices", "buffer maps", "surface switch", "resolves" };
    struct Costs { std::chrono::steady_clock::duration time{}; uint32_t count = 0; uint64_t bytes = 0; };
    inline Costs g_costs[CostKinds];
    inline const bool g_timing = getenv("NCAA_PERF") != nullptr;      // thousands of clock reads per frame otherwise
    struct Cost
    {
        CostKind kind; std::chrono::steady_clock::time_point start;
        explicit Cost(CostKind k, uint64_t bytes = 0) : kind(k) { if (g_timing) { start = std::chrono::steady_clock::now(); g_costs[k].count++; g_costs[k].bytes += bytes; } }
        ~Cost() { if (g_timing) g_costs[kind].time += std::chrono::steady_clock::now() - start; }
    };
}
