// NCAA 14 recompiled runtime: threads, kernel synchronization objects, waits, TLS, critical sections, spin locks.
// Personal project; not for redistribution.
//
// Every kernel object (event, semaphore, mutant, timer, thread) is a host KObject. Objects the game creates with Nt*
// get a small guest-memory block with a dispatcher header, so handles, ObReferenceObjectByHandle and the Ke* functions
// (which take guest object pointers) all reach the same KObject. Objects the game builds itself in its own memory
// (KeInitializeSemaphore, or KEVENTs initialized inline) are created lazily from their dispatcher header.
// All object state lives behind one lock and one condition variable: simple, and correct for waits on several objects.
#include "host.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <cstring>
#include <memory>
#include <list>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>
#include <algorithm>

#ifdef _WIN32
#   define WIN32_LEAN_AND_MEAN
#   include <windows.h>
#   include <process.h>
    // these come as macros from the Windows headers; the kernel values below are the same numbers
#   undef STATUS_TIMEOUT
#   undef STATUS_INVALID_HANDLE
#else
#   include <pthread.h>
#endif

using namespace host;
using Clock = std::chrono::steady_clock;

static constexpr uint32_t STATUS_SUCCESS = 0;
static constexpr uint32_t STATUS_TIMEOUT = 0x00000102;
static constexpr uint32_t STATUS_INVALID_HANDLE = 0xC0000008;
static constexpr uint32_t STATUS_MUTANT_NOT_OWNED = 0xC0000046;
static constexpr uint32_t STATUS_SEMAPHORE_LIMIT_EXCEEDED = 0xC0000047;
static constexpr uint32_t kCurrentThreadHandle = 0xFFFFFFFE;

#define IMPL(name) LogImport(#name, ctx, true)

// ---------------------------------------------------------------- kernel objects

enum class KType { NotificationEvent, SynchronizationEvent, Semaphore, Mutant, Thread, NotificationTimer, SynchronizationTimer };

struct KObject
{
    KType type;
    int32_t signal = 0;        // events/semaphores/timers: signal state or count
    int32_t limit = 0;         // semaphores
    uint32_t owner = 0;        // mutants: owning thread id (0 = free)
    int32_t recursion = 0;     // mutants
    bool exited = false;       // threads
    uint32_t exitCode = 0;
    bool armed = false;        // timers
    Clock::time_point due{};   // timers
    std::chrono::milliseconds period{ 0 };
    uint32_t guest = 0;        // guest object block
};

static std::mutex g_objLock;                // guards every KObject and both maps below
static std::unordered_map<uint32_t, std::shared_ptr<KObject>> g_byGuest;  // guest object address -> object
static std::unordered_map<uint32_t, uint32_t> g_handles;                  // handle -> guest object address

// Dispatcher header type bytes used by the Xbox kernel
static KType TypeFromHeader(uint8_t t)
{
    switch (t)
    {
    case 0: return KType::NotificationEvent;
    case 1: return KType::SynchronizationEvent;
    case 2: return KType::Mutant;
    case 5: return KType::Semaphore;
    case 6: return KType::Thread;
    case 8: return KType::NotificationTimer;
    case 9: return KType::SynchronizationTimer;
    default: return KType::NotificationEvent;
    }
}

static uint8_t HeaderFromType(KType t)
{
    switch (t)
    {
    case KType::NotificationEvent: return 0;
    case KType::SynchronizationEvent: return 1;
    case KType::Mutant: return 2;
    case KType::Semaphore: return 5;
    case KType::Thread: return 6;
    case KType::NotificationTimer: return 8;
    case KType::SynchronizationTimer: return 9;
    }
    return 0;
}

// caller holds g_objLock
static std::shared_ptr<KObject> ObjectAt(uint32_t guest)
{
    auto it = g_byGuest.find(guest);
    if (it != g_byGuest.end()) return it->second;
    // An object the game initialized in its own memory: read its dispatcher header
    auto obj = std::make_shared<KObject>();
    obj->type = TypeFromHeader(*Ptr(guest));
    obj->signal = int32_t(Load32(guest + 4));
    if (obj->type == KType::Semaphore) obj->limit = int32_t(Load32(guest + 0x10));
    obj->guest = guest;
    g_byGuest[guest] = obj;
    return obj;
}

// caller holds g_objLock
static std::shared_ptr<KObject> NewObject(KType type, uint32_t blockSize = 0x20)
{
    auto obj = std::make_shared<KObject>();
    obj->type = type;
    obj->guest = HeapAlloc(blockSize);
    *Ptr(obj->guest) = HeaderFromType(type);
    g_byGuest[obj->guest] = obj;
    return obj;
}

// caller holds g_objLock
static uint32_t AddHandle(const std::shared_ptr<KObject>& obj)
{
    uint32_t h = NewHandle();
    g_handles[h] = obj->guest;
    return h;
}

// ---------------------------------------------------------------- guest threads

struct ThreadExit { uint32_t code; };

struct GuestThread
{
    uint32_t id = 0;
    uint32_t kthread = 0;     // guest KTHREAD block (also the thread object's guest address)
    uint32_t pcr = 0;         // r13
    uint32_t tls = 0;         // TLS slot array
    uint32_t stackTop = 0;
    uint32_t entry = 0, startAddress = 0, startContext = 0, xapiStartup = 0, extraArg = 0;
    std::shared_ptr<KObject> obj;
    std::mutex suspendLock;
    std::condition_variable suspendCv;
    int suspendCount = 0;
};

static thread_local GuestThread* t_current = nullptr;
static std::atomic<uint32_t> g_nextThreadId{ 1 };
static std::mutex g_threadsLock;
static std::unordered_map<uint32_t, GuestThread*> g_threadsByKThread; // kthread guest address -> thread

static constexpr uint32_t kTlsSlots = 256;

// Guest memory for a thread: stack, processor control region (r13), TLS slots, KTHREAD
static GuestThread* AllocateThread(uint32_t stackSize)
{
    auto* t = new GuestThread;
    t->id = g_nextThreadId++;
    if (stackSize < 0x40000) stackSize = 0x40000;
    stackSize = (stackSize + 0xFFFF) & ~0xFFFFu;
    uint32_t stackBase = HeapAlloc(stackSize, 0x10000);
    t->stackTop = stackBase + stackSize;
    t->pcr = HeapAlloc(0x1000, 0x1000);
    t->tls = HeapAlloc(kTlsSlots * 4);
    {
        std::lock_guard lock(g_objLock);
        t->obj = NewObject(KType::Thread, 0x400);
    }
    t->kthread = t->obj->guest;
    Store32(t->pcr + 0x00, t->tls);         // TLS slot array
    Store32(t->pcr + 0x70, t->stackTop);    // stack base
    Store32(t->pcr + 0x74, stackBase);      // stack limit
    Store32(t->pcr + 0x100, t->kthread);    // current thread
    Store32(t->kthread + 0x14C, t->id);     // thread id
    std::lock_guard lock(g_threadsLock);
    g_threadsByKThread[t->kthread] = t;
    return t;
}

static void WakeWaiters();
static void FinishThread(GuestThread* t, uint32_t code)
{
    {
        std::lock_guard lock(g_objLock);
        t->obj->exited = true;
        t->obj->exitCode = code;
        // GetExitCodeThread reads both from the thread object: the exit code first, then the signal state (a 32-bit word;
        // the game looks at its low byte) that says the thread is done
        Store32(t->kthread + 320, code);
        Store32(t->kthread + 4, 1);
        WakeWaiters();
    }
}


