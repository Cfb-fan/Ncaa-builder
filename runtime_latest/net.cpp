// NCAA 14 recompiled runtime: Xbox networking (XNet / Winsock) as an offline console.
// Personal project; not for redistribution.
//
// The network stack starts and works, but there is no network behind it: sockets can be created, bound and
// configured; sends are accepted and dropped; receives and connects report that nothing is there; DNS and QoS
// lookups complete with "not found". Xbox Live reports "not signed in". The game's own network library
// (EA DirtySock) needs startup to succeed before the game registers its memory allocators.
#include "host.h"
#include "netreal.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <random>
#include <unordered_set>

using namespace host;

#define IMPL(name) LogImport(#name, ctx, true)
#define REAL(op) if (netreal::Call(netreal::Op::op, ctx, t_wsaError)) return

static constexpr int32_t SOCKET_ERROR = -1;
static constexpr uint32_t WSAEWOULDBLOCK = 10035;
static constexpr uint32_t WSAENOTSOCK = 10038;
static constexpr uint32_t WSAENETDOWN = 10050;
static constexpr uint32_t WSAENETUNREACH = 10051;
static constexpr uint32_t WSAENOTCONN = 10057;
static constexpr uint32_t WSAHOST_NOT_FOUND = 11001;

static thread_local uint32_t t_wsaError = 0;
static std::mutex g_sockLock;
static std::unordered_set<uint32_t> g_sockets;
static std::atomic<uint32_t> g_nextSocket{ 0x100 };

static bool IsSocket(uint32_t s)
{
    std::lock_guard lock(g_sockLock);
    return g_sockets.count(s) != 0;
}

static void Fail(PPCContext& ctx, uint32_t error)
{
    t_wsaError = error;
    ctx.r3.s64 = SOCKET_ERROR;
}

static uint32_t RandomU32()
{
    static std::mt19937 rng{ std::random_device{}() };
    static std::mutex m;
    std::lock_guard lock(m);
    return rng();
}

// ---------------------------------------------------------------- Winsock setup

// NetDll_WSAStartup(caller, versionRequested, WSADATA*): wVersion, wHighVersion, szDescription[257],
// szSystemStatus[129], iMaxSockets, iMaxUdpDg, lpVendorInfo
HOST_IMPORT(NetDll_WSAStartup)
{
    IMPL(NetDll_WSAStartup);
    uint32_t data = ctx.r5.u32;
    if (data)
    {
        memset(Ptr(data), 0, 400);
        uint16_t version = ctx.r4.u16 ? uint16_t(ctx.r4.u32) : 0x0202;
        Store16(data + 0, version);
        Store16(data + 2, 0x0202);
        strcpy((char*)Ptr(data + 4), "Xbox 360 sockets (offline)");
        strcpy((char*)Ptr(data + 4 + 257), "Running");
        Store16(data + 4 + 257 + 129 + 1, 64);    // iMaxSockets (after 1 byte of padding)
        Store16(data + 4 + 257 + 129 + 3, 1264);  // iMaxUdpDg
    }
    ctx.r3.u64 = 0;
}

HOST_IMPORT(NetDll_WSACleanup) { IMPL(NetDll_WSACleanup); ctx.r3.u64 = 0; }
HOST_IMPORT(NetDll_WSAGetLastError) { IMPL(NetDll_WSAGetLastError); ctx.r3.u64 = t_wsaError; }

// ---------------------------------------------------------------- Winsock events

HOST_IMPORT(NetDll_WSACreateEvent) { IMPL(NetDll_WSACreateEvent); ctx.r3.u64 = CreateEventHandle(true, false); }
HOST_IMPORT(NetDll_WSACloseEvent) { IMPL(NetDll_WSACloseEvent); CloseKernelHandle(ctx.r3.u32); ctx.r3.u64 = 1; }
HOST_IMPORT(NetDll_WSASetEvent) { IMPL(NetDll_WSASetEvent); SignalHandle(ctx.r3.u32); ctx.r3.u64 = 1; }
HOST_IMPORT(NetDll_WSAResetEvent) { IMPL(NetDll_WSAResetEvent); ResetHandle(ctx.r3.u32); ctx.r3.u64 = 1; }

