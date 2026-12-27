// Dynasty with more teams than the disc has; most of it is done by recomp/fix_team_limit.py.
//
// Recruiting boards with more than 126 FBS teams.
//
// While a week is simulated the game keeps every team's board (table RECB, 35 recruits at most) in one object with 126 * 35 entries. The
// boards of the last teams did not fit in, so they looked empty and were filled again every week: they grew to 70 recruits, many of them
// twice, and 82993FA0, which sorts a board on the stack (room for 40), then overwrote its caller. The simulation hung or the game's memory
// was damaged. fix_team_limit.py makes the object larger; the entries in the new room are handed to the game here. Boards that are too
// long already (Dynasties from before this fix) are cut back first.
#include "query.h"
#include <cstdio>

extern "C" int g_maxTeams;

namespace
{
constexpr uint32_t OLD_TEAMS = 126, BOARD = 35;
constexpr uint32_t ENTRIES = 212296 + 144 * 4;          // in the object, see CAL and ROOM in fix_team_limit.py
constexpr uint32_t NODES = ENTRIES + (144 - OLD_TEAMS) * BOARD * 20;

void CutBoards(PPCContext& ctx, uint8_t* base)
{
    Db db(ctx, base);
    auto count = [&](uint32_t team) { db.Run("use 'DYND' select count(*) into %d from 'RECB' where 'TGID' = %d", { db.Out(0, 0), team }); return db.In(0); };
    const uint32_t list = host::Load32(0x83E8DCEC), teams = host::Load32(0x83E8DCF4) >> 16;     // the game's list of FBS teams, 12 bytes each
    for (uint32_t i = 0; list && i < teams && i < 144; i++)
    {
        const uint32_t team = host::Load32(list + 12 * i), before = count(team);
        if (before <= BOARD) continue;
        // one of each recruit
        for (uint32_t rank = 0; rank < 64; rank++)
            for (int pass = 0; pass < 8; pass++)
            {
                // a recruit of this rank who is on the board more than once: the ranks' own recruits come one after the other
                uint32_t twice = 65535, last = 0;
                for (int k = 0; k < 8 && twice == 65535; k++)
                {
                    db.Run("use 'DYND' select 'PRSI' into %d from 'RECB' where 'TGID' = %d and 'PROR' = %d and 'PRSI' >= %d", { db.Out(0, 65535), team, rank, last });
                    const uint32_t recruit = db.In(0);
                    if (recruit == 65535) break;
                    db.Run("use 'DYND' select count(*) into %d from 'RECB' where 'TGID' = %d and 'PRSI' = %d", { db.Out(0, 0), team, recruit });
                    if (db.In(0) > 1) twice = recruit;
                    last = recruit + 1;
                }
                if (twice == 65535) break;
                db.Run("use 'DYND' select 'PPSC' into %d and 'USEL' into %d and 'PPSL' into %d and 'PSCP' into %d and 'PEPV' into %d from 'RECB' where 'TGID' = %d and 'PRSI' = %d",
                       { db.Out(1, 0), db.Out(2, 0), db.Out(3, 0), db.Out(4, 0), db.Out(5, 0), team, twice });
                const uint32_t v[5] = { db.In(1), db.In(2), db.In(3), db.In(4), db.In(5) };
                if (db.Run("use 'DYND' delete from 'RECB' where 'TGID' = %d and 'PRSI' = %d", { team, twice })) break;
                db.Run("use 'DYND' insert into 'RECB' set 'TGID' = %d and 'PRSI' = %d and 'PROR' = %d and 'PPSC' = %d and 'USEL' = %d and 'PPSL' = %d and 'PSCP' = %d and 'PEPV' = %d",
                       { team, twice, rank, v[0], v[1], v[2], v[3], v[4] });
            }
        // then the last ones
        uint32_t now = count(team);
        for (uint32_t rank = 64; rank-- > 0 && now > BOARD; now = count(team))
            db.Run("use 'DYND' delete from 'RECB' where 'TGID' = %d and 'PROR' = %d", { team, rank });
        fprintf(stderr, "[recruiting] team %u had %u recruits on its board, now %u\n", team, before, now);
    }
}
}

extern "C" PPC_FUNC(__imp__sub_829D2728);               // sets up the object and reads the boards from the database
PPC_FUNC(sub_829D2728)
{
    if (g_maxTeams > int(OLD_TEAMS)) CutBoards(ctx, base);
    __imp__sub_829D2728(ctx, base);
}
extern "C" PPC_FUNC(__imp__sub_82981A98);               // empties a hash table; 829D2728 calls it right before it fills the list of free entries
PPC_FUNC(sub_82981A98)
{
    const bool boards = uint32_t(ctx.lr) == 0x829D27CC && g_maxTeams > int(OLD_TEAMS);
    const uint32_t object = ctx.r3.u32 - 141664;
    __imp__sub_82981A98(ctx, base);
    if (!boards) return;
    const uint32_t head = object + 508;
    for (uint32_t i = 0; i < (uint32_t(g_maxTeams) - OLD_TEAMS) * BOARD; i++)
    {
        const uint32_t e = object + ENTRIES + 20 * i, n = object + NODES + 12 * i, last = host::Load32(head + 4);
        host::Store32(e, host::Load32(object + 53464));     // like the entries the object has: its class, no next, no team, no recruit
        host::Store32(e + 4, 0);
        host::Store32(e + 8, 1023u << 16 | 0xFFFF);
        host::Store32(e + 12, 0xFFFFu << 16);
        host::Store32(e + 16, 0);
        host::Store32(n, head);
        host::Store32(n + 4, last);
        host::Store32(n + 8, e);
        host::Store32(last, n);
        host::Store32(head + 4, n);
    }
}

// The teams for the transfers and position needs, 44 bytes each. They are read together with their stadiums, and the game adds a second row
// for a stadium that two schools share: with three such pairs 139 teams became 145 entries, more than the callers have room for.
extern "C" PPC_FUNC(__imp__sub_82963280);
PPC_FUNC(sub_82963280)
{
    const uint32_t where = ctx.r4.u32;
    __imp__sub_82963280(ctx, base);
    const uint32_t n = ctx.r3.u32 & 255, list = host::Load32(where);
    uint32_t kept = 0;
    for (uint32_t i = 0; i < n; i++)
    {
        const uint32_t e = list + 44 * i;
        bool twice = false;
        for (uint32_t k = 0; k < kept && !twice; k++) twice = host::Load32(list + 44 * k) == host::Load32(e);
        if (twice) continue;
        if (kept != i) memcpy(base + list + 44 * kept, base + e, 44);
        kept++;
    }
    ctx.r3.u64 = kept;
}

// A condition "one of the teams of conference r5", in a table of r4 parts, four per team: enough for 32 teams, but the 128 FCS schools are one
// conference (17). The game then used parts it had never written, and loading a match against one of them could crash. It asks for
// all-conference players, which FCS schools have none of: the independents take their place, who have none either.
extern "C" PPC_FUNC(__imp__sub_82909E60);
PPC_FUNC(sub_82909E60)
{
    Db db(ctx, base);
    db.Run("select count(*) into %d from 'TEAM' where 'CGID' = %d", { db.Out(0, 0), ctx.r5.u32 });
    if (db.In(0) * 4 > ctx.r4.u32 + 1) ctx.r5.u64 = 5;
    __imp__sub_82909E60(ctx, base);
}
