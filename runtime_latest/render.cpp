#include <chrono>
// NCAA 14 recompiled runtime: Direct3D 11 renderer for Xenos draws.
// Personal project; not for redistribution.
//
// Model: EDRAM render targets become host textures keyed by EDRAM base and surface pitch (always RGBA16F colour,
// D24S8 depth). Resolves (RB_MODECONTROL copy mode) copy a render target into a host texture keyed by the
// destination's physical address; textures sampled later from that address use it, and the front buffer named by
// VdSwap is shown from it. Other textures are decoded from guest memory (re-checked once per frame). Vertex data is
// read in the shaders from raw guest bytes (endian swap and format conversion done there).
#include "render.h"

#include "host.h"
#include "xenos.h"
#include "xenos_shader.h"

#ifndef _WIN32

bool render::Active() { return false; }
void render::Draw(uint32_t, uint32_t, uint32_t, const uint32_t*, uint32_t, uint64_t, const std::vector<uint32_t>&, uint64_t,
                  const std::vector<uint32_t>&) {}
void render::Present(uint32_t, uint32_t, uint32_t) {}
void render::RequestDump() {}
void render::ToggleFps() {}
void render::SetNotice(const std::string&) {}
void render::ToggleAntiAliasing() {}
void render::ToggleVolumetric() {}
void render::ToggleReflections() {}
void render::SetOverlay(const uint32_t*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {}
void render::FinishReadbacks() {}

#else

#include <windows.h>
#include <immintrin.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include "volumetric.h"
#include "reflections.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <thread>
#include <mutex>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <array>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <type_traits>
#include <atomic>

using xenos::Reg;

namespace
{
    typedef HRESULT(WINAPI* CompileFn)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT,
                                      ID3DBlob**, ID3DBlob**);

    // Internal resolution (NCAA_SCALE = 1.5 for 1080p, the default; 2 for 1440p; 1 for the console's 720p): the 1280-wide surfaces, which hold the picture, are
    // that much larger than the game knows, and so are whole-screen copies of them. Every size, position and texture
    // size the game or its shaders see stays in the game's pixels. Shadow maps, uniforms, field paint and the small
    // effect surfaces keep their size.
    float ReadScale()
    {
        const char* e = getenv("NCAA_SCALE");
        float v = e ? float(atof(e)) : 1.5f;
        return v == 1.5f || v == 2.0f || v == 3.0f ? v : 1.0f;
    }
    // Anti-aliasing (NCAA_AA=1, F8 in game): the picture is drawn twice as large again and averaged down when shown, which
    // smooths everything (the crowd, nets and wires too), unlike MSAA. 1440p can only afford 4 x 720 lines.
    const float g_outScale = ReadScale();
    std::atomic<bool> g_reflections{ getenv("NCAA_REFLECTIONS") && atoi(getenv("NCAA_REFLECTIONS")) != 0 }; // ray traced reflections (reflections.h), Shift+F9 in game
    std::atomic<bool> g_volumetric{ getenv("NCAA_VOLUMETRIC") && atoi(getenv("NCAA_VOLUMETRIC")) != 0 }; // light in the air (volumetric.h), F10 in game
    std::atomic<bool> g_antiAlias{ getenv("NCAA_AA") && atoi(getenv("NCAA_AA")) != 0 };
    // Above 60 fps (NCAA_HZ) the card has half the time: anti-aliasing then starts at 1.5 x the output size instead of 2 and
    // gives way in steps while the card cannot keep up (AdaptScale).
    const int g_hz = getenv("NCAA_HZ") ? atoi(getenv("NCAA_HZ")) : 60;
    const int g_goodHz = std::min(g_hz, 120);  // smoothness is not given up for a rate past this one
    constexpr float kAaSteps[] = { 2.0f, 1.5f, 1.25f, 1.0f };
    const int kFirstAaStep = g_hz > 60 ? 1 : 0;
    int g_aaStep = kFirstAaStep;
    float WantedScale(bool aa) { return aa ? std::min(g_outScale * kAaSteps[g_aaStep], 4.0f) : g_outScale; }
    float g_scale = WantedScale(g_antiAlias); // changes only between frames (SetScale)
    float ScaleOf(uint32_t pitch) { return pitch == 1280 ? g_scale : 1.0f; }
    uint32_t Scaled(uint32_t v, float scale) { return uint32_t(float(v) * scale + 0.5f); }
    constexpr uint32_t kPictureRows = 1024; // rows kept of an enlarged 1280-wide surface (the game uses 720)
    constexpr uint32_t kRtHeight = 2048; // EDRAM render targets: surface pitch x this (1024x2048 field paint needs 2048)

    bool g_initTried = false, g_ok = false, g_active = false;
    HWND g_hwnd;
    ID3D11Device* g_dev;
    ID3D11DeviceContext* g_ctx;
    IDXGISwapChain* g_swap;
    ID3D11RenderTargetView* g_backRtv;
    UINT g_backW = 0, g_backH = 0;
    CompileFn g_compile;
    typedef HRESULT(WINAPI* CreateBlobFn)(SIZE_T, ID3DBlob**);
    CreateBlobFn g_createBlob;
    uint64_t g_frame = 1;

    ID3D11GeometryShader *g_rectGs, *g_quadGs, *g_pointGs = nullptr;
    ID3D11VertexShader* g_presentVs;
    ID3D11PixelShader *g_presentPs, *g_resolvePs, *g_resolveDepthPs, *g_pack7e3Ps, *g_aliasPs, *g_aliasDepthPs;
    ID3D11Buffer* g_aliasCb;
    ID3D11DepthStencilState* g_depthAlways;
    ID3D11Buffer *g_presentCb, *g_resolveCb;
    // memory export (eA/eM): shaders append records (eA, data, element) here; ApplyExports writes them to guest memory
    constexpr uint32_t kExportBytes = 64 + 262000 * 48;
    ID3D11Buffer *g_expBuf = nullptr, *g_expZero = nullptr, *g_expStageSmall = nullptr, *g_expStage = nullptr;
    ID3D11UnorderedAccessView* g_expUav = nullptr;
    struct ColorTarget;
    ColorTarget* g_mainRt = nullptr;
    uint32_t g_frontWidth = 1280;
    ID3D11SamplerState* g_presentSampler;
    ID3D11Buffer *g_cbConst, *g_cbSys, *g_indexBuffer;
    UINT g_indexBufferBytes = 0;
    ID3D11ShaderResourceView* g_white; // fallback texture
    ID3D11ShaderResourceView* g_white3d; // fallback 3D texture
    ID3D11ShaderResourceView* g_black3d = nullptr; // 1x1x1 transparent black: the glare sprites' 3D fetch of a 2D texture
    unsigned g_drawPs = 0;                          // top 16 bits of the current draw's pixel shader hash
    ID3D11ShaderResourceView* g_blackCube = nullptr; // fallback cube map (an unknown reflection reflects nothing)
    ID3D11ShaderResourceView* g_emptyBuffer; // fallback vertex buffer

    // EDRAM surfaces. Surfaces of different pitch/format share the same EDRAM tiles (80x16 samples each); seq is when
    // a surface was last written and rows how far down it has been used, so stale copies can be refreshed (SyncAliases)
    // up to which tile a surface is known to own (mark) or to have no foreign tiles in (sync) its range, valid while
    // g_tileGen has not moved: most draws go to the same surfaces as the one before and skip the tile scan
    struct TileCheck { uint64_t syncGen = 0, markGen = 0; uint32_t syncEnd = 0, markEnd = 0; };
    uint64_t g_tileGen = 1; // moves whenever a tile changes owner
    struct ColorTarget { ID3D11Texture2D* tex; ID3D11RenderTargetView* rtv; ID3D11ShaderResourceView* srv; uint32_t w, h; uint32_t format = 0;
                         uint32_t base = 0, pitch = 0, rows = 0; uint64_t seq = 0; uint32_t msaa = 0; TileCheck tiles; };
    struct DepthTarget { ID3D11Texture2D* tex; ID3D11DepthStencilView* dsv; uint32_t w, h; ID3D11ShaderResourceView* srv; ID3D11ShaderResourceView* stencilSrv = nullptr;
                         uint32_t base = 0, pitch = 0, rows = 0; uint64_t seq = 0; bool floatDepth = false; uint32_t msaa = 0; TileCheck tiles; };
    uint64_t g_seq = 0;
    std::string g_flags; // ncaa14_data\\flags.txt (re-read twice a second): debug switches such as "nodepth nocull"
    // a whole word of flags.txt (a plain substring search made "noaliascdscene" also turn on "noalias" and "noaliascd",
    // and "resmem1" turn on "resmem")
    bool FlagLookup(const char* f)
    {
        size_t n = strlen(f);
        for (size_t p = g_flags.find(f); p != std::string::npos; p = g_flags.find(f, p + 1))
        {
            bool startOk = p == 0 || isspace((unsigned char)g_flags[p - 1]);
            bool endOk = p + n == g_flags.size() || isspace((unsigned char)g_flags[p + n]);
            if (startOk && endOk) return true;
        }
        return false;
    }
    // The draw path asks for dozens of flags per draw: each call site with a literal name remembers its answer until
    // flags.txt changes (g_flagsGen). Names built at run time use FlagLookup.
    std::atomic<uint32_t> g_flagsGen{ 1 };
    template <class F> bool CachedFlag(std::atomic<uint32_t>& slot, F lookup)
    {
        uint32_t gen = g_flagsGen.load(std::memory_order_acquire), v = slot.load(std::memory_order_relaxed);
        if ((v >> 1) != gen) { v = gen << 1 | uint32_t(lookup()); slot.store(v, std::memory_order_relaxed); }
        return v & 1;
    }
#define Flag(name) ([]() -> bool { static std::atomic<uint32_t> slot{ 0 }; return CachedFlag(slot, [] { return FlagLookup("" name); }); }())
#define FlagText(text) ([]() -> bool { static std::atomic<uint32_t> slot{ 0 }; return CachedFlag(slot, [] { return g_flags.find("" text) != std::string::npos; }); }())
    struct Resolved
    {
        ID3D11Texture2D* tex; ID3D11ShaderResourceView* srv; ID3D11RenderTargetView* rtv; uint32_t w, h; uint64_t frame; bool swapped;
        float scale = 1.0f;                // the image is this much larger than w x h (see g_scale)
        uint32_t srcFormat = 0;            // colour format of the render target it came from (3/12 = 7e3 float)
        bool depth = false;                // a depth resolve: kept as 32-bit float (16-bit float can't hold depth precisely
                                           // enough for the game's depth restore, which later decals are tested against)
        ID3D11Texture2D* packed = nullptr; // the same image as the 7e3 bit patterns read as unorm (2_10_10_10 fetches)
        ID3D11ShaderResourceView* packedSrv = nullptr; ID3D11RenderTargetView* packedRtv = nullptr;
        uint64_t packedVersion = ~0ull, version = 0;
        struct Part { ID3D11Texture2D* tex; ID3D11ShaderResourceView* srv; uint32_t w, h; uint64_t version; };
        std::vector<Part> parts;           // the image without its padding (see PartView)
        uint64_t lastFrame = 0, prevFrame = 0; // frames of the last two different frames this destination was resolved in
        bool readback = false;                 // waiting in g_readbacks: guest memory and memSig are not up to date yet
        uint64_t memSig = 0, memChecked = 0;   // sampled guest bytes at the destination right after the resolve
        bool fullSig = false;                  // signature over every byte (destinations written back to memory)
        uint32_t texelBytes = 4;               // size of one pixel at the destination (see ResolvedFor)
    };
    // a cheap signature of the guest memory a resolve covers: if the CPU later loads something else there (the memory
    // is reused for an ordinary texture), the resolve's image is stale and the texture must come from memory again
    uint64_t HashBytes(const uint8_t* p, size_t n);
    uint64_t MemSignature(uint32_t phys, uint32_t bytes, bool full = false)
    {
        bytes = std::min(bytes, 0x20000000u - phys);
        if (bytes < 8) return 0;
        render::Cost cost(render::CostMemSig, full ? bytes : 2048);
        const uint8_t* p = host::Ptr(0xA0000000u | phys);
        uint64_t h = 1469598103934665603ull;
        if (full)
        {
            // the CPU may paint thin details (yard lines) into a cleared target: look at every byte
            return HashBytes(p, bytes);
        }
        for (uint32_t i = 0; i < 256; i++)
        {
            uint64_t v; memcpy(&v, p + (uint64_t(bytes - 8) * i / 255 & ~7ull), 8);
            h = (h ^ v) * 1099511628211ull;
        }
        return h;
    }
    struct Texture { ID3D11Texture2D* tex; ID3D11ShaderResourceView* srv; uint64_t hash; uint64_t checked; ID3D11Resource* res; uint64_t changed = 0, early = 0, earlyHash = 0; };
    struct VertexBuffer { ID3D11Buffer* buf; ID3D11ShaderResourceView* srv; uint64_t hash; uint64_t checked; uint64_t used = 0; uint64_t changed = 0, early = 0, earlyHash = 0; };

    // What the last frame drew and has not changed for a second is most likely drawn again, unchanged: two threads check it
    // while the frame's first draws are made. "early" is the frame the hash was taken for. Only for draws into the picture
    // or into depth (g_relaxed): uniforms and field paint are put together once, so what they read is checked right then.
    uint64_t HashBytes(const uint8_t* p, size_t n);
    struct EarlyCheck
    {
        struct Item { const uint8_t* data; size_t bytes; uint64_t *early, *hash; };
        std::vector<Item> items, next;
        std::atomic<size_t> at{ 0 }, done{ 0 };
        uint64_t frame = 0; uint32_t round = 0;
        std::mutex lock; std::condition_variable wake;
        void Work()
        {
            uint32_t seen = 0;
            for (;;)
            {
                {
                    std::unique_lock l(lock);
                    wake.wait(l, [&] { return round != seen; });
                    seen = round;
                }
                Run();
            }
        }
        void Run()
        {
            for (size_t i; (i = at.fetch_add(1)) < items.size(); done.fetch_add(1, std::memory_order_release))
            {
                const Item& t = items[i];
                *t.hash = HashBytes(t.data, t.bytes);
                __atomic_store_n(t.early, frame, __ATOMIC_RELEASE);
            }
        }
        // before anything it may point to is released
        void Finish() { while (done.load(std::memory_order_acquire) < items.size()) _mm_pause(); }
        void Start(uint64_t f)
        {
            static const bool started = [this] { for (int i = 0; i < 2; i++) std::thread([this] { Work(); }).detach(); return true; }();
            (void)started;
            {
                std::lock_guard l(lock);        // (both threads are past the last round's items: Finish came before)
                items.swap(next); next.clear(); frame = f; done = 0; at = 0; round++;
            }
            wake.notify_all();
        }
    };
    EarlyCheck& g_early = *new EarlyCheck;      // (never destroyed: its threads run to the end)
    bool g_relaxed = false;
    std::unordered_map<uint32_t, std::vector<VertexBuffer>> g_vbSpare; // by size: buffers whose address is no longer drawn
    uint64_t g_vbCreated = 0, g_vbReused = 0, g_vbReleased = 0;
    // state: 0 = not started, 1 = compiling on a worker thread, 2 = ready, 3 = failed
    template <class S> struct Compiled { S* shader = nullptr; xenos::TranslatedShader info; bool failed = false; std::atomic<int> state{ 0 }; };

    // shader compiles run on worker threads; draws that need a shader still compiling are skipped meanwhile
    struct CompilePool
    {
        std::mutex lock;
        std::condition_variable cv;
        std::deque<std::function<void()>> jobs;
        bool started = false;
        void Push(std::function<void()> job)
        {
            std::unique_lock l(lock);
            if (!started)
            {
                started = true;
                unsigned n = std::max(1u, std::min(6u, std::thread::hardware_concurrency() > 2 ? std::thread::hardware_concurrency() - 2 : 1u));
                for (unsigned i = 0; i < n; i++)
                    std::thread([this] {
                        for (;;)
                        {
                            std::function<void()> j;
                            { std::unique_lock l2(lock); cv.wait(l2, [this] { return !jobs.empty(); }); j = std::move(jobs.front()); jobs.pop_front(); }
                            j();
                        }
                    }).detach();
            }
            jobs.push_back(std::move(job));
            cv.notify_one();
        }
    } g_compilePool;
    std::atomic<int> g_compilesPending{ 0 };

    std::map<uint64_t, ColorTarget> g_colors;
    std::map<uint64_t, DepthTarget> g_depths;
    std::map<uint32_t, Resolved> g_resolved;
    std::map<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t>, Texture> g_textures;
    std::map<uint64_t, VertexBuffer> g_vbs;
    std::pair<uint64_t, VertexBuffer*> g_vbSpots[4096];
    std::pair<uint64_t, VertexBuffer*>& VbSpot(uint64_t key) { return g_vbSpots[(key >> 4 ^ key >> 17 ^ key >> 36) & 4095]; }
    std::map<uint64_t, Compiled<ID3D11VertexShader>> g_vsCache;
    std::map<uint64_t, Compiled<ID3D11PixelShader>> g_psCache;
    std::map<std::array<uint32_t, 5>, ID3D11BlendState*> g_blendStates;
    std::map<std::array<uint32_t, 2>, ID3D11DepthStencilState*> g_depthStates;
    std::map<std::tuple<uint32_t, int32_t, uint32_t>, ID3D11RasterizerState*> g_rasterStates;
    int32_t g_lastDepthBias; float g_lastSlopeBias; // for frame traces
    std::map<uint32_t, ID3D11SamplerState*> g_samplers;
    HRESULT MapDiscard(ID3D11Buffer* b, D3D11_MAPPED_SUBRESOURCE& m);

    // Indices and shader constants change on nearly every draw. Asking the driver for a fresh buffer each time makes it
    // wait for the graphics card once a few frames' worth are in flight (up to 8 ms per frame with anti-aliasing on), so
    // they are written one after another into large buffers. NCAA_OLDBUFFERS=1: one buffer renewed per draw, as before.
    struct UploadRing
    {
        ID3D11Buffer* buffer = nullptr; UINT size = 0, at = 0;
        bool Make(UINT bytes, UINT bind)
        {
            D3D11_BUFFER_DESC bd{};
            bd.ByteWidth = bytes; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = bind; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(g_dev->CreateBuffer(&bd, nullptr, &buffer))) { buffer = nullptr; return false; }
            size = bytes; at = 0; fresh = true;
            return true;
        }
        // room for this many bytes, at a multiple of 256; null if it cannot be had. Unmap(buffer) when written.
        void* Map(UINT bytes, UINT& offset)
        {
            bytes = (bytes + 255) & ~255u;
            if (!buffer || bytes > size) return nullptr;
            if (at + bytes > size) fresh = true;
            if (fresh) at = 0;
            D3D11_MAPPED_SUBRESOURCE m;
            render::Cost cost(render::CostMap);
            if (FAILED(g_ctx->Map(buffer, 0, fresh ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE, 0, &m))) return nullptr;
            fresh = false; offset = at; at += bytes;
            return (uint8_t*)m.pData + offset;
        }
        bool fresh = true;
    };
    UploadRing g_indexRing, g_constRing, g_sysRing;
    ID3D11DeviceContext1* g_ctx1 = nullptr; // set when constants can be bound from an offset (Direct3D 11.1)
    UINT g_constAt = 0, g_sysAt = 0, g_indexAt = 0;
    uint32_t g_lastResolve = 0;
    uint64_t g_stDrawn = 0, g_stNoShader = 0, g_stNoPrim = 0, g_stResolves = 0, g_stOther = 0;

    struct SysConstants
    {
        float viewport[4], depth[4], target[4];
        uint32_t vfetch[96][4];
        float texSize[32][4];
        uint32_t texInfo[32][4];
        float clampLo[4][4], clampHi[4][4]; // per colour target output range (see the pixel shader epilogue)
        float pgen[4];                       // pixel parameter generation: interpolator index (-1 = off), centre offset, is point
    };

    inline uint32_t PhysToVirt(uint32_t phys) { return 0xA0000000u | (phys & 0x1FFFFFFF); }
    inline float AsFloat(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }

    // Change check for guest memory, run on every vertex buffer of every draw and every texture of every frame: it reads
    // every byte, 128 at a time (AVX2, which the build already requires). Each 8-byte lane is mixed as in XXH3 (the
    // product of its halves, plus the lane itself added to its neighbour) into a rotated sum, so order matters and a
    // change to any single lane always changes the state.
    uint64_t HashBytes(const uint8_t* p, size_t n)
    {
        uint64_t h = 0x9E3779B97F4A7C15ull ^ n;
        if (n >= 256)
        {
            __m256i acc[4], key[4];
            for (int k = 0; k < 4; k++)
            {
                acc[k] = _mm256_set1_epi64x(int64_t(h * (2 * k + 1)));
                key[k] = _mm256_setr_epi64x(int64_t(0xBE4BA423396CFEB8ull + k), int64_t(0x1CAD21F72C81017Cull + k), int64_t(0xDB979083E96DD4DEull + k), int64_t(0x1F67B3B7A4A44072ull + k));
            }
            for (; n >= 128; n -= 128, p += 128)
                for (int k = 0; k < 4; k++)
                {
                    __m256i d = _mm256_loadu_si256((const __m256i*)(p + k * 32)), x = _mm256_xor_si256(d, key[k]);
                    __m256i mul = _mm256_mul_epu32(x, _mm256_srli_epi64(x, 32));
                    __m256i rot = _mm256_or_si256(_mm256_slli_epi64(acc[k], 13), _mm256_srli_epi64(acc[k], 51));
                    acc[k] = _mm256_add_epi64(rot, _mm256_add_epi64(mul, _mm256_shuffle_epi32(d, 0x4E)));
                }
            alignas(32) uint64_t a[16];
            for (int k = 0; k < 4; k++) _mm256_store_si256((__m256i*)(a + k * 4), acc[k]);
            for (uint64_t v : a) { h = (h ^ v) * 0x100000001B3ull; h ^= h >> 29; }
        }
        size_t i = 0;
        for (; i + 8 <= n; i += 8) { uint64_t v; memcpy(&v, p + i, 8); h = (h ^ v) * 0x100000001B3ull; h ^= h >> 29; }
        for (; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull;
        return h;
    }

    void Log(const char* fmt, const char* a = "", uint64_t b = 0)
    {
        fprintf(stderr, fmt, a, (unsigned long long)b);
    }

    // file name of a compiled shader in ncaa14_data\shadercache: its name and a hash of its HLSL
    std::string ShaderFile(const std::string& src, const char* target, const std::string& name)
    {
        uint64_t h = 1469598103934665603ull;
        for (char ch : src) h = (h ^ uint8_t(ch)) * 1099511628211ull;
        for (const char* p = target; *p; p++) h = (h ^ uint8_t(*p)) * 1099511628211ull;
        char fname[96];
        snprintf(fname, sizeof(fname), "%s_%016llX.dxbc", name.c_str(), (unsigned long long)h);
        return fname;
    }

    // Shaders made ready at startup from the shader cache, by file name. Going into a match needs about 100 at once, and
    // when neither Windows nor the driver has them at hand that added some 150 ms to the pause.
    std::mutex g_readyLock;
    std::map<std::string, ID3D11DeviceChild*> g_ready;
    ID3D11DeviceChild* TakeReady(const std::string& file)
    {
        std::lock_guard l(g_readyLock);
        auto it = g_ready.find(file);
        if (it == g_ready.end()) return nullptr;
        ID3D11DeviceChild* s = it->second;
        g_ready.erase(it);
        return s;
    }
    void PrepareShaders()
    {
        if (getenv("NCAA_NO_SHADER_PRELOAD")) return;
        std::thread([] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            auto t0 = std::chrono::steady_clock::now();
            namespace fs = std::filesystem;
            // the cache keeps the versions made by older translators too: take each shader's newest file
            std::map<std::string, std::pair<fs::file_time_type, fs::path>> newest;
            std::error_code ec;
            for (auto it = fs::directory_iterator(fs::path(host::DataRoot()) / "shadercache", ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            {
                std::string n = it->path().filename().string();
                if (n.size() < 20 || (n.compare(0, 3, "vs_") && n.compare(0, 3, "ps_")) || it->path().extension() != ".dxbc") continue;
                std::error_code e2;
                auto when = it->last_write_time(e2);
                auto& best = newest[n.substr(0, 19)];
                if (!e2 && (best.second.empty() || when > best.first)) best = { when, it->path() };
            }
            int made = 0;
            for (auto& [name, f] : newest)
            {
                std::vector<char> b;
                if (FILE* fh = _wfopen(f.second.wstring().c_str(), L"rb"))
                {
                    fseek(fh, 0, SEEK_END); long n = ftell(fh); fseek(fh, 0, SEEK_SET);
                    if (n > 0) { b.resize(size_t(n)); if (fread(b.data(), 1, b.size(), fh) != b.size()) b.clear(); }
                    fclose(fh);
                }
                if (b.empty()) continue;
                ID3D11DeviceChild* made1 = nullptr;
                if (name[0] == 'v') { ID3D11VertexShader* v = nullptr; if (SUCCEEDED(g_dev->CreateVertexShader(b.data(), b.size(), nullptr, &v))) made1 = v; }
                else { ID3D11PixelShader* q = nullptr; if (SUCCEEDED(g_dev->CreatePixelShader(b.data(), b.size(), nullptr, &q))) made1 = q; }
                if (!made1) continue;
                made++;
                std::lock_guard l(g_readyLock);
                g_ready[f.second.filename().string()] = made1;
            }
            fprintf(stderr, "[render] %d shaders prepared from the cache in %.0f ms\n", made, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        }).detach();
    }

    ID3DBlob* Compile(const std::string& src, const char* target, const std::string& name)
    {
        ID3DBlob *blob = nullptr, *err = nullptr;
        // compiled shaders are kept in ncaa14_data\\shadercache (keyed by a hash of the HLSL), so each one is only
        // compiled once: the first in-game frames need a few hundred, which takes minutes
        const std::string fname = ShaderFile(src, target, name);
        std::filesystem::path cacheDir = std::filesystem::path(host::DataRoot()) / "shadercache";
        std::filesystem::path cacheFile = cacheDir / fname;
        if (g_createBlob)
            if (FILE* f = fopen(cacheFile.string().c_str(), "rb"))
            {
                fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
                if (n > 0 && SUCCEEDED(g_createBlob(SIZE_T(n), &blob)) && fread(blob->GetBufferPointer(), 1, size_t(n), f) == size_t(n)) { fclose(f); return blob; }
                if (blob) { blob->Release(); blob = nullptr; }
                fclose(f);
            }
        {
            // keep every translated shader's HLSL (once per name; when it is first compiled) in ncaa14_data\hlsl, for checking translations
            std::filesystem::path hd = std::filesystem::path(host::DataRoot()) / "hlsl";
            std::filesystem::path hf = hd / (name + ".hlsl");
            std::error_code ec;
            if (!std::filesystem::exists(hf, ec))
            {
                std::filesystem::create_directories(hd, ec);
                if (FILE* f = fopen(hf.string().c_str(), "w")) { fputs(src.c_str(), f); fclose(f); }
            }
        }
        auto t0 = std::chrono::steady_clock::now();
        HRESULT hr = g_compile(src.data(), src.size(), name.c_str(), nullptr, nullptr, "main", target,
                               D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &blob, &err);
        if (FAILED(hr) && err && strstr((const char*)err->GetBufferPointer(), "X4000"))
        {
            // fxc's flow analysis gives up on the big pc-dispatch loop of shaders with control flow and claims the
            // register array is read uninitialised (it is zeroed at the top); compiling without optimisation, then
            // with the loop marked [fastopt], gets past the check
            err->Release(); err = nullptr;
            hr = g_compile(src.data(), src.size(), name.c_str(), nullptr, nullptr, "main", target,
                           D3DCOMPILE_SKIP_OPTIMIZATION, 0, &blob, &err);
            if (FAILED(hr))
            {
                if (err) { err->Release(); err = nullptr; }
                std::string s2 = src;
                for (size_t p = 0; (p = s2.find("[loop] for (int guard", p)) != std::string::npos; p += 30)
                    s2.replace(p, 6, "[loop][fastopt]");
                hr = g_compile(s2.data(), s2.size(), name.c_str(), nullptr, nullptr, "main", target,
                               D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &blob, &err);
            }
            if (SUCCEEDED(hr)) fprintf(stderr, "[render] shader %s compiled on retry\n", name.c_str());
        }
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (ms > 500) fprintf(stderr, "[render] shader %s took %.0f ms to compile\n", name.c_str(), ms);
        if (SUCCEEDED(hr) && blob)
        {
            std::error_code ec;
            std::filesystem::create_directories(cacheDir, ec);
            if (FILE* f = fopen(cacheFile.string().c_str(), "wb")) { fwrite(blob->GetBufferPointer(), 1, blob->GetBufferSize(), f); fclose(f); }
        }
        if (FAILED(hr) || !blob)
        {
            std::filesystem::path dir = std::filesystem::path(host::DataRoot()) / "shaders";
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            if (FILE* f = fopen((dir / (name + ".hlsl")).string().c_str(), "w")) { fputs(src.c_str(), f); fclose(f); }
            std::string msg = err ? std::string((const char*)err->GetBufferPointer(), err->GetBufferSize()) : "unknown error";
            if (FILE* f = fopen((dir / (name + ".err.txt")).string().c_str(), "w")) { fputs(msg.c_str(), f); fclose(f); }
            fprintf(stderr, "[render] shader %s failed to compile (see ncaa14_data/shaders): %.300s\n", name.c_str(), msg.c_str());
            if (err) err->Release();
            return nullptr;
        }
        if (err) err->Release();
        return blob;
    }

    const char* kFixedShaders = R"(
struct V { float4 pos : SV_Position; float4 t[16] : TEXCOORD0; float4 pts : PSIZE0; };
V Combine(V a, V b, V c)
{
    V d;
    d.pos = a.pos + b.pos - c.pos;
    [unroll] for (int i = 0; i < 16; i++) d.t[i] = a.t[i] + b.t[i] - c.t[i];
    d.pts = a.pts;
    return d;
}
[maxvertexcount(4)] void rect(triangle V v[3], inout TriangleStream<V> s)
{
    float2 p0 = v[0].pos.xy / v[0].pos.w, p1 = v[1].pos.xy / v[1].pos.w, p2 = v[2].pos.xy / v[2].pos.w;
    float d01 = dot(p1 - p0, p1 - p0), d02 = dot(p2 - p0, p2 - p0), d12 = dot(p2 - p1, p2 - p1);
    V c, a, b;
    if (d12 >= d01 && d12 >= d02) { c = v[0]; a = v[1]; b = v[2]; }
    else if (d02 >= d01) { c = v[1]; a = v[2]; b = v[0]; }
    else { c = v[2]; a = v[0]; b = v[1]; }
    s.Append(c); s.Append(a); s.Append(b); s.Append(Combine(a, b, c));
}
// point sprites: a square of the vertex's size (export 63.x) or PA_SU_POINT_SIZE, the sprite coordinate in pts.zw
cbuffer XenosSystemGs : register(b1) { float4 GViewport; float4 GDepth; float4 GTarget; uint4 GVFetch[96]; float4 GTexSize[32]; uint4 GTexInfo[32]; float4 GClampLo[4]; float4 GClampHi[4]; float4 GPGen; };
[maxvertexcount(4)] void pointgs(point V v[1], inout TriangleStream<V> s)
{
    float d = v[0].pts.x > 0.0f ? v[0].pts.x : GPGen.w;
    float2 ext = 0.5f * d * abs(GTarget.xy) * v[0].pos.w;
    [unroll] for (int k = 0; k < 4; k++)
    {
        float2 c = float2((k & 1) ? 1.0f : -1.0f, (k & 2) ? -1.0f : 1.0f);
        V o = v[0];
        o.pos.xy += c * ext;
        o.pts.zw = float2(c.x * 0.5f + 0.5f, 0.5f - c.y * 0.5f);
        s.Append(o);
    }
}
[maxvertexcount(4)] void quad(lineadj V v[4], inout TriangleStream<V> s)
{
    s.Append(v[0]); s.Append(v[1]); s.Append(v[3]); s.Append(v[2]);
}
struct P { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
P pvs(uint id : SV_VertexID)
{
    P o; float2 t = float2((id << 1) & 2, id & 2);
    o.uv = t; o.pos = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
Texture2D<float4> Front : register(t0);
SamplerState FrontSampler : register(s0);
cbuffer PresentConstants : register(b0) { uint4 PresentFlags; float4 UvScale; }; // PresentFlags.yz: samples per pixel, UvScale.zw: a pixel's size in uv
float4 pps(P i) : SV_Target
{
    // a larger picture is averaged over the pixel's area
    float4 c = 0;
    [loop] for (uint y = 0; y < PresentFlags.z; y++)
        [loop] for (uint x = 0; x < PresentFlags.y; x++)
            c += Front.SampleLevel(FrontSampler, (i.uv + ((float2(x, y) + 0.5f) / float2(PresentFlags.yz) - 0.5f) * UvScale.zw) * UvScale.xy, 0);
    c /= float(PresentFlags.y * PresentFlags.z);
    if (PresentFlags.x) c.rgb = c.bgr;
    return float4(saturate(c.rgb), 1);
}
cbuffer ResolveConstants : register(b0) { int4 ResolveInfo; float4 ResolveScale; }; // ResolveScale: exponent, size of the destination, of the source
// The source pixel. The game's pixel centres sit half a (game) pixel in, so a screen-filling triangle misses the first row
// and column of a larger surface: those repeat the next ones.
int3 ResolveAt(float2 pos)
{
    int2 p = int2(floor((pos / ResolveScale.y + float2(ResolveInfo.xy)) * ResolveScale.z));
    return int3(ResolveScale.z > 1.0f ? max(p, 1) : p, 0);
}
float4 rps(P i) : SV_Target
{
    float4 c = Front.Load(ResolveAt(i.pos.xy)) * ResolveScale.x;
    if (ResolveInfo.z) c.rgb = c.bgr;
    return c;
}
// 7e3 float (Xenos 2_10_10_10_FLOAT) -> its 10-bit code / 1023, as a fetch of the raw bits as unorm returns it
float Enc7e3(float f)
{
    f = clamp(f, 0.0f, 31.875f);
    if (f < 0.25f) return round(f * 512.0f) / 1023.0f;
    float e = floor(log2(f));
    float m = round((f / exp2(e) - 1.0f) * 128.0f);
    if (m >= 128.0f) { m = 0.0f; e += 1.0f; }
    return min((e + 3.0f) * 128.0f + m, 1023.0f) / 1023.0f;
}
float4 eps(P i) : SV_Target
{
    float4 c = Front.Load(ResolveAt(i.pos.xy));
    return float4(Enc7e3(c.r), Enc7e3(c.g), Enc7e3(c.b), round(saturate(c.a) * 3.0f) / 3.0f);
}
// ---- EDRAM aliasing copies: the destination pixel's EDRAM tile is found in the source surface (different pitch),
// and the value goes through the bit layouts of the two formats (kind 0 = 8_8_8_8, 1 = 2_10_10_10, 2 = 7e3 float,
// 3 = 24-bit depth, 5 = copy the value as is)
cbuffer AliasConstants : register(b0) { uint4 AA; uint4 AB; uint4 AC; float4 AD; }; // AD: how much larger the destination, the source are; AC: tile size in pixels of the destination, the source
Texture2D<uint2> AliasStencil : register(t1);
uint EncBits(float4 v, uint kind)
{
    if (kind == 0u) { uint4 c = uint4(round(saturate(v) * 255.0f)); return c.r | c.g << 8 | c.b << 16 | c.a << 24; }
    if (kind == 1u) { uint3 c = uint3(round(saturate(v.rgb) * 1023.0f)); return c.r | c.g << 10 | c.b << 20 | uint(round(saturate(v.a) * 3.0f)) << 30; }
    if (kind == 2u) { uint3 c = uint3(round(float3(Enc7e3(v.r), Enc7e3(v.g), Enc7e3(v.b)) * 1023.0f)); return c.r | c.g << 10 | c.b << 20 | uint(round(saturate(v.a) * 3.0f)) << 30; }
    // D24S8 as the EDRAM holds it: depth in the high 24 bits, stencil (v.y, 0-255) in the low byte
    return uint(round(saturate(v.x) * 16777215.0f)) << 8 | (uint(round(v.y)) & 255u);
}
float Dec7e3(uint c)
{
    uint e = c >> 7, m = c & 127u;
    return e == 0u ? m / 512.0f : (1.0f + m / 128.0f) * exp2(float(e) - 3.0f);
}
float4 DecBits(uint b, uint kind)
{
    if (kind == 0u) return float4(b & 255u, (b >> 8) & 255u, (b >> 16) & 255u, b >> 24) / 255.0f;
    if (kind == 1u) return float4(float3(b & 1023u, (b >> 10) & 1023u, (b >> 20) & 1023u) / 1023.0f, (b >> 30) / 3.0f);
    if (kind == 2u) return float4(Dec7e3(b & 1023u), Dec7e3((b >> 10) & 1023u), Dec7e3((b >> 20) & 1023u), (b >> 30) / 3.0f);
    return ((b >> 8) / 16777215.0f).xxxx;
}
bool AliasSource(float4 pos, out float4 v)
{
    v = 0;
    float2 g = pos.xy / AD.x, part = AD.x == 1.0f ? (0.5f).xx : frac(g);
    uint x = uint(g.x), y = uint(g.y);
    uint tile = AA.x + (y / AC.y) * AA.y + x / AC.x;
    if (tile < AB.x || tile >= AB.w || tile < AA.z) return false;
    uint t = tile - AA.z;
    // same sample position in the source tile (sample 0 of a multisampled pixel stands for the pixel)
    uint ox = (x % AC.x) * AC.z / AC.x, oy = (y % AC.y) * AC.w / AC.y;
    int3 sp = int3(int2((float2((t % AA.w) * AC.z + ox, (t / AA.w) * AC.w + oy) + part) * AD.y), 0);
    v = Front.Load(sp);
    if (AB.y == 3u) v.y = float(AliasStencil.Load(sp).y); // depth source: its stencil is the low byte of each pixel
    return true;
}
float4 aps(P i) : SV_Target
{
    float4 v;
    if (!AliasSource(i.pos, v)) discard;
    if (AB.y == 5u || AB.z == 5u) return v;
    return DecBits(EncBits(v, AB.y), AB.z);
}
float apsd(P i) : SV_Depth
{
    float4 v;
    if (!AliasSource(i.pos, v)) discard;
    if (AB.y == 5u) return v.x;
    return DecBits(EncBits(v, AB.y), 3u).x;
}
float4 dps(P i) : SV_Target
{
    return Front.Load(ResolveAt(i.pos.xy)).xxxx;
}
)";

    bool CompileEntry(const char* entry, const char* target, ID3DBlob** out)
    {
        ID3DBlob* err = nullptr;
        HRESULT hr = g_compile(kFixedShaders, strlen(kFixedShaders), "fixed", nullptr, nullptr, entry, target, 0, 0, out, &err);
        if (FAILED(hr))
        {
            fprintf(stderr, "[render] built-in shader %s failed: %s\n", entry, err ? (const char*)err->GetBufferPointer() : "?");
            return false;
        }
        return true;
    }

    bool Init()
    {
        if (g_initTried) return g_ok;
        g_hwnd = (HWND)host::GameWindow();
        if (!g_hwnd) return false; // window not created yet; try again on a later draw
        g_initTried = true;
        HMODULE dll = LoadLibraryA("d3dcompiler_47.dll");
        if (dll) g_compile = (CompileFn)GetProcAddress(dll, "D3DCompile");
        if (dll) g_createBlob = (CreateBlobFn)GetProcAddress(dll, "D3DCreateBlob");
        if (!g_compile) { fprintf(stderr, "[render] d3dcompiler_47.dll not found; no rendering\n"); return false; }

        RECT r; GetClientRect(g_hwnd, &r);
        g_backW = std::max<LONG>(1, r.right - r.left); g_backH = std::max<LONG>(1, r.bottom - r.top);
        DXGI_SWAP_CHAIN_DESC sd{};
        sd.BufferCount = 2;
        sd.BufferDesc.Width = g_backW; sd.BufferDesc.Height = g_backH;
        sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.OutputWindow = g_hwnd;
        sd.SampleDesc.Count = 1;
        sd.Windowed = TRUE;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        // 11_1 lets vertex shaders write the memory export buffer too
        D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
        HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd,
                                                   &g_swap, &g_dev, nullptr, &g_ctx);
        if (hr == E_INVALIDARG)
            hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels + 1, 1, D3D11_SDK_VERSION, &sd,
                                               &g_swap, &g_dev, nullptr, &g_ctx);
        if (FAILED(hr))
        {
            sd.BufferCount = 1; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
            hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels + 1, 1, D3D11_SDK_VERSION, &sd,
                                               &g_swap, &g_dev, nullptr, &g_ctx);
        }
        if (FAILED(hr)) { fprintf(stderr, "[render] Direct3D 11 device creation failed (%08lX)\n", (unsigned long)hr); return false; }
        // Alt+Enter is the window's own (ToggleFullScreen in gpu.cpp). DXGI answers it too unless told not to: both at once left the
        // window hidden while the game ran on.
        IDXGIFactory* factory = nullptr;
        if (SUCCEEDED(g_swap->GetParent(__uuidof(IDXGIFactory), (void**)&factory)))
        {
            hr = factory->MakeWindowAssociation(g_hwnd, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER);
            if (FAILED(hr)) fprintf(stderr, "[render] DXGI keeps its own Alt+Enter (%08lX)\n", (unsigned long)hr);
            factory->Release();
        }
        {
            D3D11_BUFFER_DESC bd{};
            bd.ByteWidth = kExportBytes; bd.BindFlags = D3D11_BIND_UNORDERED_ACCESS; bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
            g_dev->CreateBuffer(&bd, nullptr, &g_expBuf);
            D3D11_UNORDERED_ACCESS_VIEW_DESC ud{}; ud.Format = DXGI_FORMAT_R32_TYPELESS; ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
            ud.Buffer.NumElements = kExportBytes / 4; ud.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
            if (g_expBuf) g_dev->CreateUnorderedAccessView(g_expBuf, &ud, &g_expUav);
            uint8_t zeros[64] = {};
            D3D11_BUFFER_DESC zd{}; zd.ByteWidth = 64; zd.Usage = D3D11_USAGE_DEFAULT;
            D3D11_SUBRESOURCE_DATA zi{ zeros, 0, 0 };
            g_dev->CreateBuffer(&zd, &zi, &g_expZero);
            D3D11_BUFFER_DESC sdb{}; sdb.Usage = D3D11_USAGE_STAGING; sdb.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            sdb.ByteWidth = 64; g_dev->CreateBuffer(&sdb, nullptr, &g_expStageSmall);
            sdb.ByteWidth = kExportBytes; g_dev->CreateBuffer(&sdb, nullptr, &g_expStage);
            fprintf(stderr, "[render] feature level %X, memory export buffer %s\n", unsigned(g_dev->GetFeatureLevel()), g_expUav ? "ready" : "unavailable");
        }
        PrepareShaders();
        ID3D11Texture2D* back = nullptr;
        g_swap->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back);
        g_dev->CreateRenderTargetView(back, nullptr, &g_backRtv);
        back->Release();

        ID3DBlob* b;
        if (!CompileEntry("rect", "gs_5_0", &b)) return false;
        g_dev->CreateGeometryShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &g_rectGs); b->Release();
        if (!CompileEntry("quad", "gs_5_0", &b)) return false;
        g_dev->CreateGeometryShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &g_quadGs); b->Release();
        if (CompileEntry("pointgs", "gs_5_0", &b)) { g_dev->CreateGeometryShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &g_pointGs); b->Release(); }
        if (!CompileEntry("pvs", "vs_5_0", &b)) return false;
        g_dev->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &g_presentVs); b->Release();
        if (!CompileEntry("pps", "ps_5_0", &b)) return false;
        g_dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &g_presentPs); b->Release();
        if (!CompileEntry("rps", "ps_5_0", &b)) return false;
        g_dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &g_resolvePs); b->Release();
        if (!CompileEntry("eps", "ps_5_0", &b)) return false;
        g_dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &g_pack7e3Ps); b->Release();
        if (!CompileEntry("aps", "ps_5_0", &b)) return false;
        g_dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &g_aliasPs); b->Release();
        if (!CompileEntry("apsd", "ps_5_0", &b)) return false;
        g_dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &g_aliasDepthPs); b->Release();
        {
            D3D11_DEPTH_STENCIL_DESC dd{}; dd.DepthEnable = TRUE; dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
            g_dev->CreateDepthStencilState(&dd, &g_depthAlways);
        }
        if (!CompileEntry("dps", "ps_5_0", &b)) return false;
        g_dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &g_resolveDepthPs); b->Release();
        {
            D3D11_BUFFER_DESC bd{}; bd.ByteWidth = 64; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            bd.Usage = D3D11_USAGE_DYNAMIC; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            g_dev->CreateBuffer(&bd, nullptr, &g_presentCb);
            g_dev->CreateBuffer(&bd, nullptr, &g_resolveCb);
            g_dev->CreateBuffer(&bd, nullptr, &g_aliasCb);
        }

        D3D11_SAMPLER_DESC smp{};
        smp.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        smp.MaxLOD = D3D11_FLOAT32_MAX;
        g_dev->CreateSamplerState(&smp, &g_presentSampler);

        D3D11_BUFFER_DESC cb{};
        cb.Usage = D3D11_USAGE_DYNAMIC; cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER; cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        cb.ByteWidth = 512 * 16 + 2 * 16 + 8 * 16;
        g_dev->CreateBuffer(&cb, nullptr, &g_cbConst);
        cb.ByteWidth = (sizeof(SysConstants) + 15) & ~15u;
        g_dev->CreateBuffer(&cb, nullptr, &g_cbSys);

        if (!getenv("NCAA_OLDBUFFERS"))
        {
            g_indexRing.Make(16u << 20, D3D11_BIND_INDEX_BUFFER);
            D3D11_FEATURE_DATA_D3D11_OPTIONS opt{};
            if (SUCCEEDED(g_dev->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &opt, sizeof(opt))) && opt.ConstantBufferOffsetting &&
                opt.MapNoOverwriteOnDynamicConstantBuffer && g_constRing.Make(32u << 20, D3D11_BIND_CONSTANT_BUFFER) &&
                g_sysRing.Make(8u << 20, D3D11_BIND_CONSTANT_BUFFER))
                g_ctx->QueryInterface(__uuidof(ID3D11DeviceContext1), (void**)&g_ctx1);
            fprintf(stderr, "[render] draw data goes through %s\n", g_ctx1 ? "large buffers" : "renewed buffers (no Direct3D 11.1 offsets)");
        }

        // fallbacks
        uint32_t white = 0xFFFFFFFF;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = td.Height = 1; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init{ &white, 4, 4 };
        ID3D11Texture2D* wt;
        g_dev->CreateTexture2D(&td, &init, &wt);
        g_dev->CreateShaderResourceView(wt, nullptr, &g_white);
        {
            // a neutral 2x2x2 3D texture (each texel = its own coordinate) for 3D textures that cannot be decoded:
            // as a colour-grading table that leaves colours unchanged
            uint32_t cube[8];
            for (int i = 0; i < 8; i++) cube[i] = 0xFF000000u | ((i & 1) ? 0xFFu : 0) | ((i & 2) ? 0xFF00u : 0) | ((i & 4) ? 0xFF0000u : 0);
            D3D11_TEXTURE3D_DESC t3{}; t3.Width = t3.Height = t3.Depth = 2; t3.MipLevels = 1; t3.Format = DXGI_FORMAT_R8G8B8A8_UNORM; t3.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA i3{ cube, 8, 16 };
            ID3D11Texture3D* w3;
            g_dev->CreateTexture3D(&t3, &i3, &w3);
            g_dev->CreateShaderResourceView(w3, nullptr, &g_white3d);
            {
                uint32_t zero = 0;
                D3D11_TEXTURE3D_DESC b3 = t3; b3.Width = b3.Height = b3.Depth = 1;
                D3D11_SUBRESOURCE_DATA bi{ &zero, 4, 4 };
                ID3D11Texture3D* bt3 = nullptr;
                if (SUCCEEDED(g_dev->CreateTexture3D(&b3, &bi, &bt3))) g_dev->CreateShaderResourceView(bt3, nullptr, &g_black3d);
            }
            {
                D3D11_TEXTURE2D_DESC bc{}; bc.Width = bc.Height = 1; bc.MipLevels = 1; bc.ArraySize = 6; bc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                bc.SampleDesc.Count = 1; bc.BindFlags = D3D11_BIND_SHADER_RESOURCE; bc.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;
                uint32_t zero = 0; D3D11_SUBRESOURCE_DATA bd[6]; for (auto& d : bd) d = { &zero, 4, 4 };
                ID3D11Texture2D* bt = nullptr;
                if (SUCCEEDED(g_dev->CreateTexture2D(&bc, bd, &bt)))
                {
                    D3D11_SHADER_RESOURCE_VIEW_DESC vd{}; vd.Format = bc.Format; vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE; vd.TextureCube.MipLevels = 1;
                    g_dev->CreateShaderResourceView(bt, &vd, &g_blackCube); bt->Release();
                }
            }
        }
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = 256; bd.BindFlags = D3D11_BIND_SHADER_RESOURCE; bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        std::vector<uint8_t> zeros(256);
        D3D11_SUBRESOURCE_DATA bi{ zeros.data(), 0, 0 };
        ID3D11Buffer* eb;
        g_dev->CreateBuffer(&bd, &bi, &eb);
        D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format = DXGI_FORMAT_R32_TYPELESS; sv.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
        sv.BufferEx.NumElements = 64; sv.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
        g_dev->CreateShaderResourceView(eb, &sv, &g_emptyBuffer);

        fprintf(stderr, "[render] Direct3D 11 renderer ready (window %ux%u, picture drawn at %ux%u)\n", g_backW, g_backH, Scaled(1280, g_scale), Scaled(720, g_scale));
        g_ok = true;
        return true;
    }

    // ---------------------------------------------------------------- render targets

    ColorTarget* GetColor(uint32_t base, uint32_t pitch)
    {
        uint64_t key = base | uint64_t(pitch) << 32;
        auto it = g_colors.find(key);
        if (it != g_colors.end()) { it->second.msaa = Flag("nomsaatiles") ? 0 : (Reg(0x2000) >> 16) & 3; return &it->second; }
        ColorTarget t{ nullptr, nullptr, nullptr, pitch, ScaleOf(pitch) > 1.0f ? kPictureRows : kRtHeight };
        D3D11_TEXTURE2D_DESC td{};
        td.Width = Scaled(t.w, ScaleOf(pitch)); td.Height = Scaled(t.h, ScaleOf(pitch)); td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(g_dev->CreateTexture2D(&td, nullptr, &t.tex))) return nullptr;
        g_dev->CreateRenderTargetView(t.tex, nullptr, &t.rtv);
        g_dev->CreateShaderResourceView(t.tex, nullptr, &t.srv);
        float zero[4] = {};
        g_ctx->ClearRenderTargetView(t.rtv, zero);
        t.base = base; t.pitch = pitch; t.msaa = Flag("nomsaatiles") ? 0 : (Reg(0x2000) >> 16) & 3;
        return &(g_colors[key] = t);
    }

    DepthTarget* GetDepth(uint32_t base, uint32_t pitch)
    {
        uint64_t key = base | uint64_t(pitch) << 32;
        auto it = g_depths.find(key);
        if (it != g_depths.end()) { it->second.msaa = Flag("nomsaatiles") ? 0 : (Reg(0x2000) >> 16) & 3; return &it->second; }
        // 32-bit float depth covers both Xenos depth formats (D24S8 and the 20e4 float D24FS8); readable for depth resolves
        DepthTarget t{ nullptr, nullptr, pitch, ScaleOf(pitch) > 1.0f ? kPictureRows : kRtHeight, nullptr };
        D3D11_TEXTURE2D_DESC td{};
        td.Width = Scaled(t.w, ScaleOf(pitch)); td.Height = Scaled(t.h, ScaleOf(pitch)); td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_R32G8X24_TYPELESS;
        td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(g_dev->CreateTexture2D(&td, nullptr, &t.tex))) return nullptr;
        D3D11_DEPTH_STENCIL_VIEW_DESC dv{}; dv.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT; dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        g_dev->CreateDepthStencilView(t.tex, &dv, &t.dsv);
        D3D11_SHADER_RESOURCE_VIEW_DESC sv{}; sv.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sv.Texture2D.MipLevels = 1;
        g_dev->CreateShaderResourceView(t.tex, &sv, &t.srv);
        D3D11_SHADER_RESOURCE_VIEW_DESC ssv = sv; ssv.Format = DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
        g_dev->CreateShaderResourceView(t.tex, &ssv, &t.stencilSrv);
        g_ctx->ClearDepthStencilView(t.dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
        t.base = base; t.pitch = pitch; t.msaa = Flag("nomsaatiles") ? 0 : (Reg(0x2000) >> 16) & 3;
        return &(g_depths[key] = t);
    }

    // RB_DEPTH_CLEAR as a depth value: 24-bit unorm, or 20e4 float when RB_DEPTH_INFO selects D24FS8
    float DepthClearValue()
    {
        uint32_t d = Reg(0x231D) >> 8;
        if ((Reg(0x2002) >> 16) & 1)
        {
            uint32_t e = d >> 20, m = d & 0xFFFFF;
            return e ? std::ldexp(1.0f + m / 1048576.0f, int(e) - 15) : std::ldexp(m / 1048576.0f, -14);
        }
        return d / 16777215.0f;
    }

    uint32_t ColorInfoReg(uint32_t i) { return i == 0 ? 0x2001 : 0x2002 + i; }

    // ---------------------------------------------------------------- resolves

    FILE* g_trace = nullptr;      // per-draw trace of the frame after a dump request
    bool g_traceBig = false, g_traceKeep = false; // "tracebig": trace every frame, keep those that resolve a >=1024x1024 target
    bool g_traceRing = false; // "tracering": light trace (no stats/probes) of every frame, the last 400 kept on disk;
                              // a resolve to a 1024x2048 target saves them (the field paint is built over several frames)
    bool g_traceRingDone = false, g_traceRingKeep = false;
    std::string g_traceDir;       // where that trace (and the images of each resolve in it) go
    uint32_t g_traceDraw = 0;
    // flags.txt "memdump:XXXXXXXX:N" (hex physical address, decimal bytes) saves that guest memory to ncaa14_data/memdump_XXXXXXXX.bin once
    void MemDumpCheck()
    {
        {
            // "watch:XXXXXXXX:N" (hex physical address, decimal bytes): log the code that writes there; removing it stops
            static std::string active;
            size_t w = g_flags.find("watch:");
            std::string spec = w == std::string::npos ? std::string() : g_flags.substr(w, g_flags.find_first_of(" \r\n", w) - w);
            if (spec != active)
            {
                active = spec;
                if (spec.empty()) host::WatchWrites(0, 0);
                else
                {
                    uint32_t a = uint32_t(strtoul(spec.c_str() + 6, nullptr, 16));
                    size_t c = spec.find(':', 6);
                    uint32_t n = c != std::string::npos ? uint32_t(strtoul(spec.c_str() + c + 1, nullptr, 10)) : 4096;
                    host::WatchWrites(a, n);
                }
            }
        }
        {
            // "memload:XXXXXXXX:NAME" (hex physical address): copy ncaa14_data\NAME into guest memory there, once
            static std::string loaded;
            size_t q = g_flags.find("memload:");
            std::string spec = q == std::string::npos ? std::string() : g_flags.substr(q, g_flags.find_first_of(" \r\n", q) - q);
            if (!spec.empty() && spec != loaded)
            {
                loaded = spec;
                uint32_t addr = uint32_t(strtoul(spec.c_str() + 8, nullptr, 16)) & 0x1FFFFFFF;
                size_t c = spec.find(':', 8);
                std::string name = c == std::string::npos ? std::string() : spec.substr(c + 1);
                std::filesystem::path path = std::filesystem::path(host::DataRoot()) / name;
                if (FILE* f = fopen(path.string().c_str(), "rb"))
                {
                    std::vector<uint8_t> buf(1 << 24);
                    size_t n = fread(buf.data(), 1, buf.size(), f); fclose(f);
                    n = std::min<size_t>(n, 0x20000000u - addr);
                    memcpy(host::Ptr(PhysToVirt(addr)), buf.data(), n);
                    fprintf(stderr, "[memload] %s -> %08X (%zu bytes)\n", name.c_str(), addr, n);
                }
                else fprintf(stderr, "[memload] can't open %s\n", name.c_str());
            }
        }
        size_t p = g_flags.find("memdump:");
        if (p == std::string::npos) return;
        static std::string done;
        std::string spec = g_flags.substr(p, g_flags.find_first_of(" \r\n", p) - p);
        if (spec == done) return;
        done = spec;
        uint32_t addr = uint32_t(strtoul(spec.c_str() + 8, nullptr, 16)) & 0x1FFFFFFF;
        size_t c = spec.find(':', 8);
        uint32_t len = c != std::string::npos ? uint32_t(strtoul(spec.c_str() + c + 1, nullptr, 10)) : 4096;
        len = std::min(len, 0x20000000u - addr);
        char nm[64]; snprintf(nm, sizeof(nm), "memdump_%08X.bin", addr);
        std::filesystem::path path = std::filesystem::path(host::DataRoot()) / nm;
        if (FILE* f = fopen(path.string().c_str(), "wb")) { fwrite(host::Ptr(PhysToVirt(addr)), 1, len, f); fclose(f); }
        fprintf(stderr, "[memdump] %08X %u bytes -> %s\n", addr, len, nm);
    }

    void DumpTexture(ID3D11Texture2D* tex, const std::string& path, uint32_t face = 0);

    uint32_t AliasKind(uint32_t colorFormat)
    {
        switch (colorFormat)
        {
        case 0: case 1: return 0;      // 8_8_8_8 (and gamma)
        case 2: case 10: return 1;     // 2_10_10_10
        case 3: case 12: return 2;     // 2_10_10_10_FLOAT (7e3)
        default: return 5;             // 16-bit/32-bit float formats: copy values
        }
    }

    // rows of a surface a draw or resolve touches: the scissor, or (unbounded scissor) a 16:9 surface of that pitch
    uint32_t UsedRows(uint32_t pitch, uint32_t scissorBottom)
    {
        uint32_t rows = scissorBottom < 0x2000 ? scissorBottom : pitch * 9 / 16;
        return std::min(std::max(rows, 1u), kRtHeight);
    }

    // EDRAM tile ownership: which surface last wrote each 80x16-sample tile (10 MB = 2048 tiles of 5 KB)
    constexpr uint32_t kEdramTiles = 2048;
    struct TileOwner { ColorTarget* c = nullptr; DepthTarget* d = nullptr; };
    TileOwner g_tiles[kEdramTiles];

    // An EDRAM tile is 80x16 samples. With 2x MSAA a pixel is two samples stacked vertically (80x8 pixels per tile),
    // with 4x two by two (40x8 pixels), as in Xenia's render target cache. The game clears big colour surfaces through
    // 4x MSAA depth-only passes at half the pitch, so this has to match for those tiles to line up.
    uint32_t TileW(uint32_t msaa) { return msaa >= 2 ? 40u : 80u; }
    uint32_t TileH(uint32_t msaa) { return msaa >= 1 ? 8u : 16u; }
    uint32_t SurfaceTiles(uint32_t pitch, uint32_t rows, uint32_t msaa = 0) { return ((pitch + TileW(msaa) - 1) / TileW(msaa)) * ((rows + TileH(msaa) - 1) / TileH(msaa)); }

    void MarkTiles(ColorTarget* c, DepthTarget* d, uint32_t rows)
    {
        uint32_t base = c ? c->base : d->base, pitch = c ? c->pitch : d->pitch, msaa = c ? c->msaa : d->msaa;
        uint32_t end = std::min(kEdramTiles, base + SurfaceTiles(pitch, rows, msaa));
        TileCheck& t = c ? c->tiles : d->tiles;
        if (t.markGen == g_tileGen && end <= t.markEnd) return;
        bool changed = false;
        for (uint32_t i = base; i < end; i++)
            if (g_tiles[i].c != c || g_tiles[i].d != d) { g_tiles[i] = { c, d }; changed = true; }
        if (changed) g_tileGen++;
        t.markGen = t.syncGen = g_tileGen; t.markEnd = t.syncEnd = end;
    }

    // Bring an EDRAM surface up to date with the tiles other surfaces (other pitch, format, or colour vs depth)
    // wrote last, as the hardware would show them, then take ownership of those tiles.
    void SyncAliases(ColorTarget* c, DepthTarget* d, uint32_t rowsNeeded, uint32_t dstKind)
    {
        if (Flag("noalias")) return;
        uint32_t base = c ? c->base : d->base, pitch = c ? c->pitch : d->pitch, msaa = c ? c->msaa : d->msaa;
        uint32_t tilesPerRow = (pitch + TileW(msaa) - 1) / TileW(msaa);
        uint32_t end = std::min(kEdramTiles, base + SurfaceTiles(pitch, rowsNeeded, msaa));
        TileCheck& t = c ? c->tiles : d->tiles;
        if (t.syncGen == g_tileGen && end <= t.syncEnd) return;
        bool started = false, changed = false;
        uint32_t i = base;
        while (i < end)
        {
            TileOwner o = g_tiles[i];
            if ((!o.c && !o.d) || (o.c == c && o.d == d)) { i++; continue; }
            uint32_t runEnd = i + 1;
            while (runEnd < end && g_tiles[runEnd].c == o.c && g_tiles[runEnd].d == o.d) runEnd++;
            ID3D11ShaderResourceView* srv = o.c ? o.c->srv : o.d->srv;
            uint32_t sbase = o.c ? o.c->base : o.d->base, spitch = o.c ? o.c->pitch : o.d->pitch, smsaa = o.c ? o.c->msaa : o.d->msaa;
            uint32_t skind = o.c ? AliasKind(o.c->format) : 3u;
            // per-direction switches, to find which kind of copy goes wrong: colour->depth, depth->colour,
            // colour->colour, depth->depth
            bool allowed = !((o.c && d && (Flag("noaliascd") || (Flag("noaliascdscene") && pitch >= 1280))) || (o.d && c && Flag("noaliasdc")) ||
                             (o.c && c && Flag("noaliascc")) || (o.d && d && Flag("noaliasdd")));
            if (srv && i >= sbase && allowed)
            {
                if (!started)
                {
                    started = true;
                    g_ctx->ClearState();
                    const float ds = ScaleOf(pitch);
                    D3D11_VIEWPORT vp{ 0, 0, float(pitch) * ds, float(std::min(kRtHeight, (end - base + tilesPerRow - 1) / tilesPerRow * TileH(msaa))) * ds, 0, 1 };
                    g_ctx->RSSetViewports(1, &vp);
                    g_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                    g_ctx->VSSetShader(g_presentVs, nullptr, 0);
                    if (c) { g_ctx->OMSetRenderTargets(1, &c->rtv, nullptr); g_ctx->PSSetShader(g_aliasPs, nullptr, 0); }
                    else { g_ctx->OMSetRenderTargets(0, nullptr, d->dsv); g_ctx->OMSetDepthStencilState(g_depthAlways, 0); g_ctx->PSSetShader(g_aliasDepthPs, nullptr, 0); }
                }
                if (g_trace) fprintf(g_trace, "   ALIAS %s(base %03X pitch %u) tiles %03X-%03X <- %s(base %03X pitch %u kind %u)\n", c ? "color" : "depth", base, pitch, i, runEnd,
                                     o.c ? "color" : "depth", sbase, spitch, skind);
                D3D11_MAPPED_SUBRESOURCE m;
                if (SUCCEEDED(MapDiscard(g_aliasCb, m)))
                {
                    uint32_t* a = (uint32_t*)m.pData;
                    a[0] = base; a[1] = tilesPerRow; a[2] = sbase; a[3] = (spitch + TileW(smsaa) - 1) / TileW(smsaa);
                    a[4] = i; a[5] = skind; a[6] = c ? dstKind : 3u; a[7] = runEnd;
                    a[8] = TileW(msaa); a[9] = TileH(msaa); a[10] = TileW(smsaa); a[11] = TileH(smsaa);
                    const float sizes[4] = { ScaleOf(pitch), ScaleOf(spitch), 0, 0 }; memcpy(&a[12], sizes, 16);
                    g_ctx->Unmap(g_aliasCb, 0);
                }
                g_ctx->PSSetConstantBuffers(0, 1, &g_aliasCb);
                ID3D11ShaderResourceView* srvs[2] = { srv, o.d ? o.d->stencilSrv : nullptr };
                g_ctx->PSSetShaderResources(0, 2, srvs);
                g_ctx->Draw(3, 0);
                ID3D11ShaderResourceView* none[2] = {};
                g_ctx->PSSetShaderResources(0, 2, none);
            }
            for (uint32_t k = i; k < runEnd; k++) g_tiles[k] = { c, d };
            changed = true;
            i = runEnd;
        }
        if (changed) g_tileGen++;
        t.syncGen = g_tileGen; t.syncEnd = end;
        if (started) g_ctx->ClearState();
    }

    float Half(uint16_t hv);
    uint16_t ToHalf(float f)
    {
        uint32_t x; memcpy(&x, &f, 4);
        uint32_t sign = (x >> 16) & 0x8000; int e = int((x >> 23) & 0xFF) - 127 + 15; uint32_t m = x & 0x7FFFFF;
        if (((x >> 23) & 0xFF) == 0xFF) return uint16_t(sign | 0x7C00 | (m ? 0x200 : 0));
        if (e >= 31) return uint16_t(sign | 0x7C00);
        if (e <= 0) { if (e < -10) return uint16_t(sign); m |= 0x800000; return uint16_t(sign | ((m >> (14 - e)) + ((m >> (13 - e)) & 1))); }
        return uint16_t(sign | (e << 10) | ((m >> 13) + ((m >> 12) & 1)));
    }
    // memory export records -> guest memory. eA as in Xenia's xe_gpu_memexport_stream_t: x = 01 | base address >> 2,
    // y = 2^23 + element index, z = 2^23-exponent float holding endianness (0-2), ColorFormat (8-13), signed (16),
    // red/blue swap (17), w = 2^23 + element count. eM0-eM4 are elements index+0..4.
    void ApplyExports(uint64_t vsHash, uint64_t psHash)
    {
        if (!g_expStage) return;
        render::Cost cost(render::CostExport);
        D3D11_BOX box{ 0, 0, 0, 64, 1, 1 };
        g_ctx->CopySubresourceRegion(g_expStageSmall, 0, 0, 0, 0, g_expBuf, 0, &box);
        D3D11_MAPPED_SUBRESOURCE m;
        uint32_t n = 0;
        if (SUCCEEDED(g_ctx->Map(g_expStageSmall, 0, D3D11_MAP_READ, 0, &m))) { n = *(const uint32_t*)m.pData; g_ctx->Unmap(g_expStageSmall, 0); }
        static uint64_t total = 0, logged = 0;
        if (!n) { if (logged < 20) { logged++; fprintf(stderr, "[memexport] draw vs=%016llX ps=%016llX: no exports\n", (unsigned long long)vsHash, (unsigned long long)psHash); } return; }
        uint32_t cnt = std::min(n, 262000u);
        D3D11_BOX box2{ 64, 0, 0, 64 + cnt * 48, 1, 1 };
        g_ctx->CopySubresourceRegion(g_expStage, 0, 64, 0, 0, g_expBuf, 0, &box2);
        if (FAILED(g_ctx->Map(g_expStage, 0, D3D11_MAP_READ, 0, &m))) return;
        const uint8_t* recs = (const uint8_t*)m.pData + 64;
        uint32_t written = 0, invalid = 0, unknownFmt = 0;
        uint32_t firstBase = 0, firstFmt = 0, firstEndian = 0, minIdx = ~0u, maxIdx = 0, size0 = 0;
        for (uint32_t i = 0; i < cnt; i++)
        {
            const uint32_t* r = (const uint32_t*)(recs + i * 48);
            uint32_t ea[4] = { r[0], r[1], r[2], r[3] }, k = r[8];
            float v[4]; memcpy(v, r + 4, 16);
            if (logged < 60 && i < 3)
            {
                logged++;
                fprintf(stderr, "[memexport]   rec %u eA=%08X %08X %08X %08X eM%u=%08X %08X %08X %08X (%g %g %g %g)\n", i, ea[0], ea[1], ea[2], ea[3], k, r[4], r[5], r[6], r[7], v[0], v[1], v[2], v[3]);
            }
            if ((ea[0] >> 30) != 1 || (ea[1] >> 23) != 0x96 || (ea[2] >> 23) != 0x96) { invalid++; continue; }
            uint32_t base = (ea[0] & 0x3FFFFFFF) * 4, index = ea[1] & 0x7FFFFF, endian = ea[2] & 7, fmt = (ea[2] >> 8) & 0x3F;
            bool sgn = (ea[2] >> 16) & 1, swap = (ea[2] >> 17) & 1;
            uint32_t countLimit = (ea[3] >> 23) == 0x96 ? ea[3] & 0x7FFFFF : 0;
            uint32_t elem = index + k;
            if (countLimit && elem >= countLimit) continue;
            uint8_t b[16] = {}; uint32_t size = 0;
            auto unorm = [](float f, float mx) { return uint32_t(std::clamp(f, 0.0f, 1.0f) * mx + 0.5f); };
            auto snorm = [](float f, float mx) { return uint32_t(int32_t(std::lround(std::clamp(f, -1.0f, 1.0f) * mx))); };
            float c[4] = { v[0], v[1], v[2], v[3] };
            if (swap) std::swap(c[0], c[2]);
            switch (fmt)
            {
            case 0: case 1: { size = 4; for (int q = 0; q < 4; q++) b[q] = uint8_t(sgn ? snorm(c[q], 127) : unorm(c[q], 255)); break; }
            case 2: case 10:
            {
                size = 4;
                uint32_t w = sgn ? ((snorm(c[0], 511) & 1023) | (snorm(c[1], 511) & 1023) << 10 | (snorm(c[2], 511) & 1023) << 20 | (snorm(c[3], 1) & 3) << 30)
                                 : (unorm(c[0], 1023) | unorm(c[1], 1023) << 10 | unorm(c[2], 1023) << 20 | unorm(c[3], 3) << 30);
                memcpy(b, &w, 4); break;
            }
            case 4: case 5:
            {
                size = fmt == 4 ? 4 : 8;
                for (uint32_t q = 0; q < size / 2; q++) { uint16_t h = uint16_t(sgn ? snorm(c[q], 32767) : unorm(c[q], 65535)); memcpy(b + q * 2, &h, 2); }
                break;
            }
            case 6: case 7:
            {
                size = fmt == 6 ? 4 : 8;
                for (uint32_t q = 0; q < size / 2; q++) { uint16_t h = ToHalf(c[q]); memcpy(b + q * 2, &h, 2); }
                break;
            }
            case 14: size = 4; memcpy(b, &v[0], 4); break;   // raw bits (games export integers this way)
            case 15: size = 8; memcpy(b, v, 8); break;
            case 0x23: case 0x26: case 0x24: size = 16; memcpy(b, v, 16); break; // 32_32_32_32 variants: raw
            default: unknownFmt++; continue;
            }
            // Endian128: 1 8in16, 2 8in32, 3 16in32, 4 8in64, 5 8in128
            if (endian == 1) for (uint32_t q = 0; q + 1 < size; q += 2) std::swap(b[q], b[q + 1]);
            else if (endian == 2) for (uint32_t q = 0; q + 3 < size; q += 4) { std::swap(b[q], b[q + 3]); std::swap(b[q + 1], b[q + 2]); }
            else if (endian == 3) for (uint32_t q = 0; q + 3 < size; q += 4) { std::swap(b[q], b[q + 2]); std::swap(b[q + 1], b[q + 3]); }
            else if (endian == 4) for (uint32_t q = 0; q + 7 < size; q += 8) std::reverse(b + q, b + q + 8);
            else if (endian == 5 && size == 16) std::reverse(b, b + 16);
            uint64_t addr = uint64_t(base) + uint64_t(elem) * size;
            if (addr + size > 0x20000000u) continue;
            memcpy(host::Ptr(PhysToVirt(uint32_t(addr))), b, size);
            if (!written) { firstBase = base; firstFmt = fmt; firstEndian = endian; size0 = size; }
            minIdx = std::min(minIdx, elem); maxIdx = std::max(maxIdx, elem);
            written++;
        }
        g_ctx->Unmap(g_expStage, 0);
        total += written;
        if (logged < 400)
        {
            logged++;
            fprintf(stderr, "[memexport] draw vs=%016llX ps=%016llX: %u records%s, %u written (base %08X fmt %u endian %u, %u-byte elements %u-%u), %u invalid eA, %u unknown format; %llu total\n",
                (unsigned long long)vsHash, (unsigned long long)psHash, n, n > cnt ? " (truncated)" : "", written, firstBase, firstFmt, firstEndian, size0,
                written ? minIdx : 0, maxIdx, invalid, unknownFmt, (unsigned long long)total);
        }
    }
    // RB_COLOR_CLEAR holds the clear value as the render target's EDRAM pixel bits (red in the low bits), not D3D ARGB
    void ClearColor(uint32_t v, uint32_t fmt, float out[4])
    {
        auto f7e3 = [](uint32_t c) { uint32_t e = c >> 7, m = c & 127; return e ? std::ldexp(1.0f + m / 128.0f, int(e) - 3) : std::ldexp(m / 128.0f, -2); };
        switch (Flag("oldclear") ? 99u : fmt)
        {
        case 0: case 1:
            for (int i = 0; i < 4; i++) out[i] = ((v >> (8 * i)) & 255) / 255.0f;
            break;
        case 2: case 10:
            for (int i = 0; i < 3; i++) out[i] = ((v >> (10 * i)) & 1023) / 1023.0f;
            out[3] = (v >> 30) / 3.0f;
            break;
        case 3: case 12:
            for (int i = 0; i < 3; i++) out[i] = f7e3((v >> (10 * i)) & 1023);
            out[3] = (v >> 30) / 3.0f;
            break;
        case 6: out[0] = Half(uint16_t(v)); out[1] = Half(uint16_t(v >> 16)); out[2] = 0; out[3] = 1; break;
        default:
            out[0] = ((v >> 16) & 255) / 255.0f; out[1] = ((v >> 8) & 255) / 255.0f; out[2] = (v & 255) / 255.0f; out[3] = (v >> 24) / 255.0f;
            break;
        }
    }

    // Resolves the CPU reads back: copied to a staging texture at the resolve, written to guest memory before the next
    // thing that could tell the CPU the GPU got this far (render::FinishReadbacks is called for every fence, interrupt
    // and register write-back) or before a texture is decoded from that memory. Waiting at the resolve itself stalled
    // this thread until the GPU had caught up.
    struct Readback { ID3D11Texture2D* st; uint32_t dest, destW, destH, x, y, w, h, endian; bool swapRB; uint32_t tw, th, fmt; };
    std::vector<Readback> g_readbacks;
    std::map<std::array<uint32_t, 3>, std::vector<ID3D11Texture2D*>> g_stagingSpare; // width, height, format
    void FinishReadbacksNow()
    {
        render::Cost cost(render::CostReadback);
        for (auto& b : g_readbacks)
        {
            D3D11_MAPPED_SUBRESOURCE mm;
            HRESULT hr; { render::Cost wait(render::CostReadWait); hr = g_ctx->Map(b.st, 0, D3D11_MAP_READ, 0, &mm); }
            if (SUCCEEDED(hr))
            {
                const uint32_t pitchAligned = (b.destW + 31) & ~31u;
                uint8_t* dst = host::Ptr(PhysToVirt(b.dest));
                // half float -> 8 bits by table; 4 pixels next to each other (x & ~3) are next to each other when tiled
                static const std::vector<uint8_t> to8 = [] {
                    std::vector<uint8_t> t(65536);
                    for (uint32_t v = 0; v < 65536; v++) { float f = Half(uint16_t(v)); t[v] = std::isnan(f) ? 0 : uint8_t(std::clamp(f, 0.0f, 1.0f) * 255.0f + 0.5f); }
                    return t;
                }();
                const uint8_t* lut = to8.data();
                auto row8 = [&](uint32_t i) {
                    const uint32_t y = b.y + i;
                    const uint16_t* row = (const uint16_t*)((const uint8_t*)mm.pData + size_t(y) * mm.RowPitch);
                    for (uint32_t x = b.x; x < b.x + b.w;)
                    {
                        const uint32_t n = std::min(4 - (x & 3), b.x + b.w - x);
                        const uint64_t off = uint64_t(b.dest) + uint64_t(xenos::TiledIndex2D(x, y, pitchAligned, 4)) * 4;
                        if (off + n * 4 <= 0x20000000u)
                        {
                            uint32_t px[4];
                            for (uint32_t k = 0; k < n; k++)
                            {
                                const uint16_t* q = row + size_t(x + k) * 4;
                                uint32_t v = lut[q[b.swapRB ? 2 : 0]] | uint32_t(lut[q[1]]) << 8 | uint32_t(lut[q[b.swapRB ? 0 : 2]]) << 16 | uint32_t(lut[q[3]]) << 24;
                                if (b.endian == 1) v = (v & 0x00FF00FF) << 8 | ((v >> 8) & 0x00FF00FF);
                                else if (b.endian == 2) v = __builtin_bswap32(v);
                                else if (b.endian == 3) v = v << 16 | v >> 16;
                                px[k] = v;
                            }
                            memcpy(dst + (off - b.dest), px, n * 4);
                        }
                        x += n;
                    }
                };
                if (uint64_t(b.w) * b.h >= 16384) xenos::ParallelRows(b.h, row8);
                else for (uint32_t i = 0; i < b.h; i++) row8(i);
                g_ctx->Unmap(b.st, 0);
            }
            auto& spare = g_stagingSpare[{ b.tw, b.th, b.fmt }];
            if (spare.size() < 4) spare.push_back(b.st); else b.st->Release();
        }
        for (auto& b : g_readbacks)
            if (auto it = g_resolved.find(b.dest); it != g_resolved.end() && it->second.readback)
            {
                Resolved& r = it->second;
                r.memSig = MemSignature(b.dest & 0x1FFFFFFF, r.w * r.h * 4, r.fullSig);
                r.memChecked = 0;
                r.readback = false;
            }
        g_readbacks.clear();
    }

    HRESULT MapDiscard(ID3D11Buffer* b, D3D11_MAPPED_SUBRESOURCE& m)
    {
        render::Cost cost(render::CostMap);
        return g_ctx->Map(b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m);
    }

    // NCAA_GPUTIME=1: how long the graphics card takes for the draws leading up to each resolve, logged every 300 frames
    struct GpuTimer
    {
        struct Mark { ID3D11Query* q; std::string name; };
        struct Frame { ID3D11Query* disjoint = nullptr; std::vector<Mark> marks; size_t used = 0; bool open = false; };
        Frame frames[8]; uint32_t at = 0, counted = 0;
        std::map<std::string, double> total;
        const bool on = getenv("NCAA_GPUTIME") != nullptr;
        ID3D11Query* Make(D3D11_QUERY kind) { D3D11_QUERY_DESC d{ kind, 0 }; ID3D11Query* q = nullptr; g_dev->CreateQuery(&d, &q); return q; }
        void Note(const std::string& name)
        {
            if (!on) return;
            Frame& f = frames[at];
            if (!f.open) return;
            if (f.used == f.marks.size()) f.marks.push_back({ Make(D3D11_QUERY_TIMESTAMP), {} });
            f.marks[f.used].name = name; g_ctx->End(f.marks[f.used++].q);
        }
        void NextFrame()
        {
            if (!on) return;
            Note("rest of the frame, show");
            if (frames[at].open) g_ctx->End(frames[at].disjoint);
            at = (at + 1) % 8;
            Frame& f = frames[at];
            if (f.open) // eight frames old: ready, or not worth waiting for
            {
                D3D11_QUERY_DATA_TIMESTAMP_DISJOINT d{}; uint64_t last = 0; bool ok = g_ctx->GetData(f.disjoint, &d, sizeof(d), 0) == S_OK && !d.Disjoint;
                for (size_t i = 0; ok && i < f.used; i++)
                {
                    uint64_t t = 0;
                    if (g_ctx->GetData(f.marks[i].q, &t, 8, 0) != S_OK) break;
                    if (i) total[f.marks[i].name] += double(t - last) * 1000.0 / double(d.Frequency);
                    last = t;
                }
                if (ok && ++counted == 300)
                {
                    double all = 0; for (auto& [n, v] : total) all += v;
                    fprintf(stderr, "[gputime] %.2f ms per frame at %gx:", all / 300, g_scale);
                    std::vector<std::pair<double, std::string>> v; for (auto& [n, t] : total) v.push_back({ t, n });
                    std::sort(v.rbegin(), v.rend());
                    for (size_t i = 0; i < v.size() && i < 14; i++) fprintf(stderr, " | %.2f %s", v[i].first / 300, v[i].second.c_str());
                    fprintf(stderr, "\n"); total.clear(); counted = 0;
                }
            }
            if (!f.disjoint) f.disjoint = Make(D3D11_QUERY_TIMESTAMP_DISJOINT);
            f.used = 0; f.open = true; g_ctx->Begin(f.disjoint); Note("start");
        }
    } g_gpuTimer;

    // whole-picture copies change size several times a frame (one address holds both 1280x720 and 640x360 images): keep
    // the large ones for reuse instead of allocating them again
    std::vector<Resolved> g_spareResolved;
    void ReleaseResolved(Resolved& r, bool keep)
    {
        if (r.packedSrv) r.packedSrv->Release();
        if (r.packedRtv) r.packedRtv->Release();
        if (r.packed) r.packed->Release();
        r.packedSrv = nullptr; r.packedRtv = nullptr; r.packed = nullptr;
        for (auto& p : r.parts) { p.srv->Release(); p.tex->Release(); }
        r.parts.clear();
        if (keep && r.tex && r.scale > 1.0f && r.scale == g_scale && g_spareResolved.size() < 4) { g_spareResolved.push_back(r); return; }
        if (r.srv) r.srv->Release();
        if (r.rtv) r.rtv->Release();
        if (r.tex) r.tex->Release();
    }

    void SetScale(float scale)
    {
        if (scale == g_scale) return;
        g_ctx->ClearState();
        for (auto it = g_colors.begin(); it != g_colors.end();)
            if (it->second.pitch == 1280)
            {
                for (auto& t : g_tiles) if (t.c == &it->second) t = {};
                if (g_mainRt == &it->second) g_mainRt = nullptr;
                it->second.srv->Release(); it->second.rtv->Release(); it->second.tex->Release();
                it = g_colors.erase(it);
            }
            else ++it;
        for (auto it = g_depths.begin(); it != g_depths.end();)
            if (it->second.pitch == 1280)
            {
                for (auto& t : g_tiles) if (t.d == &it->second) t = {};
                it->second.srv->Release(); it->second.stencilSrv->Release(); it->second.dsv->Release(); it->second.tex->Release();
                it = g_depths.erase(it);
            }
            else ++it;
        g_tileGen++;
        for (auto it = g_resolved.begin(); it != g_resolved.end();)
            if (it->second.scale != 1.0f) { ReleaseResolved(it->second, false); it = g_resolved.erase(it); }
            else ++it;
        for (auto& r : g_spareResolved) ReleaseResolved(r, false);
        g_spareResolved.clear();
        g_scale = scale;
        fprintf(stderr, "[render] picture drawn at %ux%u\n", Scaled(1280, g_scale), Scaled(720, g_scale));
    }

    // Once per frame, with the time Present waited for the card. Behind for a second (frames too long, and the wait shows that
    // it is the card, not us): one step down. A step up is tried after a while without waiting; each time that turns out to
    // be too much, the next try comes later.
    void AdaptScale(double presentMs)
    {
        if (kFirstAaStep == 0 || !g_antiAlias) return;
        using clock = std::chrono::steady_clock;
        static clock::time_point start = clock::now(), last = start, changed = start;
        static double waited = 0; static int frames = 0; static double patience = 30; static bool raised = false;
        const auto now = clock::now();
        const double frame = std::chrono::duration<double>(now - last).count(), since = std::chrono::duration<double>(now - changed).count();
        last = now;
        if (frame > 0.05) { start = now; waited = 0; frames = 0; return; }      // loading
        waited += presentMs; frames++;
        const double s = std::chrono::duration<double>(now - start).count();
        if (s < 1) return;
        const double fps = frames / s, wait = waited / frames;
        start = now; waited = 0; frames = 0;
        if (fps < g_goodHz * 0.95 && wait > 1.0 && g_aaStep + 1 < int(std::size(kAaSteps)))
        {
            if (raised && since < 20) patience = std::min(patience * 2, 480.0);
            g_aaStep++; raised = false; changed = now;
        }
        else if (fps > g_goodHz * 0.97 && wait < 0.5 && since > patience && g_aaStep > kFirstAaStep) { g_aaStep--; raised = true; changed = now; }
        else return;
        fprintf(stderr, "[render] %.0f fps, %.1f ms waiting for the card: anti-aliasing at %gx\n", fps, wait, kAaSteps[g_aaStep]);
    }

    // flags.txt "pair" (test pictures): every draw and copy is done twice, into two sets of surfaces, with and without
    // anti-aliasing. A shot.txt request then saves NAME_1.png (as set) and NAME_2.png (the other way) of the same frame.
    struct Surfaces
    {
        std::map<uint64_t, ColorTarget> colors; std::map<uint64_t, DepthTarget> depths; std::map<uint32_t, Resolved> resolved;
        std::vector<Resolved> spare; std::vector<TileOwner> tiles = std::vector<TileOwner>(kEdramTiles);
        ColorTarget* mainRt = nullptr; float scale = 1.0f; uint64_t tileGen = 1;
    } g_other;
    bool g_pair = false, g_secondOfPair = false;
    void SwapSurfaces()
    {
        std::swap(g_colors, g_other.colors); std::swap(g_depths, g_other.depths); std::swap(g_resolved, g_other.resolved);
        std::swap(g_spareResolved, g_other.spare); std::swap(g_mainRt, g_other.mainRt); std::swap(g_scale, g_other.scale);
        std::swap(g_tileGen, g_other.tileGen); std::swap_ranges(g_tiles, g_tiles + kEdramTiles, g_other.tiles.begin());
    }
    void SetPair(bool on)
    {
        if (on == g_pair) return;
        g_pair = on;
        if (on)
        {
            g_other.scale = Flag("volpair") || Flag("refpair") ? g_scale : WantedScale(!g_antiAlias); // ("pair volpair": with and without volumetric light instead)
            for (auto& [address, r] : g_resolved) // the pictures made while loading are only made once: share them
                if (r.scale == 1.0f && r.tex && r.frame + 2 < g_frame)
                {
                    Resolved c = r; c.packed = nullptr; c.packedSrv = nullptr; c.packedRtv = nullptr; c.parts.clear();
                    c.tex->AddRef(); c.srv->AddRef(); c.rtv->AddRef();
                    g_other.resolved[address] = c;
                }
            return;
        }
        for (auto& [k, c] : g_other.colors) { c.srv->Release(); c.rtv->Release(); c.tex->Release(); }
        for (auto& [k, d] : g_other.depths) { d.srv->Release(); d.stencilSrv->Release(); d.dsv->Release(); d.tex->Release(); }
        for (auto& [k, r] : g_other.resolved) ReleaseResolved(r, false);
        for (auto& r : g_other.spare) ReleaseResolved(r, false);
        g_other = Surfaces{};
    }

    void Resolve()
    {
        uint32_t copyControl = Reg(0x2318);
        uint32_t source = copyControl & 7, command = (copyControl >> 20) & 3;
        uint32_t pitch = Reg(0x2000) & 0x3FFF;
        if (!pitch) return;
        uint32_t tl = Reg(0x2081), br = Reg(0x2082);
        uint32_t x0 = tl & 0x7FFF, y0 = (tl >> 16) & 0x7FFF, x1 = br & 0x7FFF, y1 = (br >> 16) & 0x7FFF;
        // The copy is a draw of a rectangle: its vertices (fetch constant 0, three float2) are in destination
        // coordinates, and the window offset (when enabled) maps them to the EDRAM. Games resolve surfaces taller than
        // the EDRAM in pieces this way (rendering each piece with a different window offset).
        int dx0 = 0, dy0 = 0;
        if (Flag("newrect")) // opt-in until verified in game
        {
            uint32_t v0 = Reg(0x4800), v1 = Reg(0x4801);
            uint32_t va = v0 & 0x1FFFFFFC;
            if ((v0 & 3) == 3 && va && va + 24 <= 0x20000000u)
            {
                float vx[3], vy[3];
                for (int i = 0; i < 3; i++)
                {
                    uint32_t a = PhysToVirt(va) + i * 8, bx, by;
                    if ((v1 & 3) == 2) { bx = host::Load32(a); by = host::Load32(a + 4); }
                    else { memcpy(&bx, host::Ptr(a), 4); memcpy(&by, host::Ptr(a + 4), 4); }
                    memcpy(&vx[i], &bx, 4); memcpy(&vy[i], &by, 4);
                }
                float fx0 = std::min({ vx[0], vx[1], vx[2] }), fx1 = std::max({ vx[0], vx[1], vx[2] });
                float fy0 = std::min({ vy[0], vy[1], vy[2] }), fy1 = std::max({ vy[0], vy[1], vy[2] });
                if (fx0 >= 0 && fy0 >= 0 && fx1 > fx0 && fy1 > fy0 && fx1 <= 8192 && fy1 <= 8192)
                {
                    int rx0 = int(fx0 + 0.5f), ry0 = int(fy0 + 0.5f), rx1 = int(fx1 + 0.5f), ry1 = int(fy1 + 0.5f);
                    int ox = 0, oy = 0;
                    if ((Reg(0x2205) >> 16) & 1)
                    {
                        uint32_t wo = Reg(0x2080);
                        ox = int32_t(wo << 17) >> 17; oy = int32_t((wo >> 16) << 17) >> 17;
                    }
                    int sx0 = rx0 + ox, sy0 = ry0 + oy, sx1 = rx1 + ox, sy1 = ry1 + oy;
                    // keep inside the EDRAM surface, moving the destination along with the source
                    if (sx0 < 0) { rx0 -= sx0; sx0 = 0; }
                    if (sy0 < 0) { ry0 -= sy0; sy0 = 0; }
                    sx1 = std::min(sx1, int(pitch)); sy1 = std::min(sy1, int(kRtHeight));
                    if (sx1 > sx0 && sy1 > sy0)
                    {
                        x0 = uint32_t(sx0); y0 = uint32_t(sy0); x1 = uint32_t(sx1); y1 = uint32_t(sy1);
                        dx0 = rx0; dy0 = ry0;
                    }
                }
            }
        }
        x1 = std::min(x1, pitch); y1 = std::min(y1, kRtHeight);
        if (g_gpuTimer.on)
        {
            char n[80]; snprintf(n, sizeof(n), "%s %ux%u fmt%u", source == 4 ? "depth" : "draws", x1, y1, (Reg(ColorInfoReg(source & 3)) >> 16) & 0xF);
            g_gpuTimer.Note(n);
        }
        uint32_t destBase = Reg(0x2319) & 0x1FFFFFFF, destPitchReg = Reg(0x231A);
        uint32_t destW = destPitchReg & 0x3FFF, destH = (destPitchReg >> 16) & 0x3FFF;

        ColorTarget* src = source < 4 ? GetColor(Reg(ColorInfoReg(source)) & 0xFFF, pitch) : nullptr;
        DepthTarget* dsrc = source == 4 ? GetDepth(Reg(0x2002) & 0xFFF, pitch) : nullptr;
        if (src) SyncAliases(src, nullptr, y1, AliasKind((Reg(ColorInfoReg(source)) >> 16) & 0xF));
        if (dsrc) SyncAliases(nullptr, dsrc, y1, 3);
        ID3D11ShaderResourceView* srcView = src ? src->srv : dsrc ? dsrc->srv : nullptr;
        if (srcView && command != 3 && destBase && destW && destH && x1 > x0 && y1 > y0)
        {
            auto& r = g_resolved[destBase];
            // a copy of the whole picture keeps the larger size; anything else (it may be read by the CPU) gets the
            // game's size, unless it goes into a picture that is already larger
            const float srcScale = ScaleOf(pitch);
            float scale = 1.0f;
            if (srcScale != 1.0f && x0 == 0 && y0 == 0 && x1 == 1280 && y1 == 720 && destW == 1280 && destH >= 720) scale = srcScale;
            else if (r.tex && r.w == destW && r.h == destH) scale = r.scale;
            if (!r.tex || r.scale != scale || r.w != destW || r.h != destH || r.depth != (dsrc != nullptr))
            {
                ReleaseResolved(r, true);
                render::Cost cost(render::CostTarget, uint64_t(destW) * destH * 8);
                uint64_t version = r.version, lastFrame = r.lastFrame, prevFrame = r.prevFrame;
                r = {};
                r.version = version + 1; r.lastFrame = lastFrame; r.prevFrame = prevFrame;
                D3D11_TEXTURE2D_DESC td{};
                td.Width = Scaled(destW, scale); td.Height = Scaled(destH, scale); td.MipLevels = td.ArraySize = 1;
                td.Format = dsrc && !Flag("depthresolve16") ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT;
                td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
                r.depth = dsrc != nullptr;
                auto spare = std::find_if(g_spareResolved.begin(), g_spareResolved.end(), [&](const Resolved& o) {
                    return scale > 1.0f && o.scale == scale && o.w == destW && o.h == destH && o.depth == r.depth; });
                if (spare != g_spareResolved.end())
                {
                    r.tex = spare->tex; r.srv = spare->srv; r.rtv = spare->rtv;
                    g_spareResolved.erase(spare);
                }
                else
                {
                    g_dev->CreateTexture2D(&td, nullptr, &r.tex);
                    g_dev->CreateShaderResourceView(r.tex, nullptr, &r.srv);
                    g_dev->CreateRenderTargetView(r.tex, nullptr, &r.rtv);
                }
                r.w = destW; r.h = destH; r.scale = scale;
            }
            // copy with a pixel shader: source offset, RB_COPY_DEST_INFO red/blue swap (bit 24) and exponent bias (16-21)
            uint32_t info = Reg(0x231B);
            int bias = int((info >> 16) & 0x3F); if (bias & 0x20) bias -= 64;
            D3D11_MAPPED_SUBRESOURCE m;
            if (SUCCEEDED(g_ctx->Map(g_resolveCb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))
            {
                int32_t* d = (int32_t*)m.pData;
                d[0] = int32_t(x0) - dx0; d[1] = int32_t(y0) - dy0; d[2] = (info >> 24) & 1; d[3] = 0;
                float sc = std::ldexp(1.0f, bias); memcpy(&d[4], &sc, 4);
                memcpy(&d[5], &scale, 4); memcpy(&d[6], &srcScale, 4); d[7] = 0;
                g_ctx->Unmap(g_resolveCb, 0);
            }
            g_ctx->ClearState();
            uint32_t cw = std::min(x1 - x0, destW > uint32_t(dx0) ? destW - dx0 : 0u), ch = std::min(y1 - y0, destH > uint32_t(dy0) ? destH - dy0 : 0u);
            D3D11_VIEWPORT vp{ float(dx0) * scale, float(dy0) * scale, float(cw) * scale, float(ch) * scale, 0, 1 };
            g_ctx->OMSetRenderTargets(1, &r.rtv, nullptr);
            g_ctx->RSSetViewports(1, &vp);
            g_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            g_ctx->VSSetShader(g_presentVs, nullptr, 0);
            // EDRAM written as 7e3 float but resolved as 2_10_10_10 copies the raw float bits (games decode them by hand)
            uint32_t readFormat = src ? (Reg(ColorInfoReg(source)) >> 16) & 0xF : 0;
            bool rawBits = src && (src->format == 3 || src->format == 12) && (readFormat == 2 || readFormat == 10);
            g_ctx->PSSetShader(dsrc ? g_resolveDepthPs : rawBits ? g_pack7e3Ps : g_resolvePs, nullptr, 0);
            g_ctx->PSSetShaderResources(0, 1, &srcView);
            g_ctx->PSSetConstantBuffers(0, 1, &g_resolveCb);
            g_ctx->Draw(3, 0);
            g_ctx->ClearState();
            r.frame = g_frame;
            if (Flag("logres"))
                fprintf(stderr, "[resolve] f%llu dest=%08X %ux%u rect=%u,%u-%u,%u at %d,%d src=%s fmt=%u destinfo=%08X\n", (unsigned long long)g_frame, destBase, destW, destH,
                        x0, y0, x1, y1, dx0, dy0, dsrc ? "depth" : "color", src ? (Reg(ColorInfoReg(source)) >> 16) & 0xF : 99u, info);
            bool wroteBack = false;
            // flags.txt "resmem": also write the result to guest memory (tiled, as the hardware does) for CPU readers.
            // Only 8-bit-per-channel destinations so far.
            {
                uint32_t dfmt = (info >> 7) & 0x3F, dendian = info & 7;
                bool is8888 = dfmt == 0 || dfmt == 1 || dfmt == 6;
                // per-frame copies (post-processing chains) are only read by the GPU: skip those, write the others
                if (r.lastFrame != g_frame) { r.prevFrame = r.lastFrame; r.lastFrame = g_frame; }
                bool oneOff = r.prevFrame == 0 || r.prevFrame + 1 < g_frame;
                // by default each destination is written back the first two times it is resolved: the compositing the
                // game does at load (field paint, uniforms, faces) is read back by the CPU, while per-frame targets then
                // stop costing a GPU readback. The count starts again when a destination was left alone for a while: the next
                // match puts its pictures together at the same addresses, and from the third match in one run on the CPU got
                // to read those of an older one (sideline players in another team's uniform; flags.txt "wbonce": as before)
                struct WbCount { int n = 0; uint64_t last = 0; };
                static std::map<uint32_t, WbCount> wbCounts;
                WbCount& wbCount = wbCounts[destBase];
                if (wbCount.last + 600 < g_frame && !Flag("wbonce")) wbCount.n = 0;
                wbCount.last = g_frame;
                // the field texture chain (1024x2048 and its mips, twice as tall as wide) is rebuilt as the field
                // streams in, and the CPU compresses each result: always write those back
                bool fieldChain = destH == destW * 2 && destW >= 32 && !Flag("nofieldwb");
                // the frame and its smaller copies (a whole 16:9 target: 1280x720, 640x360 ... 80x45) only feed screen effects on
                // the GPU; reading them back at the start of a match cost several GPU waits (flags.txt "screenwb": as before)
                const uint32_t srcPitch = Reg(0x2000) & 0x3FFF;
                const bool screenCopy = cw * 9 == ch * 16 && cw >= 80 && srcPitch == cw && !dx0 && !dy0 && !Flag("screenwb");
                // the six sides of the reflection (256x256) and lighting (64x64) cube maps are drawn one after another into the
                // same buffer, and the CPU compresses each into its side: always write those back, or the later sides repeat
                // an old one (flags.txt "nocubewb": as before)
                const bool cubeSide = destW == destH && (destW == 256 || destW == 64) && cw == destW && ch == destH && !Flag("nocubewb");
                if (cubeSide && Flag("logcube"))
                    fprintf(stderr, "[cube] f%llu dest=%08X %u count=%d src pitch=%u fmt=%u\n", (unsigned long long)g_frame, destBase, destW, wbCount.n, srcPitch, src ? (Reg(ColorInfoReg(source)) >> 16) & 0xF : 99u);
                bool want = Flag("resmem") || (Flag("resmem1") && oneOff) || (!Flag("noresmem") && !screenCopy && (wbCount.n < 2 || fieldChain || cubeSide));
                if (want && scale == 1.0f && is8888 && !dsrc && dendian <= 3 && cw && ch)
                {
                    render::Cost cost(render::CostReadback, uint64_t(cw) * ch * 4);
                    wbCount.n++;
                    wroteBack = true;
                    // (the game's CPU-side consumers, e.g. the uniform compositor, read the copy with red and blue the other way
                    // round from copy_dest_swap: Nebraska came out blue. flags.txt "wbnoflip" restores the old order)
                    bool swapRB = ((info >> 24) & 1) == Flag("wbnoflip");
                    if (Flag("wbdump"))
                    {
                        // "wbdump": save every written-back resolve as an image, to see what the CPU gets to read
                        static int n = 0;
                        std::filesystem::path dir = std::filesystem::path(host::DataRoot()) / "wb";
                        std::error_code ec; std::filesystem::create_directories(dir, ec);
                        char nm[96]; snprintf(nm, sizeof(nm), "wb%04d_f%llu_%08X_%ux%u_at%u_%u.png", n++, (unsigned long long)g_frame, destBase, destW, destH, dx0, dy0);
                        DumpTexture(r.tex, (dir / nm).string());
                        fprintf(stderr, "[writeback] %s rect %ux%u info %08X src fmt %u\n", nm, cw, ch, info, src ? (Reg(ColorInfoReg(source)) >> 16) & 0xF : 99);
                    }
                    uint32_t w = cw, h = ch;
                    D3D11_TEXTURE2D_DESC sd{}; r.tex->GetDesc(&sd);
                    sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ; sd.MiscFlags = 0;
                    ID3D11Texture2D* st = nullptr;
                    auto& spareSt = g_stagingSpare[{ sd.Width, sd.Height, uint32_t(sd.Format) }];
                    if (sd.MipLevels == 1 && !spareSt.empty()) { st = spareSt.back(); spareSt.pop_back(); }
                    if (st || SUCCEEDED(g_dev->CreateTexture2D(&sd, nullptr, &st)))
                    {
                        g_ctx->CopyResource(st, r.tex);
                        g_ctx->Flush(); // start it now
                        g_readbacks.push_back({ st, destBase, destW, destH, uint32_t(dx0), uint32_t(dy0), w, h, dendian, swapRB, sd.Width, sd.Height, uint32_t(sd.Format) });
                        r.readback = true;
                    }
                }
            }
            r.fullSig = wroteBack;
            if (!r.readback) r.memSig = MemSignature(destBase & 0x1FFFFFFF, destW * destH * 4, r.fullSig); // else in FinishReadbacks
            r.memChecked = 0;
            r.swapped = (info >> 24) & 1;
            r.srcFormat = src ? (Reg(ColorInfoReg(source)) >> 16) & 0xF : 0;
            r.texelBytes = dsrc ? 4 : std::max(1u, xenos::FormatBytesPerBlock((info >> 7) & 0x3F));
            r.version++;
            // "tracebig2048": keep only frames that resolve a 1024x2048 target (the field paint), not 1024x1024 menu targets
            if (g_traceBig && destW >= 1024 && destH >= (Flag("tracebig2048") ? 2048u : 1024u)) g_traceKeep = true;
            // "ring512:N": keep the ring at the N-th 512x512 resolve after tracing started instead (the sideline uniform
            // textures are composed after the field paint)
            static int ring512 = 0;
            size_t r512 = g_flags.find("ring512:");
            if (g_traceRing && r512 == std::string::npos && destW >= 1024 && destH >= 2048 && !Flag("ringcube")) g_traceRingKeep = true;
            if (g_traceRing && r512 != std::string::npos && destW == 512 && destH == 512 && ++ring512 >= atoi(g_flags.c_str() + r512 + 8)) g_traceRingKeep = true;
            if (g_trace && (!g_traceBig || (destW >= 512 && destH >= 512)) && (!g_traceRing || (destW >= 512 && destH >= 512)))
            {
                char nm[64];
                snprintf(nm, sizeof(nm), "/step%03u_resolve_%08X.png", g_traceDraw, destBase);
                DumpTexture(r.tex, g_traceDir + nm);
            }
            g_lastResolve = destBase;
        }
        // clears (the rows of the resolve rectangle); other surfaces sharing those EDRAM tiles pick them up in SyncAliases
        if (copyControl & 0x100) // colour clear
        {
            if (ColorTarget* c = GetColor(Reg(ColorInfoReg(source & 3)) & 0xFFF, pitch))
            {
                float color[4];
                ClearColor(Reg(0x231E), (Reg(ColorInfoReg(source & 3)) >> 16) & 0xF, color);
                g_ctx->ClearRenderTargetView(c->rtv, color);
                MarkTiles(c, nullptr, y1); // other surfaces on these tiles see the clear through SyncAliases
            }
        }
        if (copyControl & 0x200) // depth clear
        {
            if (DepthTarget* d = GetDepth(Reg(0x2002) & 0xFFF, pitch))
            {
                g_ctx->ClearDepthStencilView(d->dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, DepthClearValue(), uint8_t(Reg(0x231D)));
                MarkTiles(nullptr, d, y1);
            }
        }
    }


    std::atomic<bool> g_dumpRequested{ false };

    ID3D11Texture2D* g_probe = nullptr;

    float Half(uint16_t hv)
    {
        uint32_t e = (hv >> 10) & 31;
        if (e == 31) return (hv & 1023) ? NAN : ((hv >> 15) ? -INFINITY : INFINITY);
        float f = e == 0 ? (hv & 1023) / 16777216.0f : std::ldexp(1.0f + (hv & 1023) / 1024.0f, int(e) - 15);
        return (hv >> 15) ? -f : f;
    }

    // samples 5 pixels of a colour target (centre and quadrant centres) into the trace
    void Probe(ID3D11Texture2D* tex, uint32_t w, uint32_t h)
    {
        if (!g_probe)
        {
            D3D11_TEXTURE2D_DESC td{};
            td.Width = 5; td.Height = 1; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_STAGING; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            g_dev->CreateTexture2D(&td, nullptr, &g_probe);
        }
        uint32_t pts[5][2] = { { w / 2, h / 2 }, { w / 4, h / 4 }, { 3 * w / 4, h / 4 }, { w / 4, 3 * h / 4 }, { 3 * w / 4, 3 * h / 4 } };
        // flags.txt "probe:X:Y" (pixel of a 1280x720 frame, scaled to this target) replaces the first point
        if (size_t at = g_flags.find("probe:"); at != std::string::npos)
        {
            unsigned px = 0, py = 0;
            if (sscanf(g_flags.c_str() + at + 6, "%u:%u", &px, &py) == 2 && w && h)
            { pts[0][0] = std::min<uint32_t>(w - 1, px * w / 1280); pts[0][1] = std::min<uint32_t>(h - 1, py * h / 720); }
        }
        for (int i = 0; i < 5; i++)
        {
            D3D11_BOX b{ pts[i][0], pts[i][1], 0, pts[i][0] + 1, pts[i][1] + 1, 1 };
            g_ctx->CopySubresourceRegion(g_probe, 0, i, 0, 0, tex, 0, &b);
        }
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(g_ctx->Map(g_probe, 0, D3D11_MAP_READ, 0, &m)))
        {
            const uint16_t* p = (const uint16_t*)m.pData;
            for (int i = 0; i < 5; i++) fprintf(g_trace, " (%.3g %.3g %.3g %.3g)", Half(p[i * 4]), Half(p[i * 4 + 1]), Half(p[i * 4 + 2]), Half(p[i * 4 + 3]));
            g_ctx->Unmap(g_probe, 0);
        }
    }

    void DumpTexture(ID3D11Texture2D* tex, const std::string& path, uint32_t face)
    {
        D3D11_TEXTURE2D_DESC td; tex->GetDesc(&td);
        const uint32_t sub = face * td.MipLevels;
        if (face + 1 < td.ArraySize) DumpTexture(tex, path.substr(0, path.size() - (face ? 10 : 4)) + "_side" + std::to_string(face + 1) + ".png", face + 1);
        if (td.Format != DXGI_FORMAT_R16G16B16A16_FLOAT && td.Format != DXGI_FORMAT_R8G8B8A8_UNORM) return;
        td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; td.MiscFlags = 0;
        ID3D11Texture2D* st;
        if (FAILED(g_dev->CreateTexture2D(&td, nullptr, &st))) return;
        g_ctx->CopyResource(st, tex);
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(g_ctx->Map(st, sub, D3D11_MAP_READ, 0, &m)))
        {
            std::vector<uint8_t> rgba(size_t(td.Width) * td.Height * 4);
            for (uint32_t y = 0; y < td.Height; y++)
                for (uint32_t x = 0; x < td.Width; x++)
                    for (int c = 0; c < 4; c++)
                    {
                        float f;
                        if (td.Format == DXGI_FORMAT_R8G8B8A8_UNORM) f = ((uint8_t*)m.pData)[y * m.RowPitch + x * 4 + c] / 255.0f;
                        else
                        {
                            uint16_t hv = ((uint16_t*)((uint8_t*)m.pData + y * m.RowPitch))[x * 4 + c];
                            uint32_t sign = hv >> 15, e = (hv >> 10) & 31, man = hv & 1023, bits;
                            if (e == 0) bits = sign << 31; else if (e == 31) bits = sign << 31 | 0x7F800000 | man << 13;
                            else bits = sign << 31 | (e + 112) << 23 | man << 13;
                            memcpy(&f, &bits, 4);
                        }
                        rgba[(size_t(y) * td.Width + x) * 4 + c] = uint8_t(std::clamp(f, 0.0f, 1.0f) * 255.0f + 0.5f);
                    }
            if (Flag("texalpha")) // flags.txt "texalpha": also save the alpha channel as a grey image (NAME.a.png)
            {
                std::vector<uint8_t> a(rgba.size());
                for (size_t i = 0; i < rgba.size(); i += 4) { a[i] = a[i + 1] = a[i + 2] = rgba[i + 3]; a[i + 3] = 255; }
                std::string ap = path.substr(0, path.size() - 4) + ".a.png";
                xenos::WritePng(ap, td.Width, td.Height, a.data());
            }
            for (size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255; // show colour regardless of alpha
            if (td.Format == DXGI_FORMAT_R16G16B16A16_FLOAT)
            {
                // value statistics per channel (NaN/Inf/min/max) next to the PNG
                uint64_t nan[4] = {}, inf[4] = {};
                float lo[4] = { 1e30f, 1e30f, 1e30f, 1e30f }, hi[4] = { -1e30f, -1e30f, -1e30f, -1e30f };
                for (uint32_t y = 0; y < td.Height; y++)
                    for (uint32_t x = 0; x < td.Width * 4; x++)
                    {
                        uint16_t hv = ((uint16_t*)((uint8_t*)m.pData + y * m.RowPitch))[x];
                        int c = x & 3;
                        uint32_t e = (hv >> 10) & 31;
                        if (e == 31) { (hv & 1023) ? nan[c]++ : inf[c]++; continue; }
                        float f = (e == 0 ? (hv & 1023) / 16777216.0f : std::ldexp(1.0f + (hv & 1023) / 1024.0f, int(e) - 15)) * ((hv >> 15) ? -1.0f : 1.0f);
                        lo[c] = std::min(lo[c], f); hi[c] = std::max(hi[c], f);
                    }
                if (FILE* f = fopen((path + ".txt").c_str(), "w"))
                {
                    for (int c = 0; c < 4; c++)
                        fprintf(f, "%c: nan=%llu inf=%llu min=%g max=%g\n", "xyzw"[c], (unsigned long long)nan[c], (unsigned long long)inf[c], lo[c], hi[c]);
                    fclose(f);
                }
            }
            g_ctx->Unmap(st, sub);
            xenos::WritePng(path, td.Width, td.Height, rgba.data());
        }
        st->Release();
    }

    void DumpAll()
    {
        std::filesystem::path dir = std::filesystem::path(host::DataRoot()) / "rtdump" / ("frame_" + std::to_string(g_frame));
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        char name[96];
        for (auto& [k, c] : g_colors)
        {
            snprintf(name, sizeof(name), "rt_%03X_pitch%u.png", uint32_t(k & 0xFFF), uint32_t(k >> 32));
            DumpTexture(c.tex, (dir / name).string());
        }
        for (auto& [a, r] : g_resolved)
        {
            snprintf(name, sizeof(name), "resolve_%08X_%ux%u_f%llu.png", a, r.w, r.h, (unsigned long long)r.frame);
            DumpTexture(r.tex, (dir / name).string());
        }
        g_trace = fopen((dir / "trace.txt").string().c_str(), "w");
        g_traceDir = dir.string();
        g_traceDraw = 0;
        fprintf(stderr, "[render] dumped %zu render targets and %zu resolves to %s\n", g_colors.size(), g_resolved.size(), dir.string().c_str());
    }

    // ---------------------------------------------------------------- shaders

    // Could this shader export to memory? Looks for the control-flow instruction that allocates a memory export (48 bits,
    // two in three dwords: opcode 12 in the top 4 bits, type 3). The control flow ends where the first exec block starts.
    bool MayExportMemory(const std::vector<uint32_t>& code)
    {
        size_t end = code.size() / 3; // in 3-dword units, as exec addresses are
        for (size_t i = 0; i < end; i++)
        {
            const uint32_t* d = &code[i * 3];
            const uint64_t pair[2] = { d[0] | uint64_t(d[1] & 0xFFFF) << 32, (d[1] >> 16) | uint64_t(d[2]) << 16 };
            for (uint64_t cf : pair)
            {
                uint32_t op = uint32_t(cf >> 44) & 15;
                if (op == 12 && ((cf >> 41) & 3) == 3) return true;
                if ((op >= 1 && op <= 6) || op == 13 || op == 14)
                    if (size_t addr = size_t(cf & 0xFFF); addr > i) end = std::min(end, addr);
            }
        }
        return false;
    }

    template <class S>
    Compiled<S>* GetShader(std::map<uint64_t, Compiled<S>>& cache, uint64_t hash, const std::vector<uint32_t>& code, uint32_t type, bool sync = false)
    {
        auto& c = cache[hash];
        int st = c.state.load(std::memory_order_acquire);
        if (st == 2) return &c;
        if (st == 3) return nullptr;
        if (st == 1)
        {
            // already compiling in the background: a draw that must not be lost waits for it
            if (!sync) return nullptr;
            while (c.state.load(std::memory_order_acquire) == 1) std::this_thread::yield();
            return c.state.load() == 2 ? &c : nullptr;
        }
        render::Cost cost(render::CostShader);
        c.state.store(1);
        g_compilesPending++;
        // translating is quick: do it here so shaders that export to memory can be compiled before their (often one-off)
        // draw instead of the draw being skipped while the compile runs in the background
        xenos::SetLegacyMultiply(Flag("legacymul")); // (off by default: it turned the distant field pale)
        xenos::SetComputedLod(!Flag("lod0"));
        const bool now = sync || getenv("NCAA_SYNC_SHADERS") || MayExportMemory(code);
        if (now) c.info = xenos::TranslateShader(code, type);
        if (now && c.info.memexport) fprintf(stderr, "[memexport] %s shader %016llX exports to memory\n", type ? "pixel" : "vertex", (unsigned long long)hash);
        auto job = [&c, type, hash, later = now ? std::vector<uint32_t>() : code] {
            if (!later.empty())
            {
                c.info = xenos::TranslateShader(later, type);
                if (c.info.memexport) fprintf(stderr, "[memexport] shader %016llX exports to memory but MayExportMemory missed it: its first draws were skipped\n", (unsigned long long)hash);
            }
            char name[64];
            snprintf(name, sizeof(name), "%s_%016llX", type ? "ps" : "vs", (unsigned long long)hash);
            std::string plain;                          // the game's own text, if ours doesn't compile
            if (const int slot = type ? reflections::CubeSlot(hash) : -1; slot >= 0 && c.info.ok)
            {
                plain = c.info.hlsl;
                if (!reflections::Patch(c.info.hlsl, slot)) { plain.clear(); fprintf(stderr, "[reflections] shader %016llX is not as expected\n", (unsigned long long)hash); }
            }
            if (c.info.ok) c.shader = static_cast<S*>(TakeReady(ShaderFile(c.info.hlsl, type ? "ps_5_0" : "vs_5_0", name)));
            const bool ready = c.shader != nullptr;
            ID3DBlob* blob = c.info.ok && !ready ? Compile(c.info.hlsl, type ? "ps_5_0" : "vs_5_0", name) : nullptr;
            if (!blob && !ready && !plain.empty()) { c.info.hlsl = plain; blob = Compile(plain, "ps_5_0", name); }
            HRESULT hr = ready ? S_OK : E_FAIL;
            if (blob)
            {
                if constexpr (std::is_same_v<S, ID3D11VertexShader>)
                    hr = g_dev->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &c.shader);
                else
                    hr = g_dev->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &c.shader);
                blob->Release();
            }
            if (SUCCEEDED(hr) && getenv("NCAA_SHADER_DUMP")) // the same text is kept in ncaa14_data\hlsl
            {
                std::filesystem::path dir = std::filesystem::path(host::DataRoot()) / "shaders";
                std::error_code ec;
                std::filesystem::create_directories(dir, ec);
                if (FILE* f = fopen((dir / (std::string(name) + ".hlsl")).string().c_str(), "w")) { fputs(c.info.hlsl.c_str(), f); fclose(f); }
            }
            c.failed = FAILED(hr);
            g_compilesPending--;
            c.state.store(FAILED(hr) ? 3 : 2, std::memory_order_release);
        };
        if (now && (sync || getenv("NCAA_SYNC_SHADERS") || c.info.memexport)) { job(); return c.state.load() == 2 ? &c : nullptr; }
        g_compilePool.Push(job);
        return nullptr;
    }

    // ---------------------------------------------------------------- resources from guest memory

    ID3D11ShaderResourceView* GetVertexBuffer(uint32_t slot, uint32_t& endian)
    {
        uint32_t d0 = Reg(0x4800 + slot * 2), d1 = Reg(0x4800 + slot * 2 + 1);
        endian = d1 & 3;
        uint32_t address = d0 & 0x1FFFFFFC, bytes = ((d1 >> 2) & 0xFFFFFF) * 4;
        if ((d0 & 3) != 3 || !address || !bytes) return g_emptyBuffer;
        bytes = std::min(bytes, 0x20000000u - address);
        const uint8_t* data = host::Ptr(PhysToVirt(address));
        uint64_t key = address | uint64_t(bytes) << 32;
        auto& spot = VbSpot(key); // the map has thousands: remember where the last ones were
        if (spot.first != key || !spot.second) spot = { key, &g_vbs[key] };
        auto& vb = *spot.second;
        // each time it is drawn, or once a frame when it has not changed for a while
        const bool settled = g_relaxed && vb.changed + 60 < g_frame;
        bool check = vb.checked != g_frame || (bytes <= 256 * 1024 && !settled);
        if (!vb.buf)
        {
            render::Cost cost(render::CostVbCreate, bytes);
            const uint32_t width = (bytes + 15) & ~15u;
            // a buffer of the same size that no draw has used for 300 frames
            auto& spare = g_vbSpare[width];
            if (!spare.empty())
            {
                vb.buf = spare.back().buf; vb.srv = spare.back().srv; spare.pop_back();
                vb.hash = ~0ull; vb.changed = g_frame; g_vbReused++;
                check = true;
            }
            else
            {
                D3D11_BUFFER_DESC bd{};
                bd.ByteWidth = width; bd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
                // create it with its contents when the rounded-up size is still inside guest memory (touch the last
                // byte here: an untouched page is committed by our exception handler, not in the middle of the driver)
                const bool filled = uint64_t(address) + width <= 0x20000000u;
                uint64_t h = ~0ull;
                if (filled) { h = HashBytes(data, bytes); (void)*(const volatile uint8_t*)(data + width - 1); }
                D3D11_SUBRESOURCE_DATA init{ data, 0, 0 };
                if (FAILED(g_dev->CreateBuffer(&bd, filled ? &init : nullptr, &vb.buf))) { g_vbs.erase(key); spot = {}; return g_emptyBuffer; }
                D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
                sv.Format = DXGI_FORMAT_R32_TYPELESS; sv.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
                sv.BufferEx.NumElements = bd.ByteWidth / 4; sv.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
                g_dev->CreateShaderResourceView(vb.buf, &sv, &vb.srv);
                vb.hash = h; vb.changed = g_frame; g_vbCreated++;
                vb.checked = g_frame;
                check = !filled;
            }
        }
        vb.used = g_frame;
        if (check)
        {
            const bool first = vb.checked != g_frame;
            vb.checked = g_frame;
            const uint64_t h = settled && __atomic_load_n(&vb.early, __ATOMIC_ACQUIRE) == g_frame ? vb.earlyHash : HashBytes(data, bytes);
            if (first && settled && bytes >= 2048) g_early.next.push_back({ data, bytes, &vb.early, &vb.earlyHash });
            if (h != vb.hash)
            {
                vb.hash = h; vb.changed = g_frame;
                render::Cost cost(render::CostVertex, bytes);
                D3D11_BOX box{ 0, 0, 0, bytes & ~3u, 1, 1 };
                g_ctx->UpdateSubresource(vb.buf, 0, &box, data, 0, 0);
            }
        }
        return vb.srv;
    }

    // A copy's row length is rounded up to 32 pixels, so a picture that is not a multiple of 32 wide has padding on the right.
    // The shaders address the picture itself, from 0 to 1: give them a texture without the padding. The automatic exposure
    // lives in a 1x1 picture read at its middle; with the padding that read 0, and the exposure stayed at its lower limit.
    ID3D11ShaderResourceView* PartView(Resolved& r, uint32_t w, uint32_t h)
    {
        Resolved::Part* part = nullptr;
        for (auto& p : r.parts) if (p.w == w && p.h == h) part = &p;
        if (part && part->version == r.version) return part->srv;
        if (!part)
        {
            D3D11_TEXTURE2D_DESC td{}; r.tex->GetDesc(&td);
            td.Width = Scaled(w, r.scale); td.Height = Scaled(h, r.scale); td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            Resolved::Part p{ nullptr, nullptr, w, h, 0 };
            if (FAILED(g_dev->CreateTexture2D(&td, nullptr, &p.tex))) return r.srv;
            if (FAILED(g_dev->CreateShaderResourceView(p.tex, nullptr, &p.srv))) { p.tex->Release(); return r.srv; }
            if (Flag("logres")) fprintf(stderr, "[part] %ux%u of %ux%u\n", w, h, r.w, r.h);
            r.parts.push_back(p); part = &r.parts.back();
        }
        const D3D11_BOX box{ 0, 0, 0, Scaled(w, r.scale), Scaled(h, r.scale), 1 };
        g_ctx->CopySubresourceRegion(part->tex, 0, 0, 0, 0, r.tex, 0, &box);
        part->version = r.version;
        return part->srv;
    }

    ID3D11ShaderResourceView* PackedView(Resolved& r)
    {
        if (r.packedVersion == r.version && r.packedSrv) return r.packedSrv;
        if (!r.packed)
        {
            D3D11_TEXTURE2D_DESC td{};
            td.Width = Scaled(r.w, r.scale); td.Height = Scaled(r.h, r.scale); td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
            td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
            if (FAILED(g_dev->CreateTexture2D(&td, nullptr, &r.packed))) return r.srv;
            g_dev->CreateShaderResourceView(r.packed, nullptr, &r.packedSrv);
            g_dev->CreateRenderTargetView(r.packed, nullptr, &r.packedRtv);
        }
        // the conversion runs in the middle of a draw's setup: keep the bound state
        ID3D11RenderTargetView* oldRtv[4] = {}; ID3D11DepthStencilView* oldDsv = nullptr;
        g_ctx->OMGetRenderTargets(4, oldRtv, &oldDsv);
        D3D11_VIEWPORT oldVp; UINT nvp = 1; g_ctx->RSGetViewports(&nvp, &oldVp);
        ID3D11RasterizerState* oldRs = nullptr; g_ctx->RSGetState(&oldRs);
        ID3D11VertexShader* oldVs = nullptr; g_ctx->VSGetShader(&oldVs, nullptr, nullptr);
        ID3D11PixelShader* oldPs = nullptr; g_ctx->PSGetShader(&oldPs, nullptr, nullptr);
        ID3D11ShaderResourceView* oldSrv = nullptr; g_ctx->PSGetShaderResources(0, 1, &oldSrv);
        ID3D11BlendState* oldBs = nullptr; float bf[4]; UINT sm; g_ctx->OMGetBlendState(&oldBs, bf, &sm);
        D3D11_VIEWPORT vp{ 0, 0, float(Scaled(r.w, r.scale)), float(Scaled(r.h, r.scale)), 0, 1 };
        g_ctx->OMSetRenderTargets(1, &r.packedRtv, nullptr);
        g_ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        g_ctx->RSSetState(nullptr);
        g_ctx->RSSetViewports(1, &vp);
        g_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_ctx->VSSetShader(g_presentVs, nullptr, 0);
        g_ctx->GSSetShader(nullptr, nullptr, 0);
        g_ctx->PSSetShader(g_pack7e3Ps, nullptr, 0);
        g_ctx->PSSetShaderResources(0, 1, &r.srv);
        static ID3D11Buffer* same = nullptr; // no offset, same size
        if (!same)
        {
            const float one[8] = { 0, 0, 0, 0, 1, 1, 1, 0 };
            D3D11_BUFFER_DESC bd{}; bd.ByteWidth = sizeof(one); bd.Usage = D3D11_USAGE_IMMUTABLE; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            D3D11_SUBRESOURCE_DATA init{ one, 0, 0 };
            g_dev->CreateBuffer(&bd, &init, &same);
        }
        ID3D11Buffer* oldCb = nullptr; g_ctx->PSGetConstantBuffers(0, 1, &oldCb);
        g_ctx->PSSetConstantBuffers(0, 1, &same);
        g_ctx->Draw(3, 0);
        g_ctx->PSSetConstantBuffers(0, 1, &oldCb);
        if (oldCb) oldCb->Release();
        g_ctx->OMSetRenderTargets(4, oldRtv, oldDsv);
        g_ctx->RSSetViewports(1, &oldVp);
        g_ctx->RSSetState(oldRs);
        g_ctx->VSSetShader(oldVs, nullptr, 0);
        g_ctx->PSSetShader(oldPs, nullptr, 0);
        g_ctx->PSSetShaderResources(0, 1, &oldSrv);
        g_ctx->OMSetBlendState(oldBs, bf, sm);
        for (auto* v : oldRtv) if (v) v->Release();
        if (oldDsv) oldDsv->Release();
        if (oldRs) oldRs->Release();
        if (oldVs) oldVs->Release();
        if (oldPs) oldPs->Release();
        if (oldSrv) oldSrv->Release();
        if (oldBs) oldBs->Release();
        r.packedVersion = r.version;
        return r.packedSrv;
    }

    // The picture a resolve left at this texture's address, or null if the fetch can't mean it. A compressed or 8-bit
    // texture is never a picture that was drawn with 4 bytes per pixel: the game loaded something else into that memory.
    // Checking the bytes alone (MemSignature) misses it when the same data is loaded there again: a resolve that is not
    // written back leaves the old bytes in place. From the fourth match in one run on, the shade of the field (an 8-bit
    // plane, PS A4EF) was read from a fan's sign drawn at its address in the match before, and the field had the sign's
    // letters on it, 20 yards tall (flags.txt "anyres": as before).
    Resolved* ResolvedFor(const xenos::TextureInfo& t)
    {
        auto it = g_resolved.find(t.address & 0x1FFFFFFF);
        if (it == g_resolved.end()) return nullptr;
        const uint32_t bytes = xenos::FormatBytesPerBlock(t.format);
        if ((xenos::FormatBlockWidth(t.format) > 1 || (bytes && bytes != it->second.texelBytes)) && !Flag("anyres")) return nullptr;
        return &it->second;
    }

    ID3D11ShaderResourceView* GetTexture(uint32_t slot, float size[4], uint32_t info[4], ID3D11SamplerState** sampler, bool want3d, bool wantCube = false)
    {
        uint32_t fc[6];
        for (int k = 0; k < 6; k++) fc[k] = Reg(0x4800 + slot * 6 + k);
        xenos::TextureInfo t = xenos::ParseTextureFetch(fc);
        // streamed textures: the fetch constant's minimum mip level (dword 4 bits 2-5) says the larger levels are not
        // loaded (often still zero = black), so use that level from the mip chain (mip address, dword 5) as the image
        uint32_t minLevel = (fc[4] >> 2) & 15, maxLevel = (fc[4] >> 6) & 15, mipAddr = fc[5] & 0xFFFFF000;
        // a base level that is still all zero (never filled in) while a mip chain exists: show the largest mip level
        // that has data instead of black (the game fills or streams the levels separately)
        if (minLevel == 0 && maxLevel > 0 && mipAddr && t.valid && t.dimension < 2 && t.width >= 256 && !Flag("nozerobase") &&
            !ResolvedFor(t))
        {
            uint32_t phys0 = t.address & 0x1FFFFFFF;
            uint32_t bytes0 = std::min(xenos::TextureByteSize(t), 0x20000000u - phys0);
            const uint8_t* p0 = host::Ptr(PhysToVirt(phys0));
            bool zero = true;
            for (uint32_t i = 0; i < bytes0 && zero; i += 4096) // sample one dword per page, then confirm
                if (p0[i] | p0[i + 1] | p0[i + 2] | p0[i + 3]) zero = false;
            if (zero) for (uint32_t i = 0; i < bytes0 && zero; i++) if (p0[i]) zero = false;
            if (zero)
            {
                static std::set<uint32_t> told;
                if (told.insert(phys0).second)
                    fprintf(stderr, "[texture] %08X %ux%u %s: base level is empty, using the mip chain at %08X\n", phys0, t.width, t.height, xenos::FormatName(t.format), mipAddr);
                minLevel = 1;
            }
        }
        if (minLevel > 0 && mipAddr && t.valid && t.dimension < 2 && !Flag("nominlevel") && !ResolvedFor(t))
        {
            auto pow2 = [](uint32_t v) { uint32_t p = 1; while (p < v) p <<= 1; return p; };
            uint32_t bw = xenos::FormatBlockWidth(t.format), bpb = xenos::FormatBytesPerBlock(t.format);
            if (bw && bpb)
            {
                uint32_t offset = 0, lw = t.width, lh = t.height;
                for (uint32_t level = 1; level <= minLevel; level++)
                {
                    lw = std::max(1u, pow2(t.width) >> level); lh = std::max(1u, pow2(t.height) >> level);
                    if (level == minLevel) break;
                    uint32_t bx = ((lw + bw - 1) / bw + 31) & ~31u, by = ((lh + bw - 1) / bw + 31) & ~31u;
                    offset += (bx * by * bpb + 4095) & ~4095u;
                }
                t.address = mipAddr + offset;
                t.width = lw; t.height = lh;
                t.pitch = (((lw + bw - 1) / bw + 31) & ~31u) * bw;
            }
        }
        // sampler from the fetch constant
        uint32_t clampX = (fc[0] >> 10) & 7, clampY = (fc[0] >> 13) & 7, mag = (fc[3] >> 19) & 3, min = (fc[3] >> 21) & 3;
        uint32_t skey = clampX | clampY << 3 | mag << 6 | min << 8;
        auto& s = g_samplers[skey];
        if (!s)
        {
            auto addr = [](uint32_t c) {
                switch (c)
                {
                case 0: return D3D11_TEXTURE_ADDRESS_WRAP;
                case 1: return D3D11_TEXTURE_ADDRESS_MIRROR;
                case 3: case 7: return D3D11_TEXTURE_ADDRESS_MIRROR_ONCE;
                case 6: return D3D11_TEXTURE_ADDRESS_BORDER;
                default: return D3D11_TEXTURE_ADDRESS_CLAMP;
                }
            };
            D3D11_SAMPLER_DESC sd{};
            sd.Filter = D3D11_FILTER((min == 1 ? 0x10 : 0) | (mag == 1 ? 0x4 : 0) | 0x1);
            sd.AddressU = addr(clampX); sd.AddressV = addr(clampY); sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            sd.MaxLOD = D3D11_FLOAT32_MAX;
            g_dev->CreateSamplerState(&sd, &s);
        }
        *sampler = s;
        size[0] = float(t.width); size[1] = float(t.height); size[2] = float(t.depth); size[3] = 0;
        // info[0]: swizzle (bits 0-11) and the fetch constant's signed 6-bit exponent adjust (bits 12-17), which scales
        // every fetched value by 2^exp. The 360 FXAA (9545) binds the frame three times at exp 0/-1/-2 and sums the
        // fetches; ignoring the adjust made every anti-aliased edge 2-4x too bright (the light halos on players/lines).
        info[0] = t.valid ? (t.swizzle | (Flag("noexpadj") ? 0u : ((Reg(0x4800 + slot * 6 + 3) >> 13) & 0x3Fu) << 12)) : 0x688;
        info[1] = info[2] = info[3] = 0;
        if (wantCube != (t.dimension == 3) || (wantCube && !t.valid)) return wantCube ? g_blackCube : g_white;
        if (!t.valid) return g_white;
        // a 3D fetch of a 2D texture: give the shader the 2D image as a one-slice volume (helmets and others need it).
        // The stadium lights' glare sprites (PS 45B2, additive, tex0 * colour) do this while the camera moves: with the
        // colour-identity volume they drew red/yellow/green sheets over the stands, with the one-slice volume they
        // flash and streak along the light poles. For them only, read transparent black, which adds nothing
        // (flags.txt "glare2d" gives them the one-slice volume again).
        if (want3d && t.dimension < 2 && g_drawPs == 0x45B2 && g_black3d && !Flag("glare2d")) return g_black3d;
        const bool as3d = want3d && t.dimension < 2 && !Flag("no2das3d");
        if (want3d != (t.dimension == 2) && !as3d) return want3d ? g_white3d : g_white;
        if (t.dimension == 0) { /* 1D: the row as a 2D texture */ }
        // a texture a resolve wrote?
        uint32_t phys = t.address & 0x1FFFFFFF;
        Resolved* drawn = !wantCube && !as3d ? ResolvedFor(t) : nullptr;
        if (drawn && (drawn->memChecked != g_frame || drawn->frame == g_frame) && !drawn->readback && !Flag("nostaleres"))
        {
            Resolved& r = *drawn;
            r.memChecked = g_frame;
            if (MemSignature(phys, r.w * r.h * 4, r.fullSig) != r.memSig)
            {
                static int n = 0;
                if (n++ < 40) fprintf(stderr, "[render] resolve target %08X was overwritten by the CPU: using the memory again\n", phys);
                ReleaseResolved(r, false);
                g_resolved.erase(phys);
                drawn = nullptr;
            }
        }
        if (drawn)
        {
            Resolved& r = *drawn;
            // a 7e3 render target read back through a 2_10_10_10 (unorm) fetch: the shader wants the bit patterns
            if ((r.srcFormat == 3 || r.srcFormat == 12) && (t.format == 7 || t.format == 54) && Flag("packedview"))
                return PackedView(r);
            if (r.depth) // one channel holds the depth: every channel reads it
                for (uint32_t k = 0; k < 12; k += 3)
                    if ((info[0] >> k & 7) < 4) info[0] &= ~(7u << k);
            // (only where the rows are the same length: anything else is another picture in the same memory)
            if (t.dimension == 1 && t.width <= r.w && t.height <= r.h && (t.width < r.w || t.height < r.h) &&
                ((t.width + 31) & ~31u) == ((r.w + 31) & ~31u) && !Flag("nopart"))
                return PartView(r, t.width, t.height);
            return r.srv;
        }

        auto key = std::make_tuple(phys, t.format, t.width, t.height | t.depth << 16, t.pitch, uint32_t(t.tiled) | t.endian << 1 | t.dimension << 3 | uint32_t(as3d) << 6);
        auto& tex = g_textures[key];
        if (tex.checked == g_frame && (g_relaxed || tex.early != g_frame)) return tex.srv ? tex.srv : g_white;
        const bool first = tex.checked != g_frame;
        tex.checked = g_frame;
        uint32_t bytes = std::min(xenos::TextureByteSize(t), 0x20000000u - phys);
        for (auto& b : g_readbacks)
            if (b.dest < phys + bytes && phys < b.dest + ((b.destW + 31) & ~31u) * ((b.destH + 31) & ~31u) * 4) { FinishReadbacksNow(); tex.changed = g_frame; break; }
        const uint8_t* data = host::Ptr(PhysToVirt(phys));
        const bool settled = tex.changed + 60 < g_frame;
        uint64_t h;
        if (settled && g_relaxed && __atomic_load_n(&tex.early, __ATOMIC_ACQUIRE) == g_frame) h = tex.earlyHash;
        else { render::Cost cost(render::CostTexHash, bytes); h = HashBytes(data, bytes); }
        if (first && settled) g_early.next.push_back({ data, bytes, &tex.early, &tex.earlyHash });
        if (tex.srv && h == tex.hash) return tex.srv;
        tex.hash = h; tex.changed = g_frame;
        static std::vector<uint8_t> rgba; // reused: a fresh 8 MB buffer costs its page faults every time
        bool decoded; { render::Cost cost(render::CostTexDecode, uint64_t(t.width) * t.height * 4); decoded = xenos::DecodeTexture(t, rgba, false); }
        render::Cost cost(render::CostTexCreate);
        if (!decoded) return tex.srv ? tex.srv : (want3d ? g_white3d : wantCube ? g_blackCube : g_white);
        if (tex.srv) { tex.srv->Release(); tex.res->Release(); tex.srv = nullptr; tex.res = nullptr; tex.tex = nullptr; }
        if (t.dimension == 3)
        {
            // cube map: the six faces the decoder laid out one after another, with a generated mip chain
            if (t.depth != 6 || rgba.size() < size_t(t.width) * t.height * 4 * 6) return g_blackCube;
            // The game's reflection (256x256) and lighting (64x64) cube maps start as solid-white placeholders that it
            // means to overwrite with a rendering of the stadium at load; the port doesn't get that far yet, and white
            // left in place reflects and lights every player and helmet pure white. Until then: a dim reflection and a
            // moderate grey light (flags.txt "cubewhite" keeps the white).
            if (!Flag("cubewhite") && std::all_of(rgba.begin(), rgba.end(), [](uint8_t v) { return v == 255; }))
            {
                // the game's own stadium environment cube from the disc (INDOOR_ENVCUBE_CUBE, extracted to
                // ncaa14_data/envcube_256.rgba: 6 faces of 256x256 RGBA) for reflections, and a softened 64x64 copy
                // (envcube_64.rgba) for the lighting cube; resampled if the game's cube has another size
                uint32_t srcSize = t.width >= 128 ? 256u : 64u;
                static std::map<uint32_t, std::vector<uint8_t>> env;
                auto it = env.find(srcSize);
                if (it == env.end())
                {
                    std::vector<uint8_t> b(size_t(srcSize) * srcSize * 4 * 6);
                    char nm[32]; snprintf(nm, sizeof(nm), "envcube_%u.rgba", srcSize);
                    FILE* fh = _wfopen((std::filesystem::path(host::DataRoot()) / nm).wstring().c_str(), L"rb");
                    size_t got = fh ? fread(b.data(), 1, b.size(), fh) : 0;
                    if (fh) fclose(fh);
                    if (got != b.size()) b.clear();
                    it = env.emplace(srcSize, std::move(b)).first;
                }
                const std::vector<uint8_t>& e = it->second;
                const char* what = "a grey fill";
                if (!e.empty())
                {
                    for (uint32_t f = 0; f < 6; f++)
                        for (uint32_t y = 0; y < t.height; y++)
                            for (uint32_t x = 0; x < t.width; x++)
                            {
                                uint32_t sx = x * srcSize / t.width, sy = y * srcSize / t.height;
                                memcpy(&rgba[((size_t(f) * t.height + y) * t.width + x) * 4], &e[((size_t(f) * srcSize + sy) * srcSize + sx) * 4], 4);
                            }
                    what = "the disc's stadium environment cube";
                }
                else
                {
                    uint8_t v = t.width >= 128 ? 16 : 80;
                    for (size_t i = 0; i < rgba.size(); i += 4) { rgba[i] = rgba[i + 1] = rgba[i + 2] = v; rgba[i + 3] = 255; }
                }
                static int told = 0;
                if (told++ < 8) fprintf(stderr, "[render] cube map %08X %ux%u is the white placeholder: using %s\n", t.address, t.width, t.height, what);
                // flags.txt "tracering ringcube": keep the frames before the first draw that finds a white placeholder
                // cube (where the game's environment-map capture should have filled it)
                if (g_traceRing && Flag("ringcube")) g_traceRingKeep = true;
            }
            D3D11_TEXTURE2D_DESC cd{};
            cd.Width = t.width; cd.Height = t.height; cd.MipLevels = 0; cd.ArraySize = 6; cd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            cd.SampleDesc.Count = 1; cd.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
            cd.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE | D3D11_RESOURCE_MISC_GENERATE_MIPS;
            ID3D11Texture2D* ct = nullptr;
            if (FAILED(g_dev->CreateTexture2D(&cd, nullptr, &ct))) return g_blackCube;
            ct->GetDesc(&cd);
            for (UINT f = 0; f < 6; f++)
                g_ctx->UpdateSubresource(ct, D3D11CalcSubresource(0, f, cd.MipLevels), nullptr, &rgba[size_t(f) * t.width * t.height * 4], t.width * 4, 0);
            D3D11_SHADER_RESOURCE_VIEW_DESC vd{};
            vd.Format = cd.Format; vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE; vd.TextureCube.MipLevels = UINT(-1);
            if (FAILED(g_dev->CreateShaderResourceView(ct, &vd, &tex.srv))) { ct->Release(); return g_blackCube; }
            g_ctx->GenerateMips(tex.srv);
            tex.tex = ct; tex.res = ct;
            return tex.srv;
        }
        if (t.dimension == 2 || as3d)
        {
            D3D11_TEXTURE3D_DESC td{};
            td.Width = t.width; td.Height = t.height; td.Depth = as3d ? 1 : t.depth; td.MipLevels = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA init{ rgba.data(), t.width * 4, t.width * t.height * 4 };
            ID3D11Texture3D* t3 = nullptr;
            if (FAILED(g_dev->CreateTexture3D(&td, &init, &t3))) return g_white3d;
            tex.res = t3;
            g_dev->CreateShaderResourceView(t3, nullptr, &tex.srv);
            return tex.srv;
        }
        D3D11_TEXTURE2D_DESC td{};
        td.Width = t.width; td.Height = t.height; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        // textures the game gave mip levels get a full chain, built on the GPU from the top level: pixel shaders now
        // pick their level, and without the chain distant grass, crowds and lines sparkle (flags.txt "nomips": off)
        if (((fc[4] >> 6) & 15) > 0 && (t.width > 1 || t.height > 1) && !Flag("nomips"))
        {
            D3D11_TEXTURE2D_DESC md = td;
            md.MipLevels = 0; md.BindFlags |= D3D11_BIND_RENDER_TARGET; md.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
            if (SUCCEEDED(g_dev->CreateTexture2D(&md, nullptr, &tex.tex)))
            {
                { render::Cost up(render::CostTexUpload, rgba.size()); g_ctx->UpdateSubresource(tex.tex, 0, nullptr, rgba.data(), t.width * 4, 0); }
                tex.res = tex.tex;
                if (SUCCEEDED(g_dev->CreateShaderResourceView(tex.tex, nullptr, &tex.srv))) { render::Cost mips(render::CostTexMips); g_ctx->GenerateMips(tex.srv); return tex.srv; }
                tex.tex->Release(); tex.tex = nullptr; tex.res = nullptr;
            }
        }
        D3D11_SUBRESOURCE_DATA init{ rgba.data(), t.width * 4, 0 };
        if (FAILED(g_dev->CreateTexture2D(&td, &init, &tex.tex))) return g_white;
        tex.res = tex.tex;
        g_dev->CreateShaderResourceView(tex.tex, nullptr, &tex.srv);
        return tex.srv;
    }

    // ---------------------------------------------------------------- fixed-function state

    D3D11_BLEND BlendFactor(uint32_t f, bool alpha)
    {
        switch (f)
        {
        case 0: return D3D11_BLEND_ZERO;
        case 1: return D3D11_BLEND_ONE;
        case 4: return alpha ? D3D11_BLEND_SRC_ALPHA : D3D11_BLEND_SRC_COLOR;
        case 5: return alpha ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_INV_SRC_COLOR;
        case 6: return D3D11_BLEND_SRC_ALPHA;
        case 7: return D3D11_BLEND_INV_SRC_ALPHA;
        case 8: return alpha ? D3D11_BLEND_DEST_ALPHA : D3D11_BLEND_DEST_COLOR;
        case 9: return alpha ? D3D11_BLEND_INV_DEST_ALPHA : D3D11_BLEND_INV_DEST_COLOR;
        case 10: return D3D11_BLEND_DEST_ALPHA;
        case 11: return D3D11_BLEND_INV_DEST_ALPHA;
        case 12: case 14: return D3D11_BLEND_BLEND_FACTOR;
        case 13: case 15: return D3D11_BLEND_INV_BLEND_FACTOR;
        case 16: return D3D11_BLEND_SRC_ALPHA_SAT;
        default: return D3D11_BLEND_ONE;
        }
    }

    D3D11_BLEND_OP BlendOp(uint32_t op)
    {
        switch (op)
        {
        case 1: return D3D11_BLEND_OP_SUBTRACT;
        case 2: return D3D11_BLEND_OP_MIN;
        case 3: return D3D11_BLEND_OP_MAX;
        case 4: return D3D11_BLEND_OP_REV_SUBTRACT;
        default: return D3D11_BLEND_OP_ADD;
        }
    }

    ID3D11BlendState* GetBlend(const uint32_t control[4], uint32_t writeMasks)
    {
        const std::array<uint32_t, 5> key{ control[0], control[1], control[2], control[3], writeMasks };
        auto& s = g_blendStates[key];
        if (s) return s;
        D3D11_BLEND_DESC bd{};
        bd.IndependentBlendEnable = TRUE;
        for (int i = 0; i < 4; i++)
        {
            uint32_t c = control[i];
            auto& rt = bd.RenderTarget[i];
            rt.SrcBlend = BlendFactor(c & 31, false); rt.BlendOp = BlendOp((c >> 5) & 7); rt.DestBlend = BlendFactor((c >> 8) & 31, false);
            rt.SrcBlendAlpha = BlendFactor((c >> 16) & 31, true); rt.BlendOpAlpha = BlendOp((c >> 21) & 7);
            rt.DestBlendAlpha = BlendFactor((c >> 24) & 31, true);
            bool opaque = (c & 0x1FFF) == 0x0001 && ((c >> 16) & 0x1FFF) == 0x0001; // src one, add, dst zero
            rt.BlendEnable = !opaque;
            rt.RenderTargetWriteMask = UINT8((writeMasks >> (4 * i)) & 0xF);
        }
        g_dev->CreateBlendState(&bd, &s);
        return s;
    }

    D3D11_STENCIL_OP StencilOp(uint32_t op) { return D3D11_STENCIL_OP(op + 1); }

    ID3D11DepthStencilState* GetDepthState(uint32_t control, uint32_t refMask)
    {
        const std::array<uint32_t, 2> key{ control, refMask & 0xFFFF00 };
        auto& s = g_depthStates[key];
        if (s) return s;
        D3D11_DEPTH_STENCIL_DESC dd{};
        dd.DepthEnable = (control >> 1) & 1;
        dd.DepthWriteMask = (control >> 2) & 1 ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        dd.DepthFunc = D3D11_COMPARISON_FUNC(((control >> 4) & 7) + 1);
        dd.StencilEnable = control & 1;
        dd.StencilReadMask = UINT8(refMask >> 8);
        dd.StencilWriteMask = UINT8(refMask >> 16);
        dd.FrontFace.StencilFunc = D3D11_COMPARISON_FUNC(((control >> 8) & 7) + 1);
        dd.FrontFace.StencilFailOp = StencilOp((control >> 11) & 7);
        dd.FrontFace.StencilPassOp = StencilOp((control >> 14) & 7);
        dd.FrontFace.StencilDepthFailOp = StencilOp((control >> 17) & 7);
        if ((control >> 7) & 1)
        {
            dd.BackFace.StencilFunc = D3D11_COMPARISON_FUNC(((control >> 20) & 7) + 1);
            dd.BackFace.StencilFailOp = StencilOp((control >> 23) & 7);
            dd.BackFace.StencilPassOp = StencilOp((control >> 26) & 7);
            dd.BackFace.StencilDepthFailOp = StencilOp((control >> 29) & 7);
        }
        else dd.BackFace = dd.FrontFace;
        g_dev->CreateDepthStencilState(&dd, &s);
        return s;
    }

    ID3D11RasterizerState* GetRaster(uint32_t cull, bool frontCcw, bool depthClip, int32_t depthBias = 0, float slopeBias = 0.0f)
    {
        uint32_t slopeBits; memcpy(&slopeBits, &slopeBias, 4);
        auto key = std::make_tuple(cull | (frontCcw ? 4u : 0u) | (depthClip ? 8u : 0u), depthBias, slopeBits);
        auto& s = g_rasterStates[key];
        if (s) return s;
        D3D11_RASTERIZER_DESC rd{};
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = cull == 1 ? D3D11_CULL_FRONT : cull == 2 ? D3D11_CULL_BACK : D3D11_CULL_NONE;
        rd.FrontCounterClockwise = frontCcw;
        rd.DepthClipEnable = depthClip; // PA_CL_CLIP_CNTL clip_disable turns off view-volume clipping
        rd.ScissorEnable = TRUE;
        rd.DepthBias = depthBias;
        rd.SlopeScaledDepthBias = slopeBias;
        g_dev->CreateRasterizerState(&rd, &s);
        return s;
    }

    // ---------------------------------------------------------------- indices

    bool BuildIndices(uint32_t initiator, uint32_t indexBase, uint32_t indexSize, const uint32_t* imm, uint32_t immCount,
                      std::vector<uint32_t>& out, D3D11_PRIMITIVE_TOPOLOGY& topology, ID3D11GeometryShader*& gs)
    {
        uint32_t prim = initiator & 0x3F, source = (initiator >> 6) & 3, count = initiator >> 16;
        bool is32 = (initiator >> 11) & 1;
        static std::vector<uint32_t> raw; // reused: draws come from one thread
        raw.resize(count);
        if (source == 0)
        {
            uint32_t endian = indexSize >> 30;
            const uint8_t* p = host::Ptr(PhysToVirt(indexBase & 0x1FFFFFFF));
            uint32_t* __restrict to = raw.data();       // (plain loops: the compiler makes them vector code)
            if (is32)
                for (uint32_t i = 0; i < count; i++)
                {
                    uint32_t v; memcpy(&v, p + i * 4, 4);
                    if (endian == 1) v = ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);
                    else if (endian == 2) v = __builtin_bswap32(v);
                    else if (endian == 3) v = (v << 16) | (v >> 16);
                    to[i] = v;
                }
            else if (endian == 1 || endian == 2) for (uint32_t i = 0; i < count; i++) { uint16_t v; memcpy(&v, p + i * 2, 2); to[i] = __builtin_bswap16(v); }
            else for (uint32_t i = 0; i < count; i++) { uint16_t v; memcpy(&v, p + i * 2, 2); to[i] = v; }
        }
        else if (source == 1)
        {
            for (uint32_t i = 0; i < count; i++)
            {
                if (is32) raw[i] = i < immCount ? imm[i] : 0;
                else raw[i] = i / 2 < immCount ? (imm[i / 2] >> ((i & 1) * 16)) & 0xFFFF : 0;
            }
        }
        else for (uint32_t i = 0; i < count; i++) raw[i] = i;

        uint32_t offset = Reg(0x2102);
        bool reset = (Reg(0x2205) >> 21) & 1;
        uint32_t resetIndex = Reg(0x2103) & (is32 ? 0xFFFFFFFF : 0xFFFF);
        {
            uint32_t* v = raw.data();
            if (reset && source != 2) for (uint32_t i = 0; i < count; i++) { const uint32_t moved = (v[i] + offset) & 0xFFFFFF; v[i] = v[i] == resetIndex ? 0xFFFFFFFFu : moved; }
            else for (uint32_t i = 0; i < count; i++) v[i] = (v[i] + offset) & 0xFFFFFF;
        }

        gs = nullptr;
        out.clear();
        switch (prim)
        {
        case 2: topology = D3D11_PRIMITIVE_TOPOLOGY_LINELIST; out.swap(raw); break;
        case 3: topology = D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP; out.swap(raw); break;
        case 4: topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST; raw.resize(count / 3 * 3); out.swap(raw); break;
        case 6: topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP; out.swap(raw); break;
        case 5: // fan -> list
            topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
            for (uint32_t i = 1; i + 1 < count; i++) { out.push_back(raw[0]); out.push_back(raw[i]); out.push_back(raw[i + 1]); }
            break;
        case 8: topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST; gs = g_rectGs; out.assign(raw.begin(), raw.begin() + count / 3 * 3); break;
        case 13: topology = D3D11_PRIMITIVE_TOPOLOGY_LINELIST_ADJ; gs = g_quadGs; out.assign(raw.begin(), raw.begin() + count / 4 * 4); break;
        case 1: // point list: squares from a geometry shader
            if (!g_pointGs || Flag("nopoints")) return false;
            topology = D3D11_PRIMITIVE_TOPOLOGY_POINTLIST; gs = g_pointGs; out = raw; break;
        default: return false; // line loops, polygons, quad strips: not drawn
        }
        return !out.empty();
    }

    void UploadIndices(const std::vector<uint32_t>& idx)
    {
        UINT bytes = UINT(idx.size() * 4);
        if (void* to = g_indexRing.Map(bytes, g_indexAt))
        {
            memcpy(to, idx.data(), bytes);
            g_ctx->Unmap(g_indexRing.buffer, 0);
            g_ctx->IASetIndexBuffer(g_indexRing.buffer, DXGI_FORMAT_R32_UINT, g_indexAt);
            return;
        }
        if (bytes > g_indexBufferBytes)
        {
            if (g_indexBuffer) g_indexBuffer->Release();
            g_indexBufferBytes = std::max<UINT>(bytes * 2, 64 * 1024);
            D3D11_BUFFER_DESC bd{};
            bd.ByteWidth = g_indexBufferBytes; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
            bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            g_dev->CreateBuffer(&bd, nullptr, &g_indexBuffer);
        }
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(MapDiscard(g_indexBuffer, m)))
        {
            memcpy(m.pData, idx.data(), bytes);
            g_ctx->Unmap(g_indexBuffer, 0);
        }
        g_ctx->IASetIndexBuffer(g_indexBuffer, DXGI_FORMAT_R32_UINT, 0);
    }
}

