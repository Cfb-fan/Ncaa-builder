// NCAA 14 recompiled runtime: shared host helpers.
// Personal project; not for redistribution.
#pragma once

#include "ppc_config.h"
#include "ppc_context.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <functional>
#include <string>
#include <vector>

// Defines the host implementation of an imported Xbox kernel/XAM function.
// Arguments arrive in ctx.r3..ctx.r10 (guest pointers are 32-bit guest addresses); the result goes in ctx.r3.
#define HOST_IMPORT(name) PPC_FUNC(__imp__##name)

namespace host
{
    extern uint8_t* g_base; // start of the 4 GB guest address space
    extern uint32_t g_xexHeader; // guest copy of the XEX header (for RtlImageXexHeaderField and the module record)

    // Guest memory accessors (guest memory is big-endian).
    inline uint8_t* Ptr(uint32_t guest) { return g_base + guest; }
    inline uint32_t Load32(uint32_t a) { return __builtin_bswap32(*(uint32_t*)(g_base + a)); }
    inline uint16_t Load16(uint32_t a) { return __builtin_bswap16(*(uint16_t*)(g_base + a)); }
    inline uint64_t Load64(uint32_t a) { return __builtin_bswap64(*(uint64_t*)(g_base + a)); }
    inline void Store32(uint32_t a, uint32_t v) { *(uint32_t*)(g_base + a) = __builtin_bswap32(v); }
    inline void Store16(uint32_t a, uint16_t v) { *(uint16_t*)(g_base + a) = __builtin_bswap16(v); }
    inline void Store64(uint32_t a, uint64_t v) { *(uint64_t*)(g_base + a) = __builtin_bswap64(v); }

    // Makes sure guest pages are backed before the OS itself reads or writes them (file I/O). On Windows guest
    // memory is committed lazily by an exception handler, which doesn't run for writes done inside the kernel.
    void CommitGuest(uint32_t guest, uint32_t size);
    void FileIoDone(); // after the file I/O CommitGuest prepared for
    void WatchWrites(uint32_t phys, uint32_t len);
    bool WatchActive();
    uint32_t CurrentGuestPcr();
    uint32_t CurrentGuestStackTop(); // debug: log host code writing to that physical range (0 = stop)

    // Guest allocators (bump allocators for now; frees are ignored). Memory comes back zeroed.
    uint32_t HeapAlloc(uint32_t size, uint32_t align = 16);       // general heap, 0x40000000-0x7EFFFFFF
    uint32_t PhysicalAlloc(uint32_t size, uint32_t align = 4096); // "physical" memory, 0xA0000000-0xBFFFFFFF
    uint32_t PhysicalAddress(uint32_t guestVirtual);               // what the GPU sees

    // Strings in guest memory.
    std::string ReadCString(uint32_t guest);
    std::string ReadAnsiString(uint32_t ansiStringPtr);       // ANSI_STRING { u16 Length; u16 MaxLength; u32 Buffer }
    std::string ReadObjectName(uint32_t objectAttributesPtr); // OBJECT_ATTRIBUTES { u32 Root; u32 ObjectName; u32 Attributes }

    // Kernel handles.
    uint32_t NewHandle();

    // Arguments past the eighth live on the caller's stack: argument n (n >= 9) at r1 + 0x54 + (n - 9) * 8.
    inline uint32_t StackArg(PPCContext& ctx, int n) { return Load32(ctx.r1.u32 + 0x54 + (n - 9) * 8); }

    // UTF-16 (big-endian, guest) strings
    std::u16string ReadWString(uint32_t guest, size_t maxChars = 4096);
    void WriteWString(uint32_t guest, const std::u16string& s, size_t maxChars); // writes a terminator, truncates
    std::string Narrow(const std::u16string& s); // UTF-16 -> UTF-8 (for logs and host paths)
    std::u16string Widen(const std::string& s);

    // Keyboard mapped to controller 1 while the game window has focus (gpu.cpp); false if not available
    bool KeyboardPad(uint16_t& buttons, uint8_t& lt, uint8_t& rt, int16_t& lx, int16_t& ly, int16_t& rx, int16_t& ry);

    // Xbox notifications (xam.cpp): queued to every listener whose area mask covers the id
    void BroadcastNotification(uint32_t id, uint32_t param);

    // Threads (threads.cpp): register the main thread's control region, and tell a guest ExTerminateThread apart
    void RegisterMainThread(uint32_t pcr, uint32_t stackTop);
    bool IsThreadExit(const std::exception_ptr& e);
    void SignalHandle(uint32_t handle);
    uint32_t CurrentGuestThreadId(); // for logging
    // guest call stack from the PowerPC back chain (saved LR sits 8 bytes below each caller frame), e.g. " <- 82B2F6F0 <- ..."
    std::string GuestBacktrace(uint32_t sp, uint32_t lr, int depth = 12);
    uint32_t CreateEventHandle(bool manualReset, bool initialState);
    void ResetHandle(uint32_t handle);
    int WaitHandles(const uint32_t* handles, uint32_t count, bool waitAll, int64_t timeoutMs); // -1 = timeout
    bool CloseKernelHandle(uint32_t handle);
    uint32_t CreateGuestThread(uint32_t fn, uint32_t arg1, uint32_t arg2);
    uint32_t StartPeriodicGuestCall(uint32_t fn, uint32_t arg1, uint32_t arg2, uint64_t periodUs);
    void StopPeriodicGuestCall(uint32_t id);
    void AudioCallbackLock(bool on); // audio.cpp: the game's audio callbacks share a buffer
    // Runs fn(a1..a4) on the kernel's deferred-call thread (DPCs, APCs); `after` runs on that thread afterwards
    void QueueGuestCall(uint32_t fn, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, std::function<void()> after = {}, int cpu = -1);
    void CallGuest(uint32_t fn, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, PPCContext& caller);