// ---------------------------------------------------------------- sampling profiler (Linux test builds, NCAA_PROFILE=1)
// Every 2 ms each guest thread is interrupted and its host instruction address counted; the exit report lists the
// hottest addresses per thread (map them to recompiled functions with nm on the test binary).
#ifndef _WIN32
#include <pthread.h>
#include <signal.h>
#include <ucontext.h>
namespace
{
    constexpr int kProfThreads = 128, kProfSlots = 4096;
    struct ProfThread { std::atomic<bool> used{ false }; pthread_t pt; uint64_t rip[kProfSlots]; uint32_t count[kProfSlots]; uint64_t total; };
    ProfThread* g_prof = nullptr;
    thread_local int t_profIndex = -1;

    void OnProfSignal(int, siginfo_t*, void* uc)
    {
        if (t_profIndex < 0) return;
        auto& p = g_prof[t_profIndex];
        uint64_t rip = uint64_t(((ucontext_t*)uc)->uc_mcontext.gregs[REG_RIP]);
        uint32_t h = uint32_t((rip >> 2) * 2654435761u) % kProfSlots;
        for (int i = 0; i < 64; i++, h = (h + 1) % kProfSlots)
            if (p.rip[h] == rip || p.rip[h] == 0) { p.rip[h] = rip; p.count[h]++; break; }
        p.total++;
    }
}

void ProfileRegister(uint32_t id)
{
    static bool enabled = getenv("NCAA_PROFILE") != nullptr;
    if (!enabled || id >= kProfThreads) return;
    static std::once_flag once;
    std::call_once(once, [] {
        g_prof = new ProfThread[kProfThreads]();
        struct sigaction sa {};
        sa.sa_sigaction = OnProfSignal;
        sa.sa_flags = SA_SIGINFO | SA_RESTART;
        sigaction(SIGURG, &sa, nullptr);
        std::thread([] {
            for (;;)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(3));
                for (int i = 0; i < kProfThreads; i++) if (g_prof[i].used) pthread_kill(g_prof[i].pt, SIGURG);
            }
        }).detach();
    });
    t_profIndex = int(id);
    g_prof[id].pt = pthread_self();
    g_prof[id].used = true;
    // stop sampling this thread when it exits (pthread_kill on a finished thread is undefined)
    struct Unregister { int i; ~Unregister() { if (g_prof && i >= 0) g_prof[i].used = false; } };
    static thread_local Unregister unreg{ -1 };
    unreg.i = int(id);
}

void host::ProfileReport()
{
    if (!g_prof) return;
    fprintf(stderr, "\n==== profile (host addresses) ====\n");
    for (int t = 0; t < kProfThreads; t++)
    {
        auto& p = g_prof[t];
        if (!p.total) continue;
        std::vector<std::pair<uint32_t, uint64_t>> v;
        for (int i = 0; i < kProfSlots; i++) if (p.count[i]) v.emplace_back(p.count[i], p.rip[i]);
        std::sort(v.rbegin(), v.rend());
        fprintf(stderr, "t%d (%llu samples):", t, (unsigned long long)p.total);
        for (size_t i = 0; i < v.size() && i < 12; i++) fprintf(stderr, " %llx:%u", (unsigned long long)v[i].second, v[i].first);
        fprintf(stderr, "\n");
    }
}
#else
// Windows: a sampler thread suspends each guest thread every 5 ms and records its instruction address (as an offset
// from the executable's base). F10 in the game window writes ncaa14_data/profile.txt for the samples since the last F10.
namespace
{
    constexpr int kProfThreads = 128, kProfSlots = 4096;
    struct ProfThread { std::atomic<HANDLE> h{ nullptr }; uint64_t rip[kProfSlots]; uint32_t count[kProfSlots]; uint64_t total; };
    ProfThread* g_prof = nullptr;
    std::mutex g_profLock;
    // sampling pauses every guest thread 200 times a second, which costs frame rate: off until the first F10 (or
    // NCAA_PROFILE=1 at start)
    std::atomic<bool> g_profOn{ getenv("NCAA_PROFILE") != nullptr };
}

void ProfileRegister(uint32_t id)
{
    if (id >= kProfThreads) return;
    static std::once_flag once;
    std::call_once(once, [] {
        g_prof = new ProfThread[kProfThreads]();
        std::thread([] {
            uint64_t base = uint64_t(GetModuleHandleA(nullptr));
            for (;;)
            {
                static const int every = getenv("NCAA_PROFILE_STALL") ? 1 : 5;
                std::this_thread::sleep_for(std::chrono::milliseconds(every));
                if (!g_profOn) continue;
                // NCAA_PROFILE_STALL=<ms>: only while the current frame has taken longer than that
                static const int stall = getenv("NCAA_PROFILE_STALL") ? atoi(getenv("NCAA_PROFILE_STALL")) : 0;
                if (stall && std::chrono::steady_clock::now().time_since_epoch().count() - host::g_lastPresent.load(std::memory_order_relaxed) <
                             std::chrono::steady_clock::duration(std::chrono::milliseconds(stall)).count()) continue;
                std::lock_guard lock(g_profLock);
                for (int i = 0; i < kProfThreads; i++)
                {
                    HANDLE h = g_prof[i].h;
                    if (!h || SuspendThread(h) == DWORD(-1)) continue;
                    CONTEXT c{};
                    c.ContextFlags = CONTEXT_CONTROL;
                    if (GetThreadContext(h, &c))
                    {
                        auto& p = g_prof[i];
                        uint64_t rip = c.Rip - base;
                        uint32_t hs = uint32_t((rip >> 2) * 2654435761u) % kProfSlots;
                        for (int k = 0; k < 64; k++, hs = (hs + 1) % kProfSlots)
                            if (p.rip[hs] == rip || p.rip[hs] == 0) { p.rip[hs] = rip; p.count[hs]++; break; }
                        p.total++;
                    }
                    ResumeThread(h);
                }
            }
        }).detach();
    });
    HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, GetCurrentThreadId());
    g_prof[id].h = h;
    struct Unregister { int i; ~Unregister() { if (g_prof && i >= 0) { std::lock_guard lock(g_profLock); g_prof[i].h = nullptr; } } };
    static thread_local Unregister unreg{ -1 };
    unreg.i = int(id);
}

std::atomic<long long> host::g_lastPresent{ 0 };

void host::ProfileReport()
{
    if (!g_prof) return;
    if (!g_profOn.exchange(true)) { fprintf(stderr, "[profile] sampling started: press F10 again to write profile.txt\n"); return; }
    std::lock_guard lock(g_profLock);
    FILE* f = fopen((DataRoot() + "/profile.txt").c_str(), "w");
    if (!f) return;
    fprintf(f, "offsets from the executable base (ImageBase 0x%llx)\n", (unsigned long long)0);
    for (int t = 0; t < kProfThreads; t++)
    {
        auto& p = g_prof[t];
        if (!p.total) continue;
        std::vector<std::pair<uint32_t, uint64_t>> v;
        for (int i = 0; i < kProfSlots; i++) if (p.count[i]) v.emplace_back(p.count[i], p.rip[i]);
        std::sort(v.rbegin(), v.rend());
        fprintf(f, "t%d (%llu samples):", t, (unsigned long long)p.total);
        // every address; ones outside the executable name their module (driver, ntdll, ...) as addr:count:module
        uint64_t base = uint64_t(GetModuleHandleA(nullptr));
        for (size_t i = 0; i < v.size(); i++)
        {
            HMODULE mod = nullptr;
            char name[MAX_PATH] = "";
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   (LPCSTR)(v[i].second + base), &mod) && uint64_t(mod) != base)
            {
                GetModuleFileNameA(mod, name, MAX_PATH);
                const char* slash = strrchr(name, '\\');
                fprintf(f, " %llx:%u:%s+%llx", (unsigned long long)v[i].second, v[i].first, slash ? slash + 1 : name, (unsigned long long)(v[i].second + base - uint64_t(mod)));
            }
            else fprintf(f, " %llx:%u", (unsigned long long)v[i].second, v[i].first);
        }
        fprintf(f, "\n");
        memset(p.rip, 0, sizeof(p.rip)); memset(p.count, 0, sizeof(p.count)); p.total = 0;
    }
    fclose(f);
    fprintf(stderr, "[profile] written to ncaa14_data/profile.txt\n");
}
#endif

