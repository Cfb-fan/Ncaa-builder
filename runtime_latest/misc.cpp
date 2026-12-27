// NCAA 14 recompiled runtime: the rest of the kernel -- runtime library (Rtl), I/O manager, DPCs and APCs, crypto,
// module loading, tracing and small device stubs.
// Personal project; not for redistribution.
#include "host.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <mutex>
#include <random>
#include <set>

using namespace host;

#define IMPL(name) LogImport(#name, ctx, true)

static constexpr uint32_t STATUS_SUCCESS = 0;
static constexpr uint32_t STATUS_UNSUCCESSFUL = 0xC0000001;
static constexpr uint32_t STATUS_INVALID_DEVICE_REQUEST = 0xC0000010;
static constexpr uint32_t STATUS_OBJECT_NAME_NOT_FOUND = 0xC0000034;
static constexpr uint32_t STATUS_DEVICE_NOT_CONNECTED = 0xC000009D;

// ---------------------------------------------------------------- tracing (ETX): accepted and ignored

HOST_IMPORT(EtxProducerRegister) { IMPL(EtxProducerRegister); if (ctx.r4.u32) Store32(ctx.r4.u32, NewHandle()); ctx.r3.u64 = 0; }
HOST_IMPORT(EtxProducerUnregister) { IMPL(EtxProducerUnregister); ctx.r3.u64 = 0; }
HOST_IMPORT(EtxProducerLog) { IMPL(EtxProducerLog); ctx.r3.u64 = 0; }

// ---------------------------------------------------------------- DPCs and APCs

// KDPC: u16 type; u8 inserted; u8 pad; LIST_ENTRY; u32 routine @12; u32 context @16; u32 arg1 @20; u32 arg2 @24
// KeInitializeDpc(dpc, routine, context)
HOST_IMPORT(KeInitializeDpc)
{
    IMPL(KeInitializeDpc);
    uint32_t dpc = ctx.r3.u32;
    memset(Ptr(dpc), 0, 28);
    Store16(dpc, 19);
    Store32(dpc + 12, ctx.r4.u32);
    Store32(dpc + 16, ctx.r5.u32);
}

static std::mutex g_dpcLock;
static std::set<uint32_t> g_queuedDpcs;

// KeInsertQueueDpc(dpc, arg1, arg2) -> FALSE if already queued. Runs routine(dpc, context, arg1, arg2).
HOST_IMPORT(KeInsertQueueDpc)
{
    IMPL(KeInsertQueueDpc);
    uint32_t dpc = ctx.r3.u32;
    {
        std::lock_guard lock(g_dpcLock);
        if (!g_queuedDpcs.insert(dpc).second) { ctx.r3.u64 = 0; return; }
    }
    Store32(dpc + 20, ctx.r4.u32);
    Store32(dpc + 24, ctx.r5.u32);
    QueueGuestCall(Load32(dpc + 12), dpc, Load32(dpc + 16), ctx.r4.u32, ctx.r5.u32, [dpc] {
        std::lock_guard lock(g_dpcLock);
        g_queuedDpcs.erase(dpc);
    });
    ctx.r3.u64 = 1;
}

// KAPC: u16 type; u8 mode; u8 inserted; u32 thread @4; LIST_ENTRY @8; u32 kernelRoutine @16; u32 rundownRoutine @20;
//       u32 normalRoutine @24; u32 normalContext @28; u32 arg1 @32; u32 arg2 @36
// KeInitializeApc(apc, thread, kernelRoutine, rundownRoutine, normalRoutine, mode, normalContext)
HOST_IMPORT(KeInitializeApc)
{
    IMPL(KeInitializeApc);
    uint32_t apc = ctx.r3.u32;
    memset(Ptr(apc), 0, 40);
    Store16(apc, 18);
    *Ptr(apc + 2) = uint8_t(ctx.r8.u32);
    Store32(apc + 4, ctx.r4.u32);
    Store32(apc + 16, ctx.r5.u32);
    Store32(apc + 20, ctx.r6.u32);
    Store32(apc + 24, ctx.r7.u32);
    Store32(apc + 28, ctx.r9.u32);
}