    // XOVERLAPPED completion (InternalLow, InternalHigh, InternalContext, hEvent, completion routine/context, extended error)
    inline void CompleteOverlapped(uint32_t ov, uint32_t result, uint32_t extendedError = 0, uint32_t length = 0)
    {
        if (!ov) return;
        Store32(ov + 0, result);
        Store32(ov + 4, length);
        Store32(ov + 24, extendedError);
        if (uint32_t ev = Load32(ov + 12)) SignalHandle(ev);
    }

    // Writable host folders mounted as devices (fs.cpp), e.g. save game content
    void MountHostFolder(const std::string& link, const std::string& hostFolder);
    void UnmountHostFolder(const std::string& link);
    void* GameWindow(); // HWND of the game window (Windows), or nullptr
    extern std::atomic<long long> g_lastPresent; // steady_clock ticks at the last frame (Windows profiler)
    void ProfileReport(); // NCAA_PROFILE=1 (Linux): hottest host code addresses per guest thread
    std::string CurrentField(); // name of the team field the game last loaded from disc ("" until one is)
    std::string DataRoot(); // set an event (by handle) from host code, e.g. when I/O completes

    PPCFunc* LookupSystemFunction(int module, uint32_t ordinal, const std::string& name); // ordinals.cpp
    const char* SystemFunctionName(int module, uint32_t ordinal);
    uint32_t AddGuestFunction(PPCFunc* f); // guest address that calls f (for XexGetProcedureAddress results)
    // Every import by name (imports_table.cpp, generated by gen_stubs.py)
    struct ImportEntry { const char* name; PPCFunc* func; };
    extern const ImportEntry g_importTable[];

    // File system (fs.cpp)
    void InitFileSystem(const char* isoPath);
    void MenuFocus(PPCContext& ctx, uint8_t* base, uint32_t call, uint32_t argument, uint32_t value); // a menu script's call to the game (playoff.cpp)
    void ScriptCall(PPCContext& ctx, uint8_t* base, const char* name);
    bool MenuBusy();                                    // the A button has to wait
    bool MenuDead();                                    // the A button does nothing here
    void MenuKey(uint32_t key);                         // a button on its way to the menus
    uint32_t MenuNumber(PPCContext& ctx, uint8_t* base, uint32_t call, uint32_t argument, uint32_t value); // the same, and what the game gets as the number (fcs_menu.cpp)
    struct School { uint32_t team; std::string name; };
    const std::vector<School>& FcsSchools();    // those a mod can make a full team for Dynasty, one at a time (fs.cpp)
    uint32_t FcsSchool();                       // the one that is; 0: none
    bool SetFcsSchool(uint32_t team);
    extern thread_local uint32_t g_moreRows;    // room for so many rows more in the tables the game makes now (fcs_menu.cpp)
    bool MovedUp(PPCContext& ctx, uint8_t* base, uint32_t school);   // the full FCS school has moved up to the FBS (fcs_menu.cpp)
    void LoadConferences(const char* path); // conferences.txt of a mod (conferences.cpp)
    std::vector<std::string> ModContentFolders(); // add-on packages of the loaded mods (mods\<name>\dlc\<package>)
    bool CloseFileHandle(uint32_t handle);
    bool IsFileHandle(uint32_t handle);

    // Logging.
    void LogImport(const char* name, PPCContext& ctx, bool implemented);
    void DumpThreads(); // flags.txt "dumpthreads"
    void Unimplemented(const char* name, PPCContext& ctx); // logs and returns 0 (STATUS_SUCCESS)
    void PrintImportSummary();
    [[noreturn]] void Exit(int code, const char* why);

    // Guest printf used by DbgPrint and the C runtime imports.
    // Arguments come from an ArgSource (registers + stack for _snprintf, or a va_list pointer).
    struct ArgSource
    {
        PPCContext* ctx = nullptr;
        int nextReg = 0;      // index into r3..r10 for register arguments
        uint32_t stack = 0;   // guest address of the next 8-byte stack/va_list slot
        uint64_t Next();
    };
    std::string FormatGuest(const std::string& fmt, ArgSource& args, bool wide);
}

// Host thread entry with a large stack (recompiled code uses the host stack for guest call depth).
void RunOnBigStack(void (*fn)(void*), void* arg, size_t stackBytes);