static void RunGuestThread(void* arg)
{
    auto* t = (GuestThread*)arg;
    t_current = t;
    ProfileRegister(t->id);
    {
        std::unique_lock lock(t->suspendLock);
        t->suspendCv.wait(lock, [&] { return t->suspendCount <= 0; });
    }

    PPCContext ctx{};
    ctx.r1.u64 = t->stackTop - 0x100;
    ctx.r13.u64 = t->pcr;
    ctx.fpscr.loadFromHost();
    uint32_t entry;
    if (t->xapiStartup) { ctx.r3.u64 = t->startAddress; ctx.r4.u64 = t->startContext; entry = t->xapiStartup; }
    else { ctx.r3.u64 = t->startContext; ctx.r4.u64 = t->extraArg; entry = t->startAddress; }

    fprintf(stderr, "[thread %u] start %08X (context %08X)\n", t->id, t->startAddress, t->startContext);
    uint32_t code = 0;
    try
    {
        (PPC_LOOKUP_FUNC(g_base, entry))(ctx, g_base);
        code = ctx.r3.u32;
    }
    catch (const ThreadExit& e)
    {
        code = e.code;
    }
    fprintf(stderr, "[thread %u] exited (%u)\n", t->id, code);
    FinishThread(t, code);
}

static void StartHostThread(GuestThread* t)
{
    // detached host thread with a large stack (guest call depth runs on the host stack)
#ifdef _WIN32
    struct Thunk { static unsigned __stdcall Run(void* p) { RunGuestThread(p); return 0; } };
    HANDLE h = (HANDLE)_beginthreadex(nullptr, 64u << 20, Thunk::Run, t, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (h) CloseHandle(h);
#else
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, size_t(64) << 20);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t th;
    pthread_create(&th, &attr, [](void* p) -> void* { RunGuestThread(p); return nullptr; }, t);
    pthread_attr_destroy(&attr);
#endif
}

// The main thread is set up by main.cpp; it registers here so TLS, ids and the current-thread handle work for it too.
void host::RegisterMainThread(uint32_t pcr, uint32_t stackTop)
{
    auto* t = new GuestThread;
    t->id = g_nextThreadId++;
    t->pcr = pcr;
    t->stackTop = stackTop;
    t->tls = Load32(pcr + 0x00);
    t->kthread = Load32(pcr + 0x100);
    {
        std::lock_guard lock(g_objLock);
        t->obj = std::make_shared<KObject>();
        t->obj->type = KType::Thread;
        t->obj->guest = t->kthread;
        *Ptr(t->kthread) = HeaderFromType(KType::Thread);
        g_byGuest[t->kthread] = t->obj;
    }
    Store32(t->kthread + 0x14C, t->id);
    std::lock_guard lock(g_threadsLock);
    g_threadsByKThread[t->kthread] = t;
    t_current = t;
    ProfileRegister(t->id);
}

bool host::IsThreadExit(const std::exception_ptr& e)
{
    try { std::rethrow_exception(e); }
    catch (const ThreadExit&) { return true; }
    catch (...) { return false; }
}

static uint32_t CurrentThreadId() { return t_current ? t_current->id : 0; }
namespace host { uint32_t CurrentGuestPcr() { return t_current ? t_current->pcr : 0; } uint32_t CurrentGuestStackTop() { return t_current ? t_current->stackTop : 0; } }
uint32_t host::CurrentGuestThreadId() { return CurrentThreadId(); }

// ExCreateThread(u32* handle, stackSize, u32* threadId, xapiStartup, startAddress, startContext, creationFlags)
HOST_IMPORT(ExCreateThread)
{
    IMPL(ExCreateThread);
    auto* t = AllocateThread(ctx.r4.u32);
    t->xapiStartup = ctx.r6.u32;
    t->startAddress = ctx.r7.u32;
    t->startContext = ctx.r8.u32;
    t->suspendCount = (ctx.r9.u32 & 1) ? 1 : 0; // CREATE_SUSPENDED
    uint32_t handle;
    {
        std::lock_guard lock(g_objLock);
        handle = AddHandle(t->obj);
    }
    if (ctx.r3.u32) Store32(ctx.r3.u32, handle);
    if (ctx.r5.u32) Store32(ctx.r5.u32, t->id);
    StartHostThread(t);
    ctx.r3.u64 = STATUS_SUCCESS;
}

static GuestThread* ThreadFromHandle(uint32_t handle)
{
    uint32_t guest;
    if (handle == kCurrentThreadHandle) return t_current;
    {
        std::lock_guard lock(g_objLock);
        auto it = g_handles.find(handle);
        if (it == g_handles.end()) return nullptr;
        guest = it->second;
    }
    std::lock_guard lock(g_threadsLock);
    auto it = g_threadsByKThread.find(guest);
    return it == g_threadsByKThread.end() ? nullptr : it->second;
}

static int ResumeThread(GuestThread* t)
{
    int previous;
    {
        std::lock_guard lock(t->suspendLock);
        previous = t->suspendCount;
        if (t->suspendCount > 0) t->suspendCount--;
    }
    t->suspendCv.notify_all();
    return previous;
}

// NtResumeThread(handle, u32* previousSuspendCount)
HOST_IMPORT(NtResumeThread)
{
    IMPL(NtResumeThread);
    auto* t = ThreadFromHandle(ctx.r3.u32);
    if (!t) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
    int previous = ResumeThread(t);
    if (ctx.r4.u32) Store32(ctx.r4.u32, uint32_t(previous));
    ctx.r3.u64 = STATUS_SUCCESS;
}

HOST_IMPORT(ExTerminateThread)
{
    IMPL(ExTerminateThread);
    throw ThreadExit{ ctx.r3.u32 };
}

HOST_IMPORT(KeSetAffinityThread) { IMPL(KeSetAffinityThread); ctx.r3.u64 = 0x3F; }
HOST_IMPORT(KeSetBasePriorityThread) { IMPL(KeSetBasePriorityThread); ctx.r3.u64 = 0; }
HOST_IMPORT(KeQueryBasePriorityThread) { IMPL(KeQueryBasePriorityThread); ctx.r3.u64 = 0; }
HOST_IMPORT(XamTaskShouldExit) { IMPL(XamTaskShouldExit); ctx.r3.u64 = 0; }

// ---------------------------------------------------------------- handles and objects

// ObReferenceObjectByHandle(handle, objectType, void** object)
HOST_IMPORT(ObReferenceObjectByHandle)
{
    IMPL(ObReferenceObjectByHandle);
    uint32_t handle = ctx.r3.u32, guest = 0;
    if (handle == kCurrentThreadHandle) guest = t_current ? t_current->kthread : 0;
    else
    {
        std::lock_guard lock(g_objLock);
        auto it = g_handles.find(handle);
        if (it != g_handles.end()) guest = it->second;
    }
    if (!guest) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
    if (ctx.r5.u32) Store32(ctx.r5.u32, guest);
    ctx.r3.u64 = STATUS_SUCCESS;
}

