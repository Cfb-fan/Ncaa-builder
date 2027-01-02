// What is painted on a field where the home team is not at home (bowls, kick-off games, FCS schools without a stadium).
//
// The paint is put together from lists of choices by team code (FieldPalette.xml, NCAALogoPalette.xml in qkl_fe2ig). They only know the
// schools of the original game and two generic FCS ones. They cannot be made longer: a choice keeps the number of its name in one byte.
#include "host.h"
#include "query.h"
#include <cstring>

extern "C" PPC_FUNC(__imp__sub_83272110);       // (compositor, name): number of the list, or -1
extern "C" PPC_FUNC(__imp__sub_83275C30);       // (compositor, list, name): number of the choice, or -1
extern "C" PPC_FUNC(__imp__sub_82AA6E10);       // (settings, name, text, 0)
extern "C" PPC_FUNC(__imp__sub_825E6658);
extern "C" PPC_FUNC(__imp__sub_829F2CD8);       // writes the next career game into GINF

namespace
{
constexpr uint32_t HOME = 0x8203ADA4, AWAY = 0x8203AD98;        // "HomeEndZone", "AwayEndZone"

template <class F> uint32_t Call(F f, const PPCContext& ctx, uint8_t* base, uint32_t r3, uint32_t r4, uint32_t r5 = 0, uint32_t r6 = 0)
{
    PPCContext c = ctx;
    c.r1.u64 = (ctx.r1.u32 - 0x400) & ~15u;
    c.r3.u64 = r3; c.r4.u64 = r4; c.r5.u64 = r5; c.r6.u64 = r6;
    f(c, base);
    return c.r3.u32;
}
}

// A school that is not in a list gets the generic FCS school's entry.
PPC_FUNC(sub_83275C30)
{
    const uint32_t list = ctx.r4.u32, compositor = ctx.r3.u32, name = ctx.r5.u32;
    const PPCContext before = ctx;
    __imp__sub_83275C30(ctx, base);
    if (int32_t(ctx.r3.u32) >= 0 || !name || strnlen((const char*)host::Ptr(name), 8) != 6) return;
    static const uint32_t generic = [] { uint32_t a = host::HeapAlloc(16); strcpy((char*)host::Ptr(a), "D1AAMW"); return a; }();
    ctx.r3.u64 = int32_t(Call(__imp__sub_83275C30, before, base, compositor, list, generic));
}

// The end zones: r4 = settings, compositor, home and away team, ..., home and away code (+24, +28). For the code of a created team the game
// writes the team's name in its colours, so a school without a picture of its own becomes one.
PPC_FUNC(sub_825E6658)
{
    const uint32_t settings = host::Load32(ctx.r4.u32), compositor = host::Load32(ctx.r4.u32 + 4);
    for (const auto& [list, at] : { std::pair{ HOME, 24u }, std::pair{ AWAY, 28u } })
    {
        const uint32_t code = host::Load32(ctx.r4.u32 + at);
        const uint32_t n = Call(__imp__sub_83272110, ctx, base, compositor, list);
        if (int32_t(n) < 0 || int32_t(Call(__imp__sub_83275C30, ctx, base, compositor, n, code)) >= 0) continue;
        strcpy((char*)host::Ptr(code), "CASXXX");
        Call(__imp__sub_82AA6E10, ctx, base, settings, list, code);
    }
    __imp__sub_825E6658(ctx, base);
}

// The mod's database for careers that start in high school says UNLV's stadium (100) has a roof, the one for everything else says it has none.
// There is no light for it as a roofed one: everything is white and the field grey. Done here, so careers already begun are right too.
PPC_FUNC(sub_829F2CD8)
{
    Db(ctx, base).Run("update 'STAD' set 'STRY' = 0 where 'SGID' = 100", {});
    __imp__sub_829F2CD8(ctx, base);
}
