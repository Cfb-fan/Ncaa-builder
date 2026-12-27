#pragma once
#include <cstdint>
#include <string>
// The way to a league server on another PC (online/gateway.py), used when ncaa14_data\online.txt holds a join code.
namespace tunnel
{
bool On();                              // a valid join code is there
const std::string& Player();            // the name in it
uint16_t LocalPort(uint16_t port);      // a port on 127.0.0.1 of this PC that leads to that port of the server; 0 if none
void Send(uint16_t from, uint32_t to, uint16_t toPort, const void* data, int size); // a match packet to another player
uint16_t InPort();                      // match packets come in from 127.0.0.1 and this port, kHead bytes in front:
constexpr int kHead = 6;                // the sender's address and port, both in network order
}
