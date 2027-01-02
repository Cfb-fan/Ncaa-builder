// NCAA 14 recompiled runtime: video (Vd*) -- display mode, the GPU ring buffer, vertical-blank interrupts, swaps,
// and the game window.
// Personal project; not for redistribution.
//
// There is no renderer yet. A small command processor reads the game's GPU command stream so the game sees its
// commands complete: it follows the ring buffer and indirect buffers, performs memory writes, fences and register
// waits, raises interrupts and counts presented frames. Draw commands are skipped. On Windows a window opens when
// the game initializes the GPU; it shows the frame count until rendering exists.
#include "host.h"
#include "controls.h"
#include "firstperson.h"
#include "xenos.h"
#include "render.h"

#include <map>
#include <algorithm>
#include <atomic>
#include <memory>
#include <chrono>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace host;
using Clock = std::chrono::steady_clock;

// Short waits for another thread (the game, an interrupt handler): sleep_for of 50-200 us really sleeps 1 ms or more
// on Windows, which made the command processor and the game take turns. Yield for the first 2 ms of a wait, then sleep
// 1 ms at a time so an idle wait (menus, loading) does not keep a core busy.
// Time spent in WaitBriefly (GPU thread only): in total and by reason, for the NCAA_PERF log
enum WaitReason { WaitRing, WaitInterrupt, WaitMemory };
static Clock::duration g_waited{}, g_waitedFor[3]{}, g_waitedTotal[3]{};
static std::map<std::pair<uint32_t, uint32_t>, Clock::duration> g_waitedAt; // WAIT_REG_MEM: (address, info)
static void WaitBriefly(Clock::time_point since, WaitReason why)
{
    struct Timer { WaitReason why; Clock::time_point t = Clock::now(); ~Timer() { auto d = Clock::now() - t; g_waited += d; g_waitedFor[why] += d; g_waitedTotal[why] += d; } } timer{ why };
    if (Clock::now() - since < std::chrono::milliseconds(2)) std::this_thread::yield();
    else std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

#define IMPL(name) LogImport(#name, ctx, true)

static constexpr uint32_t kWidth = 1280, kHeight = 720;

static inline uint32_t PhysToVirt(uint32_t phys) { return 0xA0000000u | (phys & 0x1FFFFFFF); }

// ---------------------------------------------------------------- video mode

// X_VIDEO_MODE (0x30): u32 width; u32 height; u32 interlaced; u32 widescreen; u32 hiDef; float refreshRate;
//                      u32 videoStandard; u32 unknown 0x4A; u32 unknown 0x01; u32 reserved[3]
static void FillVideoMode(uint32_t m)
{
    memset(Ptr(m), 0, 0x30);
    Store32(m + 0, kWidth);
    Store32(m + 4, kHeight);
    Store32(m + 8, 0);
    Store32(m + 12, 1);
    Store32(m + 16, 1);
    float hz = 60.0f; uint32_t bits; memcpy(&bits, &hz, 4);
    Store32(m + 20, bits);
    Store32(m + 24, 1); // NTSC-M
    Store32(m + 28, 0x4A);
    Store32(m + 32, 0x01);
}

HOST_IMPORT(XGetVideoMode) { IMPL(XGetVideoMode); FillVideoMode(ctx.r3.u32); }
HOST_IMPORT(VdQueryVideoMode) { IMPL(VdQueryVideoMode); FillVideoMode(ctx.r3.u32); }
HOST_IMPORT(VdQueryVideoFlags) { IMPL(VdQueryVideoFlags); ctx.r3.u64 = 0x3; /* widescreen | 720p+ */ }

// VdGetCurrentDisplayGamma(u32* type, float* power)
HOST_IMPORT(VdGetCurrentDisplayGamma)
{
    IMPL(VdGetCurrentDisplayGamma);
    Store32(ctx.r3.u32, 1);
    float p = 2.22222233f; uint32_t bits; memcpy(&bits, &p, 4);
    Store32(ctx.r4.u32, bits);
}

// VdGetCurrentDisplayInformation(X_DISPLAY_INFO*)
HOST_IMPORT(VdGetCurrentDisplayInformation)
{
    IMPL(VdGetCurrentDisplayInformation);
    uint32_t d = ctx.r3.u32;
    memset(Ptr(d), 0, 0x5C);
    Store16(d + 0x00, kWidth);
    Store16(d + 0x02, kHeight);
    Store16(d + 0x4C, kWidth);
    Store16(d + 0x4E, kHeight);
    float hz = 60.0f; uint32_t bits; memcpy(&bits, &hz, 4);
    Store32(d + 0x50, bits);
    Store16(d + 0x5A, kWidth);
}

HOST_IMPORT(VdSetDisplayMode) { IMPL(VdSetDisplayMode); ctx.r3.u64 = 0; }
HOST_IMPORT(VdSetDisplayModeOverride) { IMPL(VdSetDisplayModeOverride); ctx.r3.u64 = 0; }
HOST_IMPORT(VdEnableDisableClockGating) { IMPL(VdEnableDisableClockGating); ctx.r3.u64 = 0; }
HOST_IMPORT(VdRetrainEDRAM) { IMPL(VdRetrainEDRAM); ctx.r3.u64 = 0; }
HOST_IMPORT(VdRetrainEDRAMWorker) { IMPL(VdRetrainEDRAMWorker); ctx.r3.u64 = 0; }
HOST_IMPORT(VdIsHSIOTrainingSucceeded) { IMPL(VdIsHSIOTrainingSucceeded); ctx.r3.u64 = 1; }
HOST_IMPORT(VdCallGraphicsNotificationRoutines) { IMPL(VdCallGraphicsNotificationRoutines); ctx.r3.u64 = 0; }

// VdPersistDisplay(unknown, u32* out): the title later frees *out with MmFreePhysicalMemory
HOST_IMPORT(VdPersistDisplay)
{
    IMPL(VdPersistDisplay);
    if (ctx.r4.u32) Store32(ctx.r4.u32, PhysicalAlloc(64, 32));
    ctx.r3.u64 = 0;
}

// ---------------------------------------------------------------- the window (Windows)

static std::atomic<uint64_t> g_frames{ 0 };

#ifdef _WIN32
static HWND g_window;
static std::atomic<bool> g_keys[256];
static std::atomic<int64_t> g_keyDownAt[256]; // ms timestamp of the last key-down: a quick tap still reads as pressed for 120 ms

// Alt+Enter: a borderless window over the whole monitor, and back
static void ToggleFullScreen(HWND h)
{
    static WINDOWPLACEMENT before{ sizeof(before) };
    const LONG style = GetWindowLongA(h, GWL_STYLE);
    if (style & WS_OVERLAPPEDWINDOW)
    {
        MONITORINFO mi{ sizeof(mi) };
        if (!GetWindowPlacement(h, &before) || !GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) return;
        SetWindowLongA(h, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(h, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    else
    {
        SetWindowLongA(h, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(h, &before);
        SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM w, LPARAM l)
{
    switch (msg)
    {
    case WM_GETMINMAXINFO: // Windows limits a window to the desktop's size; NCAA_WINDOW may ask for more (test pictures)
        if (getenv("NCAA_WINDOW")) { ((MINMAXINFO*)l)->ptMaxTrackSize = { 8192, 8192 }; return 0; }
        break;
    case WM_SETCURSOR: // no mouse pointer over the borderless picture
        if (LOWORD(l) == HTCLIENT && !(GetWindowLongA(h, GWL_STYLE) & WS_CAPTION)) { SetCursor(nullptr); return TRUE; }
        break;
    case WM_SYSCHAR: if (w == VK_RETURN) return 0; break; // (no beep for Alt+Enter)
    case WM_WINDOWPOSCHANGING: // ... and it keeps that size (a maximised window would change the test pictures)
        if (static int fw = 0, fh = 0; const char* ask = getenv("NCAA_WINDOW"))
        {
            if (!fw && sscanf(ask, "%dx%d", &fw, &fh) == 2) { RECT r{ 0, 0, fw, fh }; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE); fw = r.right - r.left; fh = r.bottom - r.top; }
            auto* pos = (WINDOWPOS*)l;
            if (fw && !(pos->flags & SWP_NOSIZE)) { pos->cx = fw; pos->cy = fh; }
            return 0;
        }
        break;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (msg == WM_SYSKEYDOWN && w == VK_RETURN) { if (!(l & (1 << 30))) ToggleFullScreen(h); return 0; }
        if (w == VK_F12 && !(l & (1 << 30))) xenos::RequestCapture(); // F12: capture the next frame
        if (w == VK_F11 && !(l & (1 << 30))) render::RequestDump(); // F11: dump render targets
        if (w == VK_F10 && !(l & (1 << 30))) { if (GetKeyState(VK_SHIFT) < 0) host::ProfileReport(); else render::ToggleVolumetric(); } // F10: light in the air; with Shift: write the CPU profile
        if (w == VK_F7 && !(l & (1 << 30))) firstperson::Toggle(); // F7: first person
        if (w == VK_F8 && !(l & (1 << 30))) render::ToggleAntiAliasing(); // F8: anti-aliasing
        if (w == VK_F9 && !(l & (1 << 30))) { if (GetKeyState(VK_SHIFT) < 0) render::ToggleReflections(); else render::ToggleFps(); } // F9: frame-rate counter; with Shift: ray traced reflections
        if (w < 256) { g_keys[w] = true; g_keyDownAt[w] = int64_t(GetTickCount64()); }
        if (w == VK_F10) return 0; // (or Windows opens the window's menu, which takes the next key)
        break;
    case WM_KEYUP: case WM_SYSKEYUP: if (w < 256) g_keys[w] = false; if (w == VK_F10) return 0; break;
    case WM_KILLFOCUS: for (auto& k : g_keys) k = false; break;
    case WM_CLOSE: Exit(0, "window closed");
    case WM_PAINT:
    {
        if (render::Active()) { ValidateRect(h, nullptr); return 0; }
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r; GetClientRect(h, &r);
        FillRect(dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
        SetTextColor(dc, RGB(200, 200, 200));
        SetBkMode(dc, TRANSPARENT);
        char text[200];
        snprintf(text, sizeof(text), "NCAA 14 is running -- %llu frames presented (no renderer yet)", (unsigned long long)g_frames.load());
        DrawTextA(dc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcA(h, msg, w, l);
}

void* host::GameWindow() { return g_window; }

static void WindowThread()
{
    WNDCLASSA wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = "NCAA14Window";
    RegisterClassA(&wc);
    // The window opens at the size the picture is drawn at (NCAA_SCALE, see render.cpp), or the largest 16:9 that fits
    // the desktop. Then real pixels are wanted: without this call Windows would stretch the window on a scaled desktop.
    // NCAA_WINDOW=WxH opens it at exactly that size. NCAA_BORDERLESS=1 opens it as Alt+Enter would make it: borderless,
    // over the whole monitor (Alt+Enter then goes back to the window described above).
    RECT r{ 0, 0, LONG(kWidth), LONG(kHeight) };
    const char* scaleText = getenv("NCAA_SCALE");
    const double scale = scaleText ? atof(scaleText) : 1.5; // (the default in render.cpp)
    const char* borderlessText = getenv("NCAA_BORDERLESS");
    const bool borderless = borderlessText && atoi(borderlessText) && !getenv("NCAA_WINDOW");
    if (borderless) SetProcessDPIAware();
    int askW = 0, askH = 0;
    if (const char* ask = getenv("NCAA_WINDOW"); ask && sscanf(ask, "%dx%d", &askW, &askH) == 2 && askW > 0 && askH > 0) r = { 0, 0, askW, askH };
    else if (scale > 1.0 && scale <= 3.0)
    {
        SetProcessDPIAware();
        RECT work{}, frame{};
        SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
        AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, FALSE);
        const double room = std::min((work.right - work.left - (frame.right - frame.left)) / double(kWidth), (work.bottom - work.top - (frame.bottom - frame.top)) / double(kHeight));
        const double fit = room > 0.25 ? std::min(scale, room) : 1.0;
        r = { 0, 0, LONG(kWidth * fit), LONG(kHeight * fit) };
    }
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    const bool quiet = getenv("NCAA_QUIET") != nullptr;     // for tests while somebody uses the computer: beside the screen, without the focus or sound
    g_window = CreateWindowA("NCAA14Window", "NCAA 14", WS_OVERLAPPEDWINDOW | (borderless || quiet ? 0 : WS_VISIBLE), quiet ? -4000 : CW_USEDEFAULT, quiet ? 100 : CW_USEDEFAULT,
                             r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
    if (borderless)
    {
        ToggleFullScreen(g_window);
        ShowWindow(g_window, SW_SHOW);
        SetForegroundWindow(g_window);
    }
    else if (quiet) ShowWindow(g_window, SW_SHOWNOACTIVATE);
    SetTimer(g_window, 1, 500, nullptr);
    MSG m;
    while (GetMessageA(&m, nullptr, 0, 0) > 0)
    {
        if (m.message == WM_TIMER && !render::Active()) InvalidateRect(g_window, nullptr, FALSE);
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
}

// Keyboard as controller 1, also beside a gamepad (window focused). Which key is what: controls.h, or the player's own choice in
// controls.txt. Stays connected while the window exists.
bool host::KeyboardPad(uint16_t& buttons, uint8_t& lt, uint8_t& rt, int16_t& lx, int16_t& ly, int16_t& rx, int16_t& ry)
{
    if (!g_window) return false;
    // stays "connected" while the window exists; reads as idle when another window has focus (a test's window never has it)
    static const bool quiet = getenv("NCAA_QUIET") != nullptr;
    const bool focused = quiet || GetForegroundWindow() == g_window;
    int64_t nowMs = int64_t(GetTickCount64());
    const controls::Layout l = controls::Now();
    bool on[controls::kCount];
    auto k = [focused, nowMs](int vk) { return vk > 0 && vk < 256 && focused && (g_keys[vk].load() || nowMs - g_keyDownAt[vk].load() < 120); };
    for (int i = 0; i < controls::kCount; i++) on[i] = k(l.key[i]);
    for (int i = 0; i < 4; i++) if (l.Arrow(i)) on[controls::kArrows[i].control] |= k(controls::kArrows[i].key);
    buttons = 0;
    for (int i = 0; i < controls::LT; i++) if (on[i]) buttons |= controls::kBits[i];
    lt = on[controls::LT] ? 255 : 0;
    rt = on[controls::RT] ? 255 : 0;
    auto axis = [&](int plus, int minus) { return int16_t((on[plus] ? 32767 : 0) - (on[minus] ? 32767 : 0)); };
    lx = axis(controls::LSRIGHT, controls::LSLEFT); ly = axis(controls::LSUP, controls::LSDOWN);
    rx = axis(controls::RSRIGHT, controls::RSLEFT); ry = axis(controls::RSUP, controls::RSDOWN);
    return true;
}

static void OpenWindow()
{
    static std::once_flag once;
    std::call_once(once, [] { std::thread(WindowThread).detach(); });
}
#else
void* host::GameWindow() { return nullptr; }
bool host::KeyboardPad(uint16_t&, uint8_t&, uint8_t&, int16_t&, int16_t&, int16_t&, int16_t&) { return false; }
static void OpenWindow() { fprintf(stderr, "[gpu] (a window would open here on Windows)\n"); }
#endif

// ---------------------------------------------------------------- command processor

static uint32_t g_gpuRegs = 0x7FC80000;           // guest address of the GPU register block
static std::atomic<uint32_t> g_ringBase{ 0 };      // guest virtual
static uint32_t g_ringDwords = 0;
static uint32_t g_rptrWriteback = 0;               // guest virtual, 0 if not enabled
static uint32_t g_rptr = 0;
static uint32_t g_interruptCallback = 0, g_interruptData = 0;
static uint32_t g_vblankCall = 0;
static uint32_t g_gpuIdentifierAddress = 0;
static std::atomic<uint64_t> g_swapCounter{ 0 };

static constexpr uint32_t CP_RB_WPTR = 0x01C5;

static uint32_t ReadReg(uint32_t index) { return Load32(g_gpuRegs + index * 4); }
static void DumpHistory();
static constexpr uint32_t SCRATCH_UMSK = 0x01DC, SCRATCH_ADDR = 0x01DD, SCRATCH_REG0 = 0x0578;

// Scratch registers can also be written by the CPU through the register block. Mirror a scratch register to
// memory whenever its register value changes, from either side (not continuously: the CPU acknowledges by
// editing the memory copy).
static uint32_t g_lastScratch[8];
static void SyncScratch()
{
    uint32_t mask = Load32(g_gpuRegs + 0x01DC * 4), addr = Load32(g_gpuRegs + 0x01DD * 4);
    static uint32_t lastMask = 0, lastAddr = 0;
    if (mask != lastMask || addr != lastAddr)
    {
        static int n = 0;
        if (n++ < 20) fprintf(stderr, "[gpu] scratch mask/addr now %08X / %08X\n", mask, addr);
        lastMask = mask; lastAddr = addr;
    }
    for (uint32_t n = 0; n < 8; n++)
    {
        uint32_t v = Load32(g_gpuRegs + (0x0578 + n) * 4);
        if (v == g_lastScratch[n]) continue;
        g_lastScratch[n] = v;
        if (addr && (mask & (1u << n))) Store32(PhysToVirt(addr + n * 4), v);
    }
}

static void WriteReg(uint32_t index, uint32_t v)
{
    if ((index == 0x01DC || index == 0x01DD) && Load32(g_gpuRegs + index * 4) != v)
    {
        static int n = 0;
        if (n++ < 20) fprintf(stderr, "[gpu] command stream sets %s = %08X\n", index == 0x01DC ? "SCRATCH_UMSK" : "SCRATCH_ADDR", v);
        static bool dumped = false;
        if (index == 0x01DD && n > 1 && !dumped) { dumped = true; DumpHistory(); }
    }
    if (index - 0x4000 < 0x928 && Load32(g_gpuRegs + index * 4) != v) render::g_constantsDirty = true;
    if (index >= 0x0578 && index < 0x0580) render::FinishReadbacks();
    if (index >= 0x0578 && index < 0x0580) g_lastScratch[index - 0x0578] = v;
    Store32(g_gpuRegs + index * 4, v);
    // Scratch registers whose bit is set in SCRATCH_UMSK are also written to memory at SCRATCH_ADDR + n * 4;
    // the CPU and later commands poll those copies as fences.
    if (index >= SCRATCH_REG0 && index < SCRATCH_REG0 + 8)
    {
        uint32_t n = index - SCRATCH_REG0;
        if (ReadReg(SCRATCH_UMSK) & (1u << n)) Store32(PhysToVirt(ReadReg(SCRATCH_ADDR) + n * 4), v);
    }
}

// Values the GPU writes to memory are byte-swapped per the address's endian mode (low 2 bits)
static uint32_t GpuSwap(uint32_t v, uint32_t mode)
{
    switch (mode & 3)
    {
    case 1: return ((v & 0x00FF00FF) << 8) | ((v >> 8) & 0x00FF00FF);
    case 2: return __builtin_bswap32(v);
    case 3: return (v << 16) | (v >> 16);
    default: return v;
    }
}

static void GpuWrite(uint32_t addressAndEndian, uint32_t value)
{
    render::FinishReadbacks();
    uint32_t a = PhysToVirt(addressAndEndian & ~3u);
    uint32_t v = GpuSwap(value, addressAndEndian & 3);
    memcpy(Ptr(a), &v, 4); // the GPU stores little-endian; the swap mode makes it what the CPU expects
}

static uint32_t GpuRead(uint32_t addressAndEndian)
{
    uint32_t v;
    memcpy(&v, Ptr(PhysToVirt(addressAndEndian & ~3u)), 4);
    return GpuSwap(v, addressAndEndian & 3);
}

static bool Compare(uint32_t fn, uint32_t value, uint32_t ref)
{
    switch (fn & 7)
    {
    case 0: return false;
    case 1: return value < ref;
    case 2: return value <= ref;
    case 3: return value == ref;
    case 4: return value != ref;
    case 5: return value >= ref;
    case 6: return value > ref;
    default: return true;
    }
}

// Command-stream interrupt: the game's handler acknowledges by clearing bit (1 << cpu) of a fence word, with cpu
// taken from the processor it runs on -- so run it once per CPU named in the packet's mask.
// The handler reads what the command stream put in scratch registers just before the interrupt (a callback and
// its argument), so the command processor waits for it to finish before running later packets -- as the CPU
// services the interrupt at once on the console. A timeout guards against a handler that waits on the GPU.
static void RaiseInterrupt(uint32_t cpuMask)
{
    render::FinishReadbacks();
    if (!g_interruptCallback) return;
    SyncScratch();
    for (int cpu = 0; cpu < 6; cpu++)
    {
        if (!(cpuMask & (1u << cpu))) continue;
        auto done = std::make_shared<std::atomic<bool>>(false);
        QueueGuestCall(g_interruptCallback, 1, g_interruptData, 0, 0, [done] { *done = true; }, cpu);
        auto start = Clock::now();
        while (!*done && Clock::now() - start < std::chrono::milliseconds(200))
            WaitBriefly(start, WaitInterrupt);
    }
}

static void Present(uint32_t frontBuffer, uint32_t width, uint32_t height)
{
    uint64_t n = ++g_frames;
    static auto last = Clock::now();
    static uint64_t lastN = 0;
    auto now = Clock::now();
#ifdef _WIN32
    host::g_lastPresent.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
#endif
    // NCAA_PERF=1: once a second, the frame count, the longest frame and the GPU thread's working time per frame
    static const bool perf = getenv("NCAA_PERF") != nullptr;
    if (perf)
    {
        static auto secStart = now, prev = now;
        static Clock::duration worst{}, waited0{};
        static int frames = 0;
        auto ms = [](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
        // every frame over 25 ms: what the GPU thread waited for and the one-off work it did
        static Clock::duration waitedPrev[3]{};
        if (ms(now - prev) > 25)
        {
            char line[700]; int at = snprintf(line, sizeof(line), "[slow] frame %llu %.1f ms: waits ring %.1f interrupt %.1f memory %.1f;", (unsigned long long)n, ms(now - prev),
                ms(g_waitedTotal[0] - waitedPrev[0]), ms(g_waitedTotal[1] - waitedPrev[1]), ms(g_waitedTotal[2] - waitedPrev[2]));
            for (int k = 0; k < render::CostKinds; k++)
                if (ms(render::g_costs[k].time) >= 0.5)
                    at += snprintf(line + at, sizeof(line) - at, " %s %.1f (x%u, %.1f MB)", render::g_costNames[k], ms(render::g_costs[k].time), render::g_costs[k].count, render::g_costs[k].bytes / 1048576.0);
            fprintf(stderr, "%s\n", line);
        }
        static double costSum[render::CostKinds];
        for (int k = 0; k < render::CostKinds; k++) { costSum[k] += ms(render::g_costs[k].time); render::g_costs[k] = {}; }
        for (int k = 0; k < 3; k++) waitedPrev[k] = g_waitedTotal[k];
        frames++; worst = std::max(worst, now - prev); prev = now;
        if (now - secStart >= std::chrono::seconds(1))
        {
            char costs[600]; int used = snprintf(costs, sizeof(costs), "[perf]   ms per frame:");
            for (int k = 0; k < render::CostKinds; k++)
            {
                if (costSum[k] / frames >= 0.2) used += snprintf(costs + used, sizeof(costs) - used, " %s %.1f,", render::g_costNames[k], costSum[k] / frames);
                costSum[k] = 0;
            }
            fprintf(stderr, "%s\n", costs);
            fprintf(stderr, "[perf] %d frames in %.0f ms, worst %.1f ms, GPU thread works %.1f ms per frame\n", frames, ms(now - secStart), ms(worst),
                    (ms(now - secStart) - ms(g_waited - waited0)) / frames);
            fprintf(stderr, "[perf]   waits per frame: ring empty %.1f, interrupt %.1f, memory %.1f ms:", ms(g_waitedFor[0]) / frames, ms(g_waitedFor[1]) / frames, ms(g_waitedFor[2]) / frames);
            for (auto& [k, d] : g_waitedAt) if (ms(d) / frames >= 0.2) fprintf(stderr, " %08X/%X=%.1f", k.first, k.second, ms(d) / frames);
            fprintf(stderr, "\n");
            fprintf(stderr, "[perf]   refreshes per frame asked for:");
            for (int k = 0; k < 16; k++) if (uint32_t n = render::g_swapIntervals[k].exchange(0)) fprintf(stderr, " %d (x%u)", k, n);
            fprintf(stderr, "\n");
            for (auto& d : g_waitedFor) d = {};
            g_waitedAt.clear();
            secStart = now; waited0 = g_waited; worst = {}; frames = 0;
        }
    }
    if (n == 1) fprintf(stderr, "[gpu] first frame presented (%ux%u, front buffer %08X)\n", width, height, frontBuffer);
    if (now - last > std::chrono::seconds(5))
    {
        double s = std::chrono::duration<double>(now - last).count();
        fprintf(stderr, "[gpu] %llu frames presented (%.1f fps)\n", (unsigned long long)n, (n - lastN) / s);
        last = now; lastN = n;
    }
}

// Runs `count` dwords of PM4 packets starting at guest virtual address `buf` (ring: wraps at ringDwords)
static uint32_t Execute(uint32_t buf, uint32_t start, uint32_t end, uint32_t wrapDwords, int depth);

static uint32_t At(uint32_t buf, uint32_t i, uint32_t wrap) { return Load32(buf + (wrap ? i % wrap : i) * 4); }

struct HistEntry { uint32_t h, buf, i, depth; };
static HistEntry g_history[48];
static uint32_t g_historyPos = 0;
static void DumpHistory()
{
    fprintf(stderr, "[gpu] recent packets (buffer+index: header):\n");
    for (uint32_t k = 0; k < 48; k++)
    {
        auto& e = g_history[(g_historyPos + k) % 48];
        if (!e.h) continue;
        fprintf(stderr, "    %s%08X+%-5u %08X", e.depth ? "  IB " : "ring ", e.buf, e.i, e.h);
        if ((e.h >> 30) == 3) fprintf(stderr, "  op%02X n=%u", (e.h >> 8) & 0x7F, ((e.h >> 16) & 0x3FFF) + 1);
        else if ((e.h >> 30) == 0) fprintf(stderr, "  reg%04X n=%u", e.h & 0x7FFF, ((e.h >> 16) & 0x3FFF) + 1);
        fprintf(stderr, "\n");
    }
}

// Shader constants (0x4000-0x4927) straight from memory: same byte order on both sides, no side effects
static bool CopyConstants(uint32_t index, uint32_t src, uint32_t n)
{
    if (index < 0x4000 || index + n > 0x4928) return false;
    uint8_t* d = Ptr(g_gpuRegs + index * 4);
    const uint8_t* s = Ptr(src);
    if (!render::Same(d, s, n * 4)) { memcpy(d, s, n * 4); render::g_constantsDirty = true; }
    return true;
}

static uint32_t ExecutePacket(uint32_t buf, uint32_t i, uint32_t wrap, int depth)
{
    uint32_t h = At(buf, i, wrap);
    if ((h >> 30) != 2) g_history[g_historyPos++ % 48] = { h, buf, i, uint32_t(depth) };
    switch (h >> 30)
    {
    case 0: // register writes
    {
        uint32_t count = ((h >> 16) & 0x3FFF) + 1, base = h & 0x7FFF;
        bool oneReg = (h >> 15) & 1;
        if (!oneReg && !wrap && CopyConstants(base, buf + (i + 1) * 4, count)) return 1 + count;
        for (uint32_t k = 0; k < count; k++) WriteReg(oneReg ? base : base + k, At(buf, i + 1 + k, wrap));
        return 1 + count;
    }
    case 1:
        WriteReg(h & 0x7FF, At(buf, i + 1, wrap));
        WriteReg((h >> 11) & 0x7FF, At(buf, i + 2, wrap));
        return 3;
    case 2:
        return 1;
    }
    uint32_t op = (h >> 8) & 0x7F, count = ((h >> 16) & 0x3FFF) + 1;
    auto arg = [&](uint32_t k) { return At(buf, i + 1 + k, wrap); };
    switch (op)
    {
    case 0x3F: // INDIRECT_BUFFER
    case 0x37: // INDIRECT_BUFFER_PFD
    {
        uint32_t addr = arg(0), size = arg(1) & 0xFFFFF;
        if ((addr & 3) || size > 0x40000 || !addr)
        {
            static int n = 0;
            if (n++ < 3)
            {
                fprintf(stderr, "[gpu] implausible indirect buffer %08X, %u dwords (packet %08X at %08X+%u) -- skipped\n", addr, size, h, buf, i);
                DumpHistory();
            }
            break;
        }
        if (depth < 4) Execute(PhysToVirt(addr), 0, size, 0, depth + 1);
        break;
    }
    case 0x3D: // MEM_WRITE: address, values...
        for (uint32_t k = 1; k < count; k++) GpuWrite(arg(0) + (k - 1) * 4, arg(k));
        break;
    case 0x58: // EVENT_WRITE_SHD: initiator, address, value (bit 31 of initiator: write the swap counter)
        GpuWrite(arg(1), (arg(0) >> 31) ? uint32_t(g_swapCounter.load()) : arg(2));
        break;
    case 0x59: // EVENT_WRITE_EXT: initiator, address, extents -- report a full-screen extent
        render::FinishReadbacks();
        if (count >= 2)
        {
            uint16_t extents[6] = { 0, uint16_t(kWidth / 8), 0, uint16_t(kHeight / 8), 0, 1 };
            uint32_t a = PhysToVirt(arg(1) & ~3u);
            for (int k = 0; k < 6; k++) Store16(a + k * 2, extents[k]);
        }
        break;
    case 0x3C: // WAIT_REG_MEM: info, address/register, reference, mask, wait interval
    {
        render::FinishReadbacks();
        uint32_t info = arg(0), poll = arg(1), ref = arg(2), mask = arg(3);
        auto start = Clock::now();
        for (;;)
        {
            uint32_t v = (info & 0x10) ? GpuRead(poll) : ReadReg(poll & 0xFFFF);
            if (Compare(info, v & mask, ref)) break;
            if (Clock::now() - start > std::chrono::seconds(2))
            {
                fprintf(stderr, "[gpu] WAIT_REG_MEM on %08X timed out (value %08X, want %08X)\n", poll, v & mask, ref);
                static int dumps = 0;
                if (dumps++ < 2) DumpHistory();
                break;
            }
            WaitBriefly(start, WaitMemory);
        }
        g_waitedAt[{ poll, info }] += Clock::now() - start;
        break;
    }
    case 0x45: // COND_WRITE: info, poll address/register, reference, mask, write address/register, value
    {
        uint32_t info = arg(0), poll = arg(1), ref = arg(2), mask = arg(3), dst = arg(4), value = arg(5);
        uint32_t v = (info & 0x10) ? GpuRead(poll) : ReadReg(poll & 0xFFFF);
        if (Compare(info, v & mask, ref))
        {
            if (info & 0x100) GpuWrite(dst, value);
            else WriteReg(dst & 0xFFFF, value);
        }
        break;
    }
    case 0x21: // REG_RMW: register, and-mask, or-mask
    {
        uint32_t reg = arg(0) & 0x1FFF, andMask = arg(1), orMask = arg(2);
        WriteReg(reg, (ReadReg(reg) & andMask) | orMask);
        break;
    }
    case 0x54: // INTERRUPT: cpu mask
        RaiseInterrupt(arg(0));
        break;
    case 0x64: // XE_SWAP (written by VdSwap): 'SWAP', front buffer, width, height
        g_swapCounter++;
        xenos::FrameEnd(arg(1), arg(2), arg(3));
        Present(arg(1), arg(2), arg(3));
        break;
    case 0x2D: // SET_CONSTANT: offset/type, values...
    case 0x55: // SET_CONSTANT2
    case 0x56: // SET_SHADER_CONSTANTS (same layout as SET_CONSTANT2)
    {
        uint32_t ot = arg(0), index;
        if (op == 0x55 || op == 0x56) index = ot & 0xFFFF;
        else
        {
            static const uint32_t bases[] = { 0x4000, 0x4800, 0x4900, 0x4908, 0x2000 };
            uint32_t type = (ot >> 16) & 0xFF;
            index = (type < 5 ? bases[type] : 0x2000) + (ot & 0x7FF);
        }
        if (!wrap && CopyConstants(index, buf + (i + 2) * 4, count - 1)) break;
        for (uint32_t k = 1; k < count; k++) WriteReg(index + k - 1, arg(k));
        break;
    }
    case 0x2F: // LOAD_ALU_CONSTANT: address, offset/type, size (dwords)
    {
        static const uint32_t bases[] = { 0x4000, 0x4800, 0x4900, 0x4908, 0x2000 };
        uint32_t src = PhysToVirt(arg(0) & 0x3FFFFFFF), ot = arg(1), n = arg(2) & 0xFFF, type = (ot >> 16) & 0xFF;
        uint32_t index = (type < 5 ? bases[type] : 0x2000) + (ot & 0x7FF);
        if (CopyConstants(index, src, n)) break;
        for (uint32_t k = 0; k < n; k++) WriteReg(index + k, Load32(src + k * 4));
        break;
    }
    case 0x27: // IM_LOAD: address | type, start << 16 | size (dwords)
    {
        uint32_t addrType = arg(0), size = arg(1) & 0xFFFF;
        static std::vector<uint32_t> code; // reused: hundreds of these per frame, one thread
        code.resize(size);
        const uint8_t* src = Ptr(PhysToVirt(addrType & ~3u));
        for (uint32_t k = 0; k < size; k++) { uint32_t v; memcpy(&v, src + k * 4, 4); code[k] = __builtin_bswap32(v); }
        xenos::LoadShader(addrType & 3, code.data(), size);
        break;
    }
    case 0x2B: // IM_LOAD_IMMEDIATE: type, start << 16 | size, microcode...
    {
        uint32_t size = std::min(arg(1) & 0xFFFF, count - 2);
        std::vector<uint32_t> code(size);
        for (uint32_t k = 0; k < size; k++) code[k] = arg(2 + k);
        xenos::LoadShader(arg(0) & 3, code.data(), size);
        break;
    }
    case 0x22: // DRAW_INDX: viz query, VGT_DRAW_INITIATOR, [index base, index size]
    {
        uint32_t init = arg(1);
        bool dma = ((init >> 6) & 3) == 0;
        xenos::Draw(init, dma && count > 2 ? arg(2) : 0, dma && count > 3 ? arg(3) : 0, false);
        break;
    }
    case 0x36: // DRAW_INDX_2: VGT_DRAW_INITIATOR, immediate indices...
    {
        std::vector<uint32_t> imm;
        for (uint32_t k = 1; k < count; k++) imm.push_back(arg(k));
        xenos::Draw(arg(0), 0, 0, true, imm.data(), uint32_t(imm.size()));
    }
        break;
    default: // other packets: report each kind once
    {
        static bool seen[128];
        if (op < 128 && !seen[op])
        {
            seen[op] = true;
            fprintf(stderr, "[cp] unhandled packet %02X (%u dwords):", op, count);
            for (uint32_t k = 0; k < count && k < 6; k++) fprintf(stderr, " %08X", arg(k));
            fprintf(stderr, "\n");
        }
        break;
    }
    }
    return 1 + count;
}

// Size in dwords of the packet at buf[i] (header included)
static uint32_t PacketSize(uint32_t h)
{
    switch (h >> 30)
    {
    case 0: return 2 + ((h >> 16) & 0x3FFF);
    case 1: return 3;
    case 2: return 1;
    default: return 2 + ((h >> 16) & 0x3FFF);
    }
}

// Runs whole packets from start up to end; returns where it stopped (a packet that isn't completely written yet
// is left for the next round, as the hardware waits for it).
static uint32_t Execute(uint32_t buf, uint32_t start, uint32_t end, uint32_t wrap, int depth)
{
    uint32_t i = start;
    uint32_t guard = 0;
    while (i != end && guard++ < (1u << 22))
    {
        uint32_t avail = wrap ? (end + wrap - i) % wrap : end - i;
        uint32_t size = PacketSize(At(buf, i, wrap));
        if (size > avail)
        {
            if (!wrap)
            {
                static int n = 0;
                if (n++ < 5) fprintf(stderr, "[gpu] packet %08X at %08X+%u runs past the end of its buffer (%u > %u)\n", At(buf, i, wrap), buf, i, size, avail);
                return end;
            }
            return i;
        }
        ExecutePacket(buf, i, wrap, depth);
        i = wrap ? (i + size) % wrap : i + size;
        // the ring: tell the game how far the GPU has read after every packet, so it can keep writing while the rest
        // runs (it waits on this read pointer for space)
        if (depth == 0 && wrap)
        {
            g_rptr = i;
            if (g_rptrWriteback) Store32(g_rptrWriteback, i);
        }
    }
    return i;
}

void ProfileRegister(uint32_t id); // threads.cpp: sample this thread too (F10 profile, slot 127)
static void CommandProcessor()
{
    ProfileRegister(127);
    auto idleSince = Clock::now();
    for (;;)
    {
        uint32_t ring = g_ringBase.load();
        SyncScratch();
        if (ring)
        {
            uint32_t wptr = ReadReg(CP_RB_WPTR) % g_ringDwords;
            if (wptr != g_rptr)
            {
                uint32_t reached = Execute(ring, g_rptr, wptr, g_ringDwords, 0);
                render::FinishReadbacks();
                bool progressed = reached != g_rptr;
                g_rptr = reached;
                if (g_rptrWriteback) Store32(g_rptrWriteback, g_rptr);
                if (progressed) { idleSince = Clock::now(); continue; }
            }
        }
        WaitBriefly(idleSince, WaitRing);
    }
}

// ---------------------------------------------------------------- GPU setup

// VdInitializeEngines(unknown, callback, arg, pfpMicrocode, meMicrocode)
HOST_IMPORT(VdInitializeEngines)
{
    IMPL(VdInitializeEngines);
    static std::once_flag once;
    std::call_once(once, [] { std::thread(CommandProcessor).detach(); });
    OpenWindow();
    ctx.r3.u64 = 1;
}

HOST_IMPORT(VdShutdownEngines) { IMPL(VdShutdownEngines); }

// VdInitializeRingBuffer(physicalAddress, sizeLog2): the ring is 2^(sizeLog2 + 3) bytes
HOST_IMPORT(VdInitializeRingBuffer)
{
    IMPL(VdInitializeRingBuffer);
    g_ringDwords = (1u << (ctx.r4.u32 + 3)) / 4;
    g_rptr = 0;
    WriteReg(CP_RB_WPTR, 0);
    g_ringBase = PhysToVirt(ctx.r3.u32);
    fprintf(stderr, "[gpu] ring buffer at %08X, %u dwords\n", g_ringBase.load(), g_ringDwords);
}

// VdEnableRingBufferRPtrWriteBack(physicalAddress, blockSizeLog2)
HOST_IMPORT(VdEnableRingBufferRPtrWriteBack)
{
    IMPL(VdEnableRingBufferRPtrWriteBack);
    g_rptrWriteback = PhysToVirt(ctx.r3.u32);
    Store32(g_rptrWriteback, g_rptr);
}

HOST_IMPORT(VdSetSystemCommandBufferGpuIdentifierAddress) { IMPL(VdSetSystemCommandBufferGpuIdentifierAddress); g_gpuIdentifierAddress = ctx.r3.u32; }

// VdGetSystemCommandBuffer(p0, p1)
HOST_IMPORT(VdGetSystemCommandBuffer)
{
    IMPL(VdGetSystemCommandBuffer);
    memset(Ptr(ctx.r3.u32), 0, 0x94);
    Store32(ctx.r3.u32, 0xBEEF0000);
    Store32(ctx.r4.u32, 0xBEEF0001);
}

// VdInitializeScalerCommandBuffer(8 scaler parameters, dest [9]): NOPs (the scaler is ours); returns the size the
// caller copies, in units of 4 bytes >> 2
HOST_IMPORT(VdInitializeScalerCommandBuffer)
{
    IMPL(VdInitializeScalerCommandBuffer);
    uint32_t dest = StackArg(ctx, 9);
    const uint32_t words = 0x1CC / 4;
    if (dest) for (uint32_t i = 0; i < words; i++) Store32(dest + i * 4, 0x80000000);
    ctx.r3.u64 = words >> 2; // the caller copies (result << 2) bytes
}

// VdSetGraphicsInterruptCallback(callback, userData): called with source 0 at every vertical blank (60 Hz)
// and source 1 for command-stream interrupts
HOST_IMPORT(VdSetGraphicsInterruptCallback)
{
    IMPL(VdSetGraphicsInterruptCallback);
    if (g_vblankCall) { StopPeriodicGuestCall(g_vblankCall); g_vblankCall = 0; }
    g_interruptCallback = ctx.r3.u32;
    g_interruptData = ctx.r4.u32;
    // the vertical-blank handler only does its work when the display controller's vblank status bit is set
    Store32(g_gpuRegs + 0x6544, 1);
    // NCAA_HZ=n (30-240): experiment, a display refresh other than 60 Hz
    const char* hzText = getenv("NCAA_HZ");
    int hz = hzText ? atoi(hzText) : 60;
    if (hz < 30 || hz > 240) hz = 60;
    if (g_interruptCallback) g_vblankCall = StartPeriodicGuestCall(g_interruptCallback, 0, g_interruptData, (1000000 + hz / 2) / hz);
}

// VdSwap(buffer, fetchConstant, unknown, unknown, unknown, u32* frontBuffer, u32* textureFormat, u32* colorSpace,
//        u32* width [9], u32* height [10]): writes a 64-dword swap packet into the command buffer
HOST_IMPORT(VdSwap)
{
    IMPL(VdSwap);
    uint32_t b = ctx.r3.u32;
    uint32_t front = ctx.r8.u32 ? Load32(ctx.r8.u32) : 0;
    uint32_t wPtr = StackArg(ctx, 9), hPtr = StackArg(ctx, 10);
    uint32_t w = wPtr ? Load32(wPtr) : kWidth, h = hPtr ? Load32(hPtr) : kHeight;
    Store32(b, (3u << 30) | (62u << 16) | (0x64 << 8)); // type 3, XE_SWAP, 63 dwords follow
    Store32(b + 4, 0x53574150);                          // 'SWAP'
    Store32(b + 8, front & 0x1FFFFFFF);
    Store32(b + 12, w);
    Store32(b + 16, h);
    for (uint32_t i = 5; i < 64; i++) Store32(b + i * 4, 0x80000000);
    ctx.r3.u64 = 0;
}