bool render::Active() { return g_active; }
void render::RequestDump() { g_dumpRequested = true; }

static void DrawOnce(uint32_t initiator, uint32_t indexBase, uint32_t indexSize, const uint32_t* imm, uint32_t immCount,
                     uint64_t vsHash, const std::vector<uint32_t>& vsCode, uint64_t psHash, const std::vector<uint32_t>& psCode);
void render::Draw(uint32_t initiator, uint32_t indexBase, uint32_t indexSize, const uint32_t* imm, uint32_t immCount,
                  uint64_t vsHash, const std::vector<uint32_t>& vsCode, uint64_t psHash, const std::vector<uint32_t>& psCode)
{
    DrawOnce(initiator, indexBase, indexSize, imm, immCount, vsHash, vsCode, psHash, psCode);
    if (!g_pair) return;
    SwapSurfaces(); g_secondOfPair = true;
    DrawOnce(initiator, indexBase, indexSize, imm, immCount, vsHash, vsCode, psHash, psCode);
    SwapSurfaces(); g_secondOfPair = false;
}

// ---- volumetric lighting (volumetric.h)
namespace
{
    constexpr uint64_t kLampVs = 0xBBDCDEEDDCEA647Bull, kToneMapPs = 0x609EE2429A8687BDull, kFieldPs = 0x8A082AAF1E4789CBull;
    std::vector<volumetric::Lamp> g_lamps; float g_lampColor[3];
    uint64_t g_lampFrame = 0;                       // when the game last drew its lamps
    ID3D11ShaderResourceView* g_fieldShade = nullptr;

