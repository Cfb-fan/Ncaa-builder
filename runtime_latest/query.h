#pragma once
#include "host.h"
#include <cstring>
#include <initializer_list>
#include <string>

PPC_FUNC(sub_8329BCA0);

namespace
{
// The game's queries, readable: names are stored backwards and %d is a byte, like # (a table) and $ (a text).
struct Db
{
    PPCContext& ctx; uint8_t* base; uint32_t frame, out, text;
    Db(PPCContext& c, uint8_t* b) : ctx(c), base(b), frame((c.r1.u32 - 2048) & ~15u), out(frame + 320), text(frame + 512) {}

    static std::string Game(const char* q)
    {
        std::string s;
        for (; *q; q++)
        {
            if (*q == '\'') { s += '\''; for (int i = 4; i >= 1; i--) s += q[i]; s += '\''; q += 5; }
            else if (*q == '%') { s += '\x85'; q++; }
            else if (*q == '$') s += '\x88';
            else if (*q == '#') s += '\x8D';
            else s += *q;
        }
        return s + "\n";
    }
    uint32_t Run(const char* q, std::initializer_list<uint32_t> args)
    {
        const std::string s = Game(q);
        memcpy(base + text, s.c_str(), s.size() + 1);
        PPCContext c = ctx;
        c.r1.u64 = frame;
        c.r3.u64 = c.r4.u64 = c.r5.u64 = 0;
        c.r6.u64 = text;
        PPCRegister* regs[] = { &c.r7, &c.r8, &c.r9, &c.r10 };
        uint32_t i = 0;
        for (uint32_t a : args)
        {
            if (i < 4) regs[i]->u64 = a;
            else host::Store32(frame + 84 + 8 * (i - 4), a);
            i++;
        }
        sub_8329BCA0(c, base);
        return c.r3.u32;
    }
    uint32_t Out(int i, uint32_t v) { host::Store32(out + 4 * i, v); return out + 4 * i; }
    uint32_t In(int i) { return host::Load32(out + 4 * i); }
};
}