// NetDll_WSAWaitForMultipleEvents(count, handles*, waitAll, timeoutMs, alertable)
HOST_IMPORT(NetDll_WSAWaitForMultipleEvents)
{
    IMPL(NetDll_WSAWaitForMultipleEvents);
    uint32_t count = std::min<uint32_t>(ctx.r3.u32, 64);
    uint32_t handles[64];
    for (uint32_t i = 0; i < count; i++) handles[i] = Load32(ctx.r4.u32 + i * 4);
    int64_t timeout = ctx.r6.u32 == 0xFFFFFFFF ? -1 : int64_t(ctx.r6.u32);
    int r = WaitHandles(handles, count, ctx.r5.u32 != 0, timeout);
    ctx.r3.u64 = r < 0 ? 0x102 /* WSA_WAIT_TIMEOUT */ : uint32_t(r);
}

// ---------------------------------------------------------------- sockets (no network behind them)

// NetDll_socket(caller, af, type, protocol)
HOST_IMPORT(NetDll_socket)
{
    IMPL(NetDll_socket); REAL(Socket);
    uint32_t s = g_nextSocket++;
    std::lock_guard lock(g_sockLock);
    g_sockets.insert(s);
    ctx.r3.u64 = s;
}

HOST_IMPORT(NetDll_closesocket)
{
    IMPL(NetDll_closesocket); REAL(Close);
    std::lock_guard lock(g_sockLock);
    if (!g_sockets.erase(ctx.r4.u32)) { t_wsaError = WSAENOTSOCK; ctx.r3.s64 = SOCKET_ERROR; return; }
    ctx.r3.u64 = 0;
}

#define SOCKET_OK(name, op) HOST_IMPORT(name) { IMPL(name); REAL(op); if (!IsSocket(ctx.r4.u32)) { Fail(ctx, WSAENOTSOCK); return; } ctx.r3.u64 = 0; }
SOCKET_OK(NetDll_shutdown, Shutdown)
SOCKET_OK(NetDll_setsockopt, Setsockopt)
SOCKET_OK(NetDll_ioctlsocket, Ioctl)
SOCKET_OK(NetDll_bind, Bind)

// NetDll_getsockopt(caller, socket, level, optname, optval*, optlen*)
HOST_IMPORT(NetDll_getsockopt)
{
    IMPL(NetDll_getsockopt); REAL(Getsockopt);
    if (!IsSocket(ctx.r4.u32)) { Fail(ctx, WSAENOTSOCK); return; }
    uint32_t val = ctx.r7.u32, len = ctx.r8.u32;
    if (val && len) { uint32_t n = Load32(len); if (n >= 4) Store32(val, 0); }
    ctx.r3.u64 = 0;
}

// NetDll_connect(caller, socket, sockaddr*, namelen): nothing to connect to
HOST_IMPORT(NetDll_connect)
{
    IMPL(NetDll_connect); REAL(Connect);
    Fail(ctx, IsSocket(ctx.r4.u32) ? WSAENETUNREACH : WSAENOTSOCK);
}

HOST_IMPORT(NetDll_accept) { IMPL(NetDll_accept); REAL(Accept); Fail(ctx, IsSocket(ctx.r4.u32) ? WSAEWOULDBLOCK : WSAENOTSOCK); }

// NetDll_send(caller, socket, buf, len, flags) / sendto(..., to, tolen): accepted and dropped
HOST_IMPORT(NetDll_send) { IMPL(NetDll_send); REAL(Send); if (!IsSocket(ctx.r4.u32)) { Fail(ctx, WSAENOTSOCK); return; } ctx.r3.u64 = ctx.r6.u32; }
HOST_IMPORT(NetDll_sendto) { IMPL(NetDll_sendto); REAL(Sendto); if (!IsSocket(ctx.r4.u32)) { Fail(ctx, WSAENOTSOCK); return; } ctx.r3.u64 = ctx.r6.u32; }