    // The game draws the glare of its stadium's lamps: remember where they are. (several times per frame, the same ones)
    void SeeLamps(uint32_t corners)
    {
        static uint64_t seen = 0;
        const uint32_t a = Reg(0x4800 + 95 * 2) & 0x1FFFFFFC, bytes = corners * 32;
        if (g_lampFrame == g_frame + 1 || !a || !corners || corners > 8192 || a + bytes > 0x20000000u) return;
        g_lampFrame = g_frame + 1;
        for (int k = 0; k < 3; k++) g_lampColor[k] = AsFloat(Reg(0x4000 + 4 * 4 + k));
        const uint8_t* p = host::Ptr(PhysToVirt(a));
        const uint64_t h = HashBytes(p, bytes) ^ a;
        if (h == seen) return;
        seen = h;
        std::vector<float> q(bytes / 4);
        for (size_t i = 0; i < q.size(); i++) { uint32_t v; memcpy(&v, p + 4 * i, 4); v = __builtin_bswap32(v); memcpy(&q[i], &v, 4); }
        g_lamps = volumetric::Gather(q);
        if (static uint32_t told = 0; told != corners) { told = corners; float n = 0; for (const auto& l : g_lamps) n += l.power; fprintf(stderr, "[volumetric] %g lamps in %zu places\n", n, g_lamps.size()); }
    }