// The kernel routine gets pointers to the normal routine, its context and the two arguments and may change them;
// then the normal routine runs as normalRoutine(context, arg1, arg2). APCs run on the deferred-call thread rather
// than in the target thread's next alertable wait.
static void RunApc(uint32_t apc)
{
    auto runNormal = [apc] {
        *Ptr(apc + 3) = 0;
        if (uint32_t normal = Load32(apc + 24))
            QueueGuestCall(normal, Load32(apc + 28), Load32(apc + 32), Load32(apc + 36), 0);
    };
    if (uint32_t kernel = Load32(apc + 16)) QueueGuestCall(kernel, apc, apc + 24, apc + 28, apc + 32, runNormal);
    else runNormal();
}

// KeInsertQueueApc(apc, arg1, arg2, priorityIncrement)
HOST_IMPORT(KeInsertQueueApc)
{
    IMPL(KeInsertQueueApc);
    uint32_t apc = ctx.r3.u32;
    if (*Ptr(apc + 3)) { ctx.r3.u64 = 0; return; }
    *Ptr(apc + 3) = 1;
    Store32(apc + 32, ctx.r4.u32);
    Store32(apc + 36, ctx.r5.u32);
    RunApc(apc);
    ctx.r3.u64 = 1;
}

// NtQueueApcThread(thread, routine, context, arg1, arg2)
HOST_IMPORT(NtQueueApcThread)
{
    IMPL(NtQueueApcThread);
    QueueGuestCall(ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, 0);
    ctx.r3.u64 = STATUS_SUCCESS;
}

HOST_IMPORT(KiApcNormalRoutineNop) { IMPL(KiApcNormalRoutineNop); }

HOST_IMPORT(KeLockL2) { IMPL(KeLockL2); ctx.r3.u64 = 0; }
HOST_IMPORT(KeUnlockL2) { IMPL(KeUnlockL2); }

static std::mutex g_terminateLock;
static std::set<uint32_t> g_terminateNotifications;

// ExRegisterTitleTerminateNotification(registration, create)
HOST_IMPORT(ExRegisterTitleTerminateNotification)
{
    IMPL(ExRegisterTitleTerminateNotification);
    std::lock_guard lock(g_terminateLock);
    if (ctx.r4.u32) g_terminateNotifications.insert(ctx.r3.u32);
    else g_terminateNotifications.erase(ctx.r3.u32);
}

// ---------------------------------------------------------------- I/O manager (title-created devices)

// IoCreateDevice(driverObject, extensionSize, name, deviceType, characteristics, u32* deviceObject)
HOST_IMPORT(IoCreateDevice)
{
    IMPL(IoCreateDevice);
    uint32_t ext = ctx.r4.u32;
    uint32_t dev = HeapAlloc(0x50 + ext);
    Store16(dev, 3);           // IO_TYPE_DEVICE
    Store16(dev + 2, 0x50);
    Store32(dev + 8, ctx.r3.u32); // driver object
    Store32(dev + 0x18, ext ? dev + 0x50 : 0); // device extension
    Store32(dev + 0x1C, ctx.r6.u32);           // device type
    if (ctx.r8.u32) Store32(ctx.r8.u32, dev);
    ctx.r3.u64 = STATUS_SUCCESS;
}

HOST_IMPORT(IoDeleteDevice) { IMPL(IoDeleteDevice); }
HOST_IMPORT(IoCompleteRequest) { IMPL(IoCompleteRequest); }
HOST_IMPORT(IoInvalidDeviceRequest) { IMPL(IoInvalidDeviceRequest); ctx.r3.u64 = STATUS_INVALID_DEVICE_REQUEST; }
HOST_IMPORT(IoCheckShareAccess) { IMPL(IoCheckShareAccess); ctx.r3.u64 = STATUS_SUCCESS; }
HOST_IMPORT(IoSetShareAccess) { IMPL(IoSetShareAccess); }
HOST_IMPORT(IoRemoveShareAccess) { IMPL(IoRemoveShareAccess); }
HOST_IMPORT(IoDismountVolume) { IMPL(IoDismountVolume); ctx.r3.u64 = STATUS_SUCCESS; }
HOST_IMPORT(IoDismountVolumeByFileHandle) { IMPL(IoDismountVolumeByFileHandle); ctx.r3.u64 = STATUS_SUCCESS; }