// receives: nothing ever arrives
HOST_IMPORT(NetDll_recv) { IMPL(NetDll_recv); REAL(Recv); Fail(ctx, IsSocket(ctx.r4.u32) ? WSAEWOULDBLOCK : WSAENOTSOCK); }
HOST_IMPORT(NetDll_recvfrom) { IMPL(NetDll_recvfrom); REAL(Recvfrom); Fail(ctx, IsSocket(ctx.r4.u32) ? WSAEWOULDBLOCK : WSAENOTSOCK); }

// NetDll_WSARecv(socket, buffers, count, bytesReceived*, flags*, overlapped, completion) / WSARecvFrom(...)
HOST_IMPORT(NetDll_WSARecv) { IMPL(NetDll_WSARecv); Fail(ctx, WSAEWOULDBLOCK); }
HOST_IMPORT(NetDll_WSARecvFrom) { IMPL(NetDll_WSARecvFrom); REAL(WSARecvFrom); Fail(ctx, WSAEWOULDBLOCK); }

// NetDll_WSAGetOverlappedResult(caller, socket, overlapped, bytes*, wait, flags*): nothing completes offline
HOST_IMPORT(NetDll_WSAGetOverlappedResult)
{
    IMPL(NetDll_WSAGetOverlappedResult); REAL(OverlappedResult);
    if (ctx.r6.u32) Store32(ctx.r6.u32, 0);
    t_wsaError = 996; // WSA_IO_INCOMPLETE
    ctx.r3.u64 = 0;
}

// NetDll_select(caller, nfds, readfds*, writefds*, exceptfds*, timeval*): fd_set = { u32 count; u32 sockets[64] }.
// Nothing is ever readable; every socket is writable (sends are accepted).
HOST_IMPORT(NetDll_select)
{
    IMPL(NetDll_select); REAL(Select);
    uint32_t readfds = ctx.r5.u32, writefds = ctx.r6.u32, exceptfds = ctx.r7.u32;
    if (readfds) Store32(readfds, 0);
    if (exceptfds) Store32(exceptfds, 0);
    uint32_t ready = writefds ? Load32(writefds) : 0;
    ctx.r3.u64 = ready;
}

// NetDll_getsockname(caller, socket, sockaddr*, namelen*): an unbound IPv4 address
HOST_IMPORT(NetDll_getsockname)
{
    IMPL(NetDll_getsockname); REAL(Getsockname);
    if (!IsSocket(ctx.r4.u32)) { Fail(ctx, WSAENOTSOCK); return; }
    uint32_t addr = ctx.r5.u32, len = ctx.r6.u32;
    if (addr && len && Load32(len) >= 16) { memset(Ptr(addr), 0, 16); Store16(addr, 2); Store32(len, 16); }
    ctx.r3.u64 = 0;
}

HOST_IMPORT(NetDll_getpeername) { IMPL(NetDll_getpeername); REAL(Getpeername); Fail(ctx, IsSocket(ctx.r4.u32) ? WSAENOTCONN : WSAENOTSOCK); }

// ---------------------------------------------------------------- XNet

HOST_IMPORT(NetDll_XNetStartup) { IMPL(NetDll_XNetStartup); ctx.r3.u64 = 0; }
HOST_IMPORT(NetDll_XNetCleanup) { IMPL(NetDll_XNetCleanup); ctx.r3.u64 = 0; }

// NetDll_XNetRandom(caller, buffer, length)
HOST_IMPORT(NetDll_XNetRandom)
{
    IMPL(NetDll_XNetRandom);
    for (uint32_t i = 0; i < ctx.r5.u32; i++) *Ptr(ctx.r4.u32 + i) = uint8_t(RandomU32());
    ctx.r3.u64 = 0;
}