    // Do the lamps shine? By day the game draws them in black. In some scenes at night it leaves them out for a while: then they still do, as long as the
    // light of the match (direction and colour, c204 and c205) is the one they were last seen in. Otherwise the air would flash in the light of the "sun".
    bool LampsLit()
    {
        static float with[6]; float now[6];
        for (int k = 0; k < 3; k++) { now[k] = AsFloat(Reg(0x4000 + 204 * 4 + k)); now[3 + k] = AsFloat(Reg(0x4000 + 205 * 4 + k)); }
        if (!g_lampFrame || g_lamps.empty() || !(g_lampColor[0] + g_lampColor[1] + g_lampColor[2] > 0.05f)) return false;
        if (g_frame + 1 - g_lampFrame < 4) { memcpy(with, now, sizeof with); return true; }
        for (int k = 0; k < 6; k++) if (!(fabsf(with[k] - now[k]) < 0.002f)) return false;
        return true;
    }

    // ---- ray traced reflections (reflections.h)
    struct Camera { float right[4], up[4], back[4], lens[4], clip[4][4]; };
    bool ReadCamera(Camera& c)                      // from the game's shared vertex constants
    {
        auto V = [](uint32_t i, int k) { return AsFloat(Reg(0x4000 + i * 4 + k)); };
        for (int k = 0; k < 4; k++) { c.right[k] = V(176, k); c.up[k] = V(177, k); c.back[k] = V(178, k); for (int i = 0; i < 4; i++) c.clip[i][k] = V(156 + i, k); }
        c.lens[0] = V(160, 0); c.lens[1] = V(161, 1); c.lens[2] = V(162, 2); c.lens[3] = V(163, 2);
        return V(162, 3) == -1 && c.lens[0] > 0 && c.lens[1] > 0 && c.lens[2] < -0.9f && c.lens[3] < 0;
    }
    reflections::History& SceneHistory() { static reflections::History h(g_compile); return h; }
    uint64_t g_rainFrame = 0;                           // when the last drops fell
    float g_rain = 1;                                   // how hard: 1 = the game's heavy rain
    void SeeRain(uint32_t corners)
    {
        static uint32_t sum = 0; static uint64_t at = 0;
        if (g_secondOfPair) return;
        if (at != g_frame) { if (sum) g_rain = std::clamp(sum / 24000.0f, 0.0f, 1.0f); sum = 0; at = g_frame; }
        sum += corners; g_rainFrame = g_frame + 1;
    }
    Camera g_sceneCamera; uint64_t g_sceneFrame = 0;    // what SceneHistory holds, and since when
    bool WantReflections() { return g_reflections != (Flag("refpair") && g_secondOfPair); }

