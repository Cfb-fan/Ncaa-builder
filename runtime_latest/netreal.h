#pragma once
#include <atomic>
#include <cstdint>
#include <string>
// Real sockets for the online test, limited to this PC. See netreal.cpp.
struct PPCContext;
namespace netreal
{
enum class Op { Socket, Close, Shutdown, Setsockopt, Getsockopt, Ioctl, Bind, Connect, Accept, Send, Sendto, Recv, Recvfrom, Getsockname, Getpeername, Select, WSARecvFrom, OverlappedResult };
bool On();                                       // NCAA_ONLINE=1
std::string Http(const std::string& method, const std::string& path, const std::string& body); // the league server's answer, empty if none
extern std::atomic<uint32_t> Teams;                // stands for the teams and their ratings (hooks.cpp); 0: not known yet
uint32_t OwnAddress();                           // this player's address in 127.x.x.x
bool Call(Op op, PPCContext& ctx, uint32_t& error); // false when off: the caller answers as an unplugged console
}