// NetDll_XNetCreateKey(caller, XNKID* (8 bytes), XNKEY* (16 bytes))
HOST_IMPORT(NetDll_XNetCreateKey)
{
    IMPL(NetDll_XNetCreateKey);
    for (int i = 0; i < 8; i++) *Ptr(ctx.r4.u32 + i) = uint8_t(RandomU32());
    *Ptr(ctx.r4.u32) = (*Ptr(ctx.r4.u32) & 0x0F) | 0xE0; // system-link session key id
    for (int i = 0; i < 16; i++) *Ptr(ctx.r5.u32 + i) = uint8_t(RandomU32());
    ctx.r3.u64 = 0;
}

HOST_IMPORT(NetDll_XNetRegisterKey) { IMPL(NetDll_XNetRegisterKey); ctx.r3.u64 = 0; }
HOST_IMPORT(NetDll_XNetUnregisterKey) { IMPL(NetDll_XNetUnregisterKey); ctx.r3.u64 = 0; }

// XNADDR: ina (4), inaOnline (4), wPortOnline (2), abEnet[6], abOnline[20]
// NetDll_XNetGetTitleXnAddr(caller, XNADDR*): a local address with no Live connection
HOST_IMPORT(NetDll_XNetGetTitleXnAddr)
{
    IMPL(NetDll_XNetGetTitleXnAddr);
    uint32_t a = ctx.r4.u32;
    memset(Ptr(a), 0, 36);
    Store32(a, 0x7F000001);                          // 127.0.0.1
    static const uint8_t mac[6] = { 0x00, 0x22, 0x48, 0x4E, 0x43, 0x41 };
    memcpy(Ptr(a + 10), mac, 6);
    // No network (as with the cable unplugged): XNET_GET_XNADDR_NONE. Reporting an Ethernet address made EA's online
    // layer keep trying to connect, and the main menu's loading screen waited on it forever.
    // NCAA_NETWORK=1 restores the old answer (XNET_GET_XNADDR_STATIC | XNET_GET_XNADDR_ETHERNET).
    static const bool network = getenv("NCAA_NETWORK") != nullptr || netreal::On();
    if (netreal::On()) { Store32(a, netreal::OwnAddress()); Store32(a + 4, netreal::OwnAddress()); Store16(a + 8, 3074); *Ptr(a + 14) = uint8_t(netreal::OwnAddress() >> 8); *Ptr(a + 15) = uint8_t(netreal::OwnAddress()); ctx.r3.u64 = 0x02 | 0x04 | 0x20 | 0x40 | 0x80; return; } // ethernet, static, gateway, DNS, online; the game waits for gateway or DNS
    ctx.r3.u64 = network ? (0x04 | 0x02) : 0x01;
}

// NetDll_XNetGetEthernetLinkStatus(caller): cable connected, 100 Mbps, full duplex
HOST_IMPORT(NetDll_XNetGetEthernetLinkStatus) { IMPL(NetDll_XNetGetEthernetLinkStatus); ctx.r3.u64 = getenv("NCAA_NETWORK") || netreal::On() ? (0x01 | 0x02 | 0x08) : 0; }

// NetDll_XNetXnAddrToInAddr(caller, XNADDR*, XNKID*, IN_ADDR*)
HOST_IMPORT(NetDll_XNetXnAddrToInAddr)
{
    IMPL(NetDll_XNetXnAddrToInAddr);
    if (ctx.r6.u32) Store32(ctx.r6.u32, Load32(ctx.r4.u32));
    ctx.r3.u64 = 0;
}

// NetDll_XNetServerToInAddr(caller, IN_ADDR ina, serviceId, IN_ADDR*)
HOST_IMPORT(NetDll_XNetServerToInAddr)
{
    IMPL(NetDll_XNetServerToInAddr);
    if (netreal::On()) fprintf(stderr, "[net] XNetServerToInAddr %08X service %08X\n", ctx.r4.u32, ctx.r5.u32);
    if (ctx.r6.u32) Store32(ctx.r6.u32, ctx.r4.u32);
    ctx.r3.u64 = 0;
}

