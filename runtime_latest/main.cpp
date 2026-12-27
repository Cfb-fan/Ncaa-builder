// NCAA 14 recompiled runtime: loader and entry point.
// Personal project; not for redistribution.
//
// Usage: ncaa14 [path/to/default.xex]
#include "host.h"

#include <chrono>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include <file.h>
#include <image.h>
#include <xex.h>

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <thread>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#   define WIN32_LEAN_AND_MEAN
#   include <windows.h>
#   include <mmsystem.h>
#   include <process.h>
#   include <tlhelp32.h>
#else
#   include <pthread.h>
#   include <signal.h>
#   include <sys/mman.h>
#   include <unistd.h>
#   include <unistd.h>
#   include <ucontext.h>
#endif

extern std::unordered_map<size_t, const char*> XboxKernelExports; // from XenonUtils
extern std::unordered_map<size_t, const char*> XamExports;

namespace host
{
    uint8_t* g_base = nullptr;
    static uint8_t* g_regionStart = nullptr; // start of the reservation (below g_base, see kBelowGuest)
    uint32_t g_xexHeader = 0;

    static constexpr uint64_t kGuestSpace = 0x100000000ull;
    // The recompiled code finds indirect-call targets at base + IMAGE_BASE + IMAGE_SIZE + (addr - CODE_BASE) * 2.
    // For addr 0 (a null function pointer) that slot is ~2 GB below the guest base, so we also reserve that much
    // below it and put a trap there.
    static constexpr uint64_t kBelowGuest = 0xC0000000ull;
    static constexpr uint32_t kEntryPoint = 0x824B5F90;

    // ---------------------------------------------------------------- guest memory

