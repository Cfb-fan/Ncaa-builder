// NCAA 14 recompiled runtime: real sockets for the online test (NCAA_ONLINE=1). Personal project; not for redistribution.
//
// Off by default; net.cpp then answers as an unplugged console. When on, every address outside 127.x.x.x is replaced by
// 127.0.0.1 (the stand-in server), so nothing can leave this PC, except through tunnel.cpp to the server of a join code. Each player has an own address in 127.x.x.x, made from
// the player name, so two copies on one PC can use the same port numbers and play against each other.
#ifdef _WIN32
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#endif
#include "host.h"
#include "netreal.h"
#include "tunnel.h"

#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

using namespace host;

std::atomic<uint32_t> netreal::Teams{ 0 }, netreal::TeamList{ 0 }, netreal::TeamsMod{ 0 }, netreal::TeamsAll{ 0 };

#ifndef _WIN32
bool netreal::On() { return false; }
uint32_t netreal::OwnAddress() { return 0x7F000001; }
std::string netreal::Http(const std::string&, const std::string&, const std::string&, size_t) { return {}; }
bool netreal::Call(Op, PPCContext&, uint32_t&) { return false; }
#else

bool netreal::On()
{
    static const bool on = [] {
        const char* e = getenv("NCAA_ONLINE");
        if (!e || !*e || *e == '0') return false;
        WSADATA d;
        return WSAStartup(MAKEWORD(2, 2), &d) == 0;
    }();
    return on;
}

uint32_t netreal::OwnAddress()
{
    static const uint32_t a = [] {
        const char* e = getenv("NCAA_PLAYER_NAME");
        const std::string n = tunnel::On() ? tunnel::Player() : e ? std::string(e).substr(0, 15) : "";
        if (n.empty() || n == "Player") return 0x7F010101u;
        uint32_t h = 2166136261u; // FNV-1a
        for (unsigned char c : n) h = (h ^ (uint32_t)tolower(c)) * 16777619u;
        return 0x7F020000u | ((h >> 8 & 0xFF) % 254 + 1) << 8 | ((h & 0xFF) % 254 + 1);
    }();
    return a;
}

// One request to the league server's file port (online/locker.py). Blocks, at most 2 seconds a step: not for game threads, except while loading.
std::string netreal::Http(const std::string& method, const std::string& path, const std::string& body, size_t most)
{
    if (!On()) return {};
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return {};
    DWORD ms = 2000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&ms, sizeof(ms));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&ms, sizeof(ms));
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_port = htons(tunnel::On() ? tunnel::LocalPort(33180) : 33180); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    std::string in;
    if (connect(s, (sockaddr*)&a, sizeof(a)) == 0)
    {
        const std::string out = method + " " + path + " HTTP/1.1\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
        size_t sent = 0; // in pieces: two seconds are enough for each, not for a whole roster
        for (int n; sent < out.size() && (n = send(s, out.data() + sent, int(std::min<size_t>(out.size() - sent, 16384)), 0)) > 0;) sent += size_t(n);
        if (sent == out.size())
        {
            char b[16384];
            for (int n; in.size() < most && (n = recv(s, b, sizeof(b), 0)) > 0;) in.append(b, size_t(n));
        }
    }
    closesocket(s);
    const size_t h = in.find("\r\n\r\n");
    return in.rfind("HTTP/1.1 200", 0) == 0 && h != std::string::npos ? in.substr(h + 4) : std::string();
}

static std::mutex g_lock;
static std::unordered_map<uint32_t, SOCKET> g_map;
static uint32_t g_next = 0x100;

static SOCKET Find(uint32_t s)
{
    std::lock_guard l(g_lock);
    auto it = g_map.find(s);
    return it == g_map.end() ? INVALID_SOCKET : it->second;
}

static uint32_t Add(SOCKET s)
{
    std::lock_guard l(g_lock);
    g_map[g_next] = s;
    return g_next++;
}

// Guest sockaddr_in: u16 family (big endian), then port and address in network order, as on the PC.
static sockaddr_in ReadAddr(uint32_t p, const char* what, uint32_t s)
{
    sockaddr_in a{};
    a.sin_family = AF_INET;
    memcpy(&a.sin_port, Ptr(p + 2), 2);
    if (what)
    {
        const uint8_t* b = Ptr(p + 4);
        static std::unordered_map<uint64_t, int> seen; // a match sends 60 packets a second: the first few are enough
        static std::mutex m;
        std::lock_guard l(m);
        if (seen[uint64_t(s) << 48 | uint64_t(ntohs(a.sin_port)) << 32 | Load32(p + 4)]++ < 3)
            fprintf(stderr, "[net] %X %s %u.%u.%u.%u:%u\n", s, what, b[0], b[1], b[2], b[3], ntohs(a.sin_port));
    }
    const uint32_t to = Load32(p + 4);
    a.sin_addr.s_addr = htonl(to >> 24 == 127 ? to : INADDR_LOOPBACK);
    return a;
}