    void KeepScene()
    {
        Resolved *color = nullptr, *depth = nullptr;
        for (uint32_t slot = 0; slot < 2; slot++)
        {
            uint32_t fc[6]; for (int k = 0; k < 6; k++) fc[k] = Reg(0x4800 + slot * 6 + k);
            if (Resolved* r = ResolvedFor(xenos::ParseTextureFetch(fc)); r && r->w == 1280 && r->h == 720) (r->depth ? depth : color) = r;
        }
        Camera c;
        if (!color || !depth || !ReadCamera(c)) return;
        g_gpuTimer.Note("before reflections");
        if (SceneHistory().Keep(g_dev, g_ctx, color->srv, depth->srv, c.lens)) { g_sceneCamera = c; g_sceneFrame = g_frame + 1; }
        g_gpuTimer.Note("reflections: keep the scene");
        if (g_sceneFrame != g_frame + 1 || !WantReflections()) return;

        // the wet field: ten seconds after the last drop it counts as dry
        if (!Flag("wet") && !(g_rainFrame && g_frame + 1 - g_rainFrame < 600)) return;
        reflections::WetConstants w{};
        memcpy(w.ray.right, c.right, 16); memcpy(w.ray.up, c.up, 16); memcpy(w.ray.back, c.back, 16); memcpy(w.ray.lens, c.lens, 16); memcpy(w.ray.old, c.clip, 64);
        w.ray.size[2] = 1; w.ray.size[3] = Flag("refshow");
        float tune[4] = { 1.5f, 0.045f, 1.4f, 0.07f };
        if (size_t at = g_flags.find("wetk:"); at != std::string::npos) sscanf(g_flags.c_str() + at + 5, "%f:%f:%f:%f", tune, tune + 1, tune + 2, tune + 3);   // tests: how wet, roughness, lamps, their width
        w.wet[0] = tune[0] * (0.6f + 0.4f * g_rain); w.wet[1] = tune[1]; w.wet[3] = tune[3];
        if (LampsLit())
        {
            const size_t n = std::min<size_t>(g_lamps.size(), volumetric::kLamps);
            w.wet[2] = float(n);
            for (size_t i = 0; i < n; i++) { memcpy(w.lamp[i], g_lamps[i].place, 12); w.lamp[i][3] = g_lamps[i].power / g_lamps[0].power; }
            for (int k = 0; k < 3; k++) w.lampColor[k] = g_lampColor[k] * tune[2];
        }
        D3D11_TEXTURE2D_DESC d; color->tex->GetDesc(&d);
        static reflections::WetField field(g_compile);
        if (static bool told = false; !told) { told = true; fprintf(stderr, "[reflections] wet field, rain %.2f, %g lamps (%.2f %.2f %.2f)\n", g_rain, w.wet[2], w.lampColor[0], w.lampColor[1], w.lampColor[2]); }
        if (field.Draw(g_dev, g_ctx, SceneHistory().srv, depth->srv, color->rtv, d.Width, d.Height, w)) color->version++;
        g_gpuTimer.Note("reflections: wet field");
    }

