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
std::string Http(const std::string& method, const std::string& path, const std::string& body, size_t most = 65536); // the league server's answer, empty if none
extern std::atomic<uint32_t> Teams;                // stands for the rosters in use (rosters.cpp); 0: not known yet
extern std::atomic<uint32_t> TeamsMod;             // the same for the teams of the mod, without a saved roster
extern std::atomic<uint32_t> TeamsAll;             // the same for the rosters in use, with the FCS schools
extern std::atomic<uint32_t> TeamList;             // stands for which teams there are, whatever their ratings: the same with the same mod
std::string OwnRosters();                          // rosters.cpp; both wait for the game's thread, so not to be called on it
std::string UseRosters(std::string data);
void RosterWork(PPCContext& ctx, uint8_t* base);
void MarkTeams(PPCContext& ctx, uint8_t* base);
uint64_t Xuid();                                 // this player's number
uint32_t OwnAddress();                           // this player's address in 127.x.x.x
bool Call(Op op, PPCContext& ctx, uint32_t& error); // false when off: the caller answers as an unplugged console
}