HOST_IMPORT(ObDereferenceObject) { IMPL(ObDereferenceObject); }
HOST_IMPORT(ObReferenceObject) { IMPL(ObReferenceObject); }

HOST_IMPORT(NtClose)
{
    IMPL(NtClose);
    if (CloseFileHandle(ctx.r3.u32)) { ctx.r3.u64 = STATUS_SUCCESS; return; }
    std::lock_guard lock(g_objLock);
    g_handles.erase(ctx.r3.u32);
    ctx.r3.u64 = STATUS_SUCCESS;
}

// NtDuplicateObject(sourceHandle, u32* targetHandle, options)
HOST_IMPORT(NtDuplicateObject)
{
    IMPL(NtDuplicateObject);
    uint32_t src = ctx.r3.u32, guest = 0;
    std::lock_guard lock(g_objLock);
    if (src == kCurrentThreadHandle) guest = t_current ? t_current->kthread : 0;
    else if (auto it = g_handles.find(src); it != g_handles.end()) guest = it->second;
    if (!guest) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
    uint32_t h = NewHandle();
    g_handles[h] = guest;
    if (ctx.r4.u32) Store32(ctx.r4.u32, h);
    ctx.r3.u64 = STATUS_SUCCESS;
}

// caller holds g_objLock
static std::shared_ptr<KObject> FromHandle(uint32_t handle)
{
    if (handle == kCurrentThreadHandle) return t_current ? ObjectAt(t_current->kthread) : nullptr;
    auto it = g_handles.find(handle);
    if (it != g_handles.end()) return ObjectAt(it->second);
    if (IsFileHandle(handle))
    {
        // file I/O completes synchronously, so a file handle is always signalled
        static std::shared_ptr<KObject> done = [] { auto o = std::make_shared<KObject>(); o->type = KType::NotificationEvent; o->signal = 1; o->guest = HeapAlloc(0x20); return o; }();
        return done;
    }
    return nullptr;
}

void host::SignalHandle(uint32_t handle)
{
    {
        std::lock_guard lock(g_objLock);
        auto it = g_handles.find(handle);
        if (it == g_handles.end()) return;
        auto o = ObjectAt(it->second);
        o->signal = 1;
        Store32(o->guest + 4, 1);
        WakeWaiters();
    }
}

// ---------------------------------------------------------------- waits

// caller holds g_objLock
static bool Signalled(KObject& o, uint32_t tid, Clock::time_point now)
{
    switch (o.type)
    {
    case KType::NotificationEvent:
    case KType::SynchronizationEvent:
    case KType::Semaphore: return o.signal > 0;
    case KType::Mutant: return o.owner == 0 || o.owner == tid;
    case KType::Thread: return o.exited;
    case KType::NotificationTimer:
    case KType::SynchronizationTimer:
        if (o.armed && now >= o.due) { o.signal = 1; if (o.period.count()) o.due += o.period; else o.armed = false; }
        return o.signal > 0;
    }
    return false;
}

// caller holds g_objLock; consumes the signal of a satisfied object
static void Acquire(KObject& o, uint32_t tid)
{
    switch (o.type)
    {
    case KType::SynchronizationEvent:
    case KType::SynchronizationTimer: o.signal = 0; break;
    case KType::Semaphore: o.signal--; break;
    case KType::Mutant: o.owner = tid; o.recursion++; break;
    default: break;
    }
    if (o.type != KType::Thread) Store32(o.guest + 4, uint32_t(o.signal));
}

// Timeout: guest LARGE_INTEGER* (null = forever; negative = relative, 100 ns units; positive = absolute FILETIME)
static bool Deadline(uint32_t timeoutPtr, Clock::time_point& deadline)
{
    if (!timeoutPtr) return false;
    int64_t v = int64_t(Load64(timeoutPtr));
    if (v <= 0) { deadline = Clock::now() + std::chrono::nanoseconds(-v * 100); return true; }
    using namespace std::chrono;
    int64_t nowFt = duration_cast<nanoseconds>(system_clock::now().time_since_epoch()).count() / 100 + 116444736000000000ll;
    deadline = Clock::now() + nanoseconds(std::max<int64_t>(0, v - nowFt) * 100);
    return true;
}

// Threads blocked in WaitObjects, oldest first (guarded by g_objLock).
//
// The Xbox kernel gives a signal to the threads already waiting at the moment it is raised. Leaving the signal on the
// object for whichever thread runs first is not the same: the thread that signalled can wait on the same object again
// and take its own signal before the sleeping one is scheduled. The game's condition variables (82B6EAE8 / 82B6EC40)
// depend on the handoff: without it the movie decoder sometimes slept forever and the game stayed on a black screen.
struct Waiter
{
    const std::vector<std::shared_ptr<KObject>>& objs;
    bool waitAll;
    uint32_t tid;
    bool done = false;
    uint32_t result = 0;
    std::condition_variable cv;
};
static std::list<Waiter*> g_waiters;

// caller holds g_objLock; completes the wait (consuming the signals) if its objects are signalled
static bool TryWait(const std::vector<std::shared_ptr<KObject>>& objs, bool waitAll, uint32_t tid, uint32_t& result)
{
    auto now = Clock::now();
    if (waitAll)
    {
        for (auto& o : objs) if (!Signalled(*o, tid, now)) return false;
        for (auto& o : objs) Acquire(*o, tid);
        result = STATUS_SUCCESS;
        return true;
    }
    for (size_t i = 0; i < objs.size(); i++)
        if (Signalled(*objs[i], tid, now)) { Acquire(*objs[i], tid); result = uint32_t(i); return true; }
    return false;
}

// caller holds g_objLock; call after any object became signalled, before releasing the lock
static void WakeWaiters()
{
    for (auto it = g_waiters.begin(); it != g_waiters.end();)
    {
        Waiter* w = *it;
        if (TryWait(w->objs, w->waitAll, w->tid, w->result)) { w->done = true; w->cv.notify_one(); it = g_waiters.erase(it); }
        else ++it;
    }
}

// Waits on guest object addresses. waitAll: every object must be signalled at once.
// Returns STATUS_WAIT_0 + index (wait any), STATUS_SUCCESS (wait all) or STATUS_TIMEOUT.
static uint32_t WaitObjects(const std::vector<std::shared_ptr<KObject>>& objs, bool waitAll, uint32_t timeoutPtr)
{
    Clock::time_point deadline;
    const bool timed = Deadline(timeoutPtr, deadline);
    std::unique_lock lock(g_objLock);
    WakeWaiters(); // a timer may have come due: threads already waiting go first
    Waiter w{ objs, waitAll, CurrentThreadId() };
    if (TryWait(objs, waitAll, w.tid, w.result)) return w.result;
    if (timed && Clock::now() >= deadline) return STATUS_TIMEOUT;
    g_waiters.push_back(&w);
    for (;;)
    {
        // wake for the deadline, for any armed timer, and at least every 50 ms as a safety net
        auto wake = Clock::now() + std::chrono::milliseconds(50);
        if (timed && deadline < wake) wake = deadline;
        for (auto& o : objs) if (o->armed && o->due < wake) wake = o->due;
        w.cv.wait_until(lock, wake);
        if (!w.done) WakeWaiters();
        if (w.done) return w.result;
        if (timed && Clock::now() >= deadline) { g_waiters.remove(&w); return STATUS_TIMEOUT; }
    }
}