static void WriteAddr(uint32_t p, uint32_t len, const sockaddr_in& a)
{
    if (!p) return;
    memset(Ptr(p), 0, 16);
    Store16(p, 2);
    memcpy(Ptr(p + 2), &a.sin_port, 2);
    memcpy(Ptr(p + 4), &a.sin_addr, 4);
    if (len) Store32(len, 16);
}

// recvfrom for the game. With a tunnel its packets come from the tunnel, with the real sender in front; others are dropped.
static int From(SOCKET s, uint32_t buffer, int size, sockaddr_in& a)
{
    int al = sizeof(a);
    if (!tunnel::On()) return recvfrom(s, (char*)Ptr(buffer), size, 0, (sockaddr*)&a, &al);
    for (;;)
    {
        char b[2048];
        const int n = recvfrom(s, b, sizeof(b), 0, (sockaddr*)&a, &al);
        if (n < 0) return n;
        if (n < tunnel::kHead || ntohl(a.sin_addr.s_addr) != INADDR_LOOPBACK || ntohs(a.sin_port) != tunnel::InPort()) continue;
        memcpy(&a.sin_addr, b, 4); memcpy(&a.sin_port, b + 4, 2);
        const int k = std::min(n - tunnel::kHead, size);
        memcpy(Ptr(buffer), b + tunnel::kHead, size_t(k));
        return k;
    }
}

// Guest fd_set: u32 count, u32 sockets[64]
static void ReadSet(uint32_t p, fd_set& f)
{
    FD_ZERO(&f);
    if (p) for (uint32_t i = 0, n = std::min<uint32_t>(Load32(p), 64); i < n; i++)
    {
        SOCKET s = Find(Load32(p + 4 + i * 4));
        if (s != INVALID_SOCKET) FD_SET(s, &f);
    }
}

static void WriteSet(uint32_t p, fd_set& f)
{
    if (!p) return;
    uint32_t n = std::min<uint32_t>(Load32(p), 64), k = 0;
    for (uint32_t i = 0; i < n; i++)
    {
        uint32_t g = Load32(p + 4 + i * 4);
        SOCKET s = Find(g);
        if (s != INVALID_SOCKET && FD_ISSET(s, &f)) Store32(p + 4 + k++ * 4, g);
    }
    Store32(p, k);
}

// Background reads (overlapped WSARecvFrom): the game's receive thread leaves one per socket and waits for its event.
// One thread waits for all of them; a byte to its own socket makes it look at the list again.
namespace
{
struct Read { uint32_t socket, buffer, size, from, fromLen, event; int result; uint32_t error; }; // error 997 while it waits
std::mutex g_readLock;
std::map<uint32_t, Read> g_reads; // by the address of the game's overlapped block
SOCKET g_wake = INVALID_SOCKET;
sockaddr_in g_wakeAddr{};

void Wake() { char c = 0; sendto(g_wake, &c, 1, 0, (sockaddr*)&g_wakeAddr, sizeof(g_wakeAddr)); }

bool TryRead(SOCKET s, Read& r) // true when it is over
{
    sockaddr_in a{};
    const int n = From(s, r.buffer, int(r.size), a);
    if (n < 0)
    {
        const int e = WSAGetLastError();
        if (e == WSAEWOULDBLOCK || e == WSAECONNRESET) return false;
        r.result = 0; r.error = uint32_t(e);
        return true;
    }
    if (r.from) WriteAddr(r.from, r.fromLen, a);
    r.result = n; r.error = 0;
    return true;
}

void ReadThread()
{
    for (;;)
    {
        fd_set f;
        FD_ZERO(&f);
        FD_SET(g_wake, &f);
        {
            std::lock_guard l(g_readLock);
            for (auto& [ov, r] : g_reads)
                if (r.error == WSA_IO_PENDING)
                    if (SOCKET s = Find(r.socket); s != INVALID_SOCKET && f.fd_count < FD_SETSIZE) FD_SET(s, &f);
        }
        if (select(0, &f, nullptr, nullptr, nullptr) < 0) { std::this_thread::yield(); continue; } // a socket was closed meanwhile
        if (FD_ISSET(g_wake, &f)) { char b[16]; recv(g_wake, b, sizeof(b), 0); }
        std::lock_guard l(g_readLock);
        for (auto& [ov, r] : g_reads)
        {
            if (r.error != WSA_IO_PENDING) continue;
            SOCKET s = Find(r.socket);
            if (s != INVALID_SOCKET && FD_ISSET(s, &f) && TryRead(s, r)) SignalHandle(r.event);
        }
    }
}

void StartReads()
{
    static std::once_flag once;
    std::call_once(once, [] {
        g_wake = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        g_wakeAddr.sin_family = AF_INET; g_wakeAddr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(g_wake, (sockaddr*)&g_wakeAddr, sizeof(g_wakeAddr));
        int al = sizeof(g_wakeAddr);
        getsockname(g_wake, (sockaddr*)&g_wakeAddr, &al);
        std::thread(ReadThread).detach();
    });
}
}