// NtDeviceIoControlFile(handle, event, apc, apcContext, iosb, code, input, inputLength, output [9], outputLength [10])
HOST_IMPORT(NtDeviceIoControlFile)
{
    IMPL(NtDeviceIoControlFile);
    uint32_t iosb = ctx.r7.u32, code = ctx.r8.u32, out = StackArg(ctx, 9), outLen = StackArg(ctx, 10);
    uint32_t status = STATUS_SUCCESS, info = 0;
    switch (code)
    {
    case 0x70000: // IOCTL_DISK_GET_DRIVE_GEOMETRY: u64 cylinders; u32 mediaType; u32 tracks; u32 sectors; u32 bytesPerSector
        if (outLen >= 24) { memset(Ptr(out), 0, 24); Store64(out, 0x1000000); Store32(out + 8, 0x0B); Store32(out + 12, 1); Store32(out + 16, 1); Store32(out + 20, 2048); info = 24; }
        break;
    case 0x74004: // IOCTL_DISK_GET_PARTITION_INFO: u64 start; u64 length; ...
        if (outLen >= 16) { memset(Ptr(out), 0, outLen); Store64(out + 8, 0x200000000ull); info = outLen; }
        break;
    default:
        fprintf(stderr, "        unhandled device ioctl %08X\n", code);
        status = STATUS_INVALID_DEVICE_REQUEST;
    }
    if (iosb) { Store32(iosb, status); Store32(iosb + 4, info); }
    if (ctx.r4.u32) SignalHandle(ctx.r4.u32);
    ctx.r3.u64 = status;
}

// ---------------------------------------------------------------- memory

// NtQueryVirtualMemory(address, MEMORY_BASIC_INFORMATION*): base, allocBase, allocProtect, size, state, protect, type
HOST_IMPORT(NtQueryVirtualMemory)
{
    IMPL(NtQueryVirtualMemory);
    uint32_t a = ctx.r3.u32 & ~0xFFFu, info = ctx.r4.u32;
    Store32(info + 0, a);
    Store32(info + 4, a);
    Store32(info + 8, 4);       // PAGE_READWRITE
    Store32(info + 12, 0x1000);
    Store32(info + 16, 0x1000); // MEM_COMMIT
    Store32(info + 20, 4);
    Store32(info + 24, 0x20000); // MEM_PRIVATE
    ctx.r3.u64 = STATUS_SUCCESS;
}

// MmMapIoSpace(unknown, physicalAddress, size, flags): GPU registers are already mapped where the title expects them
HOST_IMPORT(MmMapIoSpace) { IMPL(MmMapIoSpace); ctx.r3.u64 = ctx.r4.u32; }

HOST_IMPORT(ObIsTitleObject) { IMPL(ObIsTitleObject); ctx.r3.u64 = 1; }
HOST_IMPORT(FscSetCacheElementCount) { IMPL(FscSetCacheElementCount); ctx.r3.u64 = STATUS_SUCCESS; }

// ---------------------------------------------------------------- devices that aren't attached

HOST_IMPORT(HidReadKeys) { IMPL(HidReadKeys); ctx.r3.u64 = STATUS_DEVICE_NOT_CONNECTED; }
HOST_IMPORT(XUsbcamGetState) { IMPL(XUsbcamGetState); ctx.r3.u64 = 0; /* not connected */ }
HOST_IMPORT(XUsbcamSetConfig) { IMPL(XUsbcamSetConfig); ctx.r3.u64 = 1167; /* ERROR_DEVICE_NOT_CONNECTED */ }

// In-title STFS packages (downloadable content) aren't supported
HOST_IMPORT(StfsCreateDevice) { IMPL(StfsCreateDevice); ctx.r3.u64 = STATUS_UNSUCCESSFUL; }
HOST_IMPORT(StfsControlDevice) { IMPL(StfsControlDevice); ctx.r3.u64 = STATUS_UNSUCCESSFUL; }

// ---------------------------------------------------------------- modules

// XexLoadImage(name, flags, minVersion, u32* handle): the game ships no extra modules we can load
HOST_IMPORT(XexLoadImage)
{
    IMPL(XexLoadImage);
    fprintf(stderr, "        load module \"%s\" -> not found\n", ReadCString(ctx.r3.u32).c_str());
    if (ctx.r6.u32) Store32(ctx.r6.u32, 0);
    ctx.r3.u64 = STATUS_OBJECT_NAME_NOT_FOUND;
}

HOST_IMPORT(XexLoadImageHeaders)
{
    IMPL(XexLoadImageHeaders);
    fprintf(stderr, "        load module headers \"%s\" -> not found\n", ReadAnsiString(ctx.r3.u32).c_str());
    ctx.r3.u64 = STATUS_OBJECT_NAME_NOT_FOUND;
}

