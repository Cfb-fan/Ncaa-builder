// Road to Glory: transfer portal, past schools and earnings (portal.cpp)
#pragma once
#include "host.h"

namespace portal
{
    bool Pad(uint32_t index, uint16_t& buttons, int16_t& lx, int16_t& ly);  // true: one of the pages is open and has taken what is not the game's
    void ScriptCall(PPCContext& ctx, uint8_t* base, const char* name);
    uint32_t Number(const char* name, uint32_t argument, uint32_t value);   // a number a menu's script hands to the game
    void Focus(PPCContext& ctx, uint8_t* base, const char* name, uint32_t argument, uint32_t value);
}