    // Before a draw whose shader follows reflected rays
    void BindReflections(bool mainView)             // (not the stadium's video board, which is a smaller picture from elsewhere)
    {
        static ID3D11Buffer* buffer = nullptr;
        if (!buffer) { D3D11_BUFFER_DESC bd{ sizeof(reflections::Constants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 }; g_dev->CreateBuffer(&bd, nullptr, &buffer); }
        reflections::Constants k{}; Camera c;
        if (mainView && WantReflections() && g_sceneFrame && g_frame + 1 - g_sceneFrame <= 2 && ReadCamera(c))
        {
            // after a cut the last picture shows something else
            float moved = 0, turned = 0;
            for (const auto& [a, b] : { std::pair{ c.right, g_sceneCamera.right }, std::pair{ c.up, g_sceneCamera.up }, std::pair{ c.back, g_sceneCamera.back } }) moved += (a[3] - b[3]) * (a[3] - b[3]), turned += a[2] * b[2];
            if (moved < 9 && turned > 0.95f)
            {
                memcpy(k.right, c.right, 16); memcpy(k.up, c.up, 16); memcpy(k.back, c.back, 16); memcpy(k.lens, c.lens, 16); memcpy(k.old, g_sceneCamera.clip, 64);
                k.size[0] = 1.0f / Scaled(1280, g_scale); k.size[1] = 1.0f / Scaled(720, g_scale); k.size[2] = 1.5f; k.size[3] = Flag("refshow");
                if (size_t at = g_flags.find("refgain:"); at != std::string::npos) sscanf(g_flags.c_str() + at + 8, "%f", &k.size[2]);      // tests
                static bool told = false; if (!told) { told = true; fprintf(stderr, "[reflections] first rays\n"); }
            }
        }
        static reflections::Constants last{}; static bool filled = false;
        if (!filled || memcmp(&last, &k, sizeof k)) { last = k; filled = true; g_ctx->UpdateSubresource(buffer, 0, nullptr, &k, 0, 0); }
        g_ctx->PSSetConstantBuffers(5, 1, &buffer);
        ID3D11ShaderResourceView* srv = SceneHistory().srv; g_ctx->PSSetShaderResources(60, 1, &srv);
    }

    // The scene is finished and its depth copied; the draw that comes next reads both.
    void LightTheAir()
    {
        Resolved *color = nullptr, *depth = nullptr;
        for (uint32_t slot = 0; slot < 2; slot++)
        {
            uint32_t fc[6]; for (int k = 0; k < 6; k++) fc[k] = Reg(0x4800 + slot * 6 + k);
            const xenos::TextureInfo t = xenos::ParseTextureFetch(fc);
            if (Resolved* r = ResolvedFor(t); r && r->w == 1280 && r->h == 720) (r->depth ? depth : color) = r;
        }
        auto V = [](uint32_t i, int k) { return AsFloat(Reg(0x4000 + i * 4 + k)); };    // the game's shared vertex constants
        volumetric::Constants c{};
        for (int k = 0; k < 4; k++) { c.right[k] = V(176, k); c.up[k] = V(177, k); c.back[k] = V(178, k); }
        c.lens[0] = V(160, 0); c.lens[1] = V(161, 1); c.lens[2] = V(162, 2); c.lens[3] = V(163, 2);
        if (!color || !depth || V(162, 3) != -1 || !(c.lens[0] > 0) || !(c.lens[1] > 0) || !(c.lens[2] < -0.9f) || !(c.lens[3] < 0))
        {
            static int told = 0;
            if (told++ < 5) fprintf(stderr, "[volumetric] nothing done: colour %d depth %d lens %g %g %g %g %g\n", color != nullptr, depth != nullptr, c.lens[0], c.lens[1], c.lens[2], c.lens[3], V(162, 3));
            return;
        }

        float tune[3] = { 1, 1, 1 };
        if (size_t at = g_flags.find("vol:"); at != std::string::npos) sscanf(g_flags.c_str() + at + 4, "%f:%f:%f", tune, tune + 1, tune + 2);    // tests: haze, sun, lamps
        static const auto start = std::chrono::steady_clock::now();
        const bool lamps = LampsLit();
        if (lamps)
        {
            c.lamps = uint32_t(std::min<size_t>(g_lamps.size(), volumetric::kLamps));
            for (uint32_t i = 0; i < c.lamps; i++) c.lamp[i] = g_lamps[i];
            // How much of it reaches the air over midfield: under a roof the lamps hang much nearer, and the same strength would be fog
            float middle = 0; for (const auto& l : g_lamps) middle += l.power / (l.place[0] * l.place[0] + (l.place[1] - 20) * (l.place[1] - 20) + l.place[2] * l.place[2] + 300);
            const float each = std::clamp(powf(0.0083f / std::max(middle, 1e-5f), 0.8f), 0.1f, 1.5f);      // (0.0083: Falcon Stadium)
            if (static size_t told = 0; told != g_lamps.size()) { told = g_lamps.size(); fprintf(stderr, "[volumetric] light over midfield %.4f, strength %.2f\n", middle, each); }
            for (int k = 0; k < 3; k++) c.lampColor[k] = g_lampColor[k] * tune[2] * 120 * each;
        }
        else
        {
            const float n = sqrtf(V(204, 0) * V(204, 0) + V(204, 1) * V(204, 1) + V(204, 2) * V(204, 2));
            if (!(n > 0.9f && n < 1.1f) || V(204, 1) < 0.02f) return;
            for (int k = 0; k < 3; k++) { c.sun[k] = V(204, k) / n; c.sunColor[k] = V(205, k); }
            if (size_t at = g_flags.find("volsun:"); at != std::string::npos)       // tests: the sun somewhere else
            {
                float d[3] = { 0, 1, 0 }; sscanf(g_flags.c_str() + at + 7, "%f:%f:%f", d, d + 1, d + 2);
                const float m = std::max(1e-3f, sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]));
                for (int k = 0; k < 3; k++) c.sun[k] = d[k] / m;
            }
            c.sun[3] = tune[1] * std::clamp(V(207, 0), 0.0f, 6.0f) * 0.026f;
            // where the sun is on the picture
            const float x = c.sun[0] * c.right[0] + c.sun[1] * c.up[0] + c.sun[2] * c.back[0], y = c.sun[0] * c.right[1] + c.sun[1] * c.up[1] + c.sun[2] * c.back[1],
                        z = -(c.sun[0] * c.right[2] + c.sun[1] * c.up[2] + c.sun[2] * c.back[2]);
            if (z > 0.05f)
            {
                c.sunAt[0] = (x / z * c.lens[0] + 1) / 2; c.sunAt[1] = (1 - y / z * c.lens[1]) / 2;
                const float out = std::max(fabsf(c.sunAt[0] - 0.5f), fabsf(c.sunAt[1] - 0.5f)) - 0.5f;
                c.sunAt[2] = std::clamp(1 - out / 0.5f, 0.0f, 1.0f); c.sunAt[3] = c.lens[1] / c.lens[0];
            }
        }
        c.sunColor[3] = 0.0022f * tune[0];
        c.most = 0.5f;
        if (size_t at = g_flags.find("volmost:"); at != std::string::npos) sscanf(g_flags.c_str() + at + 8, "%f", &c.most);          // tests
        c.lampColor[3] = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
        D3D11_TEXTURE2D_DESC d; color->tex->GetDesc(&d);
        static volumetric::Pass pass(g_compile);
        static uint64_t said = 0;
        if (g_frame > said + 600)
        {
            said = g_frame;
            fprintf(stderr, "[volumetric] %u lights (%.2f %.2f %.2f), sun %.2f from (%.2f %.2f %.2f) colour (%.2f %.2f %.2f), shade %d; c204.w %.3f c205.w %.3f c207 (%.3f %.3f %.3f %.3f)\n", c.lamps, g_lampColor[0], g_lampColor[1], g_lampColor[2],
                c.sun[3], c.sun[0], c.sun[1], c.sun[2], c.sunColor[0], c.sunColor[1], c.sunColor[2], g_fieldShade != nullptr, V(204, 3), V(205, 3), V(207, 0), V(207, 1), V(207, 2), V(207, 3));
        }
        g_gpuTimer.Note("before volumetric light");
        if (pass.Draw(g_dev, g_ctx, { depth->srv, color->srv, color->rtv, d.Width, d.Height, g_fieldShade }, c)) color->version++;
        g_gpuTimer.Note("volumetric light");
    }
}

