// Conferences of any size for Dynasty: the data of mods/season_2026/conferences.py.
//
// The game makes a conference's games with one of nine schedule styles (class objects; TEMPLATE table CSST names each conference's). The
// one without divisions, "NoDivsAllConfOppsPlayedStyle", takes a season straight from the conference's own table when the table has a
// complete one, but only for conferences 2, 3 and 13 and for eight to ten teams that all play each other. A mod's conferences.txt lists
// conferences by size with the number of games; for these sizes the style always uses the table. Without the file nothing changes.
#include "host.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <sstream>
#include <string>
#include <vector>

extern "C" int g_titleTeams;    // a conference needs this many teams for a title game (recomp/fix_title_games.py)
int g_titleTeams = 12;

namespace
{
struct League { int teams, perTeam, first, later; bool topTwo; std::vector<uint32_t> members; };
std::map<int, League> g_leagues;    // by CGID
int g_making = -1;                  // the conference whose games are being made

// Conferences can be edited before a Dynasty starts. The game has styles for 4 to 16 teams; outside of that the table serves as far as it goes.
bool Suits(const League& l, int teams) { return teams == l.teams || teams > 16 || teams < 4; }

const League* Making(int teams)
{
    auto it = g_leagues.find(g_making);
    return it != g_leagues.end() && Suits(it->second, teams) ? &it->second : nullptr;
}
}

void host::LoadConferences(const char* path)
{
    FILE* f = fopen(path, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f))
    {
        int c, top; League l;
        std::istringstream in(line);
        if (!(in >> c >> l.teams >> l.perTeam >> l.first >> l.later >> top)) continue;
        l.topTwo = top != 0;
        for (uint32_t id; in >> id;) l.members.push_back(id);
        g_leagues[c] = l;
    }
    fclose(f);
    if (g_leagues.empty()) return;
    g_titleTeams = 8;
    fprintf(stderr, "[mods] %zu conferences with schedules of their own, title games from %d teams\n", g_leagues.size(), g_titleTeams);
}

// every style: get ready for a conference (r4)
extern "C" PPC_FUNC(__imp__sub_8285EF18);
PPC_FUNC(sub_8285EF18)
{
    g_making = int(ctx.r4.u32 & 0xFFFF);
    __imp__sub_8285EF18(ctx, base);
}

// the style without divisions: does it suit conference r4?
extern "C" PPC_FUNC(__imp__sub_828475D8);
PPC_FUNC(sub_829359E8);
PPC_FUNC(sub_828475D8)
{
    const uint32_t conf = ctx.r4.u32;
    __imp__sub_828475D8(ctx, base);
    auto it = g_leagues.find(int(conf));
    if (ctx.r3.u32 & 0xFF || it == g_leagues.end()) return;
    ctx.r3.u64 = conf;
    sub_829359E8(ctx, base);
    ctx.r3.u64 = Suits(it->second, ctx.r3.s32);
}

// the style for conference r3 with r4 teams after the player edited it
extern "C" PPC_FUNC(__imp__sub_82918438);
PPC_FUNC(sub_82918438)
{
    auto it = g_leagues.find(ctx.r3.s32);
    if (it != g_leagues.end() && Suits(it->second, ctx.r4.s32)) { ctx.r3.u64 = 0x8209ECA4; return; }   // "NoDivsAllConfOppsPlayedStyle"
    __imp__sub_82918438(ctx, base);
}

// The place of team r3 in the list r4 of r5 teams, or -1. A team that was swapped into the conference takes over the games of the one that left.
extern "C" PPC_FUNC(__imp__sub_82846EB0);
PPC_FUNC(sub_82846EB0)
{
    const uint32_t team = ctx.r3.u32, list = ctx.r4.u32; const int teams = ctx.r5.s32;
    __imp__sub_82846EB0(ctx, base);
    if (ctx.r3.s32 != -1 || !Making(teams)) return;
    const auto& members = g_leagues[g_making].members;
    auto member = [&](uint32_t id) { return std::find(members.begin(), members.end(), id) != members.end(); };
    if (!member(team)) return;
    auto listed = [&](uint32_t id) { for (int i = 0; i < teams; i++) if (host::Load32(list + 4 * i) == id) return true; return false; };
    int nth = 0;
    for (uint32_t id : members) { if (id == team) break; nth += !listed(id); }
    for (int i = 0; i < teams; i++)
    {
        const uint32_t id = host::Load32(list + 4 * i);
        if (id < 1023 && !member(id) && nth-- == 0) { ctx.r3.s64 = i; return; }
    }
}

// its games per team in a conference of r4 teams: all, within the division (or without divisions), across, always the same
extern "C" PPC_FUNC(__imp__sub_828476D8);
PPC_FUNC(sub_828476D8)
{
    const uint32_t teams = ctx.r4.u32, all = ctx.r5.u32, own = ctx.r6.u32;
    __imp__sub_828476D8(ctx, base);
    if (const League* l = Making(int(teams)))
    {
        if (all) host::Store32(all, l->perTeam);
        if (own) host::Store32(own, l->perTeam);
    }
}

// its room for games
extern "C" PPC_FUNC(__imp__sub_82847578);
PPC_FUNC(sub_82847578)
{
    if (const League* l = Making(int(ctx.r4.s32)))
    {
        ctx.r3.u64 = l->first > l->later ? l->first : l->later;
        return;
    }
    __imp__sub_82847578(ctx, base);
}