HOST_IMPORT(XexUnloadImage) { IMPL(XexUnloadImage); ctx.r3.u64 = STATUS_SUCCESS; }

// ---------------------------------------------------------------- exceptions

// RtlRaiseException(EXCEPTION_RECORD*: code, flags, record, address, paramCount, params[])
HOST_IMPORT(RtlRaiseException)
{
    IMPL(RtlRaiseException);
    uint32_t rec = ctx.r3.u32;
    uint32_t code = Load32(rec);
    char why[160];
    snprintf(why, sizeof(why), "game raised exception %08X at %08X (lr %08X)", code, Load32(rec + 12), ctx.lr ? uint32_t(ctx.lr) : 0);
    if (code == 0x406D1388) return; // MSVC "set thread name": informational
    Exit(1, why);
}

HOST_IMPORT(RtlUnwind) { IMPL(RtlUnwind); }

// CONTEXT capture is only used for crash reports; leave the record zeroed
HOST_IMPORT(RtlCaptureContext) { IMPL(RtlCaptureContext); }

// ---------------------------------------------------------------- runtime library

// RtlCompareMemoryUlong(source, length, pattern) -> bytes that match
HOST_IMPORT(RtlCompareMemoryUlong)
{
    IMPL(RtlCompareMemoryUlong);
    uint32_t n = 0;
    for (; n + 4 <= ctx.r4.u32; n += 4)
        if (Load32(ctx.r3.u32 + n) != ctx.r5.u32) break;
    ctx.r3.u64 = n;
}

// RtlFillMemoryUlong(destination, length, pattern)
HOST_IMPORT(RtlFillMemoryUlong)
{
    IMPL(RtlFillMemoryUlong);
    for (uint32_t i = 0; i + 4 <= ctx.r4.u32; i += 4) Store32(ctx.r3.u32 + i, ctx.r5.u32);
}

// RtlCompareStringN(s1, len1, s2, len2, caseInsensitive); a length of 0xFFFF means "up to the terminator"
HOST_IMPORT(RtlCompareStringN)
{
    IMPL(RtlCompareStringN);
    auto len = [](uint32_t s, uint32_t l) { return l == 0xFFFF ? uint32_t(strlen((char*)Ptr(s))) : l; };
    uint32_t a = ctx.r3.u32, b = ctx.r5.u32;
    uint32_t la = len(a, ctx.r4.u32 & 0xFFFF), lb = len(b, ctx.r6.u32 & 0xFFFF);
    bool ci = ctx.r7.u32 & 0xFF;
    int r = 0;
    for (uint32_t i = 0; i < std::min(la, lb) && !r; i++)
    {
        int ca = *Ptr(a + i), cb = *Ptr(b + i);
        if (ci) { ca = toupper(ca); cb = toupper(cb); }
        r = ca - cb;
    }
    if (!r) r = int(la) - int(lb);
    ctx.r3.s64 = r;
}

// ANSI_STRING / UNICODE_STRING: u16 length (bytes); u16 maxLength; u32 buffer
// RtlCopyString(destination, source)
HOST_IMPORT(RtlCopyString)
{
    IMPL(RtlCopyString);
    uint32_t d = ctx.r3.u32, s = ctx.r4.u32;
    if (!s) { Store16(d, 0); return; }
    uint16_t n = std::min(Load16(s), Load16(d + 2));
    memcpy(Ptr(Load32(d + 4)), Ptr(Load32(s + 4)), n);
    Store16(d, n);
}

// RtlFreeAnsiString(string): the buffer came from our heap, which doesn't free
HOST_IMPORT(RtlFreeAnsiString)
{
    IMPL(RtlFreeAnsiString);
    if (ctx.r3.u32) { Store16(ctx.r3.u32, 0); Store16(ctx.r3.u32 + 2, 0); Store32(ctx.r3.u32 + 4, 0); }
}

static uint8_t ToAnsi(uint16_t c) { return c < 0x100 ? uint8_t(c) : '?'; }

