// NCAA 14 recompiled runtime: the connection to a league server on another PC. Personal project; not for redistribution.
//
// Everything goes to one port of the server. TCP: for each server port the game uses there is a listener on 127.0.0.1; a
// connection to it is carried over a line of its own. UDP: match packets go to the server, which passes them on to the
// other player, so only the server's owner has to open a port. online/gateway.py describes the format. Both sides prove
// they know the player's key, and every block and packet carries a MAC with a running number. It is not encrypted.
#ifdef _WIN32
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <bcrypt.h>
#endif
#include "host.h"
#include "netreal.h"
#include "render.h"
#include "tunnel.h"

#include <algorithm>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#ifndef _WIN32
bool tunnel::On() { return false; }
const std::string& tunnel::Player() { static const std::string n; return n; }
uint16_t tunnel::LocalPort(uint16_t) { return 0; }
void tunnel::Send(uint16_t, uint32_t, uint16_t, const void*, int) {}
uint16_t tunnel::InPort() { return 0; }
#else

namespace
{
using Bytes = std::string;
struct Code { std::string host, port, player; Bytes key; };

const Code& Get() // NCAA14/address:port/name/32 hex digits
{
    static const Code code = [] {
        Code c;
        std::ifstream f(host::DataRoot() + "/online.txt");
        std::string s;
        if (!f || !(f >> s)) return c;
        const size_t a = s.find('/'), b = s.find('/', a + 1), d = b == std::string::npos ? b : s.find('/', b + 1);
        const size_t p = d == std::string::npos ? d : s.rfind(':', b);
        const std::string hex = d == std::string::npos ? "" : s.substr(d + 1);
        const std::string name = d == std::string::npos ? "" : s.substr(b + 1, d - b - 1);
        if (s.rfind("NCAA14/", 0) || p == std::string::npos || p <= a || hex.size() != 32 || hex.find_first_not_of("0123456789abcdef") != std::string::npos || name.empty() || name.size() > 15)
        {
            fprintf(stderr, "[tunnel] online.txt does not hold a join code\n");
            return c;
        }
        for (size_t i = 0; i < 32; i += 2) c.key += char(std::stoi(hex.substr(i, 2), nullptr, 16));
        c.host = s.substr(a + 1, p - a - 1); c.port = s.substr(p + 1, b - p - 1); c.player = name;
        fprintf(stderr, "[tunnel] %s plays on the server at %s:%s\n", name.c_str(), c.host.c_str(), c.port.c_str());
        return c;
    }();
    return code;
}

Bytes Mac(const Bytes& key, const Bytes& data) // HMAC-SHA256
{
    static const BCRYPT_ALG_HANDLE alg = [] { BCRYPT_ALG_HANDLE h = nullptr; BCryptOpenAlgorithmProvider(&h, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG); return h; }();
    UCHAR out[32];
    BCRYPT_HASH_HANDLE h = nullptr;
    const bool ok = BCryptCreateHash(alg, &h, nullptr, 0, (PUCHAR)key.data(), ULONG(key.size()), 0) == 0 &&
        BCryptHashData(h, (PUCHAR)data.data(), ULONG(data.size()), 0) == 0 && BCryptFinishHash(h, out, 32, 0) == 0;
    if (h) BCryptDestroyHash(h);
    if (!ok) { fprintf(stderr, "[tunnel] Windows could not compute a MAC\n"); abort(); }
    return Bytes((char*)out, 32);
}
Bytes Random(size_t n)
{
    Bytes b(n, '\0');
    if (BCryptGenRandom(nullptr, (PUCHAR)b.data(), ULONG(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG)) { fprintf(stderr, "[tunnel] no random numbers\n"); abort(); }
    return b;
}
bool Same(const Bytes& a, const Bytes& b)
{
    if (a.size() != b.size()) return false;
    unsigned char d = 0;
    for (size_t i = 0; i < a.size(); i++) d |= (unsigned char)(a[i] ^ b[i]);
    return !d;
}
template <int N> Bytes Num(uint64_t v) { Bytes b; for (int i = N - 1; i >= 0; i--) b += char(v >> i * 8); return b; }
uint64_t Val(const Bytes& b, size_t at, int n) { uint64_t v = 0; for (int i = 0; i < n; i++) v = v << 8 | (unsigned char)b[at + i]; return v; }

bool SendAll(SOCKET s, const Bytes& b)
{
    for (size_t k = 0; k < b.size();) { const int n = send(s, b.data() + k, int(b.size() - k), 0); if (n <= 0) return false; k += size_t(n); }
    return true;
}
bool Exactly(SOCKET s, Bytes& b, size_t n)
{
    b.assign(n, '\0');
    for (size_t k = 0; k < n;) { const int r = recv(s, b.data() + k, int(n - k), 0); if (r <= 0) return false; k += size_t(r); }
    return true;
}

bool Server(sockaddr_in& a) // looked up again after a failure
{
    static std::mutex m;
    static sockaddr_in known{};
    std::lock_guard l(m);
    if (!known.sin_family)
    {
        addrinfo want{}, *got = nullptr;
        want.ai_family = AF_INET;
        if (getaddrinfo(Get().host.c_str(), Get().port.c_str(), &want, &got) || !got) return false;
        memcpy(&known, got->ai_addr, sizeof(known));
        freeaddrinfo(got);
    }
    a = known;
    return true;
}

void Trouble(const char* text) // on the picture for a while, at most once a minute
{
    fprintf(stderr, "[tunnel] %s\n", text);
    static std::atomic<uint64_t> last{ 0 };
    const uint64_t now = GetTickCount64();
    uint64_t was = last;
    if ((was && now - was < 60000) || !last.compare_exchange_strong(was, now)) return;
    render::SetNotice(text);
    std::thread([] { std::this_thread::sleep_for(std::chrono::seconds(6)); render::SetNotice(""); }).detach();
}

SOCKET Dial(uint16_t port, Bytes& key)
{
    sockaddr_in a{};
    if (!Server(a)) { Trouble("LEAGUE SERVER: ADDRESS NOT FOUND"); return INVALID_SOCKET; }
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    DWORD ms = 10000, none = 0, got = 0;
    BOOL on = TRUE;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&ms, sizeof(ms));
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&on, sizeof(on));
    tcp_keepalive alive{ 1, 15000, 3000 }; // notices a server that has gone
    WSAIoctl(s, SIO_KEEPALIVE_VALS, &alive, sizeof(alive), nullptr, 0, &got, nullptr, nullptr);
    const Code& c = Get();
    Bytes all = Bytes("NG14\1", 5) + char(c.player.size()) + Num<2>(port) + Random(16) + c.player, theirs;
    const char* why = nullptr;
    if (connect(s, (sockaddr*)&a, sizeof(a))) why = "LEAGUE SERVER: NO ANSWER";
    else if (!SendAll(s, all) || !Exactly(s, theirs, 16)) why = "LEAGUE SERVER: NO ANSWER";
    else
    {
        all += theirs;
        if (!SendAll(s, Mac(c.key, "client" + all)) || !Exactly(s, theirs, 32) || !Same(theirs, Mac(c.key, "server" + all))) why = "LEAGUE SERVER: JOIN CODE NOT ACCEPTED";
    }
    if (why) { closesocket(s); Trouble(why); return INVALID_SOCKET; }
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&none, sizeof(none));
    key = Mac(c.key, "tcp" + all);
    return s;
}