// its list of games: this, conference, season (0: the first)
extern "C" PPC_FUNC(__imp__sub_828537F0);
PPC_FUNC(sub_828533C0);
PPC_FUNC(sub_82847D48);
PPC_FUNC(sub_8286AD00);
PPC_FUNC(sub_828537F0)
{
    const uint32_t self = ctx.r3.u32, conf = ctx.r4.u32, season = ctx.r5.u32, teams = host::Load32(self + 4);
    if (!Making(int(teams)) || int(conf) != g_making) { __imp__sub_828537F0(ctx, base); return; }
    ctx.r3.u64 = conf;
    ctx.r4.u64 = host::Load32(self + 52);
    ctx.r5.u64 = teams;
    ctx.r6.u64 = 0;
    sub_828533C0(ctx, base);
    ctx.r3.u64 = self;
    ctx.r4.u64 = conf;
    ctx.r5.u64 = season;
    ctx.r6.u64 = conf;
    if (season) sub_82847D48(ctx, base);
    else
    {
        ctx.r5.u64 = 0x574E4B53;    // SKNW; SANN has no games between members
        ctx.r6.u64 = 0;
        sub_8286AD00(ctx, base);
    }
    fprintf(stderr, "[conferences] %u: %u teams, season %u, %u games\n", conf, teams, season, host::Load32(self + 68));
}

// Standings. The title game is for the first of each division; where the divisions are only on paper, the two best teams of the
// conference have to be in different ones. If they are not, the second best changes places with the best of the other group.
PPC_FUNC(sub_8329BCA0);
static uint32_t Query(PPCContext& ctx, uint8_t* base, uint32_t text, uint32_t a, uint32_t b = 0, uint32_t c = 0)
{
    ctx.r3.u64 = ctx.r4.u64 = ctx.r5.u64 = 0;
    ctx.r6.u64 = text; ctx.r7.u64 = a; ctx.r8.u64 = b; ctx.r9.u64 = c;
    sub_8329BCA0(ctx, base);
    return ctx.r3.u32;
}

extern "C" PPC_FUNC(__imp__sub_829B3298);
PPC_FUNC(sub_829B3298)
{
    __imp__sub_829B3298(ctx, base);
    if (g_leagues.empty()) return;
    const uint64_t result = ctx.r3.u64, stack = ctx.r1.u64;
    ctx.r1.u64 = stack - 512;
    const uint32_t out = ctx.r1.u32 + 200, text = ctx.r1.u32 + 240;
    auto team = [&](int conf, int place) {                          // select TGID into . from TEAM where CGID = . and TSCS = .
        host::Store32(out, 1023);
        return Query(ctx, base, 0x820A5098, out, conf, place) ? 1023u : host::Load32(out);
    };
    auto group = [&](uint32_t id) {                                 // select DGID into . and CGID into . from TEAM where TGID = .
        Query(ctx, base, 0x820A2E48, out, out + 4, id);
        return host::Load32(out);
    };
    static const char update[] = "update 'MAET' set 'DIGD' = \x85 and 'SDST' = \x85 where 'DIGT' = \x85\n";
    static const char season[] = "update 'MTTS' set 'DIGD' = \x85 where 'DIGT' = \x85\n";   // the season's own list of teams; the finalists come from it
    memcpy(base + text, update, sizeof update);
    memcpy(base + text + 128, season, sizeof season);
    for (auto& [conf, l] : g_leagues)
    {
        struct Row { uint32_t id, group; };
        std::vector<Row> rows;                                      // in the order of the conference standings
        for (int place = 1; place <= 24; place++)
            if (uint32_t id = team(conf, place); id != 1023) rows.push_back({ id, group(id) });
        if (int(rows.size()) < g_titleTeams) continue;
        // Real divisions stay, but only if there are two: the game looks for a finalist from another division until it finds one, so a
        // conference with a single one hangs it (a Sun Belt of 8 teams in an older save). It has divisions of its own from 12 teams on.
        const bool two = std::any_of(rows.begin(), rows.end(), [&](const Row& r) { return r.group != rows[0].group; });
        const bool none = std::any_of(rows.begin(), rows.end(), [](const Row& r) { return r.group == 30; });
        if (!l.topTwo && rows.size() >= 12 && two && !none) continue;
        if (none || !two)
        {   // no divisions, but large enough for a title game (an edited conference or an older save): two groups by turns
            static const std::map<int, uint32_t> divisions = { {0, 6}, {1, 10}, {2, 12}, {3, 14}, {4, 8}, {7, 2}, {9, 20}, {10, 0}, {11, 4}, {13, 16} };
            auto d = divisions.find(conf);
            if (d == divisions.end()) continue;
            for (size_t i = 0; i < rows.size(); i++) rows[i].group = d->second + i % 2;
        }
        if (rows[0].group == rows[1].group)
        {
            auto other = std::find_if(rows.begin(), rows.end(), [&](const Row& r) { return r.group != rows[0].group; });
            if (other == rows.end()) continue;
            std::swap(rows[1].group, other->group);
        }
        std::map<uint32_t, uint32_t> place;                         // the game ranks a division by the games inside it; here the conference counts
        for (const Row& r : rows)
        {
            Query(ctx, base, text, r.group, ++place[r.group], r.id);
            Query(ctx, base, text + 128, r.group, r.id);
        }
    }
    ctx.r1.u64 = stack;
    ctx.r3.u64 = result;
}