// NtWaitForSingleObjectEx(handle, waitMode, alertable, LARGE_INTEGER* timeout)
HOST_IMPORT(NtWaitForSingleObjectEx)
{
    IMPL(NtWaitForSingleObjectEx);
    std::shared_ptr<KObject> o;
    {
        std::lock_guard lock(g_objLock);
        o = FromHandle(ctx.r3.u32);
    }
    ctx.r3.u64 = o ? WaitObjects({ o }, false, ctx.r6.u32) : STATUS_INVALID_HANDLE;
}

// NtWaitForMultipleObjectsEx(count, u32* handles, waitType (0 = all, 1 = any), waitMode, alertable, timeout*)
HOST_IMPORT(NtWaitForMultipleObjectsEx)
{
    IMPL(NtWaitForMultipleObjectsEx);
    std::vector<std::shared_ptr<KObject>> objs;
    {
        std::lock_guard lock(g_objLock);
        for (uint32_t i = 0; i < ctx.r3.u32 && i < 64; i++)
        {
            auto o = FromHandle(Load32(ctx.r4.u32 + i * 4));
            if (!o) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
            objs.push_back(o);
        }
    }
    ctx.r3.u64 = WaitObjects(objs, ctx.r5.u32 == 0, ctx.r8.u32);
}

// KeWaitForSingleObject(object*, waitReason, waitMode, alertable, LARGE_INTEGER* timeout)
HOST_IMPORT(KeWaitForSingleObject)
{
    IMPL(KeWaitForSingleObject);
    std::shared_ptr<KObject> o;
    {
        std::lock_guard lock(g_objLock);
        o = ObjectAt(ctx.r3.u32);
    }
    ctx.r3.u64 = WaitObjects({ o }, false, ctx.r7.u32);
}

// KeWaitForMultipleObjects(count, object** objects, waitType, waitReason, waitMode, alertable, timeout*, waitBlocks)
HOST_IMPORT(KeWaitForMultipleObjects)
{
    IMPL(KeWaitForMultipleObjects);
    std::vector<std::shared_ptr<KObject>> objs;
    {
        std::lock_guard lock(g_objLock);
        for (uint32_t i = 0; i < ctx.r3.u32 && i < 64; i++) objs.push_back(ObjectAt(Load32(ctx.r4.u32 + i * 4)));
    }
    ctx.r3.u64 = WaitObjects(objs, ctx.r5.u32 == 0, ctx.r9.u32);
    if (uint32_t(ctx.lr) == 0x8303B49C) AudioCallbackLock(true); // the audio callback, about to fill the shared buffer
}

// ---------------------------------------------------------------- events

// NtCreateEvent(u32* handle, objectAttributes, eventType (0 = notification, 1 = synchronization), initialState)
HOST_IMPORT(NtCreateEvent)
{
    IMPL(NtCreateEvent);
    std::lock_guard lock(g_objLock);
    auto o = NewObject(ctx.r5.u32 ? KType::SynchronizationEvent : KType::NotificationEvent);
    o->signal = ctx.r6.u32 ? 1 : 0;
    Store32(o->guest + 4, uint32_t(o->signal));
    Store32(ctx.r3.u32, AddHandle(o));
    ctx.r3.u64 = STATUS_SUCCESS;
}

static uint32_t SetEvent(const std::shared_ptr<KObject>& o, int32_t value)
{
    uint32_t previous;
    {
        std::lock_guard lock(g_objLock);
        previous = uint32_t(o->signal);
        o->signal = value;
        Store32(o->guest + 4, uint32_t(value));
        if (value) WakeWaiters();
    }
    return previous;
}

// NtSetEvent(handle, u32* previousState)
HOST_IMPORT(NtSetEvent)
{
    IMPL(NtSetEvent);
    std::shared_ptr<KObject> o;
    { std::lock_guard lock(g_objLock); o = FromHandle(ctx.r3.u32); }
    if (!o) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
    uint32_t previous = SetEvent(o, 1);
    if (ctx.r4.u32) Store32(ctx.r4.u32, previous);
    ctx.r3.u64 = STATUS_SUCCESS;
}

HOST_IMPORT(NtClearEvent)
{
    IMPL(NtClearEvent);
    std::shared_ptr<KObject> o;
    { std::lock_guard lock(g_objLock); o = FromHandle(ctx.r3.u32); }
    if (!o) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
    SetEvent(o, 0);
    ctx.r3.u64 = STATUS_SUCCESS;
}

// KeSetEvent(event*, increment, wait) -> previous state
HOST_IMPORT(KeSetEvent)
{
    IMPL(KeSetEvent);
    std::shared_ptr<KObject> o;
    { std::lock_guard lock(g_objLock); o = ObjectAt(ctx.r3.u32); }
    ctx.r3.u64 = SetEvent(o, 1);
}

// KeResetEvent(event*) -> previous state
HOST_IMPORT(KeResetEvent)
{
    IMPL(KeResetEvent);
    std::shared_ptr<KObject> o;
    { std::lock_guard lock(g_objLock); o = ObjectAt(ctx.r3.u32); }
    ctx.r3.u64 = SetEvent(o, 0);
}

// ---------------------------------------------------------------- semaphores

// NtCreateSemaphore(u32* handle, objectAttributes, initialCount, maximumCount)
HOST_IMPORT(NtCreateSemaphore)
{
    IMPL(NtCreateSemaphore);
    std::lock_guard lock(g_objLock);
    auto o = NewObject(KType::Semaphore);
    o->signal = int32_t(ctx.r5.u32);
    o->limit = int32_t(ctx.r6.u32);
    Store32(o->guest + 4, uint32_t(o->signal));
    Store32(o->guest + 0x10, uint32_t(o->limit));
    Store32(ctx.r3.u32, AddHandle(o));
    ctx.r3.u64 = STATUS_SUCCESS;
}

static uint32_t ReleaseSemaphore(const std::shared_ptr<KObject>& o, int32_t count, int32_t& previous)
{
    {
        std::lock_guard lock(g_objLock);
        previous = o->signal;
        if (o->limit > 0 && int64_t(o->signal) + count > o->limit) return STATUS_SEMAPHORE_LIMIT_EXCEEDED;
        o->signal += count;
        Store32(o->guest + 4, uint32_t(o->signal));
        WakeWaiters();
    }
    return STATUS_SUCCESS;
}

// NtReleaseSemaphore(handle, releaseCount, s32* previousCount)
HOST_IMPORT(NtReleaseSemaphore)
{
    IMPL(NtReleaseSemaphore);
    std::shared_ptr<KObject> o;
    { std::lock_guard lock(g_objLock); o = FromHandle(ctx.r3.u32); }
    if (!o) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
    int32_t previous = 0;
    uint32_t status = ReleaseSemaphore(o, int32_t(ctx.r4.u32), previous);
    if (status)
    {
        static int n = 0;
        if (n++ < 20) fprintf(stderr, "[sem] NtReleaseSemaphore %08X +%d failed (count %d, limit %d) lr=%08X\n", ctx.r3.u32, int32_t(ctx.r4.u32), previous, o->limit, uint32_t(ctx.lr));
    }
    if (ctx.r5.u32) Store32(ctx.r5.u32, uint32_t(previous));
    ctx.r3.u64 = status;
}

