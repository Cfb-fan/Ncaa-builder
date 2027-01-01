#include <string>
#include <vector>
// NCAA 14 recompiled runtime: fixes applied to specific game functions (strong overrides of the weak sub_X aliases).
// Personal project; not for redistribution. (Diagnostic hooks used during bring-up are kept in hooks_debug_backup.cpp.)
#include "host.h"
#include "controls.h"
#include "firstperson.h"
#include "fcs_season.h"
#include "netreal.h"
#include "portal.h"
#include "fcs_career.h"
#include "query.h"
#include "render.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

// GPU interrupt handler. For command-stream interrupts (source 1) it calls an optional hook stored at
// (*(data + 11028)) + 16 with argument +20, then acknowledges by clearing its CPU's bit in the fence word.
// The command stream raises the interrupt once per CPU in its mask; the first delivery runs the hook and resets
// the slot to a placeholder (0x0BADF00D), so later deliveries must acknowledge without calling it.
// The swap callback (GPU interrupt, once per presented frame). r3 bits 8-11: how many 60 Hz refreshes to hold the frame;
// bits 0-7: how far into a refresh (in percent) a late frame may still be shown at once instead of at the next one.
// The game asks for 2 refreshes (30 fps) in the play-call menus and cutscenes and 1 (60 fps) elsewhere, with 8 percent.
// Here every screen may run at 60, and a late frame is always shown at once: a 20 ms frame gives 50 fps, not 30. The
// window only ever shows whole frames, so that does not tear. The refresh counter the game may time things by still
// runs at 60 Hz. flags.txt "lock30" restores the original pacing.
extern "C" PPC_FUNC(__imp__sub_824A9D18);
PPC_FUNC(sub_824A9D18)
{
    uint32_t interval = (ctx.r3.u32 >> 8) & 15;
    render::CountSwapInterval(interval);
    if ((interval == 1 || interval == 2) && !render::g_lock30) ctx.r3.u64 = (ctx.r3.u32 & ~0xFFFu) | 0x100 | 100;
    __imp__sub_824A9D18(ctx, base);
}

// The game's own frame limiter: a thread loop object that runs its update once per period and passes it the elapsed time.
// +64 period (ns), +80 longest step (ns), +96 time already gained, +44 step policy (0: always one period, 1: real elapsed
// time, 2: real elapsed time up to the longest step), +116 the step in seconds. This returns the time left (ns).
// NCAA_HZ=n (experiment) sets the drawing loop's period along with the display refresh in gpu.cpp; NCAA_SIMHZ=n sets the
// 60 Hz loops.
extern "C" PPC_FUNC(__imp__sub_82AAFC10);
PPC_FUNC(sub_82AAFC10)
{
    static const int hz = getenv("NCAA_HZ") ? atoi(getenv("NCAA_HZ")) : 0;
    static const int simHz = getenv("NCAA_SIMHZ") ? atoi(getenv("NCAA_SIMHZ")) : 0;
    static const bool perf = getenv("NCAA_PERF") != nullptr;
    uint32_t p = ctx.r3.u32;
    int64_t period = int64_t(host::Load64(p + 64));
    if (perf)
    {
        static std::mutex m; static std::map<uint32_t, int64_t> seen;
        std::lock_guard l(m);
        if (auto [it, fresh] = seen.try_emplace(p, 0); fresh || it->second != period)
        {
            it->second = period;
            uint32_t dt = host::Load32(p + 116); float f; memcpy(&f, &dt, 4);
            fprintf(stderr, "[limiter] %08X vtable %08X thread %u: period %.3f ms, longest step %.3f ms, policy %u, last step %.4f s\n", p, host::Load32(p),
                host::CurrentGuestThreadId(), period / 1e6, int64_t(host::Load64(p + 80)) / 1e6, host::Load32(p + 44), f);
        }
    }
    if (hz > 60 && hz <= 240 && period >= 15000000 && period <= 15500000) host::Store64(p + 64, 1000000000ull / hz);     // drawing: 15.385 ms, 65 fps
    if (simHz > 60 && simHz <= 240 && period >= 16600000 && period <= 16700000) host::Store64(p + 64, 1000000000ull / simHz); // the 60 Hz loops, gameplay among them
    __imp__sub_82AAFC10(ctx, base);
}

// Runs when a loop is about to step; afterwards +116 holds the step it hands to its update. NCAA_PERF=1 logs, per loop,
// steps and game time advanced per real second: below 1.00 the game runs in slow motion.
extern "C" PPC_FUNC(__imp__sub_82AAFCD0);
PPC_FUNC(sub_82AAFCD0)
{
    uint32_t p = ctx.r3.u32;
    __imp__sub_82AAFCD0(ctx, base);
    static const bool perf = getenv("NCAA_PERF") != nullptr;
    if (!perf) return;
    struct Loop { std::chrono::steady_clock::time_point t = std::chrono::steady_clock::now(); int n = 0; double sum = 0; };
    static std::mutex m; static std::map<uint32_t, Loop> loops;
    uint32_t dt = host::Load32(p + 116); float f; memcpy(&f, &dt, 4);
    std::lock_guard l(m);
    Loop& o = loops[p]; o.n++; o.sum += f;
    double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - o.t).count();
    if (s >= 2) { fprintf(stderr, "[loop] thread %u: %.0f steps per second, speed %.2f\n", host::CurrentGuestThreadId(), o.n / s, o.sum / s); o = Loop{}; }
}

extern "C" PPC_FUNC(__imp__sub_824A1850);
PPC_FUNC(sub_824A1850)
{
    if (ctx.r3.u32 == 1)
    {
        uint32_t p = host::Load32(ctx.r4.u32 + 11028);
        uint32_t fn = p ? host::Load32(p + 16) : 0;
        if (fn && (fn < PPC_CODE_BASE || fn >= PPC_CODE_BASE + PPC_CODE_SIZE))
        {
            host::Store32(p + 16, 0);
            __imp__sub_824A1850(ctx, base);
            if (host::Load32(p + 16) == 0) host::Store32(p + 16, fn);
            return;
        }
    }
    __imp__sub_824A1850(ctx, base);
}