HOST_IMPORT(NetDll_XNetUnregisterInAddr) { IMPL(NetDll_XNetUnregisterInAddr); ctx.r3.u64 = 0; }
HOST_IMPORT(NetDll_XNetConnect) { IMPL(NetDll_XNetConnect); ctx.r3.u64 = 0; }
HOST_IMPORT(NetDll_XNetGetConnectStatus) { IMPL(NetDll_XNetGetConnectStatus); ctx.r3.u64 = netreal::On() ? 2 : 3; /* CONNECTED : LOST */ }

// NetDll_XNetDnsLookup(caller, hostname, event, XNDNS**): XNDNS = { s32 iStatus; u32 cina; IN_ADDR aina[8] }
HOST_IMPORT(NetDll_XNetDnsLookup)
{
    IMPL(NetDll_XNetDnsLookup);
    const bool on = netreal::On();
    fprintf(stderr, "        DNS lookup \"%s\" -> %s\n", ReadCString(ctx.r4.u32).c_str(), on ? "127.0.0.1" : "not found (offline)");
    uint32_t dns = HeapAlloc(40);
    memset(Ptr(dns), 0, 40);
    if (on) { Store32(dns + 4, 1); Store32(dns + 8, 0x7F000001); }
    else Store32(dns, WSAHOST_NOT_FOUND);
    if (ctx.r6.u32) Store32(ctx.r6.u32, dns);
    if (ctx.r5.u32) SignalHandle(ctx.r5.u32);
    ctx.r3.u64 = 0;
}

HOST_IMPORT(NetDll_XNetDnsRelease) { IMPL(NetDll_XNetDnsRelease); ctx.r3.u64 = 0; }

// QoS: XNQOS = { u32 cxnqos; u32 cxnqosPending; XNQOSINFO axnqosinfo[] }. Nothing to probe offline.
HOST_IMPORT(NetDll_XNetQosListen) { IMPL(NetDll_XNetQosListen); ctx.r3.u64 = 0; }
HOST_IMPORT(NetDll_XNetQosLookup) { IMPL(NetDll_XNetQosLookup); ctx.r3.u64 = WSAENETDOWN; }

// NetDll_XNetQosServiceLookup(caller, flags, event, XNQOS**)
HOST_IMPORT(NetDll_XNetQosServiceLookup)
{
    IMPL(NetDll_XNetQosServiceLookup);
    uint32_t q = HeapAlloc(64);
    memset(Ptr(q), 0, 64);
    if (ctx.r6.u32) Store32(ctx.r6.u32, q);
    if (ctx.r5.u32) SignalHandle(ctx.r5.u32);
    ctx.r3.u64 = 0;
}

HOST_IMPORT(NetDll_XNetQosRelease) { IMPL(NetDll_XNetQosRelease); ctx.r3.u64 = 0; }

// ---------------------------------------------------------------- Xbox Live logon (never signed in)

HOST_IMPORT(NetDll_XnpLogonGetStatus)
{
    IMPL(NetDll_XnpLogonGetStatus);
    if (ctx.r4.u32) Store32(ctx.r4.u32, 0);
    ctx.r3.u64 = 0;
}

// XNetLogonGetMachineID(u64* id) / XNetLogonGetTitleID(...): no Live machine account
HOST_IMPORT(XNetLogonGetMachineID)
{
    IMPL(XNetLogonGetMachineID);
    if (ctx.r3.u32) Store64(ctx.r3.u32, 0xFA00000000000001ull);
    ctx.r3.u64 = 0;
}

HOST_IMPORT(XNetLogonGetTitleID) { IMPL(XNetLogonGetTitleID); ctx.r3.u64 = 0; }

// SocketTranslate(socket, sockaddr* out, sockaddr* in): the game's socket layer sends every address its Live service list
// covers to that service. With the stand-in server that is all of them, so the other player's address is let through here.
extern "C" PPC_FUNC(__imp__sub_82C65378);
PPC_FUNC(sub_82C65378)
{
    const uint32_t to = ctx.r5.u32 ? Load32(ctx.r5.u32 + 4) : 0;
    if (netreal::On() && to >> 24 == 127 && to != 0x7F000001) { ctx.r3.u64 = ctx.r5.u32; return; }
    __imp__sub_82C65378(ctx, base);
}