// RtlUnicodeStringToAnsiString(destination, source, allocate)
HOST_IMPORT(RtlUnicodeStringToAnsiString)
{
    IMPL(RtlUnicodeStringToAnsiString);
    uint32_t d = ctx.r3.u32, s = ctx.r4.u32;
    uint32_t chars = Load16(s) / 2, src = Load32(s + 4);
    if (ctx.r5.u32 & 0xFF)
    {
        Store32(d + 4, HeapAlloc(chars + 1));
        Store16(d + 2, uint16_t(chars + 1));
    }
    uint32_t max = Load16(d + 2);
    if (max == 0) { ctx.r3.u64 = 0x80000005; return; } // STATUS_BUFFER_OVERFLOW
    uint32_t n = std::min(chars, max - 1), buf = Load32(d + 4);
    for (uint32_t i = 0; i < n; i++) *Ptr(buf + i) = ToAnsi(Load16(src + i * 2));
    *Ptr(buf + n) = 0;
    Store16(d, uint16_t(n));
    ctx.r3.u64 = n < chars ? 0x80000005 : STATUS_SUCCESS;
}

// RtlMultiByteToUnicodeN(dest, destBytes, u32* resultBytes, source, sourceBytes)
HOST_IMPORT(RtlMultiByteToUnicodeN)
{
    IMPL(RtlMultiByteToUnicodeN);
    uint32_t n = std::min(ctx.r4.u32 / 2, ctx.r7.u32);
    for (uint32_t i = 0; i < n; i++) Store16(ctx.r3.u32 + i * 2, *Ptr(ctx.r6.u32 + i));
    if (ctx.r5.u32) Store32(ctx.r5.u32, n * 2);
    ctx.r3.u64 = STATUS_SUCCESS;
}

// RtlUnicodeToMultiByteN(dest, destBytes, u32* resultBytes, source, sourceBytes)
HOST_IMPORT(RtlUnicodeToMultiByteN)
{
    IMPL(RtlUnicodeToMultiByteN);
    uint32_t n = std::min(ctx.r4.u32, ctx.r7.u32 / 2);
    for (uint32_t i = 0; i < n; i++) *Ptr(ctx.r3.u32 + i) = ToAnsi(Load16(ctx.r6.u32 + i * 2));
    if (ctx.r5.u32) Store32(ctx.r5.u32, n);
    ctx.r3.u64 = STATUS_SUCCESS;
}

static uint16_t CaseMap(uint16_t c, bool upper)
{
    if (upper)
    {
        if (c >= 'a' && c <= 'z') return c - 32;
        if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 32;
        if (c == 0xFF) return 0x178;
    }
    else
    {
        if (c >= 'A' && c <= 'Z') return c + 32;
        if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 32;
        if (c == 0x178) return 0xFF;
    }
    return c;
}

HOST_IMPORT(RtlUpcaseUnicodeChar) { IMPL(RtlUpcaseUnicodeChar); ctx.r3.u64 = CaseMap(ctx.r3.u16, true); }
HOST_IMPORT(RtlDowncaseUnicodeChar) { IMPL(RtlDowncaseUnicodeChar); ctx.r3.u64 = CaseMap(ctx.r3.u16, false); }

// RtlTimeFieldsToTime(TIME_FIELDS*: u16 year, month, day, hour, minute, second, ms, weekday; u64* time) -> BOOL
HOST_IMPORT(RtlTimeFieldsToTime)
{
    IMPL(RtlTimeFieldsToTime);
    uint32_t tf = ctx.r3.u32;
    int64_t y = Load16(tf), m = Load16(tf + 2), d = Load16(tf + 4);
    int64_t hh = Load16(tf + 6), mm = Load16(tf + 8), ss = Load16(tf + 10), ms = Load16(tf + 12);
    if (y < 1601 || m < 1 || m > 12 || d < 1 || d > 31 || hh > 23 || mm > 59 || ss > 59 || ms > 999) { ctx.r3.u64 = 0; return; }
    // days since 1601-01-01 (civil-from-days algorithm)
    int64_t yy = y - (m <= 2);
    int64_t era = yy / 400;
    int64_t yoe = yy - era * 400;
    int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    int64_t days1970 = era * 146097 + doe - 719468;
    int64_t days = days1970 + 134774; // 1601 -> 1970
    uint64_t t = uint64_t(((days * 24 + hh) * 60 + mm) * 60 + ss) * 10000000ull + uint64_t(ms) * 10000ull;
    Store64(ctx.r4.u32, t);
    ctx.r3.u64 = 1;
}

// sprintf(buffer, format, ...)
HOST_IMPORT(sprintf)
{
    IMPL(sprintf);
    ArgSource args{ &ctx, 2, ctx.r1.u32 + 0x50 };
    std::string s = FormatGuest(ReadCString(ctx.r4.u32), args, false);
    memcpy(Ptr(ctx.r3.u32), s.c_str(), s.size() + 1);
    ctx.r3.u64 = s.size();
}