    // The console's 512 MB of RAM is one physical pool. Title virtual memory (0x40000000-0x5FFFFFFF here) and the
    // physical views at 0xA0000000, 0xC0000000 and 0xE0000000 are all windows onto it, so the GPU -- which only sees
    // physical addresses -- reads the same bytes the CPU wrote through any of them. We reproduce that with one 512 MB
    // shared-memory object mapped at all four guest ranges.
    static constexpr uint32_t kPhysicalSize = 0x20000000;
    static constexpr uint32_t kViews[] = { 0x40000000, 0xA0000000, 0xC0000000, 0xE0000000 };

#ifdef _WIN32
    // flags.txt "watch:XXXXXXXX:N" (physical address, bytes): log which host code writes there. The pages are made
    // read-only in all four views; a write faults, gets logged by its code address (RVA in ncaa14.exe, map it to a
    // recompiled function with the symbol table), is let through by unprotecting the page for one single-stepped
    // instruction, and the page is protected again.
    static std::atomic<uint32_t> g_watchLo{0}, g_watchHi{0};
    static thread_local uint32_t t_watchReprotect = 0; // physical page + 1
    static thread_local uint32_t t_watchAddr = 0;
    static thread_local uint64_t t_watchRva = 0;
    static std::mutex g_watchLock;
    static std::map<uint64_t, uint32_t> g_watchSeen;
    static void ProtectPhys(uint32_t page, bool ro)
    {
        DWORD old;
        for (uint32_t v : kViews) VirtualProtect(g_base + v + page, 4096, ro ? PAGE_READONLY : PAGE_READWRITE, &old);
    }
    static LONG WatchHandler(EXCEPTION_POINTERS* e)
    {
        auto* rec = e->ExceptionRecord;
        if (rec->ExceptionCode == EXCEPTION_SINGLE_STEP && t_watchReprotect)
        {
            uint32_t page = t_watchReprotect - 1; t_watchReprotect = 0;
            uint32_t lo = g_watchLo, hi = g_watchHi;
            {
                // report writers that leave a solid-cyan DXT1 block (07FF 07FF 00000000), the broken field texture
                uint32_t blk = t_watchAddr & ~7u;
                const uint8_t* b = g_base + 0xA0000000u + blk;
                static const uint8_t cyan[8] = { 0x07, 0xFF, 0x07, 0xFF, 0, 0, 0, 0 };
                static const uint8_t hole[8] = { 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF };
                bool isCyan = memcmp(b, cyan, 8) == 0, isHole = !isCyan && memcmp(b, hole, 8) == 0;
                if (isCyan || isHole)
                {
                    // guest call stack: find the PPCContext among the host registers (its r13 is this thread's PCR)
                    std::string st;
                    uint32_t pcr = host::CurrentGuestPcr(), top = host::CurrentGuestStackTop();
                    auto* c = e->ContextRecord;
                    const DWORD64 regs[] = { c->Rcx, c->Rbx, c->Rsi, c->Rdi, c->Rbp, c->R12, c->R13, c->R14, c->R15, c->Rdx, c->R8, c->R9 };
                    for (DWORD64 r : regs)
                    {
                        auto* ctx = (PPCContext*)r;
                        if (!pcr || r < 0x10000 || (r & 7) || IsBadReadPtr(ctx, sizeof(PPCContext)) || ctx->r13.u32 != pcr) continue;
                        char buf[32]; snprintf(buf, sizeof(buf), "lr %08X:", uint32_t(ctx->lr)); st = buf;
                        uint32_t sp = ctx->r1.u32;
                        for (int i = 0; i < 14 && sp && sp < top; i++)
                        {
                            uint32_t next = host::Load32(sp);
                            if (next <= sp || next > top) break;
                            snprintf(buf, sizeof(buf), " %08X", host::Load32(next - 8)); st += buf;
                            sp = next;
                        }
                        break;
                    }
                    std::lock_guard lk(g_watchLock);
                    static std::map<std::string, uint32_t> cy;
                    std::string key = std::string(isCyan ? "C" : "H") + st;
                    if (cy.size() < 200 && cy[key]++ == 0)
                        fprintf(stderr, "[watch] %s block at %08X written by RVA %llX (thread %lu) %s\n", isCyan ? "CYAN" : "HOLE",
                                blk, (unsigned long long)t_watchRva, GetCurrentThreadId(), st.c_str());
                }
            }
            if (page + 4096 > lo && page < hi) ProtectPhys(page, true);
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        if (rec->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || rec->ExceptionInformation[0] != 1) return 0;
        uint32_t lo = g_watchLo, hi = g_watchHi;
        if (lo == hi) return 0;
        auto addr = (uint8_t*)rec->ExceptionInformation[1];
        if (addr < g_base) return 0;
        uint64_t off = uint64_t(addr - g_base);
        uint32_t phys = 0; bool in = false;
        for (uint32_t v : kViews) if (off >= v && off < uint64_t(v) + kPhysicalSize) { phys = uint32_t(off - v); in = true; }
        if (!in) return 0;
        uint32_t page = phys & ~0xFFFu;
        if (page + 4096 <= lo || page >= hi) return 0;
        uint64_t rva = uint64_t(e->ContextRecord->Rip) - uint64_t((uintptr_t)GetModuleHandleW(nullptr));
        {
            std::lock_guard lk(g_watchLock);
            uint32_t& n = g_watchSeen[rva];
            if (n++ == 0 && g_watchSeen.size() < 300)
                fprintf(stderr, "[watch] write to %08X from RVA %llX (thread %lu)\n", phys, (unsigned long long)rva, GetCurrentThreadId());
        }
        ProtectPhys(page, false);
        if (phys >= lo && phys < hi) { t_watchReprotect = page + 1; t_watchAddr = phys; t_watchRva = rva; e->ContextRecord->EFlags |= 0x100; }
        return EXCEPTION_CONTINUE_EXECUTION;
    }
#endif
    static void ReserveGuestMemory()
    {
#ifdef _WIN32
        // find a free 7 GB range, then rebuild it as reservations around the four views
        uint8_t* region = (uint8_t*)VirtualAlloc(nullptr, kBelowGuest + kGuestSpace, MEM_RESERVE, PAGE_NOACCESS);
        if (!region) Exit(1, "could not reserve 7 GB of address space for the guest");
        VirtualFree(region, 0, MEM_RELEASE);
        g_regionStart = region;
        g_base = region + kBelowGuest;
        HANDLE section = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kPhysicalSize, nullptr);
        if (!section) Exit(1, "could not create the guest's physical memory");
        struct Piece { uint8_t* at; uint64_t size; bool view; };
        const Piece pieces[] = {
            { region, kBelowGuest + 0x40000000ull, false },
            { g_base + 0x40000000, kPhysicalSize, true },
            { g_base + 0x60000000, 0x40000000ull, false },
            { g_base + 0xA0000000, kPhysicalSize, true },
            { g_base + 0xC0000000, kPhysicalSize, true },
            { g_base + 0xE0000000, kPhysicalSize, true },
        };
        for (auto& pc : pieces)
        {
            void* r = pc.view ? MapViewOfFileEx(section, FILE_MAP_ALL_ACCESS, 0, 0, size_t(pc.size), pc.at)
                              : VirtualAlloc(pc.at, size_t(pc.size), MEM_RESERVE, PAGE_NOACCESS);
            if (r != pc.at) Exit(1, "could not lay out the guest address space (another program took part of it; try again)");
        }
        // Other pages are committed on first touch by the exception handler below.
        AddVectoredExceptionHandler(1, [](EXCEPTION_POINTERS* e) -> LONG
            {
                if (LONG r = WatchHandler(e)) return r;
                if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
                auto addr = (uint8_t*)e->ExceptionRecord->ExceptionInformation[1];
                if (addr < g_regionStart || addr >= g_base + kGuestSpace) return EXCEPTION_CONTINUE_SEARCH;
                auto page = (uint8_t*)((uintptr_t)addr & ~uintptr_t(0xFFFF));
                return VirtualAlloc(page, 0x10000, MEM_COMMIT, PAGE_READWRITE) ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
            });
#else
        void* p = mmap(nullptr, kBelowGuest + kGuestSpace, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (p == MAP_FAILED) Exit(1, "could not reserve 7 GB of address space for the guest");
        g_regionStart = (uint8_t*)p;
        g_base = g_regionStart + kBelowGuest;
        int fd = memfd_create("ncaa14-physical", 0);
        if (fd < 0 || ftruncate(fd, kPhysicalSize) != 0) Exit(1, "could not create the guest's physical memory");
        for (uint32_t v : kViews)
            if (mmap(g_base + v, kPhysicalSize, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0) == MAP_FAILED)
                Exit(1, "could not map the guest's physical memory");
        close(fd);
#endif
    }

#ifndef _WIN32
    static uint32_t g_watchLo = 0, g_watchHi = 0;
    static uint8_t* g_watchPage = nullptr;
    static thread_local bool t_watchPaused = false;
#endif

    bool WatchActive()
    {
#ifdef _WIN32
        return g_watchLo != g_watchHi;
#else
        return false;
#endif
    }

    void WatchWrites(uint32_t phys, uint32_t len)
    {
#ifdef _WIN32
        uint32_t lo = g_watchLo, hi = g_watchHi;
        for (uint32_t p = lo & ~0xFFFu; p < hi; p += 4096) ProtectPhys(p, false);
        {
            std::lock_guard lk(g_watchLock);
            for (auto& [r, n] : g_watchSeen) fprintf(stderr, "[watch] RVA %llX wrote %u times\n", (unsigned long long)r, n);
            g_watchSeen.clear();
        }
        g_watchLo = g_watchHi = 0;
        if (!len) return;
        phys &= 0x1FFFFFFF; len = std::min(len, 0x20000000u - phys);
        for (uint32_t p = phys & ~0xFFFu; p < phys + len; p += 4096)
        {
            void* at = g_base + 0xA0000000u + p;
            if (!VirtualAlloc(at, 4096, MEM_COMMIT, PAGE_READWRITE)) {}
        }
        g_watchLo = phys; g_watchHi = phys + len;
        for (uint32_t p = phys & ~0xFFFu; p < phys + len; p += 4096) ProtectPhys(p, true);
        fprintf(stderr, "[watch] watching %08X-%08X\n", phys, phys + len);
#endif
    }

    void FileIoDone()
    {
#ifndef _WIN32
        if (t_watchPaused) { t_watchPaused = false; if (g_watchPage) mprotect(g_watchPage, 4096, PROT_READ); }
#endif
    }

    void CommitGuest(uint32_t guest, uint32_t size)
    {
#ifndef _WIN32
        // debug watchpoint: file I/O into the watched page is done by the kernel, which can't fault into our
        // handler -- report it and let it through
        if (g_watchPage)
        {
            uint32_t page = uint32_t(g_watchPage - g_base);
            if (guest < page + 4096 && guest + size > page)
            {
                bool hits = guest < g_watchHi && guest + size > g_watchLo;
                fprintf(stderr, "[watch t%u] file I/O over %08X-%08X%s\n", CurrentGuestThreadId(), guest, guest + size, hits ? " -- covers the watched range!" : "");
                mprotect(g_watchPage, 4096, PROT_READ | PROT_WRITE);
                t_watchPaused = true;
            }
        }
#endif
#ifdef _WIN32
        if (!size) return;
        uint64_t start = guest & ~0xFFFFull, end = (uint64_t(guest) + size + 0xFFFF) & ~0xFFFFull;
        VirtualAlloc(g_base + start, size_t(end - start), MEM_COMMIT, PAGE_READWRITE);
#else
        (void)guest; (void)size;
#endif
    }

    static std::mutex g_allocLock;
    // One allocator for all guest RAM, as physical page offsets. Heap memory is handed out through the 0x40000000
    // view and "physical" memory through the 0xA0000000 view; both name the same physical pages. The first 1 MB
    // belongs to the system, as on the console.
    static uint32_t g_physUsed = 0x100000;

    static uint32_t Bump(uint32_t& next, uint32_t limit, uint32_t size, uint32_t align, const char* what)
    {
        std::lock_guard lock(g_allocLock);
        if (align < 16) align = 16;
        uint32_t a = (next + align - 1) & ~(align - 1);
        if (uint64_t(a) + size > limit) Exit(1, what);
        next = a + ((size + 15) & ~15u);
        return a;
    }

    uint32_t HeapAlloc(uint32_t size, uint32_t align) { return 0x40000000 + Bump(g_physUsed, kPhysicalSize, size, align, "guest memory (512 MB) exhausted"); }
    uint32_t PhysicalAlloc(uint32_t size, uint32_t align) { return 0xA0000000 + Bump(g_physUsed, kPhysicalSize, size, align, "guest memory (512 MB) exhausted"); }

    // Physical address of a guest virtual address in RAM
    uint32_t PhysicalAddress(uint32_t v)
    {
        if (v >= 0x40000000 && v < 0x40000000 + kPhysicalSize) return v - 0x40000000;
        if (v >= 0xA0000000) return v & 0x1FFFFFFF;
        return v & 0x1FFFFFFF; // outside RAM (the image, registers): no real mapping
    }

    // ---------------------------------------------------------------- strings / handles

    std::string ReadCString(uint32_t guest)
    {
        if (!guest) return "(null)";
        return std::string((const char*)Ptr(guest));
    }

    std::string ReadAnsiString(uint32_t s)
    {
        if (!s) return "(null)";
        uint16_t len = Load16(s);
        uint32_t buf = Load32(s + 4);
        if (!buf) return "";
        return std::string((const char*)Ptr(buf), len);
    }

    std::string ReadObjectName(uint32_t oa)
    {
        if (!oa) return "(null)";
        return ReadAnsiString(Load32(oa + 4));
    }

    static std::atomic<uint32_t> g_nextHandle{ 0xF8000004 };
    uint32_t NewHandle() { return g_nextHandle.fetch_add(4); }

    // ---------------------------------------------------------------- logging

    static std::mutex g_logLock;
    static std::map<std::string, std::pair<uint64_t, bool>> g_importCalls; // name -> (count, implemented)
    static const char* g_lastImport = "(none)";
    static bool g_traceAll = getenv("NCAA_TRACE") != nullptr;

    // What each guest thread last called into the kernel for (printed when the game exits or crashes)
    struct LastCall { const char* name; uint32_t lr, r3, r4, r5; uint64_t count; uint32_t r1; };
    static LastCall g_threadLast[512];

    // flags.txt "dumpthreads": what every guest thread last called into the system for, with its guest call stack
    // (for finding what a hang is waiting on while the game keeps running)
    void DumpThreads()
    {
        std::lock_guard lock(g_logLock);
        fprintf(stderr, "[threads] snapshot:\n");
        // the game's own tick counter (*(*(8200081C)+16), read by sub_82490950): timeouts such as the audio streamer's
        // starvation wait (sub_82BFA150) count against it, so a frozen value means those timeouts never fire
        if (uint32_t tb = Load32(0x8200081C)) fprintf(stderr, "[threads] game tick (*(%08X+16)) = %u, audio starve timeout (83DE3314) = %u\n", tb, Load32(tb + 16), Load32(0x83DE3314));
        for (uint32_t t = 0; t < 512; t++)
        {
            const LastCall& c = g_threadLast[t];
            if (!c.name) continue;
            fprintf(stderr, "[threads] t%u: %s r3=%08X r4=%08X r5=%08X (call %llu) stack: %08X", t, c.name, c.r3, c.r4, c.r5,
                    (unsigned long long)c.count, c.lr);
            uint32_t sp = c.r1;
            for (int i = 0; i < 16 && sp; i++)
            {
                uint32_t next = Load32(sp);
                if (next <= sp || next - sp > 0x100000) break;
                fprintf(stderr, " <- %08X", Load32(next - 8));
                sp = next;
            }
            fprintf(stderr, "\n");
        }
        fflush(stderr);
    }

    void LogImport(const char* name, PPCContext& ctx, bool implemented)
    {
        std::lock_guard lock(g_logLock);
        if (uint32_t t = CurrentGuestThreadId(); t < 512)
        {
            static uint32_t streak[512];
            streak[t] = g_threadLast[t].name == name ? streak[t] + 1 : 0;
            g_threadLast[t] = { name, uint32_t(ctx.lr), ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, g_threadLast[t].count + 1, ctx.r1.u32 };
            // a thread calling the same thing thousands of times in a row is usually polling for something: show who
            if (streak[t] == 2000)
            {
                fprintf(stderr, "[poll t%u] %s x2000, guest call stack: %08X", t, name, uint32_t(ctx.lr));
                uint32_t sp = ctx.r1.u32;
                for (int i = 0; i < 12; i++)
                {
                    uint32_t next = Load32(sp);
                    if (next <= sp || next - sp > 0x100000) break;
                    fprintf(stderr, " <- %08X", Load32(next - 8));
                    sp = next;
                }
                fprintf(stderr, "\n");
            }
        }
        auto& e = g_importCalls[name];
        e.first++;
        e.second = implemented;
        g_lastImport = name;
        if (g_traceAll || e.first <= 3)
            fprintf(stderr, "[%s t%u] %-40s r3=%08X r4=%08X r5=%08X r6=%08X lr=%08X%s\n", implemented ? "impl" : "STUB", CurrentGuestThreadId(), name,
                ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, uint32_t(ctx.lr), (!g_traceAll && e.first == 3) ? "  (further calls not shown)" : "");
    }

    void Unimplemented(const char* name, PPCContext& ctx)
    {
        LogImport(name, ctx, false);
        ctx.r3.u64 = 0;
    }

    void PrintImportSummary()
    {
        std::lock_guard lock(g_logLock);
        uint64_t total = 0;
        fprintf(stderr, "\n==== import calls ====\n");
        for (auto& [name, e] : g_importCalls)
        {
            fprintf(stderr, "  %8llu  %s %s\n", (unsigned long long)e.first, e.second ? "     " : "STUB ", name.c_str());
            total += e.first;
        }
        fprintf(stderr, "  %zu distinct imports, %llu calls, last: %s\n", g_importCalls.size(), (unsigned long long)total, g_lastImport);
    }

#ifdef _WIN32
    // The log goes through a pipe to a writer thread: stderr is unbuffered, so every fprintf was a disk write that the
    // calling thread (and any other thread logging) waited for, and a slow one stalled the GPU thread mid-frame.
    // Exit(), which also ends every crash, waits for the writer, so the last lines are kept.
    static HANDLE g_logPipe = nullptr;
    static std::atomic<bool> g_logWriting{ false };

    static void StartLogWriter()
    {
        int err = _fileno(stderr);
        if (err < 0 || getenv("NCAA_SYNCLOG")) return;
        HANDLE target = nullptr, own = HANDLE(_get_osfhandle(err));
        if (own == INVALID_HANDLE_VALUE || !DuplicateHandle(GetCurrentProcess(), own, GetCurrentProcess(), &target, 0, FALSE, DUPLICATE_SAME_ACCESS)) return;
        HANDLE rd, wr;
        if (!CreatePipe(&rd, &wr, nullptr, 4 << 20)) { CloseHandle(target); return; }
        int fd = _open_osfhandle(intptr_t(wr), _O_TEXT);
        fflush(stderr);
        if (fd < 0 || _dup2(fd, err) != 0) { CloseHandle(target); return; }
        _close(fd);
        setvbuf(stderr, nullptr, _IONBF, 0);
        g_logPipe = rd;
        std::thread([rd, target] {
            static char buf[256 * 1024];
            for (;;)
            {
                DWORD waiting = 0, n = 0, done = 0;
                if (!PeekNamedPipe(rd, nullptr, 0, nullptr, &waiting, nullptr)) return;
                if (!waiting) { std::this_thread::sleep_for(std::chrono::milliseconds(20)); continue; }
                g_logWriting = true; // before the bytes leave the pipe, so FlushLog never sees both empty
                if (ReadFile(rd, buf, sizeof(buf), &n, nullptr) && n) WriteFile(target, buf, n, &done, nullptr);
                g_logWriting = false;
            }
        }).detach();
    }

    static void FlushLog()
    {
        fflush(stderr);
        for (int i = 0; g_logPipe && i < 400; i++) // at most 2 s
        {
            DWORD waiting = 0;
            if (!PeekNamedPipe(g_logPipe, nullptr, 0, nullptr, &waiting, nullptr) || (!waiting && !g_logWriting)) return;
            Sleep(5);
        }
    }
#endif

    void Exit(int code, const char* why)
    {
        // other threads run on while this one reports, and often fail over the same thing: only the first report counts
        static std::atomic<bool> exiting{ false };
        if (exiting.exchange(true)) for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
        fprintf(stderr, "\n[exit] %s\n", why);
        fprintf(stderr, "[memory] %u MB of 512 MB guest RAM in use\n", g_physUsed >> 20);
#ifndef _WIN32
        ProfileReport();
#endif
        fprintf(stderr, "\n==== last kernel call per thread ====\n");
        for (uint32_t t = 0; t < 512; t++)
            if (auto& l = g_threadLast[t]; l.name)
            {
                fprintf(stderr, "  t%-3u %-36s r3=%08X r4=%08X r5=%08X lr=%08X  (%llu calls)\n        stack: %08X", t, l.name, l.r3, l.r4, l.r5, l.lr, (unsigned long long)l.count, l.lr);
                uint32_t sp = l.r1;
                for (int i = 0; i < 14 && sp; i++)
                {
                    uint32_t next = Load32(sp);
                    if (next <= sp || next - sp > 0x100000) break;
                    fprintf(stderr, " <- %08X", Load32(next - 8));
                    sp = next;
                }
                fprintf(stderr, "\n");
            }
        if (g_base) PrintImportSummary();
        fflush(stderr);
#ifdef _WIN32
        FlushLog();
        // Started by double-clicking: this process is the console's only one, so the window would vanish. Wait first.
        DWORD procs[2];
        if (code != 0 && GetConsoleProcessList(procs, 2) == 1) // only keep the console open to show an error
        {
            if (GetConsoleWindow() && IsWindowVisible(GetConsoleWindow()))
            {
                fprintf(stderr, "\nPress Enter to close this window.\n");
                FlushLog();
                getchar();
            }
            else // started by the launcher, with a hidden console: the game would seem frozen, with its picture still drawn
                MessageBoxA(nullptr, "The game has crashed and has to close.\n\nThe details are in run_log.txt, next to the game. "
                            "Starting the game again replaces that file, so copy it first to keep it.",
                            "NCAA 14", MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
        }
#endif
        _Exit(code);
    }

#ifdef _WIN32
    static LONG WINAPI OnCrash(EXCEPTION_POINTERS* e)
    {
        char msg[256];
        auto* rec = e->ExceptionRecord;
        if (rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION)
        {
            uint8_t* a = (uint8_t*)rec->ExceptionInformation[1];
            if (g_base && a >= g_base && a < g_base + kGuestSpace)
                snprintf(msg, sizeof(msg), "access violation at guest address %08X (last import: %s)", uint32_t(a - g_base), g_lastImport);
            else
                snprintf(msg, sizeof(msg), "access violation at host address %p, code at %p (last import: %s)", (void*)a, rec->ExceptionAddress, g_lastImport);
        }
        else
            snprintf(msg, sizeof(msg), "exception %08lX at %p (last import: %s)", rec->ExceptionCode, rec->ExceptionAddress, g_lastImport);
        // where in the executable (RVA, for llvm-nm/addr2line on the build's symbol copy)
        fprintf(stderr, "[exit] code RVA %llX\n", (unsigned long long)((uint8_t*)rec->ExceptionAddress - (uint8_t*)GetModuleHandleA(nullptr)));
        // the calls that led there: a C++ exception (20474343) is always raised in a Windows library, which alone says nothing
        const auto* tib = (const NT_TIB*)NtCurrentTeb();
        const DWORD64 low = (DWORD64)tib->StackLimit, high = (DWORD64)tib->StackBase;
        CONTEXT c = *e->ContextRecord;
        const DWORD64 module = (DWORD64)GetModuleHandleA(nullptr);
        fprintf(stderr, "[exit] called from RVA");
        for (int i = 0, shown = 0; i < 64 && shown < 16 && c.Rip && c.Rsp >= low && c.Rsp + 8 <= high; i++)
        {
            DWORD64 image = 0, frame = 0; void* data = nullptr;
            auto* f = RtlLookupFunctionEntry(c.Rip, &image, nullptr);
            if (image == module) { fprintf(stderr, " %llX", (unsigned long long)(c.Rip - module)); shown++; }
            if (f) RtlVirtualUnwind(0, image, c.Rip, f, &c, &data, &frame, nullptr);
            else { c.Rip = *(DWORD64*)c.Rsp; c.Rsp += 8; }
        }
        fprintf(stderr, "\n");
        Exit(3, msg);
    }
#else
    // Debug write-watchpoint (Linux test builds): NCAA_WATCH=<guest hex address>:<hex length>. The page is made
    // read-only; each write in the range is logged with the host instruction address, then single-stepped.
    static void OnTrap(int, siginfo_t*, void* uc)
    {
        if (g_watchPage) mprotect(g_watchPage, 4096, PROT_READ);
#if defined(__x86_64__)
        ((ucontext_t*)uc)->uc_mcontext.gregs[REG_EFL] &= ~0x100ll;
#endif
    }

    static void OnCrash(int sig, siginfo_t* info, void* uc)
    {
        char msg[320];
        uint8_t* a = (uint8_t*)info->si_addr;
#if defined(__x86_64__)
        if (sig == SIGSEGV && g_watchPage && a >= g_watchPage && a < g_watchPage + 4096)
        {
            uint32_t ga = uint32_t(a - g_base);
            if (ga >= g_watchLo && ga < g_watchHi)
                fprintf(stderr, "[watch t%u] write %08X (+%03X) from host %p\n", CurrentGuestThreadId(), ga, ga - g_watchLo,
                    (void*)((ucontext_t*)uc)->uc_mcontext.gregs[REG_RIP]);
            mprotect(g_watchPage, 4096, PROT_READ | PROT_WRITE);
            ((ucontext_t*)uc)->uc_mcontext.gregs[REG_EFL] |= 0x100ll; // trap after this instruction, then re-protect
            return;
        }
#endif
        uintptr_t rip = 0;
#if defined(__x86_64__)
        rip = uintptr_t(((ucontext_t*)uc)->uc_mcontext.gregs[REG_RIP]);
#endif
        long off = g_base ? long(a - g_base) : 0;
#if defined(__x86_64__)
        if (rip == 0) // jumped to a null host pointer: the caller's return address is on top of the stack
            fprintf(stderr, "[crash] call to null from host code %p\n", *(void**)((ucontext_t*)uc)->uc_mcontext.gregs[REG_RSP]);
#endif
        snprintf(msg, sizeof(msg), "signal %d in guest thread %u at %s address %p (guest offset 0x%lX), code at %p (last import: %s)",
            sig, CurrentGuestThreadId(), (g_base && a >= g_base && a < g_base + kGuestSpace) ? "guest" : "host", (void*)a, off, (void*)rip, g_lastImport);
        Exit(3, msg);
    }
#endif

    std::string GuestBacktrace(uint32_t sp, uint32_t lr, int depth)
    {
        char b[16]; snprintf(b, sizeof(b), "%08X", lr);
        std::string s = b;
        for (int i = 0; i < depth; i++)
        {
            if (sp < 0x40000000 || sp >= 0xC0000000 || (sp & 3)) break;
            uint32_t prev = Load32(sp);
            if (prev <= sp || prev - sp > 0x100000) break;
            uint32_t ra = Load32(prev - 8);
            if (ra < PPC_CODE_BASE || ra >= PPC_CODE_BASE + PPC_CODE_SIZE) break;
            snprintf(b, sizeof(b), " <- %08X", ra); s += b;
            sp = prev;
        }
        return s;
    }

    // Target of every code address that has no recompiled function (see Main)
    static PPC_FUNC(UnregisteredFunction)
    {
        // A call through a null pointer has so far only come from object-lifetime races in the game's job system
        // (82A233B8: a job whose function was already cleared; 82B2C970: a slot whose +624 object was released).
        // Treat it as a call that does nothing and returns 0, logged, instead of ending the game
        // (NCAA_NULLCALL_FATAL=1 restores the exit).
        static const bool nullFatal = getenv("NCAA_NULLCALL_FATAL") != nullptr;
        if (ctx.ctr.u32 == 0 && !nullFatal)
        {
            static std::atomic<int> n{0};
            if (n++ < 50)
                fprintf(stderr, "[nullcall] skipped a call through a null function pointer (called from %08X, thread %u, r3=%08X r4=%08X); stack %s\n",
                        uint32_t(ctx.lr), CurrentGuestThreadId(), ctx.r3.u32, ctx.r4.u32, GuestBacktrace(ctx.r1.u32, uint32_t(ctx.lr)).c_str());
            ctx.r3.u64 = 0;
            return;
        }
        fprintf(stderr, "[crash] guest stack: %s\n", GuestBacktrace(ctx.r1.u32, uint32_t(ctx.lr)).c_str());
        char msg[320];
        // r3 is usually the object for a virtual call; show it and the start of its vtable
        uint32_t self = ctx.r3.u32, vt = (self >= 0x10000 && self < 0xFFFF0000) ? Load32(self) : 0;
        char obj[120] = "";
        if (vt >= 0x10000 && vt < 0xFFFF0000)
            snprintf(obj, sizeof(obj), "; r3=%08X vtable=%08X [%08X %08X %08X %08X]", self, vt, Load32(vt), Load32(vt + 4), Load32(vt + 8), Load32(vt + 12));
        else snprintf(obj, sizeof(obj), "; r3=%08X r4=%08X", self, ctx.r4.u32);
        if (ctx.ctr.u32 == 0) snprintf(msg, sizeof(msg), "call through a null function pointer (called from %08X, thread %u%s)", uint32_t(ctx.lr), CurrentGuestThreadId(), obj);
        else snprintf(msg, sizeof(msg), "call to guest code with no recompiled function: %08X (called from %08X, thread %u%s)", ctx.ctr.u32, uint32_t(ctx.lr), CurrentGuestThreadId(), obj);
        Exit(5, msg);
    }

    // A guest code address that leads to a host function, for system functions the game looks up at run time
    // (XexGetProcedureAddress). Uses trapped slots from the end of the code range: those addresses are inside
    // recompiled functions or padding, never call targets of their own.
    uint32_t AddGuestFunction(PPCFunc* f)
    {
        static std::mutex lock;
        static std::map<PPCFunc*, uint32_t> given;
        static uint32_t next = uint32_t(PPC_CODE_BASE + PPC_CODE_SIZE) & ~3u;
        std::lock_guard l(lock);
        if (auto it = given.find(f); it != given.end()) return it->second;
        while (next > PPC_CODE_BASE)
        {
            next -= 4;
            if (PPC_LOOKUP_FUNC(g_base, next) == UnregisteredFunction)
            {
                PPC_LOOKUP_FUNC(g_base, next) = f;
                given[f] = next;
                return next;
            }
        }
        return 0;
    }

    // ---------------------------------------------------------------- C runtime imports (printf family)

    static void WriteNarrow(uint32_t buf, uint32_t count, const std::string& s, PPCContext& ctx)
    {
        // MSVC _snprintf semantics: returns -1 (and does not terminate) if the output doesn't fit.
        if (s.size() < count) { memcpy(Ptr(buf), s.data(), s.size()); Ptr(buf)[s.size()] = 0; ctx.r3.s64 = int64_t(s.size()); }
        else { memcpy(Ptr(buf), s.data(), count); ctx.r3.s64 = -1; }
    }

    static void WriteWide(uint32_t buf, uint32_t count, const std::string& s, PPCContext& ctx)
    {
        size_t n = std::min<size_t>(s.size(), count);
        for (size_t i = 0; i < n; i++) Store16(buf + uint32_t(i) * 2, uint8_t(s[i]));
        if (s.size() < count) { Store16(buf + uint32_t(s.size()) * 2, 0); ctx.r3.s64 = int64_t(s.size()); }
        else ctx.r3.s64 = -1;
    }

    static std::string ReadWideAsNarrow(uint32_t p)
    {
        std::string s;
        for (uint16_t c; (c = Load16(p)) != 0; p += 2) s += c < 0x80 ? char(c) : '?';
        return s;
    }

}

using namespace host;

HOST_IMPORT(_snprintf)
{
    LogImport("_snprintf", ctx, true);
    ArgSource args{ &ctx, 3, ctx.r1.u32 + 0x50 }; // 8-byte stack slots start at r1+0x50
    WriteNarrow(ctx.r3.u32, ctx.r4.u32, FormatGuest(ReadCString(ctx.r5.u32), args, false), ctx);
}

HOST_IMPORT(_vsnprintf)
{
    LogImport("_vsnprintf", ctx, true);
    ArgSource args{ &ctx, 8, ctx.r6.u32 }; // r6 = va_list (pointer to 8-byte argument slots)
    WriteNarrow(ctx.r3.u32, ctx.r4.u32, FormatGuest(ReadCString(ctx.r5.u32), args, false), ctx);
}

HOST_IMPORT(_snwprintf)
{
    LogImport("_snwprintf", ctx, true);
    ArgSource args{ &ctx, 3, ctx.r1.u32 + 0x50 }; // 8-byte stack slots start at r1+0x50
    WriteWide(ctx.r3.u32, ctx.r4.u32, FormatGuest(ReadWideAsNarrow(ctx.r5.u32), args, true), ctx);
}

HOST_IMPORT(__C_specific_handler)
{
    LogImport("__C_specific_handler", ctx, true);
    ctx.r3.u64 = 1; // ExceptionContinueSearch
}

namespace host
{
    // ---------------------------------------------------------------- variable imports

    static void FillVariableImport(std::string_view name, uint32_t slot)
    {
        uint32_t value = 0;
        if (name == "XboxHardwareInfo")
        {
            value = HeapAlloc(16);
            Store32(value, 0x00000020);  // Flags: hard drive present
            *Ptr(value + 4) = 6;         // NumberOfProcessors (hardware threads)
        }
        else if (name == "XboxKrnlVersion")
        {
            value = HeapAlloc(8);
            Store16(value, 2); Store16(value + 2, 0); Store16(value + 4, 17559); Store16(value + 6, 0);
        }
        else if (name == "KeTimeStampBundle")
        {
            // KE_TIMESTAMP_BUNDLE { u64 InterruptTime; u64 SystemTime; u32 TickCount; u32 pad; }: the console's kernel
            // refreshes it every millisecond. Left at zero, the game's own timeouts that count TickCount never expire:
            // quitting a match hung on the loading screen, the audio streamer (sub_82BFA150) waiting forever for a
            // starved XMA stream that its 4-tick timeout should have abandoned.
            value = HeapAlloc(0x18);
            std::thread([value] {
                using namespace std::chrono;
                const auto start = steady_clock::now();
                for (;;)
                {
                    auto up = duration_cast<nanoseconds>(steady_clock::now() - start).count();
                    uint64_t sys = uint64_t(duration_cast<nanoseconds>(system_clock::now().time_since_epoch()).count() / 100) + 116444736000000000ull;
                    Store64(value, uint64_t(up / 100));
                    Store64(value + 8, sys);
                    Store32(value + 16, uint32_t(up / 1000000));
                    std::this_thread::sleep_for(milliseconds(1));
                }
            }).detach();
        }
        else if (name == "XexExecutableModuleHandle")
        {
            value = HeapAlloc(4);
            uint32_t module = HeapAlloc(0x100); // LDR_DATA_TABLE_ENTRY-like record
            Store32(module + 0x18, PPC_IMAGE_BASE); // DllBase
            Store32(module + 0x58, g_xexHeader);    // XexHeaderBase
            Store32(value, module);
        }
        else if (name == "ExLoadedCommandLine")
        {
            static const char cmd[] = "\"default.xex\"";
            value = HeapAlloc(sizeof(cmd));
            memcpy(Ptr(value), cmd, sizeof(cmd));
        }
        else if (name == "VdGpuClockInMHz") { value = HeapAlloc(4); Store32(value, 500); }
        else value = HeapAlloc(0x100); // object types, monitor data, Vd globals, locks: zeroed blocks for now

        Store32(slot, value);
        fprintf(stderr, "[load] variable import %-28s slot %08X -> %08X\n", std::string(name).c_str(), slot, value);
    }

    // ParseImage turned every function-import thunk into "return", and left variable slots holding their
    // ordinal (byte-swapped to host order). Variables are the type-0 records whose name isn't a thunk symbol.
    static void ResolveVariableImports(const std::vector<uint8_t>& file, Image& image)
    {
        auto* imports = reinterpret_cast<const Xex2ImportHeader*>(getOptHeaderPtr(file.data(), XEX_HEADER_IMPORT_LIBRARIES));
        if (!imports) return;

        std::vector<std::string_view> libs;
        auto* strings = reinterpret_cast<const char*>(imports + 1);
        for (size_t i = 0, off = 0; i < imports->numImports; i++)
        {
            libs.emplace_back(strings + off);
            off += ((libs.back().size() + 1) + 3) & ~size_t(3);
        }

        std::unordered_set<std::string> functionImports; // thunk symbols ParseImage created
        for (auto& sym : image.symbols) if (sym.type == Symbol_Function) functionImports.insert(sym.name);

        auto* lib = (const Xex2ImportLibrary*)(((const char*)imports) + sizeof(Xex2ImportHeader) + imports->sizeOfStringTable);
        for (auto& libName : libs)
        {
            auto* desc = (const Xex2ImportDescriptor*)(lib + 1);
            auto& names = libName == "xam.xex" ? XamExports : XboxKernelExports;
            for (size_t i = 0; i < lib->numberOfImports; i++)
            {
                uint32_t slot = desc[i].firstThunk;
                auto* p = (const uint32_t*)image.Find(slot);
                if (!p) continue;
                uint32_t raw = *p; // host order (ParseImage swapped it)
                if ((raw >> 24) != 0) continue;
                auto n = names.find(raw & 0xFFFF);
                if (n == names.end()) continue;
                // records inside .text are function thunks ParseImage already rewrote; their words aren't ordinals any more
                if (slot >= PPC_CODE_BASE && slot < PPC_CODE_BASE + PPC_CODE_SIZE) continue;
                std::string_view name = n->second;
                if (functionImports.count(std::string(name))) continue; // function import, handled by its thunk
                if (name.substr(0, 7) == "__imp__") name.remove_prefix(7);
                FillVariableImport(name, slot);
            }
            lib = (const Xex2ImportLibrary*)((const char*)(lib + 1) + lib->numberOfImports * sizeof(Xex2ImportDescriptor));
        }
    }

    // ---------------------------------------------------------------- main thread

    struct StartInfo { uint32_t stackTop, pcr; };

    static void GuestMain(void* p)
    {
        auto* si = (StartInfo*)p;
        PPCContext ctx{};
        ctx.r1.u64 = si->stackTop - 0x100;
        ctx.r13.u64 = si->pcr;
        ctx.fpscr.loadFromHost(); // start from the host's MXCSR (exceptions masked); a zero csr would unmask them all

        RegisterMainThread(si->pcr, si->stackTop);

        fprintf(stderr, "[run] calling entry point %08X\n", kEntryPoint);
        try
        {
            (PPC_LOOKUP_FUNC(g_base, kEntryPoint))(ctx, g_base);
        }
        catch (...)
        {
            if (!IsThreadExit(std::current_exception())) throw;
            Exit(0, "main thread called ExTerminateThread");
        }
        Exit(0, "entry point returned");
    }

    static int Main(int argc, char** argv)
    {
#ifdef _WIN32
        // 1 ms timer resolution: the game's short sleeps (KeDelayExecutionThread) otherwise last up to 15.6 ms
        timeBeginPeriod(1);
        // and keep it when the window is covered or minimized, where Windows 11 otherwise goes back to 15.6 ms
        if (!getenv("NCAA_OLDTIMER"))
        {
            PROCESS_POWER_THROTTLING_STATE st{ PROCESS_POWER_THROTTLING_CURRENT_VERSION, 0x4 /*IGNORE_TIMER_RESOLUTION*/, 0 };
            using Fn = BOOL(WINAPI*)(HANDLE, int, void*, DWORD); // not in this toolchain's headers
            auto set = (Fn)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetProcessInformation");
            if (!set || !set(GetCurrentProcess(), int(ProcessPowerThrottling), &st, sizeof(st))) fprintf(stderr, "[timer] cannot keep 1 ms timers in the background\n");
        }
#endif
        // default.xex: from the command line, else next to the working directory, else the project's work\disc folder
        const char* xexPath = argc > 1 ? argv[1] : nullptr;
        if (!xexPath)
            for (const char* candidate : { "default.xex", "../work/disc/default.xex", "work/disc/default.xex" })
                if (FILE* f = fopen(candidate, "rb")) { fclose(f); xexPath = candidate; break; }
        if (!xexPath) xexPath = "default.xex";

        // disc image: second argument, NCAA_DISC, the path in disc.txt (written by NCAA Builder), or the project's ROM folder
        const char* isoPath = argc > 2 ? argv[2] : getenv("NCAA_DISC");
        static std::string foundIso;
        if (!isoPath)
            if (FILE* f = fopen("disc.txt", "rb"))
            {
                char line[2048] = {};
                if (fgets(line, sizeof(line), f)) foundIso = line;      // UTF-8
                fclose(f);
                while (!foundIso.empty() && (unsigned char)foundIso.back() <= ' ') foundIso.pop_back();
                if (!foundIso.empty()) isoPath = foundIso.c_str();
            }
        if (!isoPath)
        {
            // first .iso in the project's ROM folder (any name), else in the working directory
            std::error_code ec;
            for (const char* dir : { "../ROM", "ROM", "." })
            {
                for (auto& e : std::filesystem::directory_iterator(dir, ec))
                {
                    auto ext = e.path().extension().string();
                    for (auto& c : ext) c = char(tolower((unsigned char)c));
                    if (e.is_regular_file() && ext == ".iso") { foundIso = e.path().string(); break; }
                }
                if (!foundIso.empty()) break;
            }
            if (!foundIso.empty()) isoPath = foundIso.c_str();
        }

#ifdef _WIN32
        SetUnhandledExceptionFilter(OnCrash);
        {
            // close leftover instances of this runtime from the same folder (e.g. one still waiting at "Press Enter"),
            // which would otherwise keep polling the shared ncaa14_data command files
            char self[MAX_PATH] = {};
            GetModuleFileNameA(nullptr, self, MAX_PATH);
            std::string dir = std::filesystem::path(self).parent_path().string();
            HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            PROCESSENTRY32 pe{ sizeof(pe) };
            if (snap != INVALID_HANDLE_VALUE && Process32First(snap, &pe))
                do
                {
                    if (pe.th32ProcessID == GetCurrentProcessId() || _strnicmp(pe.szExeFile, "ncaa14", 6) != 0) continue;
                    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE, FALSE, pe.th32ProcessID))
                    {
                        char path[MAX_PATH] = {}; DWORD n = MAX_PATH;
                        if (QueryFullProcessImageNameA(h, 0, path, &n) && _stricmp(std::filesystem::path(path).parent_path().string().c_str(), dir.c_str()) == 0)
                            TerminateProcess(h, 0);
                        CloseHandle(h);
                    }
                } while (Process32Next(snap, &pe));
            if (snap != INVALID_HANDLE_VALUE) CloseHandle(snap);
        }
        {
            // started without a console or pipe (e.g. from Explorer or a shortcut): keep the log in ncaa14_data\last_run_log.txt
            HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
            DWORD type = (h && h != INVALID_HANDLE_VALUE) ? GetFileType(h) : FILE_TYPE_UNKNOWN;
            DWORD conProcs[2];
            bool ownConsole = type == FILE_TYPE_CHAR && GetConsoleProcessList(conProcs, 2) == 1; // started by double-click / launcher
            if (type == FILE_TYPE_UNKNOWN || ownConsole)
            {
                char exe[MAX_PATH] = {};
                GetModuleFileNameA(nullptr, exe, MAX_PATH);
                std::filesystem::path log = std::filesystem::path(exe).parent_path() / "ncaa14_data" / "last_run_log.txt";
                std::error_code ec;
                std::filesystem::create_directories(log.parent_path(), ec);
                if (ownConsole) fprintf(stderr, "Log: %s\n", log.string().c_str());
                if (freopen(log.string().c_str(), "w", stderr)) setvbuf(stderr, nullptr, _IONBF, 0);
            }
        }
        StartLogWriter();
#else
        setvbuf(stderr, nullptr, _IOLBF, 0);
        struct sigaction sa {};
        sa.sa_sigaction = OnCrash;
        sa.sa_flags = SA_SIGINFO;
        sigaction(SIGSEGV, &sa, nullptr);
        sigaction(SIGBUS, &sa, nullptr);
        sigaction(SIGILL, &sa, nullptr);
        sigaction(SIGFPE, &sa, nullptr);
        signal(SIGTERM, [](int) { Exit(0, "stopped (SIGTERM)"); });
        signal(SIGINT, [](int) { Exit(0, "stopped (SIGINT)"); });
        struct sigaction st {};
        st.sa_sigaction = OnTrap;
        st.sa_flags = SA_SIGINFO;
        sigaction(SIGTRAP, &st, nullptr);
#endif

        auto file = LoadFile(xexPath);
        if (file.empty()) Exit(1, "can't read default.xex (pass its path as the first argument)");
        fprintf(stderr, "[load] %s\n", xexPath);
        auto image = Image::ParseImage(file.data(), file.size());
        if (!image.data) Exit(1, "can't parse default.xex");
        if (image.base != PPC_IMAGE_BASE || image.size > PPC_IMAGE_SIZE) Exit(1, "this runtime was built for a different executable");

        ReserveGuestMemory();
        memcpy(g_base + image.base, image.data.get(), image.size);
        fprintf(stderr, "[load] image %08zX-%08zX loaded\n", image.base, image.base + image.size);

        size_t nfn = 0;
        for (auto* m = PPCFuncMappings; m->host; m++, nfn++)
            PPC_LOOKUP_FUNC(g_base, m->guest) = m->host;
        fprintf(stderr, "[load] %zu recompiled functions registered\n", nfn);
#ifndef _WIN32
        if (const char* w = getenv("NCAA_WATCH"))
        {
            g_watchLo = uint32_t(strtoul(w, nullptr, 16));
            const char* colon = strchr(w, ':');
            g_watchHi = g_watchLo + (colon ? uint32_t(strtoul(colon + 1, nullptr, 16)) : 4);
            g_watchPage = g_base + (g_watchLo & ~0xFFFu);
            mprotect(g_watchPage, 4096, PROT_READ);
            fprintf(stderr, "[watch] %08X-%08X\n", g_watchLo, g_watchHi);
        }
#endif

        // Any other code address the game calls through a pointer without a recompiled function: report it clearly
        // instead of jumping to address 0.
        {
            size_t trapped = 0;
            for (uint32_t a = PPC_CODE_BASE; a < PPC_CODE_BASE + PPC_CODE_SIZE; a += 4)
                if (!PPC_LOOKUP_FUNC(g_base, a)) { PPC_LOOKUP_FUNC(g_base, a) = UnregisteredFunction; trapped++; }
            (void)trapped;
            PPC_LOOKUP_FUNC(g_base, 0) = UnregisteredFunction; // null function pointers
        }

        // Import stubs: the game calls kernel functions through these addresses directly and through function-pointer
        // tables, so each stub's lookup slot must lead to the host implementation, not to recompiled stub code.
        {
            std::unordered_map<std::string_view, PPCFunc*> byName;
            for (auto* e = g_importTable; e->name; e++) byName[e->name] = e->func;
            size_t bound = 0;
            for (auto& sym : image.symbols)
            {
                if (sym.address < PPC_CODE_BASE || sym.address >= PPC_CODE_BASE + PPC_CODE_SIZE) continue;
                auto it = byName.find(sym.name);
                if (it == byName.end()) continue;
                PPC_LOOKUP_FUNC(g_base, sym.address) = it->second;
                bound++;
            }
            fprintf(stderr, "[load] %zu import stubs bound to host functions\n", bound);
        }

        // The kernel keeps the XEX header in memory; titles read fields from it with RtlImageXexHeaderField.
        {
            uint32_t headerSize = __builtin_bswap32(*(const uint32_t*)(file.data() + 8)); // offset of the PE data
            if (headerSize > file.size()) headerSize = uint32_t(file.size());
            g_xexHeader = HeapAlloc(headerSize, 0x1000);
            memcpy(Ptr(g_xexHeader), file.data(), headerSize);
            fprintf(stderr, "[load] XEX header (%u bytes) at %08X\n", headerSize, g_xexHeader);
        }

        ResolveVariableImports(file, image);
        InitFileSystem(isoPath);

        // Main thread: 1 MB guest stack, processor control region (r13) with TLS and a thread block.
        StartInfo si{};
        const uint32_t stackSize = 1 << 20;
        uint32_t stackBase = HeapAlloc(stackSize, 0x10000);
        si.stackTop = stackBase + stackSize;
        si.pcr = HeapAlloc(0x1000, 0x1000);
        uint32_t tls = HeapAlloc(0x400);
        uint32_t thread = HeapAlloc(0x400);
        Store32(si.pcr + 0x00, tls);          // TLS slot array
        Store32(si.pcr + 0x70, si.stackTop);  // stack base
        Store32(si.pcr + 0x74, stackBase);    // stack limit
        Store32(si.pcr + 0x100, thread);      // current thread
        Store32(thread + 0x14C, 1);           // thread id

        RunOnBigStack(GuestMain, &si, size_t(512) << 20);
        return 0;
    }
}