// KeInitializeSemaphore(semaphore*, count, limit)
HOST_IMPORT(KeInitializeSemaphore)
{
    IMPL(KeInitializeSemaphore);
    uint32_t s = ctx.r3.u32;
    memset(Ptr(s), 0, 0x14);
    *Ptr(s) = 5;
    Store32(s + 4, ctx.r4.u32);
    Store32(s + 0x10, ctx.r5.u32);
    std::lock_guard lock(g_objLock);
    g_byGuest.erase(s); // re-read from the fresh header on next use
}

// KeReleaseSemaphore(semaphore*, increment, adjustment, wait) -> previous count
HOST_IMPORT(KeReleaseSemaphore)
{
    IMPL(KeReleaseSemaphore);
    std::shared_ptr<KObject> o;
    { std::lock_guard lock(g_objLock); o = ObjectAt(ctx.r3.u32); }
    int32_t previous = 0;
    ReleaseSemaphore(o, int32_t(ctx.r5.u32), previous);
    ctx.r3.u64 = uint32_t(previous);
}

// ---------------------------------------------------------------- mutants

// NtCreateMutant(u32* handle, objectAttributes, initialOwner)
HOST_IMPORT(NtCreateMutant)
{
    IMPL(NtCreateMutant);
    std::lock_guard lock(g_objLock);
    auto o = NewObject(KType::Mutant);
    if (ctx.r5.u32) { o->owner = CurrentThreadId(); o->recursion = 1; }
    Store32(ctx.r3.u32, AddHandle(o));
    ctx.r3.u64 = STATUS_SUCCESS;
}

// NtReleaseMutant(handle, s32* previousCount)
HOST_IMPORT(NtReleaseMutant)
{
    IMPL(NtReleaseMutant);
    std::shared_ptr<KObject> o;
    { std::lock_guard lock(g_objLock); o = FromHandle(ctx.r3.u32); }
    if (!o) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
    {
        std::lock_guard lock(g_objLock);
        if (o->owner != CurrentThreadId()) { ctx.r3.u64 = STATUS_MUTANT_NOT_OWNED; return; }
        if (ctx.r4.u32) Store32(ctx.r4.u32, uint32_t(o->recursion));
        if (--o->recursion <= 0) { o->recursion = 0; o->owner = 0; WakeWaiters(); }
    }
    ctx.r3.u64 = STATUS_SUCCESS;
}

// ---------------------------------------------------------------- timers

static void ArmTimer(const std::shared_ptr<KObject>& o, int64_t dueTime, uint32_t periodMs)
{
    using namespace std::chrono;
    {
        std::lock_guard lock(g_objLock);
        auto now = Clock::now();
        if (dueTime <= 0) o->due = now + nanoseconds(-dueTime * 100);
        else
        {
            int64_t nowFt = duration_cast<nanoseconds>(system_clock::now().time_since_epoch()).count() / 100 + 116444736000000000ll;
            o->due = now + nanoseconds(std::max<int64_t>(0, dueTime - nowFt) * 100);
        }
        o->period = milliseconds(periodMs);
        o->armed = true;
        o->signal = 0;
        Store32(o->guest + 4, 0);
        for (Waiter* w : g_waiters) w->cv.notify_one(); // they recompute when to wake
    }
}

// NtCreateTimer(u32* handle, objectAttributes, timerType (0 = notification, 1 = synchronization))
HOST_IMPORT(NtCreateTimer)
{
    IMPL(NtCreateTimer);
    std::lock_guard lock(g_objLock);
    auto o = NewObject(ctx.r5.u32 ? KType::SynchronizationTimer : KType::NotificationTimer, 0x28);
    Store32(ctx.r3.u32, AddHandle(o));
    ctx.r3.u64 = STATUS_SUCCESS;
}

// NtSetTimerEx(handle, LARGE_INTEGER* dueTime, apcRoutine, apcMode, apcContext, resume, period (ms), u32* previousState)
HOST_IMPORT(NtSetTimerEx)
{
    IMPL(NtSetTimerEx);
    std::shared_ptr<KObject> o;
    { std::lock_guard lock(g_objLock); o = FromHandle(ctx.r3.u32); }
    if (!o) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
    if (ctx.r5.u32) fprintf(stderr, "        timer APC %08X not supported yet\n", ctx.r5.u32);
    if (ctx.r10.u32) Store32(ctx.r10.u32, uint32_t(o->signal));
    ArmTimer(o, int64_t(Load64(ctx.r4.u32)), ctx.r9.u32);
    ctx.r3.u64 = STATUS_SUCCESS;
}

// NtCancelTimer(handle, u32* currentState)
HOST_IMPORT(NtCancelTimer)
{
    IMPL(NtCancelTimer);
    std::lock_guard lock(g_objLock);
    auto o = FromHandle(ctx.r3.u32);
    if (!o) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
    if (ctx.r4.u32) Store32(ctx.r4.u32, uint32_t(o->signal));
    o->armed = false;
    ctx.r3.u64 = STATUS_SUCCESS;
}

// KeInitializeTimerEx(timer*, type)
HOST_IMPORT(KeInitializeTimerEx)
{
    IMPL(KeInitializeTimerEx);
    uint32_t t = ctx.r3.u32;
    memset(Ptr(t), 0, 0x28);
    *Ptr(t) = ctx.r4.u32 ? 9 : 8;
    std::lock_guard lock(g_objLock);
    g_byGuest.erase(t);
}

// KeSetTimer(timer*, LARGE_INTEGER dueTime (by value), dpc*) -> was already set
HOST_IMPORT(KeSetTimer)
{
    IMPL(KeSetTimer);
    std::shared_ptr<KObject> o;
    { std::lock_guard lock(g_objLock); o = ObjectAt(ctx.r3.u32); }
    bool wasSet = o->armed;
    if (ctx.r5.u32) fprintf(stderr, "        timer DPC %08X not supported yet\n", ctx.r5.u32);
    ArmTimer(o, int64_t(ctx.r4.u64), 0);
    ctx.r3.u64 = wasSet;
}

// KeCancelTimer(timer*) -> was set
HOST_IMPORT(KeCancelTimer)
{
    IMPL(KeCancelTimer);
    std::lock_guard lock(g_objLock);
    auto o = ObjectAt(ctx.r3.u32);
    ctx.r3.u64 = o->armed;
    o->armed = false;
}

// ---------------------------------------------------------------- thread-local storage

static std::mutex g_tlsLock;
static uint32_t g_tlsUsed[kTlsSlots / 32] = {};

HOST_IMPORT(KeTlsAlloc)
{
    IMPL(KeTlsAlloc);
    std::lock_guard lock(g_tlsLock);
    for (uint32_t i = 0; i < kTlsSlots; i++)
        if (!(g_tlsUsed[i / 32] & (1u << (i % 32)))) { g_tlsUsed[i / 32] |= 1u << (i % 32); ctx.r3.u64 = i; return; }
    ctx.r3.u64 = 0xFFFFFFFF; // TLS_OUT_OF_INDEXES
}

HOST_IMPORT(KeTlsFree)
{
    IMPL(KeTlsFree);
    uint32_t i = ctx.r3.u32;
    std::lock_guard lock(g_tlsLock);
    if (i < kTlsSlots) g_tlsUsed[i / 32] &= ~(1u << (i % 32));
    ctx.r3.u64 = 1;
}

HOST_IMPORT(KeTlsGetValue)
{
    IMPL(KeTlsGetValue);
    uint32_t i = ctx.r3.u32;
    ctx.r3.u64 = (t_current && i < kTlsSlots) ? Load32(t_current->tls + i * 4) : 0;
}