static void DrawOnce(uint32_t initiator, uint32_t indexBase, uint32_t indexSize, const uint32_t* imm, uint32_t immCount,
                     uint64_t vsHash, const std::vector<uint32_t>& vsCode, uint64_t psHash, const std::vector<uint32_t>& psCode)
{
    if (!Init()) return;
    uint32_t mode = Reg(0x2208) & 7;
    if (mode == 6)
    {
        g_stResolves++;
        if (g_trace) fprintf(g_trace, "#%u RESOLVE copy_control=%08X dest=%08X pitch=%08X scissor=%08X-%08X surface=%08X color%u=%08X\n", g_traceDraw++,
            Reg(0x2318), Reg(0x2319), Reg(0x231A), Reg(0x2081), Reg(0x2082), Reg(0x2000), Reg(0x2318) & 7, Reg(ColorInfoReg(Reg(0x2318) & 3)));
        { render::Cost cost(render::CostResolve); Resolve(); }
        return;
    }
    if (mode != 4 && mode != 5) { g_stOther++; return; }
    if ((initiator >> 16) == 0 || vsCode.empty() || psCode.empty()) return;
    uint32_t pitch = Reg(0x2000) & 0x3FFF;
    if (!pitch) return;

    // debug: flags.txt "skip:XXXX" skips draws whose pixel shader hash starts with XXXX, "skipvs:XXXX" the same by vertex shader
    if (FlagText("skip"))
    {
        char k1[24], k2[24];
        snprintf(k1, sizeof(k1), "skip:%04X", unsigned(psHash >> 48));
        snprintf(k2, sizeof(k2), "skipvs:%04X", unsigned(vsHash >> 48));
        if (g_flags.find(k1) != std::string::npos || g_flags.find(k2) != std::string::npos) { g_stOther++; return; }
    }
    // Draws into offscreen targets (anything but the 1280-wide frame) compile their shaders before drawing instead of
    // being skipped while the compile runs: the game's load-time composites (field paint 1024x2048, uniforms, faces)
    // are drawn once, resolved and then compressed by the CPU, so a skipped draw left the field black for good.
    // flags.txt "asyncoffscreen" restores the old behaviour.
    const bool syncCompile = pitch != 1280 && !Flag("asyncoffscreen");
    g_relaxed = (pitch == 1280 || mode == 5) && !Flag("noearly");
    auto* vs = GetShader(g_vsCache, vsHash, vsCode, 0, syncCompile);
    auto* ps = GetShader(g_psCache, psHash, psCode, 1, syncCompile);
    if (!vs || !ps)
    {
        g_stNoShader++;
        if (g_trace) fprintf(g_trace, "#%u skipped (shader %s) vs=%016llX ps=%016llX pitch=%u\n", g_traceDraw++, !vs ? "vs" : "ps",
            (unsigned long long)vsHash, (unsigned long long)psHash, pitch);
        return;
    }

    static std::vector<uint32_t> indices; // reused: draws come from one thread
    D3D11_PRIMITIVE_TOPOLOGY topology;
    ID3D11GeometryShader* gs;
    if (!BuildIndices(initiator, indexBase, indexSize, imm, immCount, indices, topology, gs)) { g_stNoPrim++; if (g_trace) fprintf(g_trace, "#%u skipped prim=%u count=%u\n", g_traceDraw++, initiator & 0x3F, initiator >> 16); return; }

    if (vsHash == kLampVs) SeeLamps(initiator >> 16);
    if (psHash == reflections::kRainPs) SeeRain(initiator >> 16);
    if (psHash == kToneMapPs && (g_reflections || Flag("refpair"))) KeepScene();
    if (psHash == kToneMapPs && g_volumetric != (Flag("volpair") && g_secondOfPair)) LightTheAir();

    // ---- render targets
    ID3D11RenderTargetView* rtvs[4] = {};
    ColorTarget* boundColors[4] = {};
    DepthTarget* boundDepth = nullptr;
    uint32_t colorMask = Reg(0x2104), writeMasks = 0;
    uint32_t usedRows = UsedRows(pitch, (Reg(0x2082) >> 16) & 0x7FFF);
    // screen-space rectangles with no scissor (EDRAM clears): their real extent comes from the vertex positions
    if ((Reg(0x2082) >> 16 & 0x7FFF) >= 0x2000 && (Reg(0x2206) & 0x13F) == 0x100 && vs->info.firstFetchSlot >= 0 &&
        (vs->info.firstFetchFormat == 57 || vs->info.firstFetchFormat == 38 || vs->info.firstFetchFormat == 37))
    {
        uint32_t slot = uint32_t(vs->info.firstFetchSlot);
        uint32_t d0 = Reg(0x4800 + slot * 2), d1 = Reg(0x4800 + slot * 2 + 1);
        uint32_t addr = d0 & 0x1FFFFFFC, endian = d1 & 3, bytes = ((d1 >> 2) & 0xFFFFFF) * 4;
        uint32_t stride = vs->info.firstFetchStride * 4, off = vs->info.firstFetchOffset * 4;
        if (addr && stride && bytes)
        {
            float maxY = 0;
            for (uint32_t idx : indices)
            {
                uint32_t a = idx * stride + off + 4;
                if (a + 4 > bytes) continue;
                uint32_t raw = *(const uint32_t*)host::Ptr(PhysToVirt(addr) + a);
                uint32_t v = endian == 2 ? __builtin_bswap32(raw) : endian == 1 ? ((raw & 0x00FF00FFu) << 8 | (raw >> 8 & 0x00FF00FFu)) :
                             endian == 3 ? (raw << 16 | raw >> 16) : raw;
                float y; memcpy(&y, &v, 4);
                if (y > maxY && y < 8192.0f) maxY = y;
            }
            if (maxY >= 1.0f) usedRows = std::min(uint32_t(std::ceil(maxY)), kRtHeight);
        }
    }
    // a draw through the viewport transform can't reach below the viewport: don't claim EDRAM tiles past it (an
    // unbounded scissor otherwise claims a whole 16:9 surface, and other surfaces would copy those tiles as garbage)
    if ((Reg(0x2206) & 0xC) == 0xC && !Flag("novprows"))
    {
        float ys = AsFloat(Reg(0x2111)), yo = AsFloat(Reg(0x2112));
        if ((Reg(0x2205) >> 16) & 1) yo += float(int32_t((Reg(0x2080) >> 16) << 17) >> 17);
        float bottom = yo + std::fabs(ys);
        if (bottom >= 1.0f && bottom < 8192.0f) usedRows = std::min(usedRows, std::max(1u, uint32_t(std::ceil(bottom))));
    }
    if (mode == 4)
        for (uint32_t i = 0; i < 4; i++)
        {
            uint32_t m = (colorMask >> (4 * i)) & 0xF;
            if (!m || !(ps->info.colorTargets & (1u << i))) continue;
            if (ColorTarget* c = GetColor(Reg(ColorInfoReg(i)) & 0xFFF, pitch))
            {
                uint32_t fmt = (Reg(ColorInfoReg(i)) >> 16) & 0xF;
                SyncAliases(c, nullptr, usedRows, AliasKind(fmt));
                c->format = fmt; rtvs[i] = c->rtv; boundColors[i] = c; writeMasks |= m << (4 * i);
                if (i == 0 && pitch == g_frontWidth) g_mainRt = c;
            }
        }
    uint32_t depthControl = Reg(0x2200);
    ID3D11DepthStencilView* dsv = nullptr;
    if (depthControl & 7)
        if (DepthTarget* d = GetDepth(Reg(0x2002) & 0xFFF, pitch)) { SyncAliases(nullptr, d, usedRows, 3); dsv = d->dsv; boundDepth = d; }
    if (!dsv || Flag("nodepth")) depthControl &= ~7u;
    if (FlagText("nodepth:")) { char k[24]; snprintf(k, sizeof(k), "nodepth:%04X", unsigned(psHash >> 48)); if (FlagLookup(k)) depthControl &= ~7u; } // debug: no depth test for one pixel shader
    bool memexport = (vs->info.memexport || ps->info.memexport) && g_expUav && !Flag("nomemexport");
    if (memexport)
    {
        D3D11_BOX zb{ 0, 0, 0, 64, 1, 1 };
        g_ctx->CopySubresourceRegion(g_expBuf, 0, 0, 0, 0, g_expZero, 0, &zb);
        UINT initial = 0;
        g_ctx->OMSetRenderTargetsAndUnorderedAccessViews(4, rtvs, dsv, 4, 1, &g_expUav, &initial);
    }
    else g_ctx->OMSetRenderTargets(4, rtvs, dsv);

    // ---- fixed-function state
    uint32_t blend[4] = { Reg(0x2201), Reg(0x2209), Reg(0x220A), Reg(0x220B) };
    float blendFactor[4] = { AsFloat(Reg(0x2105)), AsFloat(Reg(0x2106)), AsFloat(Reg(0x2107)), AsFloat(Reg(0x2108)) };
    g_ctx->OMSetBlendState(GetBlend(blend, writeMasks), blendFactor, 0xFFFFFFFF);
    uint32_t refMask = Reg(0x210D);
    g_ctx->OMSetDepthStencilState(GetDepthState(depthControl, refMask), refMask & 0xFF);
    uint32_t modeCntl = Reg(0x2205);
    uint32_t cull = modeCntl & 3;
    if (cull == 3) return;
    uint32_t prim = initiator & 0x3F;
    if (prim == 8 || prim == 13 || Flag("nocull")) cull = 0;
    // polygon offset (decals such as the kick-aim arrow, which lies on the field): PA_SU_SC_MODE_CNTL bit 11 front / bit 12 back
    // enable, PA_SU_POLY_OFFSET_FRONT/BACK_SCALE/OFFSET. The offset is in depth units (x 2^24 for D24 depth, as Xenia does);
    // the scale is in 1/16 units. D3D11 has one bias for both faces: use the front one when enabled, else the back one.
    int32_t depthBias = 0; float slopeBias = 0.0f;
    if (((modeCntl >> 11) & 3) && !Flag("nopolyoffset"))
    {
        uint32_t base = ((modeCntl >> 11) & 1) ? 0x2380 : 0x2382;
        slopeBias = AsFloat(Reg(base)) * (1.0f / 16.0f) * ScaleOf(pitch); // (a smaller pixel spans less depth)
        depthBias = int32_t(AsFloat(Reg(base + 1)) * 16777216.0f);
    }
    if (FlagText("zbias:"))
    { // debug: flags.txt "zbias:XXXX:N" adds N to the depth bias of draws with that pixel shader
        char k[24]; snprintf(k, sizeof(k), "zbias:%04X:", unsigned(psHash >> 48));
        size_t at = g_flags.find(k);
        if (at != std::string::npos) depthBias += atoi(g_flags.c_str() + at + strlen(k));
    }
    g_lastDepthBias = depthBias; g_lastSlopeBias = slopeBias;
    g_ctx->RSSetState(GetRaster(cull, !((modeCntl >> 2) & 1), !((Reg(0x2204) >> 16) & 1), depthBias, slopeBias));
    const float scale = ScaleOf(pitch);
    D3D11_VIEWPORT vp{ 0, 0, float(pitch) * scale, float(kRtHeight) * scale, 0, 1 };
    g_ctx->RSSetViewports(1, &vp);
    uint32_t tl = Reg(0x2081), br = Reg(0x2082);
    D3D11_RECT sc{ LONG(tl & 0x7FFF), LONG((tl >> 16) & 0x7FFF), LONG(br & 0x7FFF), LONG((br >> 16) & 0x7FFF) };
    if (scale != 1.0f)
    {
        auto up = [scale](LONG v) { return LONG(float(v) * scale + 0.5f); };
        const D3D11_RECT big{ up(sc.left), up(sc.top), up(sc.right), up(sc.bottom) };
        g_ctx->RSSetScissorRects(1, &big);
    }
    else g_ctx->RSSetScissorRects(1, &sc);

    // ---- constants
    // ALU constants 0x4000-0x47FF, then boolean 0x4900-0x4907 and loop 0x4908-0x4927 constants: registers 0x4900-0x4927
    // are contiguous, so this is two byte-swapping copies straight from the register file. Upload only when they changed
    // since the last draw (consecutive draws often share them; each upload is 8 KB).
    D3D11_MAPPED_SUBRESOURCE m;
    {
        static uint64_t uploadedFrame = ~0ull; // and once per frame whatever happened
        // only the blocks of 16 the two shaders read (a skinned mesh: all of the vertex half); the rest is left as it is
        static uint32_t uploadedBlocks = 0;
        const uint32_t blocks = Flag("allconsts") ? ~0u : vs->info.constantBlocks | ps->info.constantBlocks;
        if (render::g_constantsDirty || uploadedFrame != g_frame || (blocks & ~uploadedBlocks))
        {
            void* to = g_ctx1 ? g_constRing.Map((2048 + 40) * 4, g_constAt) : SUCCEEDED(MapDiscard(g_cbConst, m)) ? m.pData : nullptr;
            if (to)
            {
                uint32_t* __restrict out = (uint32_t*)to;
                const uint32_t* __restrict regs = (const uint32_t*)host::Ptr(0x7FC80000);
                for (uint32_t b = 0; b < 32; b++)
                    if (blocks >> b & 1)
                        for (uint32_t i = b * 64; i < b * 64 + 64; i++) out[i] = __builtin_bswap32(regs[0x4000 + i]);
                for (uint32_t i = 0; i < 40; i++) out[2048 + i] = __builtin_bswap32(regs[0x4900 + i]);
                g_ctx->Unmap(g_ctx1 ? g_constRing.buffer : g_cbConst, 0);
                render::g_constantsDirty = false;
                uploadedFrame = g_frame; uploadedBlocks = blocks;
            }
        }
    }
    SysConstants sys{};
    for (uint32_t i = 0; i < 4; i++)
    {
        uint32_t fmt = (Reg(ColorInfoReg(i)) >> 16) & 0xF;
        float lo, hi;
        switch (fmt)
        {
        case 0: case 1: case 2: case 10: lo = 0.0f; hi = 1.0f; break;     // 8_8_8_8 (+gamma), 2_10_10_10
        case 3: case 12: lo = 0.0f; hi = 31.875f; break;                  // 2_10_10_10_FLOAT (7e3)
        case 4: case 5: lo = -32.0f; hi = 32.0f; break;                   // 16_16(_16_16) fixed point
        case 6: case 7: lo = -65504.0f; hi = 65504.0f; break;             // 16-bit float
        default: lo = -3.0e38f; hi = 3.0e38f; break;                       // 32-bit float
        }
        if (Flag("noclamp")) { lo = -3.0e38f; hi = 3.0e38f; }
        for (int k = 0; k < 4; k++) { sys.clampLo[i][k] = lo; sys.clampHi[i][k] = hi; }
    }
    {
        uint32_t vte = Reg(0x2206);
        float xs = vte & 1 ? AsFloat(Reg(0x210F)) : 1.0f, xo = vte & 2 ? AsFloat(Reg(0x2110)) : 0.0f;
        float ys = vte & 4 ? AsFloat(Reg(0x2111)) : 1.0f, yo = vte & 8 ? AsFloat(Reg(0x2112)) : 0.0f;
        float zs = vte & 16 ? AsFloat(Reg(0x2113)) : 1.0f, zo = vte & 32 ? AsFloat(Reg(0x2114)) : 0.0f;
        if ((modeCntl >> 16) & 1) // window offset
        {
            uint32_t wo = Reg(0x2080);
            int ox = int32_t(wo << 17) >> 17, oy = int32_t((wo >> 16) << 17) >> 17;
            xo += float(ox); yo += float(oy);
        }
        if (!(Reg(0x2302) & 1)) { xo += 0.5f; yo += 0.5f; } // D3D9-style pixel centres
        sys.viewport[0] = xs; sys.viewport[1] = ys; sys.viewport[2] = xo; sys.viewport[3] = yo;
        sys.depth[0] = zs; sys.depth[1] = zo; sys.depth[2] = (vte >> 8) & 1 ? 1.0f : 0.0f; sys.depth[3] = (vte >> 9) & 1 ? 1.0f : 0.0f;
        sys.target[0] = 2.0f / float(pitch); sys.target[1] = -2.0f / float(kRtHeight);
        uint32_t cc = Reg(0x2202);
        sys.target[2] = AsFloat(Reg(0x210E));
        sys.target[3] = (cc & 8) ? float(cc & 7) : 8.0f;
        // SQ_PROGRAM_CNTL (0x2180) bit 18 param_gen, SQ_CONTEXT_MISC (0x2181) bits 8-15 param_gen_pos
        bool pgen = (Reg(0x2180) >> 18) & 1;
        sys.pgen[0] = pgen && !Flag("nopgen") ? float((Reg(0x2181) >> 8) & 0xFF) : -1.0f;
        sys.pgen[1] = (Reg(0x2302) & 1) ? 0.0f : 0.5f; // D3D9 pixel centres: integer coordinates
        sys.pgen[2] = (initiator & 0x3F) == 1 ? 1.0f : 0.0f;
        sys.pgen[3] = float((Reg(0x2280) >> 16) & 0xFFFF) / 8.0f; // PA_SU_POINT_SIZE: half width, 12.4 fixed -> diameter in pixels
        if (pgen) { static int n = 0; if (n++ < 5) fprintf(stderr, "[render] pixel shader parameter generation into r%u%s\n", (Reg(0x2181) >> 8) & 0xFF, scale != 1.0f ? " (positions are not adjusted for NCAA_SCALE)" : ""); }
    }
    ID3D11ShaderResourceView* vbs[96] = {};
    uint32_t nvb = 0;
    for (uint32_t slot : vs->info.vertexFetchSlots)
    {
        uint32_t endian = 0;
        vbs[nvb] = GetVertexBuffer(slot, endian);
        sys.vfetch[nvb][0] = endian;
        nvb++;
    }
    ID3D11ShaderResourceView* textures[32] = {};
    ID3D11SamplerState* samplers[16] = {};
    uint32_t maxTex = 0;
    auto bindTextures = [&](const std::vector<uint32_t>& slots) {
        for (uint32_t slot : slots)
        {
            if (slot >= 32 || textures[slot]) continue;
            ID3D11SamplerState* s = nullptr;
            bool is3d = std::find(vs->info.texture3dSlots.begin(), vs->info.texture3dSlots.end(), slot) != vs->info.texture3dSlots.end() ||
                        std::find(ps->info.texture3dSlots.begin(), ps->info.texture3dSlots.end(), slot) != ps->info.texture3dSlots.end();
            bool isCube = std::find(vs->info.textureCubeSlots.begin(), vs->info.textureCubeSlots.end(), slot) != vs->info.textureCubeSlots.end() ||
                          std::find(ps->info.textureCubeSlots.begin(), ps->info.textureCubeSlots.end(), slot) != ps->info.textureCubeSlots.end();
            g_drawPs = unsigned(psHash >> 48);
            textures[slot] = GetTexture(slot, sys.texSize[slot], sys.texInfo[slot], &s, is3d, isCube);
            if (isCube) is3d = true; // (the 2D debug overrides below don't apply to cube slots)
            // debug: flags.txt "tw:XXXX:N" (XXXX = first 4 hex digits of the pixel shader hash) binds white to slot N
            if (FlagText("tw:") && !is3d)
            {
                char k1[32], k2[32];
                snprintf(k1, sizeof(k1), "tw:%04X:%u ", unsigned(psHash >> 48), slot);
                snprintf(k2, sizeof(k2), "tw:%04X:* ", unsigned(psHash >> 48));
                if ((g_flags + " ").find(k1) != std::string::npos || (g_flags + " ").find(k2) != std::string::npos)
                { textures[slot] = g_white; sys.texInfo[slot][0] = 0x688; }
            }
            // flags.txt "tc:XXXX:N:RRGGBB": bind a 1x1 texture of that colour to slot N of that pixel shader (stopgap for
            // a texture that comes out empty, e.g. the field paint: tc:8A08:5:<grass green>)
            if (FlagText("tc:") && !is3d)
            {
                char k[32];
                snprintf(k, sizeof(k), "tc:%04X:%u:", unsigned(psHash >> 48), slot);
                size_t at = g_flags.find(k);
                if (at != std::string::npos)
                {
                    uint32_t rgb = uint32_t(strtoul(g_flags.c_str() + at + strlen(k), nullptr, 16));
                    static std::map<uint32_t, ID3D11ShaderResourceView*> solid;
                    ID3D11ShaderResourceView*& v = solid[rgb];
                    if (!v)
                    {
                        uint32_t px = 0xFF000000u | (rgb & 0xFF) << 16 | (rgb & 0xFF00) | (rgb >> 16 & 0xFF); // RGBA8 bytes R,G,B,A
                        D3D11_TEXTURE2D_DESC td{ 1, 1, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
                        D3D11_SUBRESOURCE_DATA sd{ &px, 4, 4 };
                        ID3D11Texture2D* t = nullptr;
                        if (SUCCEEDED(g_dev->CreateTexture2D(&td, &sd, &t))) { g_dev->CreateShaderResourceView(t, nullptr, &v); t->Release(); }
                    }
                    if (v) { textures[slot] = v; sys.texInfo[slot][0] = 0x688; }
                }
            }
            // flags.txt "tf:XXXX:N:NAME": bind ncaa14_data\fields\NAME.bc1 (a team's 1024x2048 field paint, DXT1, linear,
            // exported from qkl_fe2ig.AST) to slot N of that pixel shader, in place of the field the game builds at load
            if (FlagText("tf:") && !is3d)
            {
                char k[32];
                snprintf(k, sizeof(k), "tf:%04X:%u:", unsigned(psHash >> 48), slot);
                size_t at = g_flags.find(k);
                if (at != std::string::npos)
                {
                    size_t b = at + strlen(k);
                    std::string name = g_flags.substr(b, g_flags.find_first_of(" \r\n\t", b) - b);
                    if (name == "AUTO") name = host::CurrentField(); // the field the game itself loaded
                    if (name.empty()) goto noField;
                    static std::map<std::string, ID3D11ShaderResourceView*> fields;
                    auto it = fields.find(name);
                    if (it == fields.end())
                    {
                        ID3D11ShaderResourceView* v = nullptr;
                        const uint32_t W = 1024, H = 2048;
                        std::vector<uint8_t> bc(size_t(W / 4) * (H / 4) * 8);
                        std::filesystem::path fp = std::filesystem::path(host::DataRoot()) / "fields" / (name + ".bc1");
                        FILE* fh = _wfopen(fp.wstring().c_str(), L"rb");
                        size_t got = fh ? fread(bc.data(), 1, bc.size(), fh) : 0;
                        if (fh) fclose(fh);
                        if (got == bc.size())
                        {
                            std::vector<uint32_t> px(size_t(W) * H);
                            for (uint32_t by = 0; by < H / 4; by++)
                                for (uint32_t bx = 0; bx < W / 4; bx++)
                                {
                                    const uint8_t* q = &bc[(size_t(by) * (W / 4) + bx) * 8];
                                    uint32_t c0 = q[0] | q[1] << 8, c1 = q[2] | q[3] << 8;
                                    uint32_t bits = q[4] | q[5] << 8 | q[6] << 16 | uint32_t(q[7]) << 24;
                                    int r[4], g[4], bl[4];
                                    r[0] = (c0 >> 11 & 31) * 255 / 31; g[0] = (c0 >> 5 & 63) * 255 / 63; bl[0] = (c0 & 31) * 255 / 31;
                                    r[1] = (c1 >> 11 & 31) * 255 / 31; g[1] = (c1 >> 5 & 63) * 255 / 63; bl[1] = (c1 & 31) * 255 / 31;
                                    if (c0 > c1)
                                    {
                                        r[2] = (2 * r[0] + r[1]) / 3; g[2] = (2 * g[0] + g[1]) / 3; bl[2] = (2 * bl[0] + bl[1]) / 3;
                                        r[3] = (r[0] + 2 * r[1]) / 3; g[3] = (g[0] + 2 * g[1]) / 3; bl[3] = (bl[0] + 2 * bl[1]) / 3;
                                    }
                                    else
                                    {
                                        r[2] = (r[0] + r[1]) / 2; g[2] = (g[0] + g[1]) / 2; bl[2] = (bl[0] + bl[1]) / 2;
                                        r[3] = g[3] = bl[3] = 0;
                                    }
                                    for (int i = 0; i < 16; i++)
                                    {
                                        int c = bits >> (2 * i) & 3;
                                        px[size_t(by * 4 + i / 4) * W + bx * 4 + i % 4] = 0xFF000000u | uint32_t(bl[c]) << 16 | uint32_t(g[c]) << 8 | uint32_t(r[c]);
                                    }
                                }
                            D3D11_TEXTURE2D_DESC td{ W, H, 0, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                                     D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, D3D11_RESOURCE_MISC_GENERATE_MIPS };
                            ID3D11Texture2D* t = nullptr;
                            if (SUCCEEDED(g_dev->CreateTexture2D(&td, nullptr, &t)))
                            {
                                g_ctx->UpdateSubresource(t, 0, nullptr, px.data(), W * 4, 0);
                                if (SUCCEEDED(g_dev->CreateShaderResourceView(t, nullptr, &v))) g_ctx->GenerateMips(v);
                                t->Release();
                            }
                            fprintf(stderr, "[render] field texture %s loaded\n", name.c_str());
                        }
                        else fprintf(stderr, "[render] field texture %s not found (%s)\n", name.c_str(), fp.string().c_str());
                        it = fields.emplace(name, v).first;
                    }
                    if (it->second) { textures[slot] = it->second; sys.texInfo[slot][0] = 0x688; }
                }
            }
        noField:
            samplers[slot & 15] = s;
            maxTex = std::max(maxTex, slot + 1);
        }
    };
    bindTextures(vs->info.textureSlots);
    bindTextures(ps->info.textureSlots);
    if (psHash == kFieldPs && textures[2] && textures[2] != g_white && textures[2] != g_fieldShade)
    { textures[2]->AddRef(); if (g_fieldShade) g_fieldShade->Release(); g_fieldShade = textures[2]; }
    {
        static SysConstants lastSys;
        static bool haveLastSys = false;
        if (!haveLastSys || !render::Same(&sys, &lastSys, sizeof(sys)) || Flag("cbalways"))
            if (void* to = g_ctx1 ? g_sysRing.Map(sizeof(sys), g_sysAt) : SUCCEEDED(MapDiscard(g_cbSys, m)) ? m.pData : nullptr)
            {
                memcpy(to, &sys, sizeof(sys));
                g_ctx->Unmap(g_ctx1 ? g_sysRing.buffer : g_cbSys, 0);
                lastSys = sys; haveLastSys = true;
            }
    }
    ID3D11Buffer* cbs[2] = { g_ctx1 ? g_constRing.buffer : g_cbConst, g_ctx1 ? g_sysRing.buffer : g_cbSys };
    const UINT cbFirst[2] = { g_constAt / 16, g_sysAt / 16 }, cbCount[2] = { (512 + 2 + 8 + 15) & ~15u, UINT((sizeof(SysConstants) / 16 + 15) & ~15u) };

    // ---- pipeline
    g_ctx->IASetInputLayout(nullptr);
    g_ctx->IASetPrimitiveTopology(topology);
    UploadIndices(indices);
    g_ctx->VSSetShader(vs->shader, nullptr, 0);
    if (g_ctx1) g_ctx1->VSSetConstantBuffers1(0, 2, cbs, cbFirst, cbCount); else g_ctx->VSSetConstantBuffers(0, 2, cbs);
    if (nvb) g_ctx->VSSetShaderResources(0, nvb, vbs);
    if (maxTex && !vs->info.textureSlots.empty()) g_ctx->VSSetShaderResources(16, maxTex, textures), g_ctx->VSSetSamplers(0, 16, samplers);
    g_ctx->GSSetShader(gs, nullptr, 0);
    if (gs) { if (g_ctx1) g_ctx1->GSSetConstantBuffers1(0, 2, cbs, cbFirst, cbCount); else g_ctx->GSSetConstantBuffers(0, 2, cbs); }
    g_ctx->PSSetShader(ps->shader, nullptr, 0);
    if (g_ctx1) g_ctx1->PSSetConstantBuffers1(0, 2, cbs, cbFirst, cbCount); else g_ctx->PSSetConstantBuffers(0, 2, cbs);
    if (maxTex) g_ctx->PSSetShaderResources(16, maxTex, textures), g_ctx->PSSetSamplers(0, 16, samplers);
    if (reflections::CubeSlot(psHash) >= 0) BindReflections(pitch == 1280);
    ID3D11Query* stats = nullptr;
    if (g_trace && !g_traceRing)
    {
        D3D11_QUERY_DESC qd{ D3D11_QUERY_PIPELINE_STATISTICS, 0 };
        g_dev->CreateQuery(&qd, &stats);
        g_ctx->Begin(stats);
    }
    if (reflections::CubeSlot(psHash) >= 0) g_gpuTimer.Note("before helmets");
    { render::Cost cost(render::CostDraw); g_ctx->DrawIndexed(UINT(indices.size()), 0, 0); }
    if (reflections::CubeSlot(psHash) >= 0) g_gpuTimer.Note("helmets");
    g_stDrawn++;
    // debug: flags.txt "hunt": after every draw into a 1280-wide target, read a 16x9 grid of pixels and log (once per
    // shader pair) the first draw that turns a grid pixel saturated yellow/green (G > 0.5, B < 0.1 G)
    if (Flag("hunt") && rtvs[0] && pitch == 1280)
        if (ColorTarget* c = GetColor(Reg(0x2001) & 0xFFF, pitch); c && c->w >= 1280 && c->h >= 720)
        {
            static ID3D11Texture2D* grid = nullptr;
            static std::vector<float> before(16 * 9 * 4);
            static std::set<uint64_t> told;
            if (!grid)
            {
                D3D11_TEXTURE2D_DESC td{};
                td.Width = 16 * 9; td.Height = 1; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
                td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_STAGING; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                g_dev->CreateTexture2D(&td, nullptr, &grid);
            }
            D3D11_TEXTURE2D_DESC cd; c->tex->GetDesc(&cd);
            if (grid && cd.Format == DXGI_FORMAT_R16G16B16A16_FLOAT)
            {
                for (uint32_t i = 0; i < 16 * 9; i++)
                {
                    uint32_t x = 40 + (i % 16) * 80, y = 40 + (i / 16) * 80;
                    D3D11_BOX b{ x, y, 0, x + 1, y + 1, 1 };
                    g_ctx->CopySubresourceRegion(grid, 0, i, 0, 0, c->tex, 0, &b);
                }
                D3D11_MAPPED_SUBRESOURCE gm;
                if (SUCCEEDED(g_ctx->Map(grid, 0, D3D11_MAP_READ, 0, &gm)))
                {
                    const uint16_t* p = (const uint16_t*)gm.pData;
                    for (uint32_t i = 0; i < 16 * 9; i++)
                    {
                        float r = Half(p[i * 4]), g = Half(p[i * 4 + 1]), bl = Half(p[i * 4 + 2]);
                        bool hit = g > 0.5f && bl < 0.1f * g, was = before[i * 4 + 1] > 0.5f && before[i * 4 + 2] < 0.1f * before[i * 4 + 1];
                        uint64_t key = psHash ^ (vsHash * 31);
                        if (hit && !was && told.insert(key).second)
                            fprintf(stderr, "[hunt] frame %u vs=%016llX ps=%016llX pixel %u,%u -> (%.3g %.3g %.3g) was (%.3g %.3g %.3g)\n",
                                g_frame, (unsigned long long)vsHash, (unsigned long long)psHash, 40 + (i % 16) * 80, 40 + (i / 16) * 80,
                                r, g, bl, before[i * 4], before[i * 4 + 1], before[i * 4 + 2]);
                        before[i * 4] = r; before[i * 4 + 1] = g; before[i * 4 + 2] = bl;
                    }
                    g_ctx->Unmap(grid, 0);
                }
            }
        }
    if (memexport) { ApplyExports(vsHash, psHash); g_ctx->OMSetRenderTargets(4, rtvs, dsv); }
    for (auto* c : boundColors) if (c) MarkTiles(c, nullptr, usedRows);
    if (boundDepth && (depthControl & 4 || (depthControl & 1 && (refMask >> 16) & 0xFF))) MarkTiles(nullptr, boundDepth, usedRows);
    if (stats)
    {
        g_ctx->End(stats);
        D3D11_QUERY_DATA_PIPELINE_STATISTICS q{};
        while (g_ctx->GetData(stats, &q, sizeof(q), 0) == S_FALSE) {}
        fprintf(g_trace, "#%u stats: vs=%llu prims_in=%llu clip_out=%llu ps=%llu | C253=(%g %g %g %g) C254=(%g %g %g %g) C255=(%g %g %g %g) alpha=%g/%g cull=%u clipcntl=%08X vtxcntl=%08X\n", g_traceDraw,
            (unsigned long long)q.VSInvocations, (unsigned long long)q.CInvocations, (unsigned long long)q.CPrimitives, (unsigned long long)q.PSInvocations,
            AsFloat(Reg(0x4000 + (256 + 253) * 4)), AsFloat(Reg(0x4000 + (256 + 253) * 4 + 1)), AsFloat(Reg(0x4000 + (256 + 253) * 4 + 2)), AsFloat(Reg(0x4000 + (256 + 253) * 4 + 3)),
            AsFloat(Reg(0x4000 + (256 + 254) * 4)), AsFloat(Reg(0x4000 + (256 + 254) * 4 + 1)), AsFloat(Reg(0x4000 + (256 + 254) * 4 + 2)), AsFloat(Reg(0x4000 + (256 + 254) * 4 + 3)),
            AsFloat(Reg(0x4000 + (256 + 255) * 4)), AsFloat(Reg(0x4000 + (256 + 255) * 4 + 1)), AsFloat(Reg(0x4000 + (256 + 255) * 4 + 2)), AsFloat(Reg(0x4000 + (256 + 255) * 4 + 3)),
            sys.target[2], sys.target[3], cull, Reg(0x2204), Reg(0x2302));
        stats->Release();
    }
    if (g_trace)
    {
        fprintf(g_trace, "#%u prim=%u n=%zu vs=%016llX ps=%016llX mode=%u pitch=%u color0=%08X mask=%04X blend=%08X depth=%08X dinfo=%08X dclear=%08X vte=%08X vp=(%g %g %g %g) z=(%g %g) scissor=%08X-%08X polyofs=%d/%g tex=%u",
            g_traceDraw++, initiator & 0x3F, indices.size(), (unsigned long long)vsHash, (unsigned long long)psHash, mode, pitch, Reg(0x2001), writeMasks, blend[0],
            depthControl, Reg(0x2002), Reg(0x231D), Reg(0x2206), sys.viewport[0], sys.viewport[1], sys.viewport[2], sys.viewport[3], sys.depth[0], sys.depth[1], tl, br, g_lastDepthBias, g_lastSlopeBias, maxTex);
        {
            // flags.txt "cdump:XXXX": all non-zero float constants (VS 0-255, PS 256-511) of draws with that pixel shader
            char key[24]; snprintf(key, sizeof(key), "cdump:%04X", unsigned(psHash >> 48));
            if (g_flags.find(key) != std::string::npos)
            {
                fprintf(g_trace, "\n   CONSTS");
                for (uint32_t i = 0; i < 512; i++)
                {
                    float v[4]; for (int k = 0; k < 4; k++) v[k] = AsFloat(Reg(0x4000 + i * 4 + k));
                    if (v[0] || v[1] || v[2] || v[3]) fprintf(g_trace, " %s%u=(%g %g %g %g)", i < 256 ? "c" : "p", i & 255, v[0], v[1], v[2], v[3]);
                }
                fprintf(g_trace, "\n   BOOLS");
                for (uint32_t i = 0; i < 8; i++) fprintf(g_trace, " %08X", Reg(0x4900 + i));
                fprintf(g_trace, "\n  ");
            }
        }
        // flags.txt "tracegeo": also save each draw's vertex shader constants, indices and vertex buffer 95 (as in guest
        // memory) to geo_N.bin: index count, index size, vertex bytes, constants (256 x 4 floats), indices, vertices
        if (Flag("tracegeo") && !g_traceRing)
        {
            char nm[40]; snprintf(nm, sizeof(nm), "/geo_%u.bin", g_traceDraw - 1);
            uint32_t d0 = Reg(0x4800 + 95 * 2), d1 = Reg(0x4800 + 95 * 2 + 1), base = d0 & 0x1FFFFFFC;
            uint32_t head[4] = { uint32_t(indices.size()), uint32_t(sizeof(indices[0])), std::min((d1 >> 2 & 0xFFFFFFu) * 4, 0x20000000u - base), d0 };
            if (FILE* f = head[2] <= 1024 * 1024 ? fopen((g_traceDir + nm).c_str(), "wb") : nullptr)
            {
                fwrite(head, 1, sizeof(head), f);
                for (uint32_t i = 0; i < 1024; i++) { uint32_t v = Reg(0x4000 + i); fwrite(&v, 4, 1, f); }
                fwrite(indices.data(), sizeof(indices[0]), indices.size(), f);
                fwrite(host::Ptr(PhysToVirt(base)), 1, head[2], f);
                fclose(f);
            }
        }
        for (uint32_t slot = 0; slot < maxTex; slot++)
            if (textures[slot])
            {
                uint32_t fc[6];
                for (int k = 0; k < 6; k++) fc[k] = Reg(0x4800 + slot * 6 + k);
                xenos::TextureInfo t = xenos::ParseTextureFetch(fc);
                fprintf(g_trace, " t%u=[%08X %ux%u %s dim%u sw%03X %s]", slot, t.address, t.width, t.height, xenos::FormatName(t.format), t.dimension, t.swizzle,
                    textures[slot] == g_white ? "WHITE" : ResolvedFor(t) ? "resolved" : "decoded");
                fprintf(g_trace, "{fc %08X %08X %08X %08X %08X %08X tiled=%u pitch=%u mips=%u-%u packed=%u mipaddr=%08X}", fc[0], fc[1], fc[2], fc[3], fc[4], fc[5], unsigned(t.tiled), t.pitch, (fc[4] >> 2) & 15, (fc[4] >> 6) & 15, (fc[5] >> 11) & 1, fc[5] & 0xFFFFF000);
                // flags.txt "texdump" with a cdump match: save the texture as the shader sees it
                char key[24]; snprintf(key, sizeof(key), "cdump:%04X", unsigned(psHash >> 48));
                if (g_flags.find("texdump") != std::string::npos && g_flags.find(key) != std::string::npos && textures[slot] != g_white)
                {
                    ID3D11Resource* res = nullptr; textures[slot]->GetResource(&res);
                    ID3D11Texture2D* t2 = nullptr;
                    if (res && SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t2)))
                    {
                        char nm[64]; snprintf(nm, sizeof(nm), "/tex_%u_slot%u_%08X.png", g_traceDraw - 1, slot, t.address);
                        DumpTexture(t2, g_traceDir + nm);
                        t2->Release();
                    }
                    if (res) res->Release();
                }
            }
        for (uint32_t k = 0; k < vs->info.vertexFetchSlots.size() && k < 2; k++)
        {
            uint32_t slot = vs->info.vertexFetchSlots[k];
            uint32_t d0 = Reg(0x4800 + slot * 2), d1 = Reg(0x4800 + slot * 2 + 1);
            fprintf(g_trace, " vb%u=[%08X %08X:", slot, d0, d1);
            uint32_t a = d0 & 0x1FFFFFFC;
            for (uint32_t i = 0; i < ((initiator & 0x3F) == 6 ? 40u : 12u) && a; i++)
            {
                uint32_t v = host::Load32(PhysToVirt(a) + i * 4);
                float f; memcpy(&f, &v, 4);
                fprintf(g_trace, " %g", f);
            }
            fprintf(g_trace, "]");
        }
        if (rtvs[0] && !g_traceRing)
            if (ColorTarget* c = GetColor(Reg(0x2001) & 0xFFF, pitch)) { fprintf(g_trace, " rt0:"); Probe(c->tex, Scaled(std::min<uint32_t>(c->w, sc.right ? sc.right : c->w), scale), Scaled(std::min<uint32_t>(c->h, sc.bottom ? sc.bottom : c->h), scale)); }
        fprintf(g_trace, "\n");
    }
}