// ---- diagnostics (NCAA_POOLDIAG=1): the 19400-byte request pool used by asset loading
#include <map>
#include <mutex>
#include <thread>
namespace
{
    struct PoolItem { uint32_t pool; bool req, job; };
    std::mutex g_poolLock;
    std::map<uint32_t, PoolItem> g_items;          // item -> state
    std::map<uint32_t, uint32_t> g_poolAcquired;   // pool -> count
    bool PoolDiag() { static bool on = getenv("NCAA_POOLDIAG") != nullptr; return on; }
    void PoolDone(uint32_t a, uint32_t b, bool job, uint32_t lr)
    {
        std::lock_guard lock(g_poolLock);
        auto it = g_items.find(b);
        if (it == g_items.end()) it = g_items.find(a);
        if (it == g_items.end()) return;
        (job ? it->second.job : it->second.req) = true;
        if (it->second.job && it->second.req) g_items.erase(it);
        (void)lr;
    }
    struct PoolReporter
    {
        PoolReporter()
        {
            if (!getenv("NCAA_POOLDIAG")) return;
            std::thread([] {
                for (;;)
                {
                    std::this_thread::sleep_for(std::chrono::seconds(10));
                    std::lock_guard lock(g_poolLock);
                    std::map<uint32_t, std::pair<int, int>> open; // pool -> (waiting for requester, waiting for job)
                    for (auto& [item, s] : g_items) { if (!s.req) open[s.pool].first++; if (!s.job) open[s.pool].second++; }
                    for (auto& [pool, n] : g_poolAcquired)
                        fprintf(stderr, "[pooldiag] pool %08X: %u acquired, %d outstanding without requester release, %d without job release\n",
                                pool, n, open[pool].first, open[pool].second);
                }
            }).detach();
        }
    } g_poolReporter;
}
extern "C" PPC_FUNC(__imp__sub_83237A18);
PPC_FUNC(sub_83237A18)
{
    uint32_t pool = ctx.r3.u32;
    __imp__sub_83237A18(ctx, base);
    if (!PoolDiag()) return;
    std::lock_guard lock(g_poolLock);
    g_poolAcquired[pool]++;
    g_items[ctx.r3.u32] = { pool, false, false };
}
extern "C" PPC_FUNC(__imp__sub_83237A68);
PPC_FUNC(sub_83237A68) { if (PoolDiag()) PoolDone(ctx.r3.u32, ctx.r4.u32, false, uint32_t(ctx.lr)); __imp__sub_83237A68(ctx, base); }
extern "C" PPC_FUNC(__imp__sub_83237B00);
PPC_FUNC(sub_83237B00) { if (PoolDiag()) PoolDone(ctx.r3.u32, ctx.r4.u32, true, uint32_t(ctx.lr)); __imp__sub_83237B00(ctx, base); }