HOST_IMPORT(KeTlsSetValue)
{
    IMPL(KeTlsSetValue);
    uint32_t i = ctx.r3.u32;
    if (t_current && i < kTlsSlots) { Store32(t_current->tls + i * 4, ctx.r4.u32); ctx.r3.u64 = 1; }
    else ctx.r3.u64 = 0;
}

// ---------------------------------------------------------------- critical sections and spin locks

// RTL_CRITICAL_SECTION (28 bytes): dispatcher header (16), LockCount @0x10, RecursionCount @0x14, OwningThread @0x18
static std::mutex g_lockTableLock;
static std::unordered_map<uint32_t, std::unique_ptr<std::recursive_mutex>> g_critSections;
static std::unordered_map<uint32_t, std::unique_ptr<std::mutex>> g_spinLocks;

static std::recursive_mutex& CritSection(uint32_t guest)
{
    std::lock_guard lock(g_lockTableLock);
    auto& m = g_critSections[guest];
    if (!m) m = std::make_unique<std::recursive_mutex>();
    return *m;
}

static std::mutex& SpinLock(uint32_t guest)
{
    std::lock_guard lock(g_lockTableLock);
    auto& m = g_spinLocks[guest];
    if (!m) m = std::make_unique<std::mutex>();
    return *m;
}

static void InitCritSection(uint32_t cs)
{
    memset(Ptr(cs), 0, 28);
    *Ptr(cs) = 1;                    // synchronization event type, as the kernel does
    Store32(cs + 0x10, 0xFFFFFFFF);  // LockCount = -1 (free)
    CritSection(cs);
}

HOST_IMPORT(RtlInitializeCriticalSection) { IMPL(RtlInitializeCriticalSection); InitCritSection(ctx.r3.u32); }
HOST_IMPORT(RtlInitializeCriticalSectionAndSpinCount) { IMPL(RtlInitializeCriticalSectionAndSpinCount); InitCritSection(ctx.r3.u32); ctx.r3.u64 = STATUS_SUCCESS; }

static void NoteEntered(uint32_t cs)
{
    Store32(cs + 0x10, Load32(cs + 0x10) + 1);
    Store32(cs + 0x14, Load32(cs + 0x14) + 1);
    Store32(cs + 0x18, t_current ? t_current->kthread : 0);
}

HOST_IMPORT(RtlEnterCriticalSection)
{
    IMPL(RtlEnterCriticalSection);
    uint32_t cs = ctx.r3.u32;
    CritSection(cs).lock();
    NoteEntered(cs);
}

HOST_IMPORT(RtlTryEnterCriticalSection)
{
    IMPL(RtlTryEnterCriticalSection);
    uint32_t cs = ctx.r3.u32;
    if (CritSection(cs).try_lock()) { NoteEntered(cs); ctx.r3.u64 = 1; }
    else ctx.r3.u64 = 0;
}

HOST_IMPORT(RtlLeaveCriticalSection)
{
    IMPL(RtlLeaveCriticalSection);
    uint32_t cs = ctx.r3.u32;
    uint32_t recursion = Load32(cs + 0x14);
    if (recursion) recursion--;
    Store32(cs + 0x14, recursion);
    if (!recursion) Store32(cs + 0x18, 0);
    Store32(cs + 0x10, Load32(cs + 0x10) - 1);
    CritSection(cs).unlock();
}

HOST_IMPORT(KeEnterCriticalRegion) { IMPL(KeEnterCriticalRegion); }
HOST_IMPORT(KeLeaveCriticalRegion) { IMPL(KeLeaveCriticalRegion); }

// KfAcquireSpinLock(lock*) -> old IRQL; KfReleaseSpinLock(lock*, oldIrql)
HOST_IMPORT(KfAcquireSpinLock) { IMPL(KfAcquireSpinLock); SpinLock(ctx.r3.u32).lock(); ctx.r3.u64 = 0; }
HOST_IMPORT(KfReleaseSpinLock) { IMPL(KfReleaseSpinLock); SpinLock(ctx.r3.u32).unlock(); }
HOST_IMPORT(KeAcquireSpinLockAtRaisedIrql) { IMPL(KeAcquireSpinLockAtRaisedIrql); SpinLock(ctx.r3.u32).lock(); }
HOST_IMPORT(KeReleaseSpinLockFromRaisedIrql) { IMPL(KeReleaseSpinLockFromRaisedIrql); SpinLock(ctx.r3.u32).unlock(); }

// ---------------------------------------------------------------- helpers for other host modules

uint32_t host::CreateEventHandle(bool manualReset, bool initialState)
{
    std::lock_guard lock(g_objLock);
    auto o = NewObject(manualReset ? KType::NotificationEvent : KType::SynchronizationEvent);
    o->signal = initialState ? 1 : 0;
    Store32(o->guest + 4, uint32_t(o->signal));
    return AddHandle(o);
}

void host::ResetHandle(uint32_t handle)
{
    std::lock_guard lock(g_objLock);
    auto it = g_handles.find(handle);
    if (it == g_handles.end()) return;
    auto o = ObjectAt(it->second);
    o->signal = 0;
    Store32(o->guest + 4, 0);
}

// Waits on handles; timeoutMs < 0 = forever. Returns index of the signalled object, or -1 on timeout / bad handle.
int host::WaitHandles(const uint32_t* handles, uint32_t count, bool waitAll, int64_t timeoutMs)
{
    std::vector<std::shared_ptr<KObject>> objs;
    {
        std::lock_guard lock(g_objLock);
        for (uint32_t i = 0; i < count; i++)
        {
            auto o = FromHandle(handles[i]);
            if (!o) return -1;
            objs.push_back(o);
        }
    }
    uint32_t timeout = 0;
    if (timeoutMs >= 0)
    {
        timeout = HeapAlloc(8);
        Store64(timeout, uint64_t(-timeoutMs * 10000));
    }
    uint32_t r = WaitObjects(objs, waitAll, timeout);
    if (r == STATUS_TIMEOUT) return -1;
    return waitAll ? 0 : int(r);
}

bool host::CloseKernelHandle(uint32_t handle)
{
    std::lock_guard lock(g_objLock);
    return g_handles.erase(handle) != 0;
}

// Runs a guest function as a new guest thread: fn(arg1, arg2). Returns the thread handle.
uint32_t host::CreateGuestThread(uint32_t fn, uint32_t arg1, uint32_t arg2)
{
    auto* t = AllocateThread(0x40000);
    t->startAddress = fn;
    t->startContext = arg1;
    t->xapiStartup = 0;
    t->extraArg = arg2;
    uint32_t handle;
    {
        std::lock_guard lock(g_objLock);
        handle = AddHandle(t->obj);
    }
    StartHostThread(t);
    return handle;
}

// Calls a guest function fn(arg1, arg2) every periodUs microseconds on its own guest thread, until stopped.
struct PeriodicCall { uint32_t fn, arg1, arg2; uint64_t periodUs; std::atomic<bool> stop{ false }; GuestThread* t; };
static std::mutex g_periodicLock;
static std::unordered_map<uint32_t, PeriodicCall*> g_periodic;
static std::atomic<uint32_t> g_nextPeriodic{ 1 };