namespace
{
    // frame-rate counter: frames presented per half second, drawn top left with ClearView rectangles (no shaders)
    std::atomic<int> g_fpsShow{ -1 };   // -1: not decided yet (NCAA_FPS), 0 off, 1 on
    // NCAA_NEWPICS=1: how many presented frames differ from the one before (middle band of the window), logged per second.
    // A frame rate above the game's own update rate can be made of repeats; or only the camera moves in every frame and the
    // players in every other one: then the change from frame to frame swings (near 0: even motion, near 1: every other).
    void CountNewPictures(UINT w, UINT h)
    {
        static const bool on = getenv("NCAA_NEWPICS") != nullptr;
        if (!on) return;
        static ID3D11Texture2D* ring[3]{}; static UINT rw = 0, rh = 0; static uint64_t n = 0, prev = 0;
        static uint32_t frames = 0, fresh = 0; static double change = 0, swing = 0; static auto t0 = std::chrono::steady_clock::now();
        UINT bh = h * 3 / 10;
        ID3D11Texture2D* back = nullptr;
        if (FAILED(g_swap->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back)) || !back) return;
        if (rw != w || rh != bh)
        {
            D3D11_TEXTURE2D_DESC d; back->GetDesc(&d);
            d.Width = w; d.Height = bh; d.MipLevels = d.ArraySize = 1; d.Usage = D3D11_USAGE_STAGING; d.BindFlags = 0; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; d.MiscFlags = 0;
            for (auto& t : ring) { if (t) t->Release(); t = nullptr; g_dev->CreateTexture2D(&d, nullptr, &t); }
            rw = w; rh = bh; n = 0;
        }
        D3D11_BOX box{ 0, h * 3 / 10, 0, w, h * 3 / 10 + bh, 1 };
        if (ring[n % 3]) g_ctx->CopySubresourceRegion(ring[n % 3], 0, 0, 0, 0, back, 0, &box);
        back->Release();
        n++;
        D3D11_MAPPED_SUBRESOURCE m;
        if (n >= 3 && ring[n % 3] && SUCCEEDED(g_ctx->Map(ring[n % 3], 0, D3D11_MAP_READ, 0, &m)))
        {
            uint64_t x = 1469598103934665603ull;
            static std::vector<uint8_t> before; static double lastDiff = 0;
            before.resize(size_t(w) * bh);
            uint64_t diff = 0;
            for (UINT y = 0; y < bh; y += 2)
            {
                const uint8_t* q = (const uint8_t*)m.pData + y * m.RowPitch + 1;       // green
                for (UINT i = 0; i < w; i++) { uint8_t& o = before[size_t(y) * w + i]; diff += uint32_t(std::abs(int(q[i * 4]) - int(o))); o = q[i * 4]; }
            }
            change += double(diff); swing += std::abs(double(diff) - lastDiff); lastDiff = double(diff);
            for (UINT y = 0; y < bh; y++)
            {
                const uint64_t* q = (const uint64_t*)((const uint8_t*)m.pData + y * m.RowPitch);
                for (UINT i = 0; i < w / 2; i++) x = (x ^ q[i]) * 1099511628211ull;
            }
            g_ctx->Unmap(ring[n % 3], 0);
            frames++; if (x != prev) fresh++;
            prev = x;
        }
        auto now = std::chrono::steady_clock::now();
        if (now - t0 > std::chrono::seconds(1)) { fprintf(stderr, "[newpics] %u of %u frames differ from the one before; change %.0f, swing %.2f\n", fresh, frames, change / std::max(1u, frames) / 1000, swing / std::max(1.0, change)); frames = fresh = 0; change = swing = 0; t0 = now; }
    }

    // A line of text in 3x5 letters on a dark box, drawn with ClearView rectangles (no shaders); x < 0 centres it
    void DrawLine(const char* text, int px, int x0, int y0, UINT w, const float* fg)
    {
        static ID3D11DeviceContext1* ctx1 = nullptr;
        static bool tried = false;
        if (!tried) { tried = true; g_ctx->QueryInterface(__uuidof(ID3D11DeviceContext1), (void**)&ctx1); }
        if (!ctx1) return;
        // rows top to bottom, 3 bits each (4 = left column)
        static const struct { char c; uint8_t rows[5]; } font[] = {
            {'0',{7,5,5,5,7}}, {'1',{2,6,2,2,7}}, {'2',{7,1,7,4,7}}, {'3',{7,1,7,1,7}}, {'4',{5,5,7,1,1}},
            {'5',{7,4,7,1,7}}, {'6',{7,4,7,5,7}}, {'7',{7,1,1,1,1}}, {'8',{7,5,7,5,7}}, {'9',{7,5,7,1,7}},
            {'A',{2,5,7,5,5}}, {'B',{6,5,6,5,6}}, {'C',{3,4,4,4,3}}, {'D',{6,5,5,5,6}}, {'E',{7,4,6,4,7}},
            {'F',{7,4,6,4,4}}, {'G',{3,4,5,5,3}}, {'H',{5,5,7,5,5}}, {'I',{7,2,2,2,7}}, {'J',{1,1,1,5,2}},
            {'K',{5,5,6,5,5}}, {'L',{4,4,4,4,7}}, {'M',{5,7,7,5,5}}, {'N',{6,5,5,5,5}}, {'O',{2,5,5,5,2}},
            {'P',{7,5,7,4,4}}, {'Q',{2,5,5,6,3}}, {'R',{6,5,6,5,5}}, {'S',{7,4,7,1,7}}, {'T',{7,2,2,2,2}},
            {'U',{5,5,5,5,7}}, {'V',{5,5,5,5,2}}, {'W',{5,5,7,7,5}}, {'X',{5,5,2,5,5}}, {'Y',{5,5,2,2,2}},
            {'Z',{7,1,2,4,7}}, {'.',{0,0,0,0,2}}, {'-',{0,0,7,0,0}}, {':',{0,2,0,2,0}},
            {',',{0,0,0,2,4}}, {'\'',{2,2,0,0,0}}, {'_',{0,0,0,0,7}}, {'!',{2,2,2,0,2}}, {'?',{7,1,2,0,2}},
        };
        const int len = int(strlen(text)), pad = px * 2;
        if (x0 < 0) x0 = std::max(0, (int(w) - (pad * 2 + len * 4 * px)) / 2);
        const D3D11_RECT box{ x0, y0, x0 + pad * 2 + len * 4 * px - px, y0 + pad * 2 + 5 * px };
        const float bg[4] = { 0, 0, 0, 0.6f };
        ctx1->ClearView(g_backRtv, bg, &box, 1);
        std::vector<D3D11_RECT> rects;
        for (int i = 0; i < len; i++)
            for (auto& g : font)
                if (g.c == toupper((unsigned char)text[i]))
                    for (int ry = 0; ry < 5; ry++)
                        for (int rx = 0; rx < 3; rx++)
                            if (g.rows[ry] & (4 >> rx))
                            {
                                LONG l = x0 + pad + (i * 4 + rx) * px, t = y0 + pad + ry * px;
                                rects.push_back({ l, t, l + px, t + px });
                            }
        if (!rects.empty()) ctx1->ClearView(g_backRtv, fg, rects.data(), UINT(rects.size()));
    }

    std::mutex g_noticeLock;
    std::string g_notice;
    void DrawNotice(UINT w, UINT h)
    {
        std::lock_guard<std::mutex> lock(g_noticeLock);
        if (g_notice.empty()) return;
        const float white[4] = { 1, 1, 1, 1 };
        const int px = std::max(2, int(h) / 180);
        DrawLine(g_notice.c_str(), px, -1, px * 3, w, white);
    }

    void DrawFps(UINT w, UINT h)
    {
        static auto t0 = std::chrono::steady_clock::now();
        static int frames = 0;
        static double fps = 0, ms = 0;
        frames++;
        auto now = std::chrono::steady_clock::now();
        double dt = std::chrono::duration<double>(now - t0).count();
        if (dt >= 0.5) { fps = frames / dt; ms = dt * 1000.0 / frames; frames = 0; t0 = now; }
        if (g_fpsShow < 0) { const char* e = getenv("NCAA_FPS"); g_fpsShow = (e && *e && *e != '0') ? 1 : 0; }
        if (!g_fpsShow && !Flag("fps")) return;
        char text[32];
        snprintf(text, sizeof(text), "%.0f FPS %.1f MS", fps, ms);
        int px = std::max(2, int(h) / 240);          // glyph pixel size: 3 at 720p, 4 at 1080p
        float fg[4];
        if (fps >= 55) { fg[0] = 0.4f; fg[1] = 1; fg[2] = 0.4f; }        // green at full speed
        else if (fps >= 28) { fg[0] = 1; fg[1] = 0.9f; fg[2] = 0.3f; }   // yellow
        else { fg[0] = 1; fg[1] = 0.35f; fg[2] = 0.35f; }                // red
        fg[3] = 1;
        DrawLine(text, px, px * 3, px * 3, w, fg);
    }
}

void render::FinishReadbacks() { if (!g_readbacks.empty()) FinishReadbacksNow(); }

namespace
{
    std::mutex g_overlayLock;
    std::vector<uint32_t> g_overlayPixels;      // new, to be uploaded
    uint32_t g_overlayW = 0, g_overlayH = 0;
    struct { uint32_t left, top, width, height; } g_overlayPage{};     // where it is on a page that fills the picture
    bool g_overlayOn = false;

    void DrawOverlay(UINT w, UINT h)
    {
        static ID3D11ShaderResourceView* srv = nullptr;
        static ID3D11BlendState* fade = nullptr;
        static UINT iw = 0, ih = 0;
        static auto page = g_overlayPage;
        static float level = 0;
        static auto last = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        const float step = std::min(0.1f, std::chrono::duration<float>(now - last).count()) / 0.2f;
        last = now;
        {
            std::lock_guard<std::mutex> lock(g_overlayLock);
            if (g_overlayOn && !g_overlayPixels.empty())
            {
                if (srv) { srv->Release(); srv = nullptr; }
                iw = g_overlayW; ih = g_overlayH; page = g_overlayPage;
                D3D11_TEXTURE2D_DESC d{ iw, ih, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
                D3D11_SUBRESOURCE_DATA data{ g_overlayPixels.data(), iw * 4, 0 };
                ID3D11Texture2D* t = nullptr;
                if (SUCCEEDED(g_dev->CreateTexture2D(&d, &data, &t))) { g_dev->CreateShaderResourceView(t, nullptr, &srv); t->Release(); }
                g_overlayPixels.clear(); g_overlayPixels.shrink_to_fit();
            }
            level = std::clamp(level + (g_overlayOn ? step : -step), 0.0f, 1.0f);
        }
        if (!srv) return;
        if (level <= 0) { srv->Release(); srv = nullptr; return; }
        if (!fade)
        {
            D3D11_BLEND_DESC b{};
            b.RenderTarget[0] = { TRUE, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_INV_BLEND_FACTOR, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL };
            g_dev->CreateBlendState(&b, &fade);
        }
        const float aspect = float(page.width) / page.height, factor[4] = { level, level, level, level };
        D3D11_VIEWPORT vp{ 0, 0, float(w), float(h), 0, 1 };
        if (float(w) / h > aspect) { vp.Width = h * aspect; vp.TopLeftX = (w - vp.Width) / 2; }
        else { vp.Height = w / aspect; vp.TopLeftY = (h - vp.Height) / 2; }
        const float zoom = vp.Width / page.width;
        vp.TopLeftX += page.left * zoom; vp.TopLeftY += page.top * zoom; vp.Width = iw * zoom; vp.Height = ih * zoom;
        g_ctx->ClearState();
        g_ctx->OMSetRenderTargets(1, &g_backRtv, nullptr);
        g_ctx->OMSetBlendState(fade, factor, 0xFFFFFFFF);
        g_ctx->RSSetViewports(1, &vp);
        g_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_ctx->VSSetShader(g_presentVs, nullptr, 0);
        g_ctx->PSSetShader(g_presentPs, nullptr, 0);
        g_ctx->PSSetShaderResources(0, 1, &srv);
        g_ctx->PSSetSamplers(0, 1, &g_presentSampler);
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(g_ctx->Map(g_presentCb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))
        {
            uint32_t* d = (uint32_t*)m.pData;
            d[0] = d[3] = 0;
            d[1] = std::clamp(uint32_t(std::ceil(iw / vp.Width - 0.01f)), 1u, 8u);
            d[2] = std::clamp(uint32_t(std::ceil(ih / vp.Height - 0.01f)), 1u, 8u);
            const float rest[4] = { 1, 1, 1.0f / vp.Width, 1.0f / vp.Height }; memcpy(&d[4], rest, 16);
            g_ctx->Unmap(g_presentCb, 0);
        }
        g_ctx->PSSetConstantBuffers(0, 1, &g_presentCb);
        g_ctx->Draw(3, 0);
        g_ctx->ClearState();
    }
}

void render::SetOverlay(const uint32_t* pixels, uint32_t width, uint32_t height, uint32_t left, uint32_t top, uint32_t pageWidth, uint32_t pageHeight)
{
    std::lock_guard<std::mutex> lock(g_overlayLock);
    g_overlayOn = pixels != nullptr;
    if (pixels) { g_overlayPixels.assign(pixels, pixels + size_t(width) * height); g_overlayW = width; g_overlayH = height; g_overlayPage = { left, top, pageWidth ? pageWidth : width, pageHeight ? pageHeight : height }; }
}

void render::ToggleAntiAliasing() { g_antiAlias = !g_antiAlias; }
void render::ToggleVolumetric() { g_volumetric = !g_volumetric; }
void render::ToggleReflections() { g_reflections = !g_reflections; }

void render::SetNotice(const std::string& text) { std::lock_guard<std::mutex> lock(g_noticeLock); g_notice = text; }
void render::ToggleFps()
{
    if (g_fpsShow < 0) { const char* e = getenv("NCAA_FPS"); g_fpsShow = (e && *e && *e != '0') ? 1 : 0; }
    g_fpsShow = g_fpsShow ? 0 : 1;
}

void render::Present(uint32_t frontBuffer, uint32_t width, uint32_t height)
{
    if (!Init()) return;
    if (g_trace) { fclose(g_trace); g_trace = nullptr; }
    if (g_traceBig)
    {
        std::error_code ec;
        std::filesystem::path tmp = std::filesystem::path(host::DataRoot()) / "rtdump" / "tracebig_tmp";
        if (g_traceKeep)
        {
            std::filesystem::rename(tmp, std::filesystem::path(host::DataRoot()) / "rtdump" / ("big_frame_" + std::to_string(g_frame)), ec);
            fprintf(stderr, "[render] kept the trace of frame %llu (it resolved a large texture)\n", (unsigned long long)g_frame);
        }
        else std::filesystem::remove_all(tmp, ec);
        g_traceBig = g_traceKeep = false;
    }
    if (g_traceRing)
    {
        std::error_code ec;
        std::filesystem::path ring = std::filesystem::path(host::DataRoot()) / "rtdump" / "ring";
        if (g_frame >= 400) std::filesystem::remove(ring / ("f" + std::to_string(g_frame - 400) + ".txt"), ec);
        if (g_traceRingKeep)
        {
            std::filesystem::rename(ring, std::filesystem::path(host::DataRoot()) / "rtdump" / ("ring_keep_" + std::to_string(g_frame)), ec);
            fprintf(stderr, "[render] kept the last 400 frame traces before frame %llu\n", (unsigned long long)g_frame);
            g_traceRingDone = true;
        }
        g_traceRing = g_traceRingKeep = false;
    }
    if (Flag("tracering") && !g_traceRingDone && !g_dumpRequested && !Flag("tracebig"))
    {
        std::error_code ec;
        std::filesystem::path ring = std::filesystem::path(host::DataRoot()) / "rtdump" / "ring";
        std::filesystem::create_directories(ring, ec);
        g_trace = fopen((ring / ("f" + std::to_string(g_frame) + ".txt")).string().c_str(), "w");
        g_traceDir = ring.string(); g_traceDraw = 0; g_traceRing = g_trace != nullptr;
    }
    if (Flag("tracebig") && !g_dumpRequested)
    {
        std::error_code ec;
        std::filesystem::path tmp = std::filesystem::path(host::DataRoot()) / "rtdump" / "tracebig_tmp";
        std::filesystem::create_directories(tmp, ec);
        g_trace = fopen((tmp / "trace.txt").string().c_str(), "w");
        g_traceDir = tmp.string(); g_traceDraw = 0; g_traceBig = g_trace != nullptr;
    }
    if (g_dumpRequested.exchange(false)) DumpAll();
    g_early.Finish();
    g_frame++;
    if (Flag("noearly")) g_early.next.clear();
    g_early.Start(g_frame);
    // retire vertex buffers unused for 300 frames (small ones: 60; crowded scenes draw from a thousand new addresses per
    // frame), looking at all of them twice a second or so. Some are kept to be used again, the rest are released.
    {
        static uint64_t at = 0;
        auto it = g_vbs.lower_bound(at);
        for (size_t n = 0, most = 200 + g_vbs.size() / 40; n < most && it != g_vbs.end(); n++)
            if (it->second.buf && it->second.used + ((it->first >> 32) <= 65536 ? 60 : 300) < g_frame)
            {
                if (g_vbCreated - g_vbReleased - g_vbs.size() < 20000) g_vbSpare[(uint32_t(it->first >> 32) + 15) & ~15u].push_back(it->second);
                else { it->second.srv->Release(); it->second.buf->Release(); g_vbReleased++; }
                if (auto& spot = VbSpot(it->first); spot.first == it->first) spot = {};
                it = g_vbs.erase(it);
            }
            else ++it;
        at = it == g_vbs.end() ? 0 : it->first;
    }
    if (g_frame % 600 == 0)
    {
        if (getenv("NCAA_PERF")) { size_t spare = 0; for (auto& [w, v] : g_vbSpare) spare += v.size(); fprintf(stderr, "[render] vertex buffers: %zu in use, %zu spare; %llu created, %llu reused\n", g_vbs.size(), spare, (unsigned long long)g_vbCreated, (unsigned long long)g_vbReused); }
        fprintf(stderr, "[render] per frame: %.1f drawn, %.1f resolves, %.1f skipped (shader), %.1f skipped (primitive), %.1f other; %zu textures, %zu resolve targets\n",
                g_stDrawn / 600.0, g_stResolves / 600.0, g_stNoShader / 600.0, g_stNoPrim / 600.0, g_stOther / 600.0, g_textures.size(), g_resolved.size());
        g_stDrawn = g_stResolves = g_stNoShader = g_stNoPrim = g_stOther = 0;
    }
    // anti-aliasing switched (flags.txt "aaflip" does it for test pictures): drop the enlarged surfaces, new ones are made
    // at the new size. Done at the end of this function, after the finished frame is shown.
    struct Rescale { ~Rescale() { SetPair(Flag("pair")); SetScale(WantedScale(g_antiAlias != Flag("aaflip"))); } } rescale;
    // resize the swap chain with the window
    RECT r; GetClientRect(g_hwnd, &r);
    UINT w = std::max<LONG>(1, r.right - r.left), h = std::max<LONG>(1, r.bottom - r.top);
    if (w != g_backW || h != g_backH)
    {
        g_ctx->OMSetRenderTargets(0, nullptr, nullptr);
        g_backRtv->Release();
        g_swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0);
        ID3D11Texture2D* back = nullptr;
        g_swap->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back);
        g_dev->CreateRenderTargetView(back, nullptr, &g_backRtv);
        back->Release();
        g_backW = w; g_backH = h;
    }
    // what to show: the front buffer if this frame resolved into it, else the main render target as drawn
    auto show = [&]() -> bool {
    Resolved* front = nullptr;
    ID3D11ShaderResourceView* image = nullptr;
    float uvScale[2] = { 1, 1 };
    uint32_t imageW = width ? width : 1280, imageH = height ? height : 720;
    g_frontWidth = imageW;
    if (auto it = g_resolved.find(frontBuffer & 0x1FFFFFFF); it != g_resolved.end() && it->second.frame + 1 >= g_frame) front = &it->second;
    if (front) { image = front->srv; imageW = front->w; imageH = front->h; }
    else if (g_mainRt) { image = g_mainRt->srv; uvScale[0] = float(imageW) / g_mainRt->w; uvScale[1] = float(imageH) / g_mainRt->h; }
    else if (auto it2 = g_resolved.find(frontBuffer & 0x1FFFFFFF); it2 != g_resolved.end()) { front = &it2->second; image = front->srv; }
    float bg[4] = { 0, 0, 0, 1 };
    g_ctx->ClearState();
    g_ctx->ClearRenderTargetView(g_backRtv, bg);
    if (image)
    {
        // letterbox to the front buffer's aspect ratio
        float fa = float(imageW) / float(imageH), wa = float(w) / float(h);
        D3D11_VIEWPORT vp{ 0, 0, float(w), float(h), 0, 1 };
        if (wa > fa) { vp.Width = h * fa; vp.TopLeftX = (w - vp.Width) / 2; }
        else { vp.Height = w / fa; vp.TopLeftY = (h - vp.Height) / 2; }
        g_ctx->OMSetRenderTargets(1, &g_backRtv, nullptr);
        g_ctx->RSSetViewports(1, &vp);
        g_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_ctx->VSSetShader(g_presentVs, nullptr, 0);
        g_ctx->PSSetShader(g_presentPs, nullptr, 0);
        g_ctx->PSSetShaderResources(0, 1, &image);
        g_ctx->PSSetSamplers(0, 1, &g_presentSampler);
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(g_ctx->Map(g_presentCb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))
        {
            uint32_t* d = (uint32_t*)m.pData;
            // a front buffer resolved with red/blue swapped (RB_COPY_DEST_INFO bit 24) is stored as the display reads it
            d[0] = ((front && front->swapped) ? 1u : 0u) ^ (getenv("NCAA_SWAP_RB") ? 1u : 0u); d[3] = 0;
            const float larger = front ? front->scale : ScaleOf(g_mainRt ? g_mainRt->pitch : 0);
            d[1] = std::clamp(uint32_t(std::ceil(imageW * larger / vp.Width - 0.01f)), 1u, 8u);
            d[2] = std::clamp(uint32_t(std::ceil(imageH * larger / vp.Height - 0.01f)), 1u, 8u);
            memcpy(&d[4], uvScale, 8);
            const float pixel[2] = { 1.0f / vp.Width, 1.0f / vp.Height }; memcpy(&d[6], pixel, 8);
            g_ctx->Unmap(g_presentCb, 0);
        }
        g_ctx->PSSetConstantBuffers(0, 1, &g_presentCb);
        g_ctx->Draw(3, 0);
    }
    return image != nullptr;
    };
    const bool image = show();
    CountNewPictures(w, h);
    DrawOverlay(w, h);
    DrawFps(w, h);
    DrawNotice(w, h);
    // remote control (ncaa14_data\\shot.txt): writing a name into it saves the next presented frame as shots\\<name>.png
    {
        static auto lastCheck = std::chrono::steady_clock::now();
        auto now = std::chrono::steady_clock::now();
        if (now - lastCheck > std::chrono::milliseconds(200))
        {
            render::Cost cost(render::CostFiles);
            lastCheck = now;
            std::error_code ec;
            {
                std::string fl;
                if (FILE* f = fopen((std::filesystem::path(host::DataRoot()) / "flags.txt").string().c_str(), "rb")) { char b[512] = {}; fread(b, 1, sizeof(b) - 1, f); fclose(f); fl = b; }
                if (fl != g_flags)
                {
                    bool dump = fl.find("dumpthreads") != std::string::npos && g_flags.find("dumpthreads") == std::string::npos;
                    g_flags = fl; g_flagsGen++; fprintf(stderr, "[render] flags: %s\n", fl.c_str());
                    if (dump) host::DumpThreads();
                    g_lock30 = Flag("lock30");
                }
                MemDumpCheck();
            }
            std::filesystem::path dreq = std::filesystem::path(host::DataRoot()) / "dump.txt";
            if (std::filesystem::exists(dreq, ec)) { std::filesystem::remove(dreq, ec); g_dumpRequested = true; }
            std::filesystem::path req = std::filesystem::path(host::DataRoot()) / "shot.txt";
            if (std::filesystem::exists(req, ec))
            {
                std::string name;
                if (FILE* f = fopen(req.string().c_str(), "rb")) { char b[128] = {}; fread(b, 1, sizeof(b) - 1, f); fclose(f); name = b; }
                std::filesystem::remove(req, ec);
                while (!name.empty() && (name.back() == '\n' || name.back() == '\r' || name.back() == ' ')) name.pop_back();
                if (name.empty()) name = "shot_" + std::to_string(g_frame);
                std::filesystem::path dir = std::filesystem::path(host::DataRoot()) / "shots";
                std::filesystem::create_directories(dir, ec);
                ID3D11Texture2D* back = nullptr;
                g_swap->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back);
                if (g_pair && back)
                {
                    show(); DumpTexture(back, (dir / (name + "_1.png")).string()); // (again, without the frame counter)
                    SwapSurfaces(); show(); DumpTexture(back, (dir / (name + "_2.png")).string()); SwapSurfaces();
                }
                else if (back) DumpTexture(back, (dir / (name + ".png")).string());
                if (back) back->Release();
                fprintf(stderr, "[shot] saved %s.png\n", name.c_str());
            }
        }
    }
    g_gpuTimer.NextFrame();
    {
        render::Cost cost(render::CostSwap);
        const auto t = std::chrono::steady_clock::now();
        g_swap->Present(0, 0);
        AdaptScale(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
    }
    g_ctx->ClearState();
    if (image && !g_active)
    {
        g_active = true;
        InvalidateRect(g_hwnd, nullptr, FALSE);
    }
}

#endif