// ---- diagnostics (NCAA_UILOG=1): results of the Favorite Team data calls
static void DumpMem(const char* tag, uint32_t a, int n)
{
    if (a < 0x40000000 || a >= 0xC0000000) return;
    fprintf(stderr, "  %s %08X:", tag, a);
    for (int i = 0; i < n; i += 4) fprintf(stderr, " %08X", host::Load32(a + i));
    fprintf(stderr, " |");
    for (int i = 0; i < n; i++) { uint8_t c = *host::Ptr(a + i); fputc(c >= 32 && c < 127 ? c : '.', stderr); }
    fprintf(stderr, "\n");
}
static void DumpDeep(const char* what, uint32_t a)
{
    fprintf(stderr, "[uiret] %s\n", what);
    DumpMem("obj", a, 32);
    for (int i = 0; i < 32; i += 4) {
        uint32_t p = host::Load32(a + i);
        DumpMem(" ->", p, 64);
        if (p >= 0x40000000 && p < 0xC0000000)
            for (int j = 0; j < 32; j += 4) { uint32_t q = host::Load32(p + j); if (q >= 0x40000000 && q < 0xC0000000 && (q < 0x82000000 || q >= 0x84000000)) DumpMem("   ->", q, 64); }
    }
}
static std::string TryStr(uint32_t a)
{
    if (a < 0x40000000 || a >= 0xC0000000) return "";
    std::string s;
    for (int i = 0; i < 48; i++) { uint8_t c = *host::Ptr(a + i); if (!c) break; if (c < 32 || c >= 127) return ""; s += (char)c; }
    return s.size() >= 2 ? s : "";
}
static std::string InlStr(uint32_t n)
{
    if (n < 0x40000000 || n >= 0xC0000000) return "<bad>";
    uint32_t len = host::Load32(n) & 0xFFFF; if (len > 200) return "<len>";
    return std::string((const char*)host::Ptr(n + 8), len);
}
static void DumpTable(uint32_t obj)
{
    uint32_t tab = host::Load32(obj + 12);
    if (tab < 0x40000000 || tab >= 0xC0000000) return;
    for (int i = 0; i < 32; i++) {
        uint32_t e = tab + 16 + i * 8, k = host::Load32(e), v = host::Load32(e + 4);
        if (!k) continue;
        if (k < 0x40000000 || k >= 0xC0000000) break;
        uint32_t vt = host::Load32(v);
        if (vt == 0x82157530) fprintf(stderr, "    %s = \"%s\"\n", InlStr(k).c_str(), InlStr(host::Load32(v + 8)).c_str());
        else fprintf(stderr, "    %s = %08X (%d) [vt %08X]\n", InlStr(k).c_str(), host::Load32(v + 8), (int)host::Load32(v + 8), vt);
    }
}
static uint32_t NativeFn(int slot) { uint32_t o = host::Load32(0x83EA56C4); return o ? host::Load32(host::Load32(o) + slot * 4) : 0; }
extern "C" PPC_FUNC(__imp__sub_82E7D238);
PPC_FUNC(sub_82E7D238) { bool l = getenv("NCAA_UILOG"); if (l) fprintf(stderr, "[uiret] GetTeamInfo native=%08X\n", NativeFn(5)); __imp__sub_82E7D238(ctx, base); if (l) { DumpDeep("GetTeamInfo", 0x83DDC64C); DumpTable(host::Load32(0x83DDC650)); } }
extern "C" PPC_FUNC(__imp__sub_82E7D318);
PPC_FUNC(sub_82E7D318) { bool l = getenv("NCAA_UILOG"); if (l) fprintf(stderr, "[uiret] GetTeamColor native=%08X\n", NativeFn(7)); __imp__sub_82E7D318(ctx, base); if (l) fprintf(stderr, "[uiret] GetTeamColor -> r3=%08X\n", ctx.r3.u32); }
extern "C" PPC_FUNC(__imp__sub_825A19B8);
PPC_FUNC(sub_825A19B8)
{
    static int n; bool l = getenv("NCAA_UILOG") && n++ < 60;
    uint32_t id = ctx.r4.u32, nm = ctx.r5.u32, loc = ctx.r6.u32, rankp = ctx.r9.u32;
    if (l) fprintf(stderr, "[team] lookup id=%d this=%08X\n", (int)id, ctx.r3.u32);
    __imp__sub_825A19B8(ctx, base);
    if (l) fprintf(stderr, "[team]   -> name='%s' loc='%s' r3=%08X\n", (const char*)host::Ptr(nm), (const char*)host::Ptr(loc), ctx.r3.u32);
}
extern "C" PPC_FUNC(__imp__sub_8329BCA0);
PPC_FUNC(sub_8329BCA0)
{
    static int n; bool l = getenv("NCAA_UILOG") && n < 300;
    std::string q;
    if (l) { const char* s = (const char*)host::Ptr(ctx.r6.u32); for (int i = 0; i < 160 && s[i] && s[i] != '\n'; i++) q += (s[i] & 0x80) ? '%' : s[i]; }
    uint32_t a7 = ctx.r7.u32, a8 = ctx.r8.u32;
    __imp__sub_8329BCA0(ctx, base);
    bool cnt = q.find("count") != std::string::npos;
    if (l && (n++ < 40 || ctx.r3.u32 || cnt)) fprintf(stderr, "[tdb] r3=%08X r7=%08X r8=%08X q=%s%s%d\n", ctx.r3.u32, a7, a8, q.c_str(), cnt ? " => " : "", cnt ? (int)host::Load32(a7) : 0);
}
// one-off TDB probe (NCAA_UILOG): how many TEAM rows does the default database see?
static void TdbProbe(PPCContext& ctx, uint8_t* base)
{
    static bool done; if (done) return; done = true;
    PPCContext saved = ctx;
    uint32_t buf = host::HeapAlloc(256);
    const char* qs[] = { "select count(*) into \x85 from 'MAET'\n", "select count(*) into \x85 from 'MAET' where 'DIGT' = \x85\n", "select count(*) into \x85 from 'INUT'\n", "use 'GAEL' select count(*) into \x85 from 'MAET'\n", "use \x8d select count(*) into \x85 from 'MAET'\n" };
    for (int i = 0; i < 5; i++) {
        strcpy((char*)host::Ptr(buf + 16), qs[i]);
        host::Store32(buf, 0xFFFF);
        ctx.r3.u64 = 0; ctx.r4.u64 = 0; ctx.r5.u64 = 0; ctx.r6.u64 = buf + 16; ctx.r7.u64 = buf; ctx.r8.u64 = 100;
        if (i == 4) { ctx.r7.u64 = 0x4741454C; ctx.r8.u64 = buf; }
        ctx.r1.u64 = saved.r1.u64 - 0x400;
        __imp__sub_8329BCA0(ctx, base);
        fprintf(stderr, "[tdbprobe] q%d r3=%08X count=%d\n", i, ctx.r3.u32, (int)host::Load32(buf));
    }
    ctx = saved;
    for (uint32_t a = 0xA69DA594; a < 0xA69DA594 + 0x80; a += 32) DumpMem("LEAG", a, 32);
    { int h = 0; for (uint32_t a = 0xA6000000; a < 0xA7000000 && h < 30; a += 4) if (host::Load32(a + 8) == 0xA69DA594 && host::Load32(a + 4) > 0x01000000 && host::Load32(a + 4) < 0x02000000) { h++; DumpMem("TAB", a, 64); } }
    for (uint32_t a = 0xA6A0F9C0; a < 0xA6A0F9C0 + 0x100; a += 32) DumpMem("x", a, 32);
    // find every loaded TDB image (header 'DB' 00 08) and every pointer to it
    uint32_t defdb = host::Load32(0x83EEC014);
    fprintf(stderr, "[tdbprobe] default db ptr %08X:", defdb);
    for (int i = 0; i < 64; i += 4) fprintf(stderr, " %08X", defdb ? host::Load32(defdb + i) : 0);
    fprintf(stderr, "\n");
    for (uint32_t a = 0x40000000; a < 0x60000000; a += 4)
        if (host::Load32(a) == 0x44420008 && host::Load32(a + 4) == 0x01000000) {
            uint32_t nt = host::Load32(a + 16);
            fprintf(stderr, "[tdbprobe] db image at %08X size %X tables %u first %.4s; refs:", a, host::Load32(a + 8), nt, (const char*)host::Ptr(a + 24));
            int refs = 0;
            for (uint32_t b = 0x40000000; b < 0x60000000 && refs < 6; b += 4) if (host::Load32(b) == a) { fprintf(stderr, " %08X", b); refs++; }
            fprintf(stderr, "\n");
        }
}
extern "C" PPC_FUNC(__imp__sub_8297CFD0);
PPC_FUNC(sub_8297CFD0) { if (getenv("NCAA_UILOG")) TdbProbe(ctx, base); __imp__sub_8297CFD0(ctx, base); }
extern "C" PPC_FUNC(__imp__sub_8328E690);
PPC_FUNC(sub_8328E690)
{
    uint32_t id = ctx.r3.u32, lr = uint32_t(ctx.lr);
    __imp__sub_8328E690(ctx, base);
    if (getenv("NCAA_UILOG")) fprintf(stderr, "[tdbopen] id=%.4s (%08X) -> r3=%08X lr=%08X\n", (const char*)&id, id, ctx.r3.u32, lr);
}
#define TDB_RET_HOOK(X) extern "C" PPC_FUNC(__imp__sub_##X); \
PPC_FUNC(sub_##X) { uint32_t a3 = ctx.r3.u32, a4 = ctx.r4.u32, a5 = ctx.r5.u32, a6 = ctx.r6.u32, lr = uint32_t(ctx.lr); __imp__sub_##X(ctx, base); \
    static int n; if (getenv("NCAA_UILOG") && n++ < 400) fprintf(stderr, "[tdbret] " #X "(%08X,%08X,%08X,%08X) -> %08X lr=%08X\n", a3, a4, a5, a6, ctx.r3.u32, lr); }
TDB_RET_HOOK(8329CB28)
TDB_RET_HOOK(8329C988)
TDB_RET_HOOK(8329B160)
TDB_RET_HOOK(83299BB8)
TDB_RET_HOOK(83297C40)
TDB_RET_HOOK(83298000)
TDB_RET_HOOK(83284A20)
TDB_RET_HOOK(83288500)
TDB_RET_HOOK(832969B0)

// ---- guard: method 82B2C928 (reached through the vtable thunk 82B2F540) on a 928-byte slot whose +624 object is gone.
// The slot release 82B2EF80 zeroes +624 first and resets the rest (+4 = -1, ...) later, with no lock; a call on the slot
// in between made a virtual call through *(0 + 16) and crashed ("null function pointer called from 82B2C970", seen
// once during repeated delay-of-game penalties). Skip the call on such a slot and log who released it.
namespace
{
    struct SlotRelease { uint32_t thread, lr; uint64_t when; bool done; };
    std::mutex g_slotLock;
    std::map<uint32_t, SlotRelease> g_slotRelease; // slot address -> last release
    // first call of each slot function on each guest thread (shows whether slots are shared between threads)
    void NoteThread(const char* fn, PPCContext& ctx)
    {
        static std::mutex m; static std::map<std::pair<const char*, uint32_t>, bool> seen;
        uint32_t t = host::CurrentGuestThreadId();
        std::lock_guard l(m);
        if (seen.emplace(std::make_pair(fn, t), true).second)
            fprintf(stderr, "[slotthread] %s first on thread %u (stack %s)\n", fn, t, host::GuestBacktrace(ctx.r1.u32, uint32_t(ctx.lr), 6).c_str());
    }
    uint64_t NowMs() { return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }
}
extern "C" PPC_FUNC(__imp__sub_82B2EF80);
PPC_FUNC(sub_82B2EF80)
{
    uint32_t arr = host::Load32(host::Load32(ctx.r3.u32 + 740)), slot = arr + ctx.r4.u32 * 928, lr = uint32_t(ctx.lr);
    NoteThread("release 82B2EF80", ctx);
    static std::atomic<int> releases{0};
    if ((++releases & 255) == 1) fprintf(stderr, "[slotthread] %d slot releases so far\n", releases.load());
    { std::lock_guard l(g_slotLock); g_slotRelease[slot] = { host::CurrentGuestThreadId(), lr, NowMs(), false }; }
    __imp__sub_82B2EF80(ctx, base);
    { std::lock_guard l(g_slotLock); g_slotRelease[slot].done = true; }
}
// Take a block from one of the job system's lock-free free lists (r3 = address of the head, r4 = offset of the "next" link
// inside a block; returns the block or 0). The game reads the head with lwarx, then its link, and stores the link as the
// new head with stwcx, which on the console fails if anything wrote the head in between. Recompiled, stwcx only compares
// the value: when other threads took block A and its successor and put A back meanwhile, the head is A again, the store
// succeeds with an outdated link, and a block still in use is handed out a second time. That is behind the calls through
// null pointers in job and animation code (jobs overwritten, reference counts dropped twice). Only this function removes
// blocks, so letting one thread at a time do so keeps A from leaving and coming back; giving back (82A22508) is safe as is.
// It is the only one of the game's 2607 lwarx/stwcx sequences that loads through the reserved value.
static std::atomic<bool> g_popLocks[64];
PPC_FUNC(sub_82A22528)
{
    const uint32_t head = ctx.r3.u32, link = ctx.r4.u32;
    auto* p = reinterpret_cast<std::atomic<uint32_t>*>(base + head);
    auto& lock = g_popLocks[(head >> 2) * 2654435761u >> 26];
    for (int spins = 0; lock.exchange(true, std::memory_order_acquire); )
        while (lock.load(std::memory_order_relaxed))
            if (++spins & 63) __builtin_ia32_pause(); else std::this_thread::yield();
    uint32_t raw = p->load(std::memory_order_acquire), block;
    do block = __builtin_bswap32(raw);
    while (block && !p->compare_exchange_weak(raw, __builtin_bswap32(host::Load32(block + link)), std::memory_order_acq_rel, std::memory_order_acquire));
    lock.store(false, std::memory_order_release);
    if (block) host::Store32(block + link, 0);
    ctx.r3.u64 = block;
}

extern "C" PPC_FUNC(__imp__sub_82B2C928);
PPC_FUNC(sub_82B2C928)
{
    uint32_t slot = ctx.r4.u32;
    NoteThread("method 82B2C928", ctx);
    if (slot >= 0x40000000 && slot < 0xC0000000 && host::Load32(slot + 624) == 0)
    {
        static std::atomic<int> n{0};
        if (n++ < 20)
        {
            SlotRelease r{}; bool known = false;
            { std::lock_guard l(g_slotLock); auto it = g_slotRelease.find(slot); if (it != g_slotRelease.end()) { r = it->second; known = true; } }
            fprintf(stderr, "[slotguard] 82B2C928 on slot %08X with no +624 object (thread %u, +4=%08X +14=%04X); stack %s\n",
                    slot, host::CurrentGuestThreadId(), host::Load32(slot + 4), host::Load32(slot + 12) & 0xFFFF,
                    host::GuestBacktrace(ctx.r1.u32, uint32_t(ctx.lr)).c_str());
            if (known) fprintf(stderr, "[slotguard]   last release: thread %u from %08X, %llu ms ago, %s\n", r.thread, r.lr,
                               (unsigned long long)(NowMs() - r.when), r.done ? "finished" : "STILL RUNNING");
            else fprintf(stderr, "[slotguard]   slot was never released through 82B2EF80\n");
        }
        static const bool off = getenv("NCAA_NOSLOTGUARD") != nullptr; // set to let the original crash happen
        if (!off) return;
    }
    __imp__sub_82B2C928(ctx, base);
}

// Team select lists the teams of one type (r6: 0 = FBS, 1 = FCS): ids into r4, at most r5, count returned. The disc's FCS
// teams are nameless fillers and stay hidden, but mods\add_fcs.py puts real schools there and adds more (ids from 165 on).
// They must stay type 1, because that is how a match knows to take their players from the generic rosters (829D1D48), so
// they are added to the list here.
static bool g_moreSchools = false; // teams 240-400 exist only with mods/fcs_real.py
extern "C" PPC_FUNC(__imp__sub_825A27A8);
PPC_FUNC(sub_825A27A8)
{
    const uint32_t self = ctx.r3.u32, out = ctx.r4.u32, room = ctx.r5.u32, type = ctx.r6.u32;
    __imp__sub_825A27A8(ctx, base);
    const uint32_t n = ctx.r3.u32;
    if (type != 0 || n >= room) return;
    ctx.r3.u64 = self; ctx.r4.u64 = out + 4 * n; ctx.r5.u64 = room - n; ctx.r6.u64 = 1;
    __imp__sub_825A27A8(ctx, base);
    const uint32_t more = ctx.r3.u32;
    bool real = false;
    for (uint32_t i = 0; i < more; i++)
    {
        const uint32_t id = host::Load32(out + 4 * (n + i));
        real |= id >= 165;
        g_moreSchools |= id >= 240 && id <= 400;
    }
    uint32_t total = n;
    for (uint32_t i = 0; real && i < more; i++)
        if (uint32_t id = host::Load32(out + 4 * (n + i)); id != 162) host::Store32(out + 4 * total++, id); // 162 = "FBS Generic"
    ctx.r3.u64 = total;
}

// Favorite Team, Default Home Team and Default Away Team (System Settings, and the question at the first start): 82774F80 fills one
// option's list (r4) with the first 126 FBS teams; 825A41A8 gives team n's name and id. The list is written again here with the teams
// of team select, so with all FBS teams and the FCS schools. Default Home and Away have three more entries at the end.
static thread_local std::vector<uint32_t> t_listed;
static thread_local uint32_t t_chosen = 0, t_setting = 0;
extern "C" PPC_FUNC(__imp__sub_825A41A8);
PPC_FUNC(sub_825A41A8) { __imp__sub_825A41A8(ctx, base); t_listed.push_back(ctx.r3.u32); }
extern "C" PPC_FUNC(__imp__sub_825203E8);
PPC_FUNC(sub_825203E8) { __imp__sub_825203E8(ctx, base); t_chosen = ctx.r3.u32; t_setting = 0; }                       // the user's favorite
extern "C" PPC_FUNC(__imp__sub_82521210);
PPC_FUNC(sub_82521210) { const uint32_t key = ctx.r5.u32, out = ctx.r6.u32; __imp__sub_82521210(ctx, base); t_chosen = host::Load32(out); t_setting = key; }
PPC_FUNC(sub_8290AB30);                                                                                                // a team's name
extern "C" PPC_FUNC(__imp__sub_82774F80);
PPC_FUNC(sub_82774F80)
{
    const uint32_t list = ctx.r4.u32;
    PPCContext c = ctx;
    c.r1.u64 = (ctx.r1.u32 - 0x1000) & ~15u;
    t_listed.clear();
    __imp__sub_82774F80(ctx, base);
    const uint32_t before = uint32_t(t_listed.size());
    if (!before) return;
    const uint32_t name = c.r1.u32 + 0x180, ids = c.r1.u32 + 0x200;
    c.r3.u64 = 0; c.r4.u64 = ids; c.r5.u64 = 400; c.r6.u64 = 0;
    PPCContext d = c;
    sub_825A27A8(d, base);
    const uint32_t teams = d.r3.u32;
    if (teams <= before) return;                                                // the disc game
    auto put = [&](uint32_t method, uint32_t row, uint32_t key, uint32_t value)     // 1 number of rows, 3 yes or no, 4 number, 6 text
    {
        PPCContext m = c;
        m.r3.u64 = list; m.r4.u64 = row; m.r5.u64 = key; m.r6.u64 = value;
        (PPC_LOOKUP_FUNC(base, host::Load32(host::Load32(list) + 4 * method)))(m, base);
    };
    enum : uint32_t { SHOWN = 0x8202E670, VALUE = 0x8202E678, DEFAULT = 0x82061144, RESET = 0x82061170 };
    struct Extra { uint32_t text, value; };
    std::vector<Extra> extras;
    if (t_setting) extras = { { 0x8206A228, 0 }, { t_setting == 0x48464450 ? 0x8206CDECu : 0x8206CDDCu, uint32_t(-1) }, { 0x82005C38, t_setting == 0x48464450 ? uint32_t(-3) : uint32_t(-2) } };
    // the game's marks: the chosen row (the first when it is none of them), and what "reset to default" goes back to
    uint32_t marked = 0, chosen = 0;
    for (uint32_t i = 0; i < before; i++) if (t_listed[i] == t_chosen) marked = i;
    for (uint32_t i = 0; i < extras.size(); i++) if (extras[i].value == t_chosen) marked = before + i;
    const uint32_t last = extras.empty() ? marked : t_setting == 0x48464450 ? before : before + 2;
    put(3, marked, DEFAULT, 0); put(3, last, RESET, 0);
    put(1, teams + uint32_t(extras.size()), 0, 0);
    for (uint32_t i = 0; i < teams; i++)
    {
        const uint32_t id = host::Load32(ids + 4 * i);
        d = c; d.r3.u64 = id; d.r4.u64 = name; d.r5.u64 = 23;
        sub_8290AB30(d, base);
        put(6, i, SHOWN, name); put(4, i, VALUE, id);
        if (id == t_chosen) chosen = i;
    }
    for (uint32_t i = 0; i < extras.size(); i++)
    {
        put(6, teams + i, SHOWN, extras[i].text); put(4, teams + i, VALUE, extras[i].value);
        if (extras[i].value == t_chosen) chosen = teams + i;
    }
    put(3, chosen, DEFAULT, 1);
    put(3, extras.empty() ? chosen : last - before + teams, RESET, 1);
}

// GetCustomLogoStatus of the menu scripts: logos 201-401 (r5) are those of downloaded Team Builder teams, and team select says
// "Press A to load team" for them. The schools of mods/fcs_real.py have logos in that range that are always there.
extern "C" PPC_FUNC(__imp__sub_82731C08);
PPC_FUNC(sub_82731C08)
{
    if (g_moreSchools && ctx.r5.s32 >= 201 && ctx.r5.s32 <= 401) ctx.r5.u64 = 0;
    __imp__sub_82731C08(ctx, base);
}

// Play Now gives both teams temporary ids before a match (home 0), but the generic players of an FCS team stay filed under
// its own id (TOID), so 829F3688 found none and the team had nobody on the field. Load them under the own id, then give
// players and depth chart the temporary one, the way 829A50B8 does it for the game's other generic teams.
static thread_local bool t_matchRosters = false;
extern "C" PPC_FUNC(__imp__sub_829F3688);
PPC_FUNC(sub_829F3688)
{
    const bool was = t_matchRosters;
    t_matchRosters = true;
    __imp__sub_829F3688(ctx, base);
    t_matchRosters = was;
}
static uint32_t GenericTeamOwnId(const PPCContext& ctx, uint8_t* base)
{
    const uint32_t id = ctx.r3.u32;
    if (!t_matchRosters || ctx.r4.u32 != 1) return id;
    const uint32_t out = ctx.r1.u32 - 0x100;
    host::Store32(out, id);
    PPCContext c = ctx;
    c.r1.u64 = ctx.r1.u32 - 0x200;
    c.r3.u64 = c.r4.u64 = c.r5.u64 = 0;
    c.r6.u64 = 0x8207A2D8; // select <field> into <int> from 'TEAM' where 'TGID' = <int>
    c.r7.u64 = 0x44494F54; // TOID
    c.r8.u64 = out;
    c.r9.u64 = id;
    sub_8329BCA0(c, base);
    return c.r3.s32 == 0 ? host::Load32(out) : id;
}
extern "C" PPC_FUNC(__imp__sub_829D1D48);
PPC_FUNC(sub_829D1D48) // players
{
    ctx.r3.u64 = GenericTeamOwnId(ctx, base);
    __imp__sub_829D1D48(ctx, base);
}
PPC_EXTERN_FUNC(sub_82983F90);
extern "C" PPC_FUNC(__imp__sub_829D1E70);
PPC_FUNC(sub_829D1E70) // depth chart, always right after the players
{
    const uint32_t id = ctx.r3.u32, own = GenericTeamOwnId(ctx, base);
    ctx.r3.u64 = own;
    __imp__sub_829D1E70(ctx, base);
    if (own == id) return;
    const uint64_t ret = ctx.r3.u64;
    PPCContext c = ctx;
    for (uint32_t table : { 0x41474C50u, 0x41474344u }) // PLGA, DCGA
    {
        c.r3.u64 = c.r4.u64 = c.r5.u64 = 0;
        c.r6.u64 = 0x820CBFB8; // update <table> set 'TGID' = <int> where 'TGID' = <int>
        c.r7.u64 = table; c.r8.u64 = id; c.r9.u64 = own;
        sub_8329BCA0(c, base);
    }
    c.r3.u64 = id; c.r4.u64 = 1;
    sub_82983F90(c, base); // player ids to match
    ctx.r3.u64 = ret;
}

// The stadium of a match (GINF.SGID). An online match takes the home team's own, and most FCS schools have none (1023): the
// field stayed grey and nobody on it was drawn. They get Falcon Stadium, as in Play Now.
extern "C" PPC_FUNC(__imp__sub_8291AA60);
PPC_FUNC(sub_8291AA60)
{
    if (ctx.r3.u32 == 1023) ctx.r3.u64 = 0;
    __imp__sub_8291AA60(ctx, base);
}

// The version of the rosters, which both players of an online match must share. In the game it is a fixed number, whatever mod is loaded. So
// what stands for the teams goes behind it (rosters.cpp): "436.1A2B3C4D", which still reads as 436. What those teams are like the server compares.
extern "C" PPC_FUNC(__imp__sub_826875B0);
PPC_FUNC(sub_826875B0) // buffer, its size
{
    const uint32_t text = ctx.r4.u32, room = ctx.r5.u32;
    __imp__sub_826875B0(ctx, base);
    if (!text) return;
    netreal::MarkTeams(ctx, base);
    if (!netreal::Teams) return;
    char s[32]; snprintf(s, sizeof(s), "%.20s.%08X", (const char*)base + text, netreal::TeamList.load());
    if (strlen(s) < room) strcpy((char*)base + text, s);
    fprintf(stderr, "[live] roster version %s\n", s);
}

// How many FBS teams Dynasty makes room for. The game was built for exactly 126; recomp/fix_team_limit.py makes its loops use
// this number and gives its arrays room for kMaxTeams. It follows the game's own list of FBS teams (TEAM.TTYP 0), which
// sub_8291D918 fills from the database whenever a dynasty, save or roster is opened. Never below 126, so nothing changes for the
// disc game and for saves made with 126 teams.
static constexpr int kMaxTeams = 144; // ROOM in fix_team_limit.py must be the same
extern "C" int g_maxTeams;
int g_maxTeams = 126;
extern "C" PPC_FUNC(__imp__sub_8291D918);
PPC_FUNC(sub_8291D918)
{
    __imp__sub_8291D918(ctx, base);
    const int teams = host::Load32(0x83E8DCF4) >> 16;
    const int cap = std::clamp(teams, 126, kMaxTeams);
    if (cap != g_maxTeams || teams > kMaxTeams)
        fprintf(stderr, "[teams] %d FBS teams, room for %d\n", teams, cap);
    g_maxTeams = cap;
}
// On the field, or in a menu? A match tells its screens what state it is in: 1 before the snap, 2 the coin toss, 3 the play, 4 after it,
// 5 the play call. The pause menu and the Skills Trainer's boxes come on top of any of them.
static uint32_t g_matchState = 0;
static void Field(uint32_t state, bool paused)
{
    static const bool l = getenv("NCAA_UILOG") != nullptr;
    if (l) fprintf(stderr, "[match] state %u%s\n", state, paused ? ", paused" : "");
    g_matchState = state;
    controls::OnField(!paused && (state == 1 || state == 3 || state == 4));
    firstperson::Match(state, paused);
}
static void FieldCall(const char* script)
{
    if (!strcmp(script, "GameResumeGame") || !strcmp(script, "StopTutorialVideo") || !strcmp(script, "ClosePreDrillTip")) Field(g_matchState, false);
    else if (!strcmp(script, "InitTutorialVideo") || !strcmp(script, "GetTutorialInfo")) Field(g_matchState, true);       // the Skills Trainer's boxes
    else if (!strcmp(script, "GameLoadFrontEnd")) Field(0, false);      // the match is over
}
extern "C" PPC_FUNC(__imp__sub_825D5538);
PPC_FUNC(sub_825D5538) { Field(ctx.r4.u32, false); __imp__sub_825D5538(ctx, base); }
extern "C" PPC_FUNC(__imp__sub_8279BB60);
PPC_FUNC(sub_8279BB60) { Field(g_matchState, true); __imp__sub_8279BB60(ctx, base); }

// What the menus' scripts ask of the game, with their whole-number arguments (logged with NCAA_UILOG)
static uint32_t g_scriptCall = 0;
extern "C" PPC_FUNC(__imp__sub_82A33358);
PPC_FUNC(sub_82A33358)
{
    static const bool l = getenv("NCAA_UILOG") != nullptr;
    g_scriptCall = ctx.r3.u32;
    if (l) fprintf(stderr, "[script] %s\n", (const char*)host::Ptr(ctx.r3.u32));
    host::ScriptCall(ctx, base, (const char*)host::Ptr(ctx.r3.u32));
    FieldCall((const char*)host::Ptr(ctx.r3.u32));
    if (netreal::On()) netreal::RosterWork(ctx, base);
    if (netreal::On() && !netreal::Teams) // known from the main menu on: an invite can come before any other online page is opened
    {
        static auto next = std::chrono::steady_clock::time_point{};
        if (const auto now = std::chrono::steady_clock::now(); now >= next) { next = now + std::chrono::seconds(1); netreal::MarkTeams(ctx, base); }
    }
    __imp__sub_82A33358(ctx, base);
}
extern "C" PPC_FUNC(__imp__sub_82A33360);
PPC_FUNC(sub_82A33360)
{
    static const bool l = getenv("NCAA_UILOG") != nullptr;
    const uint32_t i = ctx.r3.u32;
    __imp__sub_82A33360(ctx, base);
    host::MenuFocus(ctx, base, g_scriptCall, i, ctx.r3.u32);
    if (g_scriptCall) career::Number(ctx, base, (const char*)host::Ptr(g_scriptCall), i, ctx.r3.u32);
    if (g_scriptCall) ctx.r3.s64 = int32_t(portal::Number((const char*)host::Ptr(g_scriptCall), i, ctx.r3.u32));
    if (const uint32_t v = host::MenuNumber(ctx, base, g_scriptCall, i, ctx.r3.u32); v != ctx.r3.u32) ctx.r3.s64 = int32_t(v);
    if (l) fprintf(stderr, "[script]   %u: %d\n", i, ctx.r3.s32);
}
// a page opens one of its data sources (r4: its number)
extern "C" PPC_FUNC(__imp__sub_825C0A08);
PPC_FUNC(sub_825C0A08)
{
    static const bool l = getenv("NCAA_UILOG") != nullptr;
    const uint32_t n = ctx.r4.u32;
    __imp__sub_825C0A08(ctx, base);
    if (l) fprintf(stderr, "[source] %u: %08X\n", n, ctx.r3.u32);
}
// NCAA_PKGLOG=1: every picture or movie the menus ask a package for in the background, and the answer. The game counts the ones
// under way (83E9D360) and does not start a match before that count is 0.
static bool PkgLog() { static const bool on = getenv("NCAA_PKGLOG") != nullptr; return on; }
static std::string PkgName(uint32_t pkg)
{
    const uint32_t asset = host::Load32(pkg + 4);
    return asset ? std::string((const char*)host::Ptr(asset + 8)) : std::string("?");
}
extern "C" PPC_FUNC(__imp__sub_82C2EA18);
PPC_FUNC(sub_82C2EA18)
{
    const uint32_t pkg = ctx.r3.u32, id = ctx.r4.u32, lr = uint32_t(ctx.lr);
    if (PkgLog()) fprintf(stderr, "[pkg] t%u %08X asks %d of %s (under way %d), lr=%08X\n", host::CurrentGuestThreadId(), pkg, int(id), PkgName(pkg).c_str(), int(host::Load32(0x83E9D360)), lr);
    __imp__sub_82C2EA18(ctx, base);
    if (PkgLog()) fprintf(stderr, "[pkg]   asked %d of %08X, under way %d\n", int(id), pkg, int(host::Load32(0x83E9D360)));
}
extern "C" PPC_FUNC(__imp__sub_82C2C6A0);
PPC_FUNC(sub_82C2C6A0)
{
    if (PkgLog()) fprintf(stderr, "[pkg] t%u %08X answers place %d with %08X, under way %d\n", host::CurrentGuestThreadId(), ctx.r3.u32, ctx.r4.s32, host::Load32(ctx.r6.u32), int(host::Load32(0x83E9D360)));
    __imp__sub_82C2C6A0(ctx, base);
}
extern "C" PPC_FUNC(__imp__sub_82C2DB90);
PPC_FUNC(sub_82C2DB90)
{
    const std::string name((const char*)host::Ptr(ctx.r4.u32));
    const bool async = uint8_t(ctx.r6.u32) != 0;
    __imp__sub_82C2DB90(ctx, base);
    if (PkgLog()) fprintf(stderr, "[pkg] t%u opens %s%s -> %08X, under way %d\n", host::CurrentGuestThreadId(), name.c_str(), async ? " (background)" : "", ctx.r3.u32, int(host::Load32(0x83E9D360)));
}
// NCAA_OSDKLOG=1: the online library's own log (rooms, players, messages between the two games). The disc's version formats
// nothing any more, but every call and its text are still there.
extern "C" PPC_FUNC(__imp__sub_83776930);
PPC_FUNC(sub_83776930)
{
    static const bool on = getenv("NCAA_OSDKLOG") != nullptr;
    if (on && ctx.r5.u32 >= 0x82000000 && ctx.r5.u32 < 0x84000000)
    {
        const uint32_t args[5] = { ctx.r6.u32, ctx.r7.u32, ctx.r8.u32, ctx.r9.u32, ctx.r10.u32 };
        std::string line; int n = 0;
        for (const char* f = (const char*)host::Ptr(ctx.r5.u32); *f; f++)
        {
            if (*f != '%') { line += *f; continue; }
            f++;
            while (*f && strchr("0123456789.-lh", *f)) f++;
            if (!*f) break;
            if (*f == '%') { line += '%'; continue; }
            const uint32_t v = n < 5 ? args[n] : 0; n++;
            char num[32]; snprintf(num, sizeof(num), *f == 'd' || *f == 'i' ? "%d" : *f == 'u' ? "%u" : "%08X", v);
            const bool text = *f == 's' && v >= 0x10000;
            line += text ? std::string((const char*)host::Ptr(v)).substr(0, 200) : std::string(num);
        }
        fprintf(stderr, "[osdk] t%u %s\n", host::CurrentGuestThreadId(), line.c_str());
    }
    __imp__sub_83776930(ctx, base);
}
// Finds a file in a package by its number. A package that says its list is sorted is searched the quick way, but the disc's bowl
// logos say so while 17, 217 and 218 stand behind 511: those were never found, nobody answered the request, and the next match
// waited for the picture on a black screen for good (a new coach's contract shows the bowls of the last seasons). Small
// packages are therefore looked through one by one when the quick way finds nothing.
extern "C" PPC_FUNC(__imp__sub_83663710);
extern "C" PPC_FUNC(__imp__sub_83663A40);
PPC_FUNC(sub_83663710)
{
    const PPCContext before = ctx;
    __imp__sub_83663710(ctx, base);
    if (ctx.r3.s32 != 0 || host::Load32(before.r3.u32) > 512) return;
    ctx = before;
    __imp__sub_83663A40(ctx, base);
    if (PkgLog() && ctx.r3.s32 != 0) fprintf(stderr, "[pkg] %08X:%llX found out of order\n", before.r4.u32, (unsigned long long)before.r5.u64);
}
// The audio callback: see AudioCallbackLock in audio.cpp.
extern "C" PPC_FUNC(__imp__sub_8303B420);
PPC_FUNC(sub_8303B420) { __imp__sub_8303B420(ctx, base); host::AudioCallbackLock(false); }
// Sets up the kind of save file for rosters: +24 is the room for the database in it, 1400 KB on the disc. With the FCS schools it needs about
// 2.4 MB and was cut off when saved: the file had no teams any more. Rosters of the other kind are hidden (OtherGames in xam.cpp), so the
// two sizes never meet.
extern "C" PPC_FUNC(__imp__sub_8287CE60);
PPC_FUNC(sub_8287CE60)
{
    const uint32_t type = ctx.r3.u32;
    __imp__sub_8287CE60(ctx, base);
    if (fcs::Loaded()) host::Store32(type + 24, 3584 * 1024);
}
// Loads a menu script: r4 = its code, r5 = its table of texts and numbers ("Apt1", +24 count, +28 offset; 8 bytes each: type (1 = text),
// value). Signed in, the main menu adds a box for EA's adverts under Team Management and moves the other tiles; there are no adverts any
// more. It does so when GetOnline().GetLoginModule().IsLoggedIn() is true. That one call gets a name nobody has, whose answer is "no", so
// the menu is the same online and offline. The script that draws the tiles (MainMenuArt) asks the same to size Settings and Extras.
// The texts in a row are found in these two scripts only.
extern "C" PPC_FUNC(__imp__sub_82E15E50);
PPC_FUNC(sub_82E15E50)
{
    const uint32_t c = ctx.r5.u32;
    if (c && host::Load32(c) == 0x41707431)
    {
        const uint32_t count = host::Load32(c + 24), items = c + host::Load32(c + 28);
        auto is = [&](uint32_t i, const char* text)
        {
            const uint32_t v = host::Load32(items + i * 8 + 4);
            return host::Load32(items + i * 8) == 1 && v && v < 0x1000000 && !strcmp((const char*)host::Ptr(c + v), text);
        };
        if (count < 0x10000)
            for (uint32_t i = 0; i + 7 < count; i++)
                if (is(i, "IsLoggedIn") && ((is(i + 1, "MAINMENU") && is(i + 6, "GetBannerAds")) || is(i + 1, "MAINMENU_EASPORTSEXTRAS")))
                {
                    host::Store32(items + i * 8 + 4, host::Load32(items + i * 8 + 12));
                    fprintf(stderr, "[menu] main menu %s: same online as offline\n", is(i + 1, "MAINMENU") ? "tiles" : "tile sizes");
                }
    }
    __imp__sub_82E15E50(ctx, base);
}