// Sleep until a moment, to within about half a millisecond. Ordinary sleeps end on the Windows timer tick, which is
// 15.6 ms again whenever Windows 11 decides to ignore timeBeginPeriod (a covered or minimized window); a
// high-resolution waitable timer does not depend on it. NCAA_OLDTIMER=1 restores the ordinary sleep.
static void SleepPrecise(Clock::time_point until)
{
#ifdef _WIN32
    static const bool old = getenv("NCAA_OLDTIMER") != nullptr;
    thread_local HANDLE timer = old ? nullptr : CreateWaitableTimerExW(nullptr, nullptr, 0x2 /*CREATE_WAITABLE_TIMER_HIGH_RESOLUTION*/, TIMER_ALL_ACCESS);
    if (timer)
    {
        LARGE_INTEGER due;
        due.QuadPart = -std::chrono::duration_cast<std::chrono::nanoseconds>(until - Clock::now()).count() / 100;
        if (due.QuadPart >= 0) return;
        if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) { WaitForSingleObject(timer, INFINITE); return; }
    }
#endif
    std::this_thread::sleep_until(until);
}

static void RunPeriodic(void* p)
{
    static const bool perf = getenv("NCAA_PERF") != nullptr;
    auto last = Clock::now(), report = last;
    uint32_t gaps[5]{};
    auto* pc = (PeriodicCall*)p;
    t_current = pc->t;
    auto next = Clock::now();
    PPCContext ctx{};
    ctx.fpscr.loadFromHost();
    while (!pc->stop)
    {
        ctx.r1.u64 = pc->t->stackTop - 0x100;
        ctx.r13.u64 = pc->t->pcr;
        ctx.r3.u64 = pc->arg1;
        ctx.r4.u64 = pc->arg2;
        try { (PPC_LOOKUP_FUNC(g_base, pc->fn))(ctx, g_base); }
        catch (const ThreadExit&) { break; }
        next += std::chrono::microseconds(pc->periodUs);
        auto now = Clock::now();
        if (next < now - std::chrono::milliseconds(100)) next = now; // don't try to catch up after a long stall
        SleepPrecise(next);
        if (perf)
        {
            // how evenly the calls really come: gaps in tenths of the period
            now = Clock::now();
            double r = double(std::chrono::duration_cast<std::chrono::microseconds>(now - last).count()) / double(pc->periodUs);
            last = now;
            gaps[r < 0.5 ? 0 : r < 0.9 ? 1 : r <= 1.1 ? 2 : r <= 1.5 ? 3 : 4]++;
            if (now - report > std::chrono::seconds(5))
            {
                report = now;
                fprintf(stderr, "[timer] %08X every %llu us: under half %u, early %u, on time %u, late %u, over 1.5x %u\n", pc->fn, (unsigned long long)pc->periodUs, gaps[0], gaps[1], gaps[2], gaps[3], gaps[4]);
                for (auto& g : gaps) g = 0;
            }
        }
    }
}

uint32_t host::StartPeriodicGuestCall(uint32_t fn, uint32_t arg1, uint32_t arg2, uint64_t periodUs)
{
    auto* pc = new PeriodicCall{ fn, arg1, arg2, periodUs };
    pc->t = AllocateThread(0x40000);
    fprintf(stderr, "[thread %u] periodic call to %08X every %llu us\n", pc->t->id, fn, (unsigned long long)periodUs);
    uint32_t id = g_nextPeriodic++;
    {
        std::lock_guard lock(g_periodicLock);
        g_periodic[id] = pc;
    }
#ifdef _WIN32
    struct Thunk { static unsigned __stdcall Run(void* p) { RunPeriodic(p); return 0; } };
    HANDLE h = (HANDLE)_beginthreadex(nullptr, 64u << 20, Thunk::Run, pc, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (h) CloseHandle(h);
#else
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, size_t(64) << 20);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t th;
    pthread_create(&th, &attr, [](void* p) -> void* { RunPeriodic(p); return nullptr; }, pc);
    pthread_attr_destroy(&attr);
#endif
    return id;
}

void host::StopPeriodicGuestCall(uint32_t id)
{
    std::lock_guard lock(g_periodicLock);
    auto it = g_periodic.find(id);
    if (it != g_periodic.end()) { it->second->stop = true; g_periodic.erase(it); }
}

// Guest DPC / APC routines run synchronously on the calling thread
void host::CallGuest(uint32_t fn, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, PPCContext& caller)
{
    PPCContext ctx = caller;
    ctx.r1.u64 = caller.r1.u64 - 0x200; // below the caller's frame
    ctx.r3.u64 = a1; ctx.r4.u64 = a2; ctx.r5.u64 = a3; ctx.r6.u64 = a4;
    (PPC_LOOKUP_FUNC(g_base, fn))(ctx, g_base);
}

// ---------------------------------------------------------------- deferred calls (DPCs, APCs)
// Kernel DPCs and APCs run one at a time on a dedicated guest thread, in the order they were queued.

struct DeferredCall { uint32_t fn, a1, a2, a3, a4; std::function<void()> after; int cpu; };
static std::mutex g_deferLock;
static std::condition_variable g_deferCv;
static std::deque<DeferredCall> g_deferred;
static GuestThread* g_deferThread;

static void RunDeferred(void*)
{
    t_current = g_deferThread;
    PPCContext ctx{};
    ctx.fpscr.loadFromHost();
    for (;;)
    {
        DeferredCall call;
        {
            std::unique_lock lock(g_deferLock);
            g_deferCv.wait(lock, [] { return !g_deferred.empty(); });
            call = std::move(g_deferred.front());
            g_deferred.pop_front();
        }
        ctx.r1.u64 = g_deferThread->stackTop - 0x100;
        ctx.r13.u64 = g_deferThread->pcr;
        ctx.r3.u64 = call.a1; ctx.r4.u64 = call.a2; ctx.r5.u64 = call.a3; ctx.r6.u64 = call.a4;
        // interrupts are serviced "on" a particular hardware thread: the PCR's processor number (+0x10C)
        uint8_t savedCpu = *Ptr(g_deferThread->pcr + 0x10C);
        if (call.cpu >= 0) *Ptr(g_deferThread->pcr + 0x10C) = uint8_t(call.cpu);
        bool valid = call.fn >= PPC_CODE_BASE && call.fn < PPC_CODE_BASE + PPC_CODE_SIZE && !(call.fn & 3);
        if (call.fn && !valid)
            fprintf(stderr, "[defer] ignoring call to non-code address %08X (args %08X %08X %08X %08X)\n", call.fn, call.a1, call.a2, call.a3, call.a4);
        try { if (call.fn && valid) (PPC_LOOKUP_FUNC(g_base, call.fn))(ctx, g_base); }
        catch (const ThreadExit&) {}
        *Ptr(g_deferThread->pcr + 0x10C) = savedCpu;
        if (call.after) call.after();
    }
}

void host::QueueGuestCall(uint32_t fn, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, std::function<void()> after, int cpu)
{
    static std::once_flag started;
    std::call_once(started, [] {
        g_deferThread = AllocateThread(0x40000);
        fprintf(stderr, "[thread %u] kernel deferred-call thread (DPCs, APCs, GPU interrupts)\n", g_deferThread->id);
#ifdef _WIN32
        struct Thunk { static unsigned __stdcall Run(void* p) { RunDeferred(p); return 0; } };
        HANDLE h = (HANDLE)_beginthreadex(nullptr, 64u << 20, Thunk::Run, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
        if (h) CloseHandle(h);
#else
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, size_t(64) << 20);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        pthread_t th;
        pthread_create(&th, &attr, [](void* p) -> void* { RunDeferred(p); return nullptr; }, nullptr);
        pthread_attr_destroy(&attr);
#endif
    });
    {
        std::lock_guard lock(g_deferLock);
        g_deferred.push_back({ fn, a1, a2, a3, a4, std::move(after), cpu });
    }
    g_deferCv.notify_one();
}