bool netreal::Call(Op op, PPCContext& ctx, uint32_t& error)
{
    if (!On()) return false;
    uint32_t g = ctx.r4.u32;
    SOCKET s = op == Op::Socket || op == Op::Select ? INVALID_SOCKET : Find(g);
    if (s == INVALID_SOCKET && op != Op::Socket && op != Op::Select) { error = WSAENOTSOCK; ctx.r3.s64 = -1; return true; }
    if (op == Op::WSARecvFrom) // (caller, socket, buffers*, count, bytes*, flags*, from*, fromLength*, overlapped*, completion)
    {
        StartReads();
        const uint32_t ov = Load32(ctx.r1.u32 + 84), list = ctx.r5.u32;
        Read n{ g, Load32(list + 4), Load32(list), ctx.r9.u32, ctx.r10.u32, ov ? Load32(ov + 16) : 0, 0, uint32_t(WSA_IO_PENDING) };
        if (n.event) ResetHandle(n.event);
        {
            std::lock_guard l(g_readLock);
            u_long on = 1;
            ioctlsocket(s, FIONBIO, &on);
            const bool now = TryRead(s, n);
            if (now && !n.error)
            {
                if (ctx.r7.u32) Store32(ctx.r7.u32, uint32_t(n.result));
                if (n.event) SignalHandle(n.event);
                ctx.r3.u64 = 0;
                return true;
            }
            if (!now && ov) g_reads[ov] = n;
            error = now ? n.error : ov ? uint32_t(WSA_IO_PENDING) : uint32_t(WSAEWOULDBLOCK);
        }
        if (error == WSA_IO_PENDING) Wake();
        ctx.r3.s64 = -1;
        return true;
    }
    if (op == Op::OverlappedResult) // (caller, socket, overlapped*, bytes*, wait, flags*)
    {
        std::lock_guard l(g_readLock);
        auto it = g_reads.find(ctx.r5.u32);
        error = it == g_reads.end() ? uint32_t(WSAEINVAL) : it->second.error == WSA_IO_PENDING ? uint32_t(WSA_IO_INCOMPLETE) : it->second.error;
        if (ctx.r6.u32) Store32(ctx.r6.u32, error ? 0 : uint32_t(it->second.result));
        if (error != WSA_IO_INCOMPLETE && it != g_reads.end()) g_reads.erase(it);
        ctx.r3.u64 = error ? 0 : 1;
        return true;
    }
    int64_t r = -1;
    sockaddr_in a{};
    int al = sizeof(a);
    switch (op)
    {
    case Op::Socket: // (caller, af, type, protocol); 254 is VDP, Xbox's encrypted UDP
    {
        int type = ctx.r5.s32;
        SOCKET n = socket(AF_INET, type, type == SOCK_STREAM ? IPPROTO_TCP : IPPROTO_UDP);
        fprintf(stderr, "[net] socket type %d protocol %u\n", type, ctx.r6.u32);
        if (n != INVALID_SOCKET)
        {
            if (type == SOCK_DGRAM) // a console does not hear that nobody listens at the other end
            {
                BOOL off = FALSE; DWORD got = 0;
                WSAIoctl(n, _WSAIOW(IOC_VENDOR, 12) /* SIO_UDP_CONNRESET */, &off, sizeof(off), nullptr, 0, &got, nullptr, nullptr);
            }
            r = Add(n);
        }
        break;
    }
    case Op::Close:
        {
            std::lock_guard l(g_readLock); // its waiting read ends here; the game may free the buffer
            for (auto it = g_reads.begin(); it != g_reads.end();) it = it->second.socket == g ? g_reads.erase(it) : std::next(it);
        }
        r = closesocket(s);
        fprintf(stderr, "[net] %X close\n", g);
        { std::lock_guard l(g_lock); g_map.erase(g); }
        break;
    case Op::Shutdown: r = shutdown(s, ctx.r5.s32); break;
    case Op::Setsockopt: // (caller, socket, level, name, value*, length)
        if (ctx.r5.u32 == SOL_SOCKET && ctx.r8.u32 == 4 && ctx.r6.u32 < 0x2000)
        {
            int v = int(Load32(ctx.r7.u32));
            setsockopt(s, SOL_SOCKET, ctx.r6.s32, (const char*)&v, 4);
        }
        else if (ctx.r5.u32 == SOL_SOCKET)
            fprintf(stderr, "[net] %X setsockopt %X ignored\n", g, ctx.r6.u32);
        r = 0;
        break;
    case Op::Getsockopt:
        if (ctx.r7.u32 && ctx.r8.u32 && Load32(ctx.r8.u32) >= 4)
        {
            int v = 0, l = 4;
            r = getsockopt(s, ctx.r5.s32, ctx.r6.s32, (char*)&v, &l);
            Store32(ctx.r7.u32, uint32_t(v));
        }
        else r = 0;
        break;
    case Op::Ioctl:
    {
        u_long v = ctx.r6.u32 ? Load32(ctx.r6.u32) : 0;
        r = ioctlsocket(s, long(ctx.r5.u32), &v);
        if (ctx.r6.u32) Store32(ctx.r6.u32, uint32_t(v));
        break;
    }
    case Op::Bind: a = ReadAddr(ctx.r5.u32, "bind", g); a.sin_addr.s_addr = htonl(OwnAddress()); r = bind(s, (sockaddr*)&a, al); break;
    case Op::Connect:
        a = ReadAddr(ctx.r5.u32, "connect", g);
        if (tunnel::On()) { a.sin_port = htons(tunnel::LocalPort(ntohs(a.sin_port))); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); }
        r = connect(s, (sockaddr*)&a, al); break;
    case Op::Accept:
    {
        SOCKET n = accept(s, (sockaddr*)&a, &al);
        if (n != INVALID_SOCKET) { r = Add(n); WriteAddr(ctx.r5.u32, ctx.r6.u32, a); }
        break;
    }
    case Op::Send:
        r = send(s, (const char*)Ptr(ctx.r5.u32), ctx.r6.s32, 0);
        fprintf(stderr, "[net] %X send %d of %d\n", g, int(r), ctx.r6.s32);
        break;
    case Op::Sendto:
        a = ReadAddr(ctx.r8.u32, "sendto", g);
        if (tunnel::On())
        {
            r = ctx.r6.s32;
            if (ntohl(a.sin_addr.s_addr) == INADDR_LOOPBACK) break; // the old quality-of-service probes: nobody answers those
            sockaddr_in own{};
            if (getsockname(s, (sockaddr*)&own, &al) || !own.sin_port)
            {
                own = {}; own.sin_family = AF_INET; own.sin_addr.s_addr = htonl(OwnAddress());
                bind(s, (sockaddr*)&own, sizeof(own)); al = sizeof(own); getsockname(s, (sockaddr*)&own, &al);
            }
            tunnel::Send(ntohs(own.sin_port), ntohl(a.sin_addr.s_addr), ntohs(a.sin_port), Ptr(ctx.r5.u32), ctx.r6.s32);
            break;
        }
        r = sendto(s, (const char*)Ptr(ctx.r5.u32), ctx.r6.s32, 0, (sockaddr*)&a, al);
        break;
    case Op::Recv:
        r = recv(s, (char*)Ptr(ctx.r5.u32), ctx.r6.s32, 0);
        if (r >= 0) fprintf(stderr, "[net] %X recv %d\n", g, int(r));
        break;
    case Op::Recvfrom:
        r = From(s, ctx.r5.u32, ctx.r6.s32, a);
        if (r >= 0) WriteAddr(ctx.r8.u32, ctx.r9.u32, a);
        break;
    case Op::Getsockname:
        r = getsockname(s, (sockaddr*)&a, &al);
        if (!r) WriteAddr(ctx.r5.u32, ctx.r6.u32, a);
        break;
    case Op::Getpeername:
        r = getpeername(s, (sockaddr*)&a, &al);
        if (!r) WriteAddr(ctx.r5.u32, ctx.r6.u32, a);
        break;
    case Op::Select: // (caller, count, read*, write*, except*, timeval*)
    {
        fd_set rd, wr, ex;
        ReadSet(ctx.r5.u32, rd); ReadSet(ctx.r6.u32, wr); ReadSet(ctx.r7.u32, ex);
        timeval tv{ 0, 0 };
        if (ctx.r8.u32) { tv.tv_sec = long(Load32(ctx.r8.u32)); tv.tv_usec = long(Load32(ctx.r8.u32 + 4)); }
        if (!rd.fd_count && !wr.fd_count && !ex.fd_count) r = 0;
        else r = select(0, &rd, &wr, &ex, ctx.r8.u32 ? &tv : nullptr);
        if (r >= 0) { WriteSet(ctx.r5.u32, rd); WriteSet(ctx.r6.u32, wr); WriteSet(ctx.r7.u32, ex); }
        break;
    }
    }
    if (r < 0)
    {
        error = uint32_t(WSAGetLastError());
        if (error != WSAEWOULDBLOCK) fprintf(stderr, "[net] %X op %d error %u\n", g, int(op), error);
    }
    ctx.r3.s64 = r;
    return true;
}
#endif