void Carry(SOCKET game, uint16_t port) // one connection of the game
{
    Bytes key;
    SOCKET s = Dial(port, key);
    if (s == INVALID_SOCKET) { closesocket(game); return; }
    std::thread out([=] {
        char b[16384];
        uint64_t i = 0;
        for (int n; (n = recv(game, b, sizeof(b), 0)) > 0; i++)
        {
            const Bytes d(b, size_t(n)), size = Num<4>(uint64_t(n));
            if (!SendAll(s, size + Mac(key, "c" + Num<8>(i) + size + d).substr(0, 16) + d)) break;
        }
        shutdown(s, SD_BOTH);
    });
    Bytes h, d;
    for (uint64_t i = 0; Exactly(s, h, 20); i++)
    {
        const uint64_t n = Val(h, 0, 4);
        if (!n || n > 65536 || !Exactly(s, d, size_t(n))) break;
        if (!Same(h.substr(4), Mac(key, "s" + Num<8>(i) + h.substr(0, 4) + d).substr(0, 16))) { Trouble("LEAGUE SERVER: DAMAGED DATA"); break; }
        if (!SendAll(game, d)) break;
    }
    shutdown(game, SD_SEND); // what is on its way still arrives; the game then closes its side
    DWORD ms = 5000;
    setsockopt(game, SOL_SOCKET, SO_RCVTIMEO, (const char*)&ms, sizeof(ms));
    shutdown(s, SD_BOTH);
    out.join();
    closesocket(s); closesocket(game);
}

SOCKET g_udp = INVALID_SOCKET, g_in = INVALID_SOCKET; // to the server; to the game's own sockets
uint16_t g_inPort = 0;
std::mutex g_sendLock;
uint64_t g_number = 0;