// ---------------------------------------------------------------- crypto

static void Sha1Block(uint32_t h[5], const uint8_t* p)
{
    auto rol = [](uint32_t x, int n) { return (x << n) | (x >> (32 - n)); };
    uint32_t w[80];
    for (int i = 0; i < 16; i++) w[i] = uint32_t(p[i * 4]) << 24 | uint32_t(p[i * 4 + 1]) << 16 | uint32_t(p[i * 4 + 2]) << 8 | p[i * 4 + 3];
    for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++)
    {
        uint32_t f, k;
        if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
        else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
        else { f = b ^ c ^ d; k = 0xCA62C1D6; }
        uint32_t t = rol(a, 5) + f + e + k + w[i];
        e = d; d = c; c = rol(b, 30); b = a; a = t;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}

struct Sha1
{
    uint32_t h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
    uint8_t buf[64];
    uint64_t total = 0;
    void Update(const uint8_t* p, size_t n)
    {
        while (n)
        {
            size_t used = total % 64, take = std::min<size_t>(64 - used, n);
            memcpy(buf + used, p, take);
            total += take; p += take; n -= take;
            if (total % 64 == 0) Sha1Block(h, buf);
        }
    }
    void Final(uint8_t out[20])
    {
        uint64_t bits = total * 8;
        uint8_t pad = 0x80, zero = 0;
        Update(&pad, 1);
        while (total % 64 != 56) Update(&zero, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; i++) len[i] = uint8_t(bits >> (56 - i * 8));
        Update(len, 8);
        for (int i = 0; i < 5; i++) for (int j = 0; j < 4; j++) out[i * 4 + j] = uint8_t(h[i] >> (24 - j * 8));
    }
};

// XeCryptSha(in1, len1, in2, len2, in3, len3, out, outLength)
HOST_IMPORT(XeCryptSha)
{
    IMPL(XeCryptSha);
    Sha1 s;
    if (ctx.r3.u32) s.Update(Ptr(ctx.r3.u32), ctx.r4.u32);
    if (ctx.r5.u32) s.Update(Ptr(ctx.r5.u32), ctx.r6.u32);
    if (ctx.r7.u32) s.Update(Ptr(ctx.r7.u32), ctx.r8.u32);
    uint8_t digest[20];
    s.Final(digest);
    memcpy(Ptr(ctx.r9.u32), digest, std::min<uint32_t>(20, ctx.r10.u32));
}

// XeCryptRandom(buffer, length)
HOST_IMPORT(XeCryptRandom)
{
    IMPL(XeCryptRandom);
    static std::mt19937 rng{ std::random_device{}() };
    static std::mutex m;
    std::lock_guard lock(m);
    for (uint32_t i = 0; i < ctx.r4.u32; i++) *Ptr(ctx.r3.u32 + i) = uint8_t(rng());
    ctx.r3.u64 = STATUS_SUCCESS;
}

// Console-signed data (save signatures): there is no console key; signing yields an empty certificate + signature
// (0x228 bytes) and verification accepts anything this runtime signed.
HOST_IMPORT(XeKeysConsolePrivateKeySign)
{
    IMPL(XeKeysConsolePrivateKeySign);
    if (ctx.r4.u32) memset(Ptr(ctx.r4.u32), 0, 0x228);
    ctx.r3.u64 = 1;
}

HOST_IMPORT(XeKeysConsoleSignatureVerification) { IMPL(XeKeysConsoleSignatureVerification); if (ctx.r5.u32) Store32(ctx.r5.u32, 0); ctx.r3.u64 = 1; }

// ---------------------------------------------------------------- LZX decompression (xcompress LDI interface)
// Not implemented yet: report failure loudly so it's obvious if the game depends on it.

HOST_IMPORT(LDICreateDecompression)
{
    IMPL(LDICreateDecompression);
    fprintf(stderr, "        LDICreateDecompression: LZX decompression not implemented yet\n");
    ctx.r3.u64 = 1; // MDI_ERROR_NOT_ENOUGH_MEMORY
}
HOST_IMPORT(LDIDecompress) { IMPL(LDIDecompress); ctx.r3.u64 = 2; /* MDI_ERROR_BAD_PARAMETERS */ }
HOST_IMPORT(LDIDestroyDecompression) { IMPL(LDIDestroyDecompression); ctx.r3.u64 = 0; }