void RunOnBigStack(void (*fn)(void*), void* arg, size_t stackBytes)
{
#ifdef _WIN32
    struct Thunk { void (*fn)(void*); void* arg; } t{ fn, arg };
    HANDLE h = (HANDLE)_beginthreadex(nullptr, unsigned(stackBytes), [](void* p) -> unsigned { auto* t = (Thunk*)p; t->fn(t->arg); return 0; },
        &t, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    WaitForSingleObject(h, INFINITE);
#else
    struct Thunk { void (*fn)(void*); void* arg; } t{ fn, arg };
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, stackBytes);
    pthread_t th;
    pthread_create(&th, &attr, [](void* p) -> void* { auto* t = (Thunk*)p; t->fn(t->arg); return nullptr; }, &t);
    pthread_join(th, nullptr);
#endif
}

int main(int argc, char** argv) { return host::Main(argc, argv); }

// mftb (the PowerPC time base) in recompiled code: the Xbox 360's runs at 50 MHz (KeQueryPerformanceFrequency).
// Using the host TSC directly made game time run ~60x fast (menus timing out instantly).
unsigned long long ppc_mftb_raw()
{
    static const auto start = std::chrono::steady_clock::now();
    auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
    return uint64_t(ns) / 20 + 1000000;
}

#ifndef _WIN32
#include <thread>
#include <string>
#include <cstring>
// NCAA_MEMSEARCH="seconds:text1|text2": after that many seconds, report where each text appears in guest memory
// (as ASCII and as big-endian UTF-16), for working out what data the game has loaded. Debug builds only.
static struct MemSearch
{
    MemSearch()
    {
        const char* env = getenv("NCAA_MEMSEARCH");
        if (!env) return;
        std::string spec = env;
        std::thread([spec] {
            double secs = atof(spec.c_str());
            std::this_thread::sleep_for(std::chrono::milliseconds(int64_t(secs * 1000)));
            std::vector<std::string> terms;
            size_t p = spec.find(':') + 1;
            while (p < spec.size()) { size_t e = spec.find('|', p); if (e == std::string::npos) e = spec.size(); terms.push_back(spec.substr(p, e - p)); p = e + 1; }
            const uint8_t* mem = host::Ptr(0x40000000);
            for (auto& t : terms)
            {
                std::string w;
                for (char c : t) { w += '\0'; w += c; }
                for (int kind = 0; kind < 2; kind++)
                {
                    const std::string& pat = kind ? w : t;
                    int hits = 0;
                    for (const uint8_t* q = mem; q + pat.size() < mem + 0x20000000;)
                    {
                        q = (const uint8_t*)memmem(q, size_t(mem + 0x20000000 - q), pat.data(), pat.size());
                        if (!q) break;
                        if (hits < 12) fprintf(stderr, "[memsearch] \"%s\" %s at %08X\n", t.c_str(), kind ? "utf16" : "ascii", uint32_t(q - mem) + 0x40000000);
                        if (hits == 0 && getenv("NCAA_MEMDUMP"))
                        {
                            const uint8_t* d = q - 256;
                            for (int r = 0; r < 32; r++)
                            {
                                fprintf(stderr, "[memdump] %08X:", uint32_t(d + r * 16 - mem) + 0x40000000);
                                for (int k = 0; k < 16; k++) fprintf(stderr, " %02X", d[r * 16 + k]);
                                fprintf(stderr, "  ");
                                for (int k = 0; k < 16; k++) { uint8_t c = d[r * 16 + k]; fputc(c >= 32 && c < 127 ? c : '.', stderr); }
                                fprintf(stderr, "\n");
                            }
                        }
                        hits++;
                        q += pat.size();
                    }
                    fprintf(stderr, "[memsearch] \"%s\" %s: %d hits\n", t.c_str(), kind ? "utf16" : "ascii", hits);
                }
            }
        }).detach();
    }
} g_memSearch;
#endif