void Packet(uint16_t from, uint32_t to, uint16_t toPort, const void* data, int size)
{
    static const Bytes key = Mac(Get().key, "udp client");
    sockaddr_in a{};
    if (!Server(a)) return;
    std::lock_guard l(g_sendLock);
    Bytes d = "U" + Num<4>(netreal::OwnAddress()) + Num<8>(++g_number) + Num<4>(to) + Num<2>(from) + Num<2>(toPort);
    d.append((const char*)data, size_t(size));
    d += Mac(key, d).substr(0, 16);
    sendto(g_udp, d.data(), int(d.size()), 0, (sockaddr*)&a, sizeof(a));
}

void Receive()
{
    const Bytes key = Mac(Get().key, "udp server");
    uint64_t top = 0;
    std::bitset<1024> seen; // bit k: number top - k was here
    std::vector<char> b(4096);
    for (;;)
    {
        sockaddr_in a{}, server{};
        int al = sizeof(a);
        const int n = recvfrom(g_udp, b.data(), int(b.size()), 0, (sockaddr*)&a, &al);
        if (n < 0) { std::this_thread::sleep_for(std::chrono::milliseconds(5)); continue; }
        if (n < 37 || b[0] != 'U' || !Server(server) || a.sin_addr.s_addr != server.sin_addr.s_addr || a.sin_port != server.sin_port) continue;
        const Bytes d(b.data(), size_t(n) - 16);
        if (!Same(Bytes(b.data() + n - 16, 16), Mac(key, d).substr(0, 16)) || Val(d, 13, 4) != netreal::OwnAddress()) continue;
        const uint64_t num = Val(d, 5, 8);
        if (num > top) { seen = num - top < 1024 ? seen << size_t(num - top) : std::bitset<1024>(); seen[0] = true; top = num; }
        else { if (top - num >= 1024 || seen[size_t(top - num)]) continue; seen[size_t(top - num)] = true; }
        const Bytes in = d.substr(1, 4) + d.substr(17, 2) + d.substr(21);
        sockaddr_in game{};
        game.sin_family = AF_INET; game.sin_addr.s_addr = htonl(netreal::OwnAddress()); game.sin_port = htons(uint16_t(Val(d, 19, 2)));
        sendto(g_in, in.data(), int(in.size()), 0, (sockaddr*)&game, sizeof(game));
    }
}

SOCKET Udp(uint32_t address, uint16_t* port)
{
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    BOOL off = FALSE; DWORD got = 0;
    WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12) /* SIO_UDP_CONNRESET */, &off, sizeof(off), nullptr, 0, &got, nullptr, nullptr);
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(address);
    bind(s, (sockaddr*)&a, sizeof(a));
    int al = sizeof(a);
    if (port && !getsockname(s, (sockaddr*)&a, &al)) *port = ntohs(a.sin_port);
    return s;
}

void Start()
{
    static std::once_flag once;
    std::call_once(once, [] {
        g_number = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
        g_in = Udp(INADDR_LOOPBACK, &g_inPort);
        g_udp = Udp(INADDR_ANY, nullptr);
        std::thread(Receive).detach();
        std::thread([] { for (;;) { Packet(0, 0, 0, "", 0); std::this_thread::sleep_for(std::chrono::seconds(5)); } }).detach(); // keeps the way back open
    });
}
}

bool tunnel::On() { return !Get().player.empty(); }
const std::string& tunnel::Player() { return Get().player; }
uint16_t tunnel::InPort() { Start(); return g_inPort; }
void tunnel::Send(uint16_t from, uint32_t to, uint16_t toPort, const void* data, int size) { Start(); if (size >= 0 && size <= 1400) Packet(from, to, toPort, data, size); }

uint16_t tunnel::LocalPort(uint16_t port)
{
    Start();
    static std::mutex m;
    static std::map<uint16_t, uint16_t> ports;
    std::lock_guard l(m);
    uint16_t& p = ports[port];
    if (p) return p;
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int al = sizeof(a);
    if (bind(s, (sockaddr*)&a, al) || listen(s, 8) || getsockname(s, (sockaddr*)&a, &al)) { closesocket(s); return 0; }
    p = ntohs(a.sin_port);
    std::thread([s, port] {
        for (;;)
        {
            SOCKET c = accept(s, nullptr, nullptr);
            if (c == INVALID_SOCKET) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); continue; }
            std::thread(Carry, c, port).detach();
        }
    }).detach();
    return p;
}
#endif