// EA's connection state machine (DirtySock NetConn), logged when it changes: state, status code, secure (XLSP) flag
extern "C" PPC_FUNC(__imp__sub_82C4F280);
PPC_FUNC(sub_82C4F280)
{
    const uint32_t p = ctx.r3.u32;
    __imp__sub_82C4F280(ctx, base);
    if (!netreal::On()) return;
    static uint32_t state = ~0u, status = ~0u;
    const uint32_t s = Load32(p + 400), t = Load32(p + 408);
    if (s == state && t == status) return;
    state = s; status = t;
    fprintf(stderr, "[netconn] state %u status %08X '%c%c%c%c' secure %u\n", s, t, t >> 24, t >> 16 & 255, t >> 8 & 255, t & 255, *Ptr(p + 474));
}

// Online Dynasty's tasks (uploads, downloads, advancing) end in one of these two: r4 = name, r5 = title, r6 = error code
extern "C" PPC_FUNC(__imp__sub_82568B48);
PPC_FUNC(sub_82568B48)
{
    if (netreal::On())
        fprintf(stderr, "[dynasty] FAILED %s (%s) code %016llX from %08X\n", ctx.r4.u32 ? (const char*)Ptr(ctx.r4.u32) : "", ctx.r5.u32 ? (const char*)Ptr(ctx.r5.u32) : "",
            (unsigned long long)ctx.r6.u64, (uint32_t)ctx.lr);
    __imp__sub_82568B48(ctx, base);
}
extern "C" PPC_FUNC(__imp__sub_82568A58);
PPC_FUNC(sub_82568A58)
{
    if (netreal::On()) fprintf(stderr, "[dynasty] done %s from %08X\n", ctx.r4.u32 ? (const char*)Ptr(ctx.r4.u32) : "", (uint32_t)ctx.lr);
    __imp__sub_82568A58(ctx, base);
}
// every message box of Online Dynasty: r4 = 25, r5 = kind, r6 = code, r7 = title; with the callers, to find out why
extern "C" PPC_FUNC(__imp__sub_825B4F00);
PPC_FUNC(sub_825B4F00)
{
    if (netreal::On() && ctx.r4.u32 == 25)
    {
        fprintf(stderr, "[dynasty] box kind %d code %s title %s from %08X", ctx.r5.s32, ctx.r6.u32 ? (const char*)Ptr(ctx.r6.u32) : "-", ctx.r7.u32 ? (const char*)Ptr(ctx.r7.u32) : "-", (uint32_t)ctx.lr);
        uint32_t sp = ctx.r1.u32;
        for (int i = 0; i < 9 && sp > 0x10000; i++)
        {
            const uint32_t up = Load32(sp);
            if (up <= sp || up - sp > 0x10000) break;
            fprintf(stderr, " < %08X", Load32(up - 8));
            sp = up;
        }
        fprintf(stderr, "\n");
    }
    __imp__sub_825B4F00(ctx, base);
}

// The dynasty "stories" lived on easports.com. Uploading and searching them can only fail, and each failure opens a
// "lost your connection" box. r4 = worked: say yes, so the dynasty goes on without stories.
extern "C" PPC_FUNC(__imp__sub_8269F548);
PPC_FUNC(sub_8269F548) { if (netreal::On()) ctx.r4.u64 = 1; __imp__sub_8269F548(ctx, base); }
extern "C" PPC_FUNC(__imp__sub_8269F608);
PPC_FUNC(sub_8269F608) { if (netreal::On()) ctx.r4.u64 = 1; __imp__sub_8269F608(ctx, base); }
