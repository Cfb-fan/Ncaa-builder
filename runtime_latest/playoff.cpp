// A 12-team playoff in Dynasty, for databases with the four bowls of mods/season_2026/playoff.py (BIDX 46-49, the first round).
//
// The game picks all bowl teams again every week from week 7 on. Afterwards twelve of them move into the playoff here and the bowls they
// leave are filled with the teams of the big bowls that missed it. The rounds take the last four weeks of the postseason:
//   first round    BIDX 46 9 at 8, 47 11 at 6, 48 12 at 5, 49 10 at 7      (home fields)
//   quarterfinals  Peach 1, Fiesta 2, Cotton 3, Rose 4                     semifinals  Orange (1/4 side), Sugar (2/3 side)
//   final          BIDX 39, the game's own
// Everything is kept in the Dynasty's own tables. A round's games stay without teams (like the game's bowls early in a season) until the
// round before is over; the top four seeds wait in the home score (GHSC) of their quarterfinals.
#include "host.h"
#include "bracket.h"
#include "portal.h"
#include "fcs_season.h"
#include "query.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <vector>

PPC_FUNC(sub_82914D28);

extern "C" int g_firstYear;
static void ScheduleFocus(PPCContext& ctx, uint8_t* base, const char* call, uint32_t argument, uint32_t value);

namespace
{
constexpr uint32_t NOBODY = 1023, FINAL = 39, NOTRE_DAME = 68;
void Leave(Db& db);                                     // the schedule pages' guests go
bool Records(uint32_t team);                            // does a schedule page show this FCS school's record?
constexpr uint32_t FIRST_GAME = 60;                     // SGNM of the first round; the game's own bowls use up to about 45
struct FirstRound { uint32_t bidx, high, low, quarter; };
constexpr FirstRound FIRST[4] = { {46, 8, 9, 0}, {47, 6, 11, 2}, {48, 5, 12, 3}, {49, 7, 10, 1} };
constexpr uint32_t QUARTERS[4] = { 12, 26, 17, 25 };    // by the seed that waits there
constexpr uint32_t SEMIS[2] = { 28, 27 };               // quarterfinals 0 and 3, 1 and 2
constexpr uint32_t LEAGUES[] = { 0, 1, 2, 11, 3, 4, 7, 9, 10, 13 };     // by CGID; the champions of the first four are always in

bool Big(uint32_t bidx) { return bidx == 12 || bidx == 17 || (bidx >= 25 && bidx <= 28); }

struct Slot { uint32_t week = 255, game = 255; };
struct Game { uint32_t home = NOBODY, away = NOBODY, state = 0, waiting = 0; };

Slot Where(Db& db, uint32_t bidx)
{
    db.Run("select 'SEWN' into %d and 'SGNM' into %d from 'BOWL' where 'BIDX' = %d", { db.Out(0, 255), db.Out(1, 255), bidx });
    return { db.In(0), db.In(1) };
}
Game Read(Db& db, uint32_t bidx)
{
    const Slot s = Where(db, bidx);
    if (s.game == 255) return {};
    db.Run("select 'GHTG' into %d and 'GATG' into %d and 'GSTA' into %d and 'GHSC' into %d from 'SCHD' where 'SEWN' = %d and 'SGNM' = %d",
           { db.Out(0, NOBODY), db.Out(1, NOBODY), db.Out(2, 0), db.Out(3, 0), s.week, s.game });
    return { db.In(0), db.In(1), db.In(2), db.In(3) };
}
uint32_t Winner(const Game& g) { return g.state == 2 ? g.away : g.home; }       // 2: away won, 3: home won; not played: the better seed

// the season's playoff has been set up in this Dynasty
bool Active(Db& db) { return Where(db, FIRST[0].bidx).game == FIRST_GAME; }

void Put(Db& db, uint32_t bidx, uint32_t home, uint32_t away)
{
    if (home != NOBODY && away != NOBODY)
    {
        PPCContext c = db.ctx;                          // the game's own way: it also marks the games of the players' teams
        c.r1.u64 = db.frame;
        c.r3.u64 = bidx; c.r4.u64 = home; c.r5.u64 = away;
        sub_82914D28(c, db.base);
        return;
    }
    const Slot s = Where(db, bidx);
    db.Run("update 'SCHD' set 'GHTG' = %d and 'GATG' = %d and 'GFHU' = %d and 'GFFU' = %d where 'SGNM' = %d and 'SEWN' = %d", { home, away, 0, 0, s.game, s.week });
}
void Waiting(Db& db, uint32_t bidx, uint32_t team)
{
    const Slot s = Where(db, bidx);
    db.Run("update 'SCHD' set 'GHSC' = %d where 'SGNM' = %d and 'SEWN' = %d", { team, s.game, s.week });
}
void Stadium(Db& db, uint32_t bidx, uint32_t stadium)
{
    const Slot s = Where(db, bidx);
    db.Run("update 'BOWL' set 'SGID' = %d where 'BIDX' = %d", { stadium, bidx });
    db.Run("update 'SCHD' set 'SGID' = %d where 'SGNM' = %d and 'SEWN' = %d", { stadium, s.game, s.week });
}

int Weekday(int y, int m, int d)        // 0: Monday, as in GDAT
{
    static const int t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d + 6) % 7;
}
int DayOf(int y, int m, int weekday, int from) { while (Weekday(y, m, from) != weekday) from++; return from; }

// --- the FCS playoff ----------------------------------------------------------------------------------------------------
// BOWL rows 50-54 are its five rounds, in the last five weeks (SEWN 17-21, beside the bowls). Only the games of the school that is a full team
// (mods/fcs_dynasty.py) are games of the Dynasty; they get their row in SCHD when it is known that they are played. fcs_season.cpp works out
// everything else. The number its results depend on is kept in fields those rows do not use (BCR1, BCR2).
constexpr uint32_t FCS_BOWL = 50, FCS_GAME = 70;

bool FcsInstalled(Db& db)
{
    if (!fcs::Loaded()) return false;
    db.Run("select 'BIDX' into %d from 'BOWL' where 'BIDX' = %d", { db.Out(0, 255), FCS_BOWL });
    return db.In(0) == FCS_BOWL;
}
bool FcsSchool(uint32_t team) { const auto& s = fcs::Schools(); return std::find(s.begin(), s.end(), team) != s.end(); }

// the FCS school that is a full team in this Dynasty; gone: the one that has moved up to the FBS (it is none then)
uint32_t Full(Db& db, uint32_t* gone = nullptr)
{
    if (gone) *gone = NOBODY;
    if (!FcsInstalled(db)) return NOBODY;
    for (uint32_t t : fcs::Schools())
    {
        db.Run("select 'TTYP' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 1), t });
        if (db.In(0) != 0) continue;
        if (!host::MovedUp(db.ctx, db.base, t)) return t;
        if (gone) *gone = t;
        return NOBODY;
    }
    return NOBODY;
}
uint32_t Seed(Db& db)
{
    uint32_t v = 0;
    for (uint32_t i = 0; i < 4; i++)
    {
        db.Run("select 'BCR1' into %d and 'BCR2' into %d from 'BOWL' where 'BIDX' = %d", { db.Out(0, 0), db.Out(1, 0), FCS_BOWL + i });
        v = v << 8 | (db.In(0) & 15) << 4 | (db.In(1) & 15);
    }
    return v;
}
void NewSeed(Db& db)
{
    std::random_device random;
    for (uint32_t i = 0; i < 4; i++)
    {
        const uint32_t v = random();
        db.Run("update 'BOWL' set 'BCR1' = %d and 'BCR2' = %d where 'BIDX' = %d", { v & 15, v >> 4 & 15, FCS_BOWL + i });
    }
}
void FcsClear(Db& db, uint32_t round)
{
    db.Run("delete from 'SCHD' where 'SEWN' = %d and 'SGNM' = %d", { fcs::FIRST_WEEK + round, FCS_GAME + round });    // (full weeks before have such numbers too)
    db.Run("update 'BOWL' set 'SEWN' = %d and 'SGNM' = %d where 'BIDX' = %d", { 31, 127, FCS_BOWL + round });
}

// how it stands with all weeks before this one played
fcs::Bracket FcsPlay(Db& db, uint32_t week, uint32_t full)
{
    fcs::Input in;
    in.week = week; in.full = full; in.seed = Seed(db);
    Full(db, &in.gone);
    db.Run("select 'SSYE' into %d from 'SEAI'", { db.Out(0, 0) });
    in.season = int(db.In(0));
    for (uint32_t t : fcs::Schools())
    {
        db.Run("select 'TROV' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 60), t });
        in.rating[t] = int(db.In(0));
    }
    auto add = [&](uint32_t w)
    {
        const uint32_t home = db.In(0), away = db.In(1), state = db.In(2);
        if ((state == 2 || state == 3) && home != NOBODY && away != NOBODY && db.In(3) != db.In(4)) in.played.push_back({ w, home, away, int(db.In(3)), int(db.In(4)) });
    };
    for (uint32_t w = 0; w < std::min(week + 1, fcs::FIRST_WEEK); w++)
        for (uint32_t game = 0, missing = 0; game < 127 && missing < 12; game++)
        {
            db.Run("select 'GHTG' into %d and 'GATG' into %d and 'GSTA' into %d and 'GHSC' into %d and 'GASC' into %d from 'SCHD' where 'SEWN' = %d and 'SGNM' = %d",
                   { db.Out(0, NOBODY), db.Out(1, NOBODY), db.Out(2, 0), db.Out(3, 0), db.Out(4, 0), w, game });
            if (db.In(0) == NOBODY && db.In(1) == NOBODY) { missing++; continue; }
            missing = 0;
            if (!FcsSchool(db.In(0)) && !FcsSchool(db.In(1))) continue;
            if (w < week) add(w);
            else if (db.In(0) != NOBODY && db.In(1) != NOBODY) in.coming.push_back({ w, db.In(0), db.In(1), 0, 0 });
        }
    for (uint32_t round = 0; round < uint32_t(fcs::ROUNDS) && full != NOBODY; round++)
    {
        db.Run("select 'GHTG' into %d and 'GATG' into %d and 'GSTA' into %d and 'GHSC' into %d and 'GASC' into %d from 'SCHD' where 'SEWN' = %d and 'SGNM' = %d",
               { db.Out(0, NOBODY), db.Out(1, NOBODY), db.Out(2, 0), db.Out(3, 0), db.Out(4, 0), fcs::FIRST_WEEK + round, FCS_GAME + round });
        if (db.In(0) != NOBODY) add(fcs::FIRST_WEEK + round);
    }
    for (const fcs::Result& r : in.played)
        for (uint32_t t : { r.home, r.away })
            if (!in.rating.count(t))
            {
                db.Run("select 'TROV' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 75), t });
                in.rating[t] = int(db.In(0));
            }
    return fcs::Play(in);
}

struct Team { uint32_t id, league; };
std::vector<Team> Ranking(Db& db)
{
    std::vector<Team> all;
    for (uint32_t rank = 1; rank <= 150; rank++)
    {
        db.Run("select 'TGID' into %d and 'CGID' into %d from 'TEAM' where 'TBRK' = %d and 'TTYP' = %d", { db.Out(0, NOBODY), db.Out(1, 255), rank, 0 });
        if (db.In(0) != NOBODY) all.push_back({ db.In(0), db.In(1) });
    }
    return all;
}

// the winner of the title game, or the first of the standings where none has been played
uint32_t Champion(Db& db, uint32_t league)
{
    for (uint32_t bidx = 33; bidx <= 44; bidx++)
    {
        if (bidx == FINAL) continue;
        db.Run("select 'BCI1' into %d from 'BOWL' where 'BIDX' = %d", { db.Out(0, 255), bidx });
        if (db.In(0) != league) continue;
        const Game g = Read(db, bidx);
        if (g.home != NOBODY && (g.state == 2 || g.state == 3)) return Winner(g);
    }
    db.Run("select 'TGID' into %d from 'TEAM' where 'CGID' = %d and 'tscs' = %d", { db.Out(0, NOBODY), league, 1 });
    return db.In(0);
}

void Select(Db& db)
{
    std::vector<Team> all = Ranking(db);
    const uint32_t small = Full(db);                    // an FCS school has a playoff of its own: no bowl, no place in this one
    all.erase(std::remove_if(all.begin(), all.end(), [&](const Team& t) { return t.id == small; }), all.end());
    if (all.size() < 80) return;
    auto rank = [&](uint32_t id) { return size_t(std::find_if(all.begin(), all.end(), [&](const Team& t) { return t.id == id; }) - all.begin()); };
    auto has = [](const std::vector<uint32_t>& v, uint32_t id) { return std::find(v.begin(), v.end(), id) != v.end(); };
    auto better = [&](uint32_t a, uint32_t b) { return rank(a) < rank(b); };

    std::vector<uint32_t> field;
    uint32_t other = NOBODY;                            // the best champion of the smaller conferences
    for (size_t i = 0; i < std::size(LEAGUES); i++)
    {
        const uint32_t id = Champion(db, LEAGUES[i]);
        if (id == NOBODY || rank(id) == all.size()) continue;
        if (i < 4) field.push_back(id);
        else if (other == NOBODY || better(id, other)) other = id;
    }
    if (other != NOBODY) field.push_back(other);
    if (rank(NOTRE_DAME) < 12 && !has(field, NOTRE_DAME)) field.push_back(NOTRE_DAME);
    for (const Team& t : all) if (field.size() < 12 && !has(field, t.id)) field.push_back(t.id);
    std::sort(field.begin(), field.end(), better);

    // the other bowls keep their teams as far as possible
    struct Bowl { uint32_t bidx, team[2]; bool changed; };
    std::vector<Bowl> bowls;
    std::vector<uint32_t> placed, spare;
    auto out = [&](uint32_t id) { if (id != NOBODY && !has(field, id) && !has(spare, id)) spare.push_back(id); };
    for (uint32_t bidx = 0; bidx <= FINAL; bidx++)
    {
        if (bidx > 32 && bidx != FINAL) continue;
        const Game g = Read(db, bidx);
        if (Big(bidx) || bidx == FINAL) { out(g.home); out(g.away); continue; }
        Bowl b{ bidx, { g.home, g.away }, false };
        for (uint32_t& id : b.team)
            if (id == NOBODY || id == small || has(field, id) || has(placed, id)) { id = NOBODY; b.changed = true; }
            else placed.push_back(id);
        bowls.push_back(b);
    }
    spare.erase(std::remove_if(spare.begin(), spare.end(), [&](uint32_t id) { return has(placed, id) || rank(id) == all.size(); }), spare.end());
    std::sort(spare.begin(), spare.end(), better);
    for (const Team& t : all) if (!has(field, t.id) && !has(placed, t.id) && !has(spare, t.id)) spare.push_back(t.id);
    auto league = [&](uint32_t id) { const size_t r = rank(id); return r < all.size() ? all[r].league : 255u; };
    for (Bowl& b : bowls)
        for (int side = 0; side < 2; side++)
            if (b.team[side] == NOBODY && !spare.empty())
            {
                const uint32_t opponent = b.team[1 - side];
                size_t pick = 0;                        // not two of one conference, if one of the next few will do
                if (opponent != NOBODY)
                    for (size_t i = 0; i < std::min<size_t>(6, spare.size()); i++)
                        if (league(spare[i]) != league(opponent)) { pick = i; break; }
                b.team[side] = spare[pick];
                spare.erase(spare.begin() + pick);
            }
    for (const Bowl& b : bowls) if (b.changed) Put(db, b.bidx, b.team[0], b.team[1]);

    for (int i = 0; i < 4; i++) { Put(db, QUARTERS[i], NOBODY, NOBODY); Waiting(db, QUARTERS[i], field[i]); }
    for (uint32_t bidx : SEMIS) Put(db, bidx, NOBODY, NOBODY);
    Put(db, FINAL, NOBODY, NOBODY);
    for (const FirstRound& f : FIRST)
    {
        const uint32_t home = field[f.high - 1];
        Put(db, f.bidx, home, field[f.low - 1]);
        db.Run("select 'SGID' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, NOBODY), home });
        Stadium(db, f.bidx, db.In(0));
    }
    std::string s;
    for (uint32_t id : field) s += " " + std::to_string(id);
    fprintf(stderr, "[playoff] seeds:%s\n", s.c_str());
}

struct Date { uint32_t bidx, month, day, time; };
void SetDate(Db& db, const Date& d)
{
    db.Run("update 'BOWL' set 'BMON' = %d and 'BDAY' = %d and 'GTOD' = %d where 'BIDX' = %d", { d.month, d.day, d.time, d.bidx });
}

// Advancing in the bowl weeks goes on to the end of the postseason. It has to stop when a player's team has reached the next round.
bool g_canStop = false, g_stop = false;

bool Player(Db& db, uint32_t team)
{
    db.Run("select count(*) into %d from 'COCH' where 'TGID' = %d and 'CFUC' = %d", { db.Out(0, 0), team, 1 });
    return db.In(0) != 0;
}
void Next(Db& db, uint32_t bidx, uint32_t home, uint32_t away)
{
    Put(db, bidx, home, away);
    if (g_canStop && (Player(db, home) || Player(db, away))) g_stop = true;
}

// Lookups for "the bowl of this team" take the first row they find, and a new row can get any free place: the last round's game moves to the first.
void FcsSort(Db& db, uint32_t last)
{
    constexpr uint32_t FIELDS = 13, BLANK = 100;
    std::vector<std::array<uint32_t, FIELDS>> games;            // newest first
    for (uint32_t round = last + 1; round-- > 0;)
    {
        std::array<uint32_t, FIELDS> g;
        db.Run("select 'GSTA' into %d and 'GASC' into %d and 'GHSC' into %d and 'SGID' into %d and 'GTOD' into %d and 'GUTE' into %d and 'GATG' into %d and 'GHTG' into %d"
               " and 'GDAT' into %d and 'GFOT' into %d and 'SEWT' into %d and 'GFFU' into %d and 'GFHU' into %d from 'SCHD' where 'SEWN' = %d and 'SGNM' = %d",
               { db.Out(0, 0), db.Out(1, 0), db.Out(2, 0), db.Out(3, 0), db.Out(4, 0), db.Out(5, 0), db.Out(6, 0), db.Out(7, NOBODY),
                 db.Out(8, 0), db.Out(9, 0), db.Out(10, 0), db.Out(11, 0), db.Out(12, 0), fcs::FIRST_WEEK + round, FCS_GAME + round });
        if (db.In(7) == NOBODY) continue;
        for (uint32_t i = 0; i < FIELDS; i++) g[i] = db.In(i);
        db.Run("update 'SCHD' set 'SGNM' = %d where 'SEWN' = %d and 'SGNM' = %d", { BLANK + round, fcs::FIRST_WEEK + round, FCS_GAME + round });
        games.push_back(g);
        games.back()[10] |= round << 8;                         // (SEWT is a byte)
    }
    for (const auto& g : games)
    {
        db.Run("select 'SGNM' into %d from 'SCHD' where 'SGNM' >= %d", { db.Out(0, 0), BLANK });
        const uint32_t place = db.In(0), round = g[10] >> 8;
        if (place < BLANK) { fprintf(stderr, "[fcs] a game is gone\n"); return; }
        db.Run("update 'SCHD' set 'GSTA' = %d and 'GASC' = %d and 'GHSC' = %d and 'SGID' = %d and 'GTOD' = %d and 'GUTE' = %d and 'GATG' = %d and 'GHTG' = %d"
               " and 'GDAT' = %d and 'GFOT' = %d and 'SEWT' = %d and 'GFFU' = %d and 'GFHU' = %d and 'SEWN' = %d and 'SGNM' = %d where 'SGNM' = %d",
               { g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[7], g[8], g[9], g[10] & 255, g[11], g[12], fcs::FIRST_WEEK + round, FCS_GAME + round, place });
    }
}

// the full FCS school's game of a round of its playoff, if it is still in; week: those before it are over
void FcsNext(Db& db, uint32_t week)
{
    const uint32_t full = Full(db), round = week - fcs::FIRST_WEEK;
    if (full == NOBODY || round >= uint32_t(fcs::ROUNDS)) return;
    const fcs::Bracket b = FcsPlay(db, week, full);
    FcsClear(db, round);
    const fcs::Match* match = nullptr;
    for (int n = 0; n < fcs::GAMES_IN[round]; n++)
    {
        const fcs::Match& m = b.games[fcs::FIRST_OF[round] + n];
        if ((m.home == full || m.away == full) && m.home != NOBODY && m.away != NOBODY) match = &m;
    }
    // their bowl ranking is 0, which the screens of these weeks show as "#0"; the others' places after 25 are not shown
    db.Run("update 'TEAM' set 'TBRK' = %d where 'TTYP' = %d and 'TBRK' = %d", { 200, 1, 0 });
    if (!match)
    {
        fprintf(stderr, "[fcs] week %u: no game for %u\n", week, full);
        // The seeds that wait for the second round get their game now: a week in which nobody plays has no end.
        if (round == 0) FcsNext(db, week + 1);
        return;
    }
    db.Run("select 'SSYE' into %d from 'SEAI'", { db.Out(0, 0) });
    const int year = g_firstYear + int(db.In(0));
    const bool final = round == 4;
    const uint32_t saturday = DayOf(year, 12, 5, 1) + 7 * (round < 3 ? round : 2), monday = DayOf(year + 1, 1, 0, 4);
    const Date d = { FCS_BOWL + round, final ? 1u : 12u, final ? monday : saturday, final ? 1170u : 900u };
    db.Run("select 'SGID' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, NOBODY), match->home });
    const uint32_t stadium = final ? fcs::FinalStadium() : db.In(0);
    if (uint32_t e = db.Run("insert into 'SCHD' set 'SEWN' = %d and 'SEWT' = %d and 'SGNM' = %d and 'GSTA' = %d and 'GHTG' = %d and 'GATG' = %d and 'GHSC' = %d"
        " and 'GASC' = %d and 'GTOD' = %d and 'GDAT' = %d and 'SGID' = %d and 'GFHU' = %d and 'CPCK' = %d and 'HPCK' = %d",
        { week, 30, FCS_GAME + round, 1, NOBODY, NOBODY, 0, 0, d.time, final ? 0u : 5u, stadium, 0, ~0u, ~0u }))
    {
        fprintf(stderr, "[fcs] no new game: error %u\n", e);
        return;
    }
    db.Run("update 'BOWL' set 'SEWN' = %d and 'SGNM' = %d and 'SGID' = %d where 'BIDX' = %d", { week, FCS_GAME + round, stadium, d.bidx });
    SetDate(db, d);
    Next(db, d.bidx, match->home, match->away);
    FcsSort(db, round);
    fprintf(stderr, "[fcs] round %u: %u - %u\n", round + 1, match->home, match->away);
}

// after the games of a week: the next round
void Advance(Db& db, uint32_t week)
{
    if (week == Where(db, FIRST[0].bidx).week)
        for (const FirstRound& f : FIRST)
        {
            const uint32_t bidx = QUARTERS[f.quarter], seed = Read(db, bidx).waiting, guest = Winner(Read(db, f.bidx));
            Waiting(db, bidx, 0);
            Next(db, bidx, seed, guest);
            fprintf(stderr, "[playoff] quarterfinal %u: %u - %u\n", bidx, seed, guest);
        }
    else if (week == Where(db, QUARTERS[0]).week)
        for (int i = 0; i < 2; i++)
        {
            const uint32_t a = Winner(Read(db, QUARTERS[i])), b = Winner(Read(db, QUARTERS[3 - i]));
            Next(db, SEMIS[i], a, b);
            fprintf(stderr, "[playoff] semifinal %u: %u - %u\n", SEMIS[i], a, b);
        }
    else if (week == Where(db, SEMIS[0]).week)
    {
        const uint32_t a = Winner(Read(db, SEMIS[0])), b = Winner(Read(db, SEMIS[1]));
        Next(db, FINAL, a, b);
        fprintf(stderr, "[playoff] final: %u - %u\n", a, b);
    }
}

bool Installed(Db& db)
{
    db.Run("select 'BCI1' into %d from 'BOWL' where 'BIDX' = %d", { db.Out(0, 255), FIRST[0].bidx });
    return db.In(0) != 255;
}
}

// a new season: rows for the bowls. The weeks come from the dates.
extern "C" PPC_FUNC(__imp__sub_829A8648);
PPC_FUNC(sub_829A8648)
{
    Db db(ctx, base);
    if (!Installed(db)) { __imp__sub_829A8648(ctx, base); return; }
    for (const Date& d : { Date{17, 1, 3, 720}, {26, 1, 1, 1200}, {28, 1, 3, 1210}, {12, 12, 31, 960}, {25, 1, 1, 1020}, {27, 1, 2, 1245}, {39, 1, 6, 1200} }) SetDate(db, d);
    __imp__sub_829A8648(ctx, base);

    db.Run("select 'SSYE' into %d from 'SEAI'", { db.Out(0, 0) });
    const int year = g_firstYear + int(db.In(0));
    const uint32_t last = Where(db, FINAL).week, finalGame = Where(db, FINAL).game;
    if (last < 4 || last > 30) { fprintf(stderr, "[playoff] no week for the final (%u)\n", last); return; }
    const uint32_t saturday = DayOf(year, 12, 5, 17), thursday = DayOf(year + 1, 1, 3, 8);
    db.Run("select 'SGID' into %d from 'BOWL' where 'BIDX' = %d", { db.Out(0, NOBODY), FINAL });
    const uint32_t site = year == 2026 ? 159 : db.In(0);        // Las Vegas; later the game's own choice

    // Lookups for "the bowl of this team" take the first row they find: the last round comes first.
    struct Row { Date d; uint32_t week, type, game; };
    std::vector<Row> rows = { { {FINAL, 1, thursday + 11, 1170}, last, 40, finalGame } };
    const Date dates[] = { {28, 1, thursday, 1170}, {27, 1, thursday + 1, 1170}, {12, 1, 1, 960}, {26, 12, 30, 1170}, {17, 1, 1, 720}, {25, 1, 1, 1200} };
    for (int i = 0; i < 6; i++) rows.push_back({ dates[i], last - (i < 2 ? 1 : 2), i < 2 ? 32u : 31u, Where(db, dates[i].bidx).game });
    const Date first[] = { {46, 12, saturday - 1, 1200}, {47, 12, saturday, 720}, {48, 12, saturday, 930}, {49, 12, saturday, 1170} };
    for (int i = 0; i < 4; i++) rows.push_back({ first[i], last - 3, 30, FIRST_GAME + i });
    // New rows go into the places of deleted ones, so all are made first and get their games in the order in which lookups find them.
    const uint32_t blank = 100;
    for (const Row& r : rows)
    {
        const Slot old = Where(db, r.d.bidx);
        if (r.game < FIRST_GAME) db.Run("delete from 'SCHD' where 'SEWN' = %d and 'SGNM' = %d", { old.week, old.game });
    }
    for (uint32_t i = 0; i < rows.size(); i++)
        if (uint32_t e = db.Run("insert into 'SCHD' set 'SEWN' = %d and 'SEWT' = %d and 'SGNM' = %d and 'GSTA' = %d and 'GHTG' = %d and 'GATG' = %d and 'GHSC' = %d"
            " and 'GASC' = %d and 'GTOD' = %d and 'GDAT' = %d and 'SGID' = %d and 'GFHU' = %d and 'CPCK' = %d and 'HPCK' = %d",
            { last, 40, blank + i, 1, NOBODY, NOBODY, 0, 0, 1200, 0, NOBODY, 0, ~0u, ~0u }))
            fprintf(stderr, "[playoff] no new game: error %u\n", e);
    for (const Row& r : rows)
    {
        db.Run("select 'SGNM' into %d from 'SCHD' where 'SGNM' >= %d", { db.Out(0, 0), blank });
        const uint32_t place = db.In(0);
        db.Run("select 'SGID' into %d from 'BOWL' where 'BIDX' = %d", { db.Out(0, NOBODY), r.d.bidx });
        const uint32_t stadium = r.d.bidx == FINAL ? site : db.In(0);
        const uint32_t weekday = Weekday(r.d.month == 1 ? year + 1 : year, r.d.month, r.d.day);
        db.Run("update 'SCHD' set 'SEWN' = %d and 'SEWT' = %d and 'SGNM' = %d and 'GTOD' = %d and 'GDAT' = %d and 'SGID' = %d where 'SGNM' = %d",
               { r.week, r.type, r.game, r.d.time, weekday, stadium, place });
        db.Run("update 'BOWL' set 'SEWN' = %d and 'SGNM' = %d and 'SGID' = %d where 'BIDX' = %d", { r.week, r.game, stadium, r.d.bidx });
        SetDate(db, r.d);
    }
    if (FcsInstalled(db))
    {
        for (uint32_t i = 0; i < 5; i++)                // the game has made rows for these as well
        {
            const Slot old = Where(db, FCS_BOWL + i);
            db.Run("delete from 'SCHD' where 'SEWN' = %d and 'SGNM' = %d and 'GHTG' = %d", { old.week, old.game, NOBODY });
            FcsClear(db, i);
        }
        NewSeed(db);
        if (last != fcs::FIRST_WEEK + 4) fprintf(stderr, "[fcs] the title games are not in the same week (%u)\n", last);
    }
    fprintf(stderr, "[playoff] %d: weeks %u to %u\n", year, last - 3, last);
}

// the bowls' teams, every week from week 7 to the title games
extern "C" PPC_FUNC(__imp__sub_829A7FE8);
PPC_FUNC(sub_829A7FE8)
{
    __imp__sub_829A7FE8(ctx, base);
    Db db(ctx, base);
    db.Run("select 'SEWN' into %d from 'SEAI'", { db.Out(0, 0) });
    if (db.In(0) >= 7 && Active(db)) Select(db);
}

// The game counts only the games in its own schedule, so an FCS opponent came with the record 0-1 or so: give all of them their whole season.
// week: those before it are over
void FcsRecords(Db& db, uint32_t week)
{
    if (!fcs::Loaded()) return;
    const uint32_t full = Full(db);
    const fcs::Bracket b = FcsPlay(db, week, full);
    for (const auto& [team, e] : b.season)
    {
        if (team == full) continue;
        const auto l = b.league.find(team);
        const fcs::Entry in = l == b.league.end() ? fcs::Entry{} : l->second;
        db.Run("update 'TEAM' set 'TSWI' = %d and 'TSLO' = %d and 'tscw' = %d and 'tscl' = %d where 'TGID' = %d and 'TTYP' = %d",
               { uint32_t(e.wins), uint32_t(e.losses), uint32_t(in.wins), uint32_t(in.losses), team, 1 });
    }
}

// the end of week r3
extern "C" PPC_FUNC(__imp__sub_82A09BA8);
PPC_FUNC(sub_82A09BA8)
{
    const uint32_t week = ctx.r3.u32;
    __imp__sub_82A09BA8(ctx, base);
    Db db(ctx, base);
    if (week >= 17 && Active(db)) Advance(db, week);
    if (week + 1 >= fcs::FIRST_WEEK && Active(db)) FcsNext(db, week + 1);
    if (week < fcs::FIRST_WEEK + fcs::ROUNDS) FcsRecords(db, week + 1);     // (not in the off-season: the game clears them for the new year)
}

// A game of the Dynasty is set up. When it is one to be played (829FC3E0), the records are made right here too: a save from before has the old ones.
extern "C" PPC_FUNC(__imp__sub_829F93A0);
PPC_FUNC(sub_829F93A0)
{
    if (ctx.lr == 0x829FC4D0)
    {
        Db db(ctx, base);
        db.Run("select 'SEWN' into %d from 'SEAI'", { db.Out(0, 0) });
        FcsRecords(db, db.In(0));
    }
    __imp__sub_829F93A0(ctx, base);
}

// the bowl that is being played; the first round is played at home, like any game
extern "C" PPC_FUNC(__imp__sub_829A8B88);
PPC_FUNC(sub_829A8B88)
{
    __imp__sub_829A8B88(ctx, base);
    if (ctx.r3.u32 >= 46 && ctx.r3.u32 <= 54) ctx.r3.u64 = 45;
}

// The round's name (or the bowl's) on the screens before a match. The mod's TV banners have a fixed title there, its match-up screens none.
PPC_FUNC(sub_8290B2C0);
namespace
{
constexpr const char* TITLE = "ESPN COLLEGE FOOTBALL";

// of the Dynasty game that is about to be played; empty if it is not one of the postseason
std::string Occasion(Db& db)
{
    PPCContext c = db.ctx;
    c.r1.u64 = db.frame;
    sub_8290B2C0(c, db.base);
    if (c.r3.u32 != 2 && c.r3.u32 != 20) return {};     // Dynasty, online Dynasty
    db.Run("select 'SEWN' into %d from 'SEAI'", { db.Out(0, 255) });
    const uint32_t week = db.In(0);
    db.Run("select 'SGNM' into %d from 'GINF'", { db.Out(0, 255) });
    const uint32_t game = db.In(0);
    if (game == 255) return {};
    memset(host::Ptr(db.out), 0, 64);
    db.Run("select 'BNME' into $ from 'BOWL' where 'SEWN' = %d and 'SGNM' = %d", { db.out, week, game });
    std::string name((const char*)host::Ptr(db.out), strnlen((const char*)host::Ptr(db.out), 63));
    for (char& ch : name) ch = char(toupper(uint8_t(ch)));
    return name;
}
}

// a text of a banner (r6) on its way to the screen
extern "C" PPC_FUNC(__imp__sub_835E6868);
PPC_FUNC(sub_835E6868)
{
    if (!ctx.r6.u32 || strcmp((const char*)host::Ptr(ctx.r6.u32), TITLE)) { __imp__sub_835E6868(ctx, base); return; }
    Db db(ctx, base);
    const std::string name = Occasion(db);
    if (name.empty()) { __imp__sub_835E6868(ctx, base); return; }
    strcpy((char*)host::Ptr(db.out), name.c_str());
    PPCContext c = ctx;
    c.r1.u64 = db.frame; c.r6.u64 = db.out;
    __imp__sub_835E6868(c, base);
    ctx.r3 = c.r3;
}

// --- the A button in ESPN's list ---
namespace
{
// The menu names the row only a moment after the focus has moved there, but A opens the page at once: pressed in between, the row before
// decided which of the three pages came. So in ESPN's list A waits until the row is named (at most LONGEST ms after the move).
constexpr int64_t LONGEST = 600, SAME_FRAME = 40;
std::atomic<bool> g_espn{ false };
std::atomic<int64_t> g_moved{ 0 };                      // when the focus moved to a row not named yet; 0: it is known
int64_t Now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
}

bool host::MenuBusy()
{
    const int64_t moved = g_moved;
    return g_espn && moved && Now() - moved < LONGEST;
}
void host::MenuKey(uint32_t key)
{
    if (key == 0x5810 || key == 0x5811 || key == 0x5820 || key == 0x5821) { if (g_espn) g_moved = Now(); }     // up, down
    else if (key == 0x5812 || key == 0x5813 || key == 0x5822 || key == 0x5823) g_espn = false;                    // another tab
}

// The menus' scripts call the game: the match-up screen opens and closes, so do the pages of the loading screen (ratings, players, injuries)
void host::ScriptCall(PPCContext& ctx, uint8_t* base, const char* name)
{
    portal::ScriptCall(ctx, base, name);
    if (!strcmp(name, "GetListArticles")) { g_espn = true; g_moved = Now(); }     // ESPN's tab opens
    else if (!strcmp(name, "GameOnScreenExit")) g_espn = false;
    if (!strcmp(name, "InitializeTeamSelect") || !strcmp(name, "GetDynamicPanelEnums")) { Db db(ctx, base); bracket::Label(Occasion(db)); }
    else if (!strcmp(name, "ShutdownTeamSelect") || !strcmp(name, "AllowTransitionFromLoadingScreen")) bracket::Label({});
}

// Does this stadium (r3) have a field painted for its bowl? The rows of the playoff games are copies of a bowl that has one, but they are
// played on the school's own field; the game then looked for paint that is not there and drew neither grass nor lines.
extern "C" PPC_FUNC(__imp__sub_838B30B0);
PPC_FUNC(sub_838B30B0)
{
    Db db(ctx, base);
    db.Run("select count(*) into %d from 'BOWL' where 'SGID' = %d and 'SWPE' = %d and 'BIDX' < %d", { db.Out(0, 0), ctx.r3.u32, 1, FIRST[0].bidx });
    ctx.r3.u64 = db.In(0) != 0;
}

// Is the home team in its own stadium? If not, the field's code wants the bowl's paint as well. The FCS title game and schools without a stadium have none, so they get the stadium's own field.
namespace { thread_local bool g_field = false; }
extern "C" PPC_FUNC(__imp__sub_8261C390);
PPC_FUNC(sub_8261C390)
{
    g_field = true;
    __imp__sub_8261C390(ctx, base);
    g_field = false;
}
extern "C" PPC_FUNC(__imp__sub_8295E638);
PPC_FUNC(sub_8295E638)
{
    __imp__sub_8295E638(ctx, base);
    if (!g_field || ctx.r3.u32) return;
    Db db(ctx, base);
    db.Run("select 'GHTG' into %d and 'GATG' into %d from 'GINF'", { db.Out(0, NOBODY), db.Out(1, NOBODY) });
    const uint32_t home = db.In(0), away = db.In(1);
    db.Run("select count(*) into %d from 'SCHD' where 'SEWN' = %d and 'SGNM' = %d and 'GHTG' = %d and 'GATG' = %d", { db.Out(0, 0), fcs::FIRST_WEEK + 4, FCS_GAME + 4, home, away });
    if (db.In(0)) { ctx.r3.u64 = 1; return; }
    // nor is there paint for a school without a stadium (1023, most FCS ones) at home, unless the stadium has a bowl's
    db.Run("select 'SGID' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 0), home });
    if (db.In(0) != 1023) return;
    db.Run("select 'SGID' into %d from 'GINF'", { db.Out(0, 0) });
    const uint32_t stadium = db.In(0);
    db.Run("select count(*) into %d from 'BOWL' where 'SGID' = %d and 'SWPE' = %d and 'BIDX' < %d", { db.Out(0, 0), stadium, 1, FIRST[0].bidx });
    if (!db.In(0)) ctx.r3.u64 = 1;
}

// --- the screens --------------------------------------------------------------------------------------------------------
namespace
{
constexpr uint32_t BOWL_GAMES = 14, BRACKET = 1022, FCS_BRACKET = 1021;      // (teams that do not exist)
bool g_showPlayoff = false, g_showBracket = false, g_showFcs = false;
constexpr uint32_t POLL_PAGE = 38, DIALOG = 386;
std::map<uint32_t, uint32_t> g_poll;                    // while the FCS poll is open: school -> place
}

// All three rows open the bowl page; the playoff's has no team, and the bracket is a picture over the playoff's. The menu names the row that gets the focus (GetListTopicStoryInfo: page, team).
void host::MenuFocus(PPCContext& ctx, uint8_t* base, uint32_t call, uint32_t argument, uint32_t value)
{
    static uint32_t team = 0;
    if (call) ScheduleFocus(ctx, base, (const char*)Ptr(call), argument, value);
    if (call) portal::Focus(ctx, base, (const char*)Ptr(call), argument, value);
    if (call && argument == 0 && value != POLL_PAGE && value != DIALOG && !strcmp((const char*)Ptr(call), "GameOnScreenEnter")) g_poll.clear();
    if (!call || strcmp((const char*)Ptr(call), "GetListTopicStoryInfo")) return;
    if (argument == 1) team = value;
    else if (argument == 0)
    {
        g_showBracket = value == BOWL_GAMES && team == BRACKET;
        g_showFcs = value == BOWL_GAMES && team == FCS_BRACKET;
        g_showPlayoff = g_showBracket || g_showFcs || (value == BOWL_GAMES && team == NOBODY);
        if (const int64_t moved = g_moved; moved && Now() - moved >= SAME_FRAME)
        {
            if (getenv("NCAA_UILOG")) fprintf(stderr, "[playoff] row named after %d ms\n", int(Now() - moved));
            g_moved = 0;
        }
        g_espn = true;
        bracket::Hide();                                // back in the menu
        bracket::Label({});
    }
}


// ESPN in the Dynasty menu: rows for the playoff below the Top 25 polls
extern "C" PPC_FUNC(__imp__sub_825D3FE0);
PPC_FUNC(sub_825D1678); PPC_FUNC(sub_8290AB30);
PPC_FUNC(sub_825D3FE0)
{
    constexpr uint32_t SIZE = 48, SCREEN = 32;
    const uint32_t list = ctx.r3.u32 + 20;
    __imp__sub_825D3FE0(ctx, base);
    Db db(ctx, base);
    if (!Active(db)) return;
    uint32_t begin = host::Load32(list), end = host::Load32(list + 4), at = 0;
    for (uint32_t p = begin; p < end; p += SIZE)        // the playoff's pages take its place
        if (!strcmp((const char*)base + p, "BCS Rankings"))
        {
            memmove(base + p, base + p + SIZE, end - p - SIZE);
            host::Store32(list + 4, end -= SIZE);
            break;
        }
    if (Read(db, FIRST[0].bidx).home == NOBODY) return;
    for (uint32_t p = begin; p < end; p += SIZE) if (host::Load32(p + SCREEN) == 38) at = p - begin + SIZE;
    if (!at) return;
    static const struct { const char* name; uint32_t team; } ROWS[] = { { "College Football Playoff", NOBODY }, { "Playoff Bracket", BRACKET }, { "FCS Playoff Bracket", FCS_BRACKET } };
    for (int i = 0; i < (!bracket::Available() ? 1 : FcsInstalled(db) ? 3 : 2); i++, at += SIZE)
    {
        uint8_t row[SIZE];
        memcpy(row, base + begin + at - SIZE, SIZE);
        memset(row, 0, 32);
        strcpy((char*)row, ROWS[i].name);
        memcpy(base + db.out, row, SIZE);
        host::Store32(db.out + SCREEN, BOWL_GAMES);
        host::Store32(db.out + 40, ROWS[i].team);
        PPCContext c = ctx;
        c.r1.u64 = db.frame; c.r3.u64 = list; c.r4.u64 = db.out;
        sub_825D1678(c, base);
        begin = host::Load32(list); end = host::Load32(list + 4);
        std::rotate(base + begin + at, base + end - SIZE, base + end);
    }
}

// The bracket (bracket.cpp) as it stands in the Dynasty
namespace
{
std::string Name(Db& db, uint32_t team)
{
    PPCContext c = db.ctx;
    c.r1.u64 = db.frame; c.r3.u64 = team; c.r4.u64 = db.out; c.r5.u64 = 23;
    sub_8290AB30(c, db.base);
    return std::string((const char*)host::Ptr(db.out), strnlen((const char*)host::Ptr(db.out), 23));
}

void ShowBracket(Db& db)
{
    bracket::Page page;
    db.Run("select 'SEWN' into %d and 'SSYE' into %d from 'SEAI'", { db.Out(0, 0), db.Out(1, 0) });
    const uint32_t week = db.In(0), year = g_firstYear + db.In(1);

    // the places of a game's two teams and of its winner, as in bracket::Page
    static const struct { uint32_t bidx; int home, away, next; } games[] = {
        { 46, 7, 8, 12 }, { 48, 4, 11, 13 }, { 49, 6, 9, 14 }, { 47, 5, 10, 15 },
        { 12, 0, 12, 16 }, { 25, 3, 13, 17 }, { 26, 1, 14, 18 }, { 17, 2, 15, 19 },
        { 28, 16, 17, 20 }, { 27, 18, 19, 21 }, { FINAL, 20, 21, 22 } };
    uint32_t ids[23];
    std::fill(std::begin(ids), std::end(ids), NOBODY);
    int later[23][2] = {};                              // results after the one a place stands for
    bracket::Team* const places[23] = { &page.teams[0], &page.teams[1], &page.teams[2], &page.teams[3], &page.teams[4], &page.teams[5], &page.teams[6], &page.teams[7],
        &page.teams[8], &page.teams[9], &page.teams[10], &page.teams[11], &page.teams[12], &page.teams[13], &page.teams[14], &page.teams[15], &page.teams[16],
        &page.teams[17], &page.teams[18], &page.teams[19], &page.teams[20], &page.teams[21], &page.champion };
    int played = 0;
    for (const auto& b : games)
    {
        const Slot s = Where(db, b.bidx);
        db.Run("select 'GHTG' into %d and 'GATG' into %d and 'GSTA' into %d and 'GHSC' into %d and 'GASC' into %d from 'SCHD' where 'SEWN' = %d and 'SGNM' = %d",
               { db.Out(0, NOBODY), db.Out(1, NOBODY), db.Out(2, 0), db.Out(3, 0), db.Out(4, 0), s.week, s.game });
        uint32_t home = db.In(0), away = db.In(1);
        const uint32_t state = db.In(2); const int points[2] = { int(db.In(3)), int(db.In(4)) };
        if (home == NOBODY && b.home < 4 && points[0] > 0) { ids[b.home] = points[0]; continue; }       // waits for the first round
        if (home == NOBODY || away == NOBODY) continue;
        // which team is at home in the later rounds is up to Next(): go by the places filled so far
        const bool turned = ids[b.home] == away || ids[b.away] == home;
        int at[2] = { turned ? b.away : b.home, turned ? b.home : b.away };
        ids[at[0]] = home; ids[at[1]] = away;
        if (state != 2 && state != 3) continue;
        played++;
        places[at[0]]->score = points[0]; places[at[1]]->score = points[1];
        ids[b.next] = state == 3 ? home : away;
        for (int i = 0; i < 23; i++)                    // this result came after every place up to this game's own
            if (i != b.next && ids[i] != NOBODY && (ids[i] == home || ids[i] == away)) later[i][(ids[i] == home) != (state == 3)]++;
    }
    for (int i = 0; i < 23; i++)
    {
        if (ids[i] == NOBODY) continue;
        db.Run("select 'TLGL' into %d and 'TSWI' into %d and 'TSLO' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 255), db.Out(1, 0), db.Out(2, 0), ids[i] });
        places[i]->logo = db.In(0); places[i]->wins = std::max(0, int(db.In(1)) - later[i][0]); places[i]->losses = std::max(0, int(db.In(2)) - later[i][1]);
        places[i]->name = Name(db, ids[i]);
    }

    db.Run("select 'SGID' into %d and 'BMON' into %d and 'BDAY' into %d from 'BOWL' where 'BIDX' = %d", { db.Out(0, NOBODY), db.Out(1, 1), db.Out(2, 1), FINAL });
    const uint32_t stadium = db.In(0), month = db.In(1), day = db.In(2);
    auto text = [&](const char* q)
    {
        host::Store32(db.out, 0);
        db.Run(q, { db.out, stadium });
        return std::string((const char*)host::Ptr(db.out), strnlen((const char*)host::Ptr(db.out), 60));
    };
    page.city = text("select 'SCIT' into $ from 'STAD' where 'SGID' = %d");
    page.stadium = text("select 'SNAM' into $ from 'STAD' where 'SGID' = %d");
    if (played < 11) page.date = (month == 1 ? "January " : "December ") + std::to_string(day) + ", " + std::to_string(year + (month < 7));
    page.title = std::to_string(year) + " College Football Playoff";
    page.status = week < 17 ? "If the season ended today" : played < 4 ? "First Round" : played < 8 ? "Quarterfinals" : played < 10 ? "Semifinals" : played < 11 ? "National Championship" : "Final";
    bracket::Show(page);
}

// the first week whose FCS games are not over: in the playoff they all are when the player's is
uint32_t FcsWeek(Db& db)
{
    db.Run("select 'SEWN' into %d from 'SEAI'", { db.Out(0, 0) });
    const uint32_t week = db.In(0);
    if (week < fcs::FIRST_WEEK || week >= fcs::FIRST_WEEK + fcs::ROUNDS) return week;
    db.Run("select 'GSTA' into %d from 'SCHD' where 'SEWN' = %d and 'SGNM' = %d", { db.Out(0, 0), week, FCS_GAME + week - fcs::FIRST_WEEK });
    return db.In(0) == 2 || db.In(0) == 3 ? week + 1 : week;
}

void ShowFcs(Db& db)
{
    db.Run("select 'SSYE' into %d from 'SEAI'", { db.Out(0, 0) });
    const uint32_t year = g_firstYear + db.In(0), full = Full(db), week = FcsWeek(db);
    const fcs::Bracket b = FcsPlay(db, week, full);
    std::map<uint32_t, std::pair<int, bracket::Team>> teams;
    for (int i = 0; i < 24; i++)
    {
        bracket::Team t;
        db.Run("select 'TLGL' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 255), b.seeds[i].id });
        t.logo = db.In(0); t.wins = b.seeds[i].wins; t.losses = b.seeds[i].losses; t.name = Name(db, b.seeds[i].id);
        teams[b.seeds[i].id] = { i + 1, t };
    }
    bracket::Page24 page;
    bracket::Page24::Line* const rounds[] = { page.first, page.second, page.quarter, page.semi, page.final };
    int over = 0;
    for (int r = 0; r < fcs::ROUNDS; r++)
        for (int n = 0; n < fcs::GAMES_IN[r]; n++)
        {
            const fcs::Match& m = b.games[fcs::FIRST_OF[r] + n];
            const uint32_t ids[2] = { m.home, m.away };
            const int points[2] = { m.homeScore, m.awayScore };
            for (int side = 0; side < 2; side++)
            {
                if (ids[side] == NOBODY) continue;
                bracket::Page24::Line& l = rounds[r][2 * n + side];
                l.seed = teams[ids[side]].first; l.team = teams[ids[side]].second; l.team.score = points[side];
            }
            if (points[0] < 0) continue;
            over++;
            for (int side = 0; side < 2; side++) (points[side] > points[1 - side] ? teams[ids[side]].second.wins : teams[ids[side]].second.losses)++;
        }
    if (b.champion != NOBODY) page.champion = teams[b.champion].second;
    const uint32_t stadium = fcs::FinalStadium();
    host::Store32(db.out, 0);
    db.Run("select 'SNAM' into $ from 'STAD' where 'SGID' = %d", { db.out, stadium });
    page.place = std::string((const char*)host::Ptr(db.out), strnlen((const char*)host::Ptr(db.out), 60));
    page.date = "January " + std::to_string(DayOf(int(year) + 1, 1, 0, 4)) + ", " + std::to_string(year + 1);
    page.title = std::to_string(year) + " FCS Playoffs";
    page.status = week < fcs::FIRST_WEEK ? "If the season ended today" : over < 8 ? "First Round" : over < 16 ? "Second Round" : over < 20 ? "Quarterfinals"
        : over < 22 ? "Semifinals" : over < 23 ? "National Championship" : "Final";
    bracket::Show(page);
}
}

// the list of bowl games: with the first round, or the playoff alone
extern "C" PPC_FUNC(__imp__sub_8289AF28);
PPC_FUNC(sub_82CB22F0); PPC_FUNC(sub_82CB47D8); PPC_FUNC(sub_82CB2300); PPC_FUNC(sub_82CB2310);
PPC_FUNC(sub_8289AF28)
{
    Db db(ctx, base);
    if (!Active(db)) { __imp__sub_8289AF28(ctx, base); return; }
    if (g_showBracket) ShowBracket(db);
    if (g_showFcs) ShowFcs(db);
    static uint32_t text[2];
    if (!text[0])
        for (int i = 0; i < 2; i++)
        {
            std::string q = Db::Game("declare \x8a cursor for select * from 'BOWL' inner join 'SCHD' on ('SCHD'.'SGNM' = 'BOWL'.'SGNM' and 'SCHD'.'SEWN' = 'BOWL'.'SEWN') where \x90 and ");
            q.pop_back();
            q += Db::Game(i ? "(('BOWL'.'BIDX' >= 46 and 'BOWL'.'BIDX' <= 49) or 'BOWL'.'BIDX' = 39 or 'BOWL'.'BIDX' = 12 or 'BOWL'.'BIDX' = 17 or 'BOWL'.'BIDX' = 25 or 'BOWL'.'BIDX' = 26 or 'BOWL'.'BIDX' = 27 or 'BOWL'.'BIDX' = 28)"
                              : "('BOWL'.'BIDX' <= 32 or 'BOWL'.'BIDX' = 39 or 'BOWL'.'BIDX' >= 46)");
            q.pop_back();
            q += Db::Game(" order by 'BOWL'.'BMON' desc and 'BOWL'.'BDAY' asc and 'BOWL'.'GTOD' asc");
            text[i] = host::HeapAlloc(uint32_t(q.size() + 1));
            memcpy(base + text[i], q.c_str(), q.size() + 1);
        }
    const uint32_t self = ctx.r3.u32;
    PPCContext c = ctx;
    c.r1.u64 = db.frame;
    auto call = [&](PPCFunc* f) { c.r3.u64 = self; f(c, base); return c.r3.u32; };
    call(sub_82CB22F0);
    const uint32_t filter = call(sub_82CB47D8), cursor = call(sub_82CB2300);
    c.r3.u64 = c.r4.u64 = c.r5.u64 = 0;
    c.r6.u64 = text[g_showPlayoff]; c.r7.u64 = cursor; c.r8.u64 = filter;
    sub_8329BCA0(c, base);
    const uint32_t e = c.r3.u32;
    call(sub_82CB2310);
    ctx.r3.u64 = e == 0 || e == 20 || e == 21 || e == 23;
}

// "team vs team" in that list: what is known of games whose teams are not
extern "C" PPC_FUNC(__imp__sub_8281E6D0);
PPC_FUNC(sub_8275BCD0); PPC_FUNC(sub_8290AB30);
PPC_FUNC(sub_8281E6D0)
{
    const uint32_t row = ctx.r4.u32, to = ctx.r5.u32;
    Db db(ctx, base);
    __imp__sub_8281E6D0(ctx, base);
    if (!row || !to || !uint8_t(ctx.r3.u32) || host::Load32(to) > 1024 || !host::Load32(to) || !Active(db)) return;
    PPCContext c = ctx;
    c.r1.u64 = db.frame;
    c.r3.u64 = row; c.r4.u64 = 0x58444942; c.r5.u64 = db.Out(0, NOBODY); c.r6.u64 = 0;     // BIDX
    sub_8275BCD0(c, base);
    const uint32_t bidx = db.In(0);
    const auto quarter = std::find(std::begin(QUARTERS), std::end(QUARTERS), bidx);
    if (!Big(bidx) && bidx != FINAL) return;
    const Game g = Read(db, bidx);
    if (g.home != NOBODY) return;
    char text[96];
    if (quarter != std::end(QUARTERS))
    {
        if (g.waiting == 0 || g.waiting >= NOBODY) return;
        for (const FirstRound& f : FIRST)
            if (QUARTERS[f.quarter] == bidx)
            {
                c.r3.u64 = g.waiting; c.r4.u64 = db.out; c.r5.u64 = 23;
                sub_8290AB30(c, base);
                snprintf(text, sizeof text, "%.23s vs %u/%u winner", (const char*)host::Ptr(db.out), f.high, f.low);
            }
    }
    else strcpy(text, bidx == FINAL ? "Semifinal winners" : bidx == SEMIS[0] ? "Peach vs Rose winner" : "Fiesta vs Cotton winner");
    snprintf((char*)host::Ptr(host::Load32(to + 4)), host::Load32(to), "%s", text);
}

// "Advance Week": simulates week after week until the chosen one is reached or the week has games left for players
extern "C" PPC_FUNC(__imp__sub_825C95F8);
PPC_FUNC(sub_825C95F8)
{
    {
        Db db(ctx, base);
        db.Run("select 'SEWN' into %d from 'SEAI'", { db.Out(0, 0) });
        const uint32_t week = db.In(0);
        Leave(db);
        g_stop = false;
        g_canStop = Active(db) && week >= (Full(db) != NOBODY ? fcs::FIRST_WEEK - 1 : Where(db, FIRST[0].bidx).week);
    }
    __imp__sub_825C95F8(ctx, base);
    g_canStop = g_stop = false;
}
PPC_EXTERN_FUNC(sub_8291A6A8);                         // clears the match table
extern "C" PPC_FUNC(__imp__sub_829FFCA8);               // one game
PPC_FUNC(sub_829FFCA8)
{
    { Db db(ctx, base); Leave(db); }                    // (from the schedule page: "Sim to this Game")
    if (!g_stop) { __imp__sub_829FFCA8(ctx, base); return; }
    PPCContext c = ctx;                                 // a simulated game leaves "game in progress" set until the week is over: the
    c.r1.u64 = ctx.r1.u32 - 512;                        // next one would then be resumed instead of set up (no quarter length)
    sub_8291A6A8(c, base);
    base[0x83E8D8B3] = 1;                               // the game's own "stop here"
    ctx.r3.u64 = 0;
}
extern "C" PPC_FUNC(__imp__sub_829C12D8);               // how many games the week has left for players
PPC_FUNC(sub_829C12D8)
{
    __imp__sub_829C12D8(ctx, base);
    if (!g_stop) return;
    Db db(ctx, base);                                   // the simulation has taken the new games from the players: give them back
    for (uint32_t bidx = 0; bidx < FCS_BOWL + 5; bidx++)
    {
        const Game g = Big(bidx) || bidx == FINAL || bidx >= FCS_BOWL ? Read(db, bidx) : Game{};
        if (g.home != NOBODY && g.state < 2) Put(db, bidx, g.home, g.away);
    }
    ctx.r3.u64 = 1;
}

// --- the FCS poll: one more list on the page "Top 25 Polls" -----------------------------------------------------------
// The page has a table with the names of its lists (828DB078; CDSO: 0 Media, 1 Coaches, 2 Preseason, 3 BCS) and one with the teams, copied from TEAM
// when it opens (828D7DB8). For the list FCS_POLL the second one gets the FCS schools instead and is shown like the Media poll.
PPC_FUNC(sub_828D7DB8);
namespace
{
constexpr uint32_t FCS_POLL = 5, CDSO = 0x4F534443, TCRK = 0x4B524354;
std::string g_others, g_dropped;                        // the texts of "Others Receiving Votes"
uint32_t g_pollPage = 0;                                // the page (its object) whose teams are FCS schools now
thread_local uint32_t t_opening = 0;
thread_local bool t_names = false, t_opponent = false;
thread_local int t_away = -1;

void List(std::string& to, const std::string& text, size_t most) { if (to.size() + text.size() + 2 <= most) to += (to.empty() ? "" : ", ") + text; }

void FillPoll(Db& db, uint32_t page)
{
    const uint32_t table = host::Load32(page + 668);
    const uint32_t week = FcsWeek(db), full = Full(db);
    const fcs::Bracket now = FcsPlay(db, week, full), before = week ? FcsPlay(db, week - 1, full) : fcs::Bracket{};
    db.Run("select 'SEWN' into %d from 'SEAI'", { db.Out(0, 0) });
    if (db.In(0) != week) FcsRecords(db, week);             // the player's playoff game is over: the banner shows the records with this round
    std::map<uint32_t, uint32_t> old;
    for (size_t i = 0; i < 25 && i < before.poll.size(); i++) old[before.poll[i].id] = uint32_t(i + 1);
    g_poll.clear(); g_others.clear(); g_dropped.clear();
    db.Run("delete from # where 'TGID' >= %d", { table, 0 });
    for (size_t i = 0; i < now.poll.size(); i++)
    {
        const fcs::Vote& v = now.poll[i];
        const std::string name = Name(db, v.id);
        if (i >= 25)
        {
            if (v.points) List(g_others, name + " (" + std::to_string(v.points) + ")", 230);
            continue;
        }
        g_poll[v.id] = uint32_t(i + 1);
        const auto e = now.season.find(v.id);
        const auto last = now.last.find(v.id), next = now.next.find(v.id);
        const bool played = last != now.last.end(), plays = next != now.next.end();
        const fcs::Result l = played ? last->second : fcs::Result{ 0, NOBODY, NOBODY, 0, 0 }, n = plays ? next->second : fcs::Result{ 0, NOBODY, NOBODY, 0, 0 };
        strcpy((char*)host::Ptr(db.out), name.c_str());
        const uint32_t error = db.Run("insert into # set 'TGID' = %d and 'TDNA' = $ and 'TMRK' = %d and 'TMPP' = %d and 'TMPV' = %d and 'tmpp' = %d and 'TSWI' = %d and 'TSLO' = %d"
               " and 'GHSC' = %d and 'GASC' = %d and 'GFOT' = %d and 'GSTA' = %d and 'GHTG' = %d and 'PPTI' = %d and 'OGID' = %d and 'THOA' = %d",
               { table, v.id, db.out, uint32_t(i + 1), old.count(v.id) ? old[v.id] : 0, uint32_t(v.first), uint32_t(v.points),
                 uint32_t(e == now.season.end() ? 0 : e->second.wins), uint32_t(e == now.season.end() ? 0 : e->second.losses),
                 uint32_t(l.homeScore), uint32_t(l.awayScore), 0, played ? l.homeScore > l.awayScore ? 3u : 2u : 0u, l.home, l.home == v.id ? l.away : l.home,
                 n.home == v.id ? n.away : n.home, uint32_t(n.home == v.id) });
        if (error) fprintf(stderr, "[fcs] poll, place %zu: error %u\n", i + 1, error);
    }
    for (size_t i = 0; i < 25 && i < before.poll.size(); i++)
        if (!g_poll.count(before.poll[i].id)) List(g_dropped, Name(db, before.poll[i].id) + " (#" + std::to_string(i + 1) + ")", 230);
    g_pollPage = page;
}
}

// the names of the lists (r3: the page's object; +616 the table)
extern "C" PPC_FUNC(__imp__sub_828F1390);
PPC_FUNC(sub_828F1390)
{
    t_names = true;
    host::g_moreRows = 1;                               // it has room for the game's four
    __imp__sub_828F1390(ctx, base);
    host::g_moreRows = 0;
    t_names = false;
}
extern "C" PPC_FUNC(__imp__sub_828DB078);
PPC_FUNC(sub_828DB078)
{
    const uint32_t page = ctx.r3.u32;
    Db db(ctx, base);
    __imp__sub_828DB078(ctx, base);
    if (!FcsInstalled(db)) return;
    strcpy((char*)host::Ptr(db.out), "FCS");
    if (const uint32_t e = db.Run("insert into # set 'CDSN' = $ and 'CDSO' = %d", { host::Load32(page + 616), db.out, FCS_POLL })) fprintf(stderr, "[fcs] no list for the poll: error %u\n", e);
}
// Which of them are there depends on the week. In weeks 1 to 3 it is "no higher than Coaches": here "neither Preseason nor BCS".
extern "C" PPC_FUNC(__imp__sub_828ED1E8);
PPC_FUNC(sub_828ED1E8)
{
    if (t_names && ctx.r7.u32 == 0x10003 && ctx.r8.u32 == 1)
    {
        PPCContext c = ctx;
        c.r7.u64 = 0x10006; c.r8.u64 = 2;
        __imp__sub_828ED1E8(c, base);
        ctx.r7.u64 = 0x10006; ctx.r8.u64 = 3;
    }
    __imp__sub_828ED1E8(ctx, base);
}

// a list is opened (r3: the page's object); the first thing it does is to ask for the list's number
extern "C" PPC_FUNC(__imp__sub_828D3730);
PPC_FUNC(sub_828D3730)
{
    t_opening = ctx.r3.u32;
    __imp__sub_828D3730(ctx, base);
    t_opening = 0;
}
extern "C" PPC_FUNC(__imp__sub_82CB92A0);
PPC_FUNC(sub_82CB92A0)
{
    const uint32_t page = t_opening, value = ctx.r6.u32, field = ctx.r4.u32;
    Db db(ctx, base);
    __imp__sub_82CB92A0(ctx, base);
    if (!page || field != CDSO || !uint8_t(ctx.r3.u32)) return;
    t_opening = 0;
    if (host::Load32(value) == FCS_POLL)
    {
        host::Store32(value, 0);
        FillPoll(db, page);
    }
    else
    {
        g_poll.clear();
        if (g_pollPage != page) return;
        g_pollPage = 0;
        db.Run("delete from # where 'TGID' >= %d", { host::Load32(page + 668), 0 });
        PPCContext c = ctx;
        c.r1.u64 = db.frame; c.r3.u64 = page;
        sub_828D7DB8(c, base);
    }
}
extern "C" PPC_FUNC(__imp__sub_828D7DB8);
PPC_FUNC(sub_828D7DB8)
{
    if (ctx.r3.u32 == g_pollPage) g_pollPage = 0;       // a new page in the same place
    __imp__sub_828D7DB8(ctx, base);
}

// "last week": the game takes the "at" from this week's game (THOA). r4: the row
PPC_FUNC(sub_8275BCD0);
extern "C" PPC_FUNC(__imp__sub_828FB308);
PPC_FUNC(sub_828FB308)
{
    if (!g_poll.empty() && ctx.r4.u32)
    {
        Db db(ctx, base);
        auto field = [&](uint32_t name)
        {
            PPCContext c = ctx;
            c.r1.u64 = db.frame; c.r4.u64 = name; c.r5.u64 = db.Out(0, NOBODY); c.r6.u64 = 0;
            c.r3.u64 = ctx.r4.u32;
            sub_8275BCD0(c, base);
            return db.In(0);
        };
        t_away = field(0x47544847) == field(0x49545050);        // GHTG, PPTI
    }
    __imp__sub_828FB308(ctx, base);
    t_away = -1;
}
// an opponent's name (r4: team, r5: 0 "at") with its place, which is TCRK
extern "C" PPC_FUNC(__imp__sub_828113B0);
PPC_FUNC(sub_828113B0)
{
    if (t_away >= 0) ctx.r5.u64 = !t_away;
    t_opponent = !g_poll.empty();
    __imp__sub_828113B0(ctx, base);
    t_opponent = false;
}
extern "C" PPC_FUNC(__imp__sub_8290A938);
PPC_FUNC(sub_8290A938)
{
    const uint32_t field = ctx.r3.u32, out = ctx.r4.u32, team = ctx.r5.u32;
    __imp__sub_8290A938(ctx, base);
    if (!t_opponent || field != TCRK || !FcsSchool(team)) return;
    const auto p = g_poll.find(team);
    host::Store32(out, p == g_poll.end() ? 0 : p->second);
}

// what the menus show of a team (r4: where it goes, r5: team): here the banner over the list
extern "C" PPC_FUNC(__imp__sub_82749800);
PPC_FUNC(sub_82749800)
{
    const uint32_t to = ctx.r4.u32, team = ctx.r5.u32;
    PPCContext c = ctx;
    c.r1.u64 = Db(ctx, base).frame;
    __imp__sub_82749800(ctx, base);
    if (Records(team))
    {
        c.r3.u64 = to; c.r4.u64 = 0x820607EC; c.r5.u64 = 1;             // "is1A": the menu shows the record of those only
        (PPC_LOOKUP_FUNC(base, host::Load32(host::Load32(to) + 4)))(c, base);
    }
    const auto p = g_poll.find(team);
    if (p == g_poll.end()) return;
    const uint32_t functions = host::Load32(to);
    c.r3.u64 = to; c.r4.u64 = 0x8206087C; c.r5.u64 = p->second;         // "teamRank"
    (PPC_LOOKUP_FUNC(base, host::Load32(functions + 8)))(c, base);
    c.r3.u64 = to; c.r4.u64 = 0x820607E4; c.r5.u64 = 1;                 // "isTop25"
    (PPC_LOOKUP_FUNC(base, host::Load32(functions + 4)))(c, base);
}

// "Others Receiving Votes" (r4: list, r5: text, r6: size): those, and who has dropped out
namespace
{
bool PollText(PPCContext& ctx, const std::string& text)
{
    if (ctx.r4.u32 != FCS_POLL) return false;
    snprintf((char*)host::Ptr(ctx.r5.u32), ctx.r6.u32, "%s", text.empty() ? "None" : text.c_str());
    return true;
}
}
extern "C" PPC_FUNC(__imp__sub_825ACDB0);
PPC_FUNC(sub_825ACDB0) { if (!PollText(ctx, g_others)) __imp__sub_825ACDB0(ctx, base); }
extern "C" PPC_FUNC(__imp__sub_825ACFA0);
PPC_FUNC(sub_825ACFA0) { if (!PollText(ctx, g_dropped)) __imp__sub_825ACFA0(ctx, base); }

// "Strength of Schedule" on the page Custom Schedules (r4: team, r5: the table with its games): the average of what the opponents are worth, by
// their rank in the poll; 25 is an A+, more than 70 an F. The game counts every FCS school as 120. For a school that plays in the FCS the ranks are
// those among FCS schools; an FBS team has the one its rating would give it there.
PPC_FUNC(sub_82976F28);                                 // how hard it is to win in a team's stadium: 1 the hardest
extern "C" PPC_FUNC(__imp__sub_825AD228);
PPC_FUNC(sub_825AD228)
{
    const uint32_t team = ctx.r4.u32, table = ctx.r5.u32;
    Db db(ctx, base);
    if (Full(db) != team) { __imp__sub_825AD228(ctx, base); return; }
    db.Run("select 'SEWN' into %d from 'SEAI'", { db.Out(0, 0) });
    const std::vector<uint32_t> ranking = FcsPlay(db, db.In(0), team).ranking;
    auto rating = [&](uint32_t t) { db.Run("select 'TROV' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 60), t }); return db.In(0); };
    std::vector<uint32_t> ratings;
    for (uint32_t t : ranking) ratings.push_back(rating(t));
    int sum = 0, games = 0;
    for (uint32_t week = 0; week < fcs::FIRST_WEEK + fcs::ROUNDS; week++)
    {
        db.Run("select 'GHTG' into %d and 'GATG' into %d from # where 'SEWN' = %d and ('GHTG' = %d or 'GATG' = %d)",
               { db.Out(0, NOBODY), db.Out(1, NOBODY), table, week, team, team });
        const bool away = db.In(1) == team;
        const uint32_t other = db.In(away ? 0 : 1);
        if (other == NOBODY) continue;
        const auto place = std::find(ranking.begin(), ranking.end(), other);
        int rank = 1 + int(place - ranking.begin());
        if (place == ranking.end())
        {
            const uint32_t r = rating(other);
            rank = 1 + int(std::count_if(ratings.begin(), ratings.end(), [&](uint32_t x) { return x > r; }));
        }
        sum += rank <= 5 ? rank - 30 : rank <= 10 ? rank - 20 : rank <= 25 ? rank - 10 : std::min(rank, 90);      // (as the game does it)
        if (away)
        {
            PPCContext c = ctx;
            c.r1.u64 = db.frame;
            c.r3.u64 = other;
            sub_82976F28(c, base);
            sum -= c.r3.u32 >= 1 && c.r3.u32 <= 25 ? 20 : 10;
        }
        games++;
    }
    fprintf(stderr, "[fcs] schedule of %u: %d games, strength %d\n", team, games, games ? sum / games : 0);
    ctx.r3.s64 = games ? sum / games : 120;
}

// Quarter scores of a week and team (the banner over the list). In bowl weeks the game takes the week of "the team's bowl" instead of the
// one asked for, but a playoff team has several.
namespace { uint32_t g_scoreWeek = 0; }
extern "C" PPC_FUNC(__imp__sub_82722AE0);
PPC_FUNC(sub_82722AE0)
{
    g_scoreWeek = ctx.r5.u32;
    __imp__sub_82722AE0(ctx, base);
    g_scoreWeek = 0;
}
extern "C" PPC_FUNC(__imp__sub_82976748);
PPC_FUNC(sub_82976748)
{
    const uint32_t team = ctx.r3.u32, week = g_scoreWeek;
    __imp__sub_82976748(ctx, base);
    if (!week) return;
    Db db(ctx, base);
    db.Run("select count(*) into %d from 'SCHD' where 'SEWN' = %d and ('GHTG' = %d or 'GATG' = %d)", { db.Out(0, 0), week, team, team });
    if (db.In(0) && Active(db)) ctx.r3.u64 = week;
}

// The game of a team in a week (out: away, home, game). In bowl weeks the game searches all of them and takes the first one it finds.
extern "C" PPC_FUNC(__imp__sub_829B2F60);
PPC_FUNC(sub_829B2F60)
{
    constexpr uint32_t SCHD = 0x44484353;
    const uint32_t team = ctx.r3.u32, week = ctx.r4.u32, out[3] = { ctx.r5.u32, ctx.r6.u32, ctx.r7.u32 }, table = ctx.r9.u32;
    __imp__sub_829B2F60(ctx, base);
    if (week < 17 || table != SCHD) return;
    Db db(ctx, base);
    if (!Active(db)) return;
    if (db.Run("select 'GATG' into %d and 'GHTG' into %d and 'SGNM' into %d from 'SCHD' where 'SEWN' = %d and ('GHTG' = %d or 'GATG' = %d)",
               { db.Out(0, NOBODY), db.Out(1, NOBODY), db.Out(2, 255), week, team, team }) || db.In(2) == 255) return;
    for (int i = 0; i < 3; i++) if (out[i]) host::Store32(out[i], db.In(i));
}

// --- the FCS on the schedule pages (ESPN > "Scores/Schedules") ----------------------------------------------------------
// Two pages: a week's games by conference (35; data sources 60 the conferences, 109 the games) and a team's games (36; 1 the teams, 103 the
// games). Both read SCHD, the second one also TSCH, which has a row per team and week. The games among FCS schools are in neither: they are
// written there while such a list is shown (with numbers below 0) and taken out again when the page is left or a week is played.
PPC_FUNC(sub_82CB2308); PPC_FUNC(sub_82946028);
namespace
{
constexpr uint32_t BOWLS = 30;                          // SEWT, by which the week page chooses: the week, from the bowls on 30, 31, 32, 40
constexpr int GUEST = -128, LAST_GUEST = -2;            // their numbers (SGNM is a signed byte); the game's own ones are never below 0
constexpr uint32_t WEEK_PAGE = 35, TEAM_PAGE = 36, FCS_CONFERENCE = 17, ALL = 31, TOP_25 = 28, NO_GAME = 127, WEEKS = 14;
std::atomic<uint32_t> g_page{ 0 }, g_focus{ 0 };        // the menu's page, and the game (SGNM) that has the focus there
bool g_fcsList = false;                                 // the week page shows the FCS now, or did when the team page was opened
uint32_t g_week = 0, g_last[2] = { 0, 255 };            // the week of the game with the focus; week and game when the week page was left
bool g_records = false;                                 // this Dynasty has an FCS season, so the schools have records
struct Guest { fcs::Result game; int number; };
struct Visit { uint32_t team, other, week, number, home; };
std::vector<Guest> g_guests;                            // those rows of SCHD
std::vector<Visit> g_visits;                            // and of TSCH
std::recursive_mutex g_guestLock;                       // (the Dynasty is saved by another thread)

void TakeOut(Db& db)
{
    db.Run("delete from 'SCHD' where 'SGNM' < %d", { 0 });
    db.Run("delete from 'WQSC' where 'SGNM' < %d", { 0 });
    std::set<uint32_t> teams;
    for (const Visit& v : g_visits) if (teams.insert(v.team).second) db.Run("delete from 'TSCH' where 'TGID' = %d", { v.team });
}
void Leave(Db& db)
{
    std::lock_guard lock(g_guestLock);
    if (g_guests.empty() && g_visits.empty()) return;
    TakeOut(db);
    g_guests.clear(); g_visits.clear();
}

// a value the page wants its rows to have
bool Filter(Db& db, uint32_t source, uint32_t field, uint32_t& value)
{
    PPCContext c = db.ctx;
    c.r1.u64 = db.frame; c.r3.u64 = source;
    sub_82CB2308(c, db.base);
    if (!c.r3.u32) return false;
    const uint32_t holder = c.r3.u32, type = db.Out(0, 0), text = db.Out(1, 0);
    c = db.ctx;
    c.r1.u64 = db.frame; c.r3.u64 = holder; c.r4.u64 = field; c.r5.u64 = type; c.r6.u64 = text; c.r7.u64 = db.Out(2, 0);
    (PPC_LOOKUP_FUNC(db.base, host::Load32(host::Load32(holder) + 40)))(c, db.base);
    if (!uint8_t(c.r3.u32)) return false;
    const uint32_t v = db.In(1);
    switch (db.In(0))
    {
    case 0: value = v ? uint32_t(atoi((const char*)host::Ptr(v))) : 0; return v != 0;
    case 2: case 3: value = v; return true;
    case 4: { float f; memcpy(&f, &v, 4); value = uint32_t(int(f)); return true; }
    }
    return false;
}

// The games among FCS schools in a week; busy: who has a game of the Dynasty's own in it
std::vector<fcs::Result> Others(Db& db, const fcs::Bracket& season, uint32_t week)
{
    std::set<uint32_t> busy;
    for (uint32_t game = 0, missing = 0; game < NO_GAME && missing < 12; game++)
    {
        db.Run("select 'GHTG' into %d and 'GATG' into %d from 'SCHD' where 'SEWN' = %d and 'SGNM' = %d", { db.Out(0, NOBODY), db.Out(1, NOBODY), week, game });
        if (db.In(0) == NOBODY && db.In(1) == NOBODY) { missing++; continue; }
        missing = 0;
        busy.insert(db.In(0)); busy.insert(db.In(1));
    }
    std::vector<fcs::Result> games;
    for (const fcs::Result& r : season.others)
        if (r.week == week && (r.homeScore >= 0 || (!busy.count(r.home) && !busy.count(r.away)))) games.push_back(r);
    return games;
}
// a final score in touchdowns and field goals, spread over the quarters (the season is worked out without them)
std::array<int, 4> Quarters(int score, uint32_t seed)
{
    std::array<int, 4> q{};
    for (int first : { 0, 8, 6, 2, 16, 12, 4 })             // (what sevens and threes cannot make)
        for (int sevens = (score - first) / 7; score >= first && sevens >= 0; sevens--)
        {
            const int rest = score - first - 7 * sevens;
            if (rest % 3 || (rest > 12 && sevens)) continue;
            std::vector<int> plays(size_t(sevens), 7);
            plays.insert(plays.end(), size_t(rest / 3), 3);
            if (first) plays.push_back(first);
            for (int points : plays) { seed = seed * 1103515245 + 12345; q[seed >> 16 & 3] += points; }
            return q;
        }
    q[3] = score;
    return q;
}
bool PutIn(Db& db, const fcs::Result& r, int number)
{
    static constexpr uint32_t KICKOFFS[] = { 720, 780, 780, 840, 840, 900, 930, 1020, 1080, 1140 };
    const bool playoff = r.week >= fcs::FIRST_WEEK, final = r.week == fcs::FIRST_WEEK + fcs::ROUNDS - 1;
    db.Run("select 'SGID' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, NOBODY), r.home });
    const uint32_t stadium = final ? fcs::FinalStadium() : db.In(0);
    const uint32_t time = final ? 1170 : KICKOFFS[(r.home * 7 + r.away * 3 + r.week) % std::size(KICKOFFS)];
    const bool played = r.homeScore >= 0;
    const uint32_t e = db.Run("insert into 'SCHD' set 'SEWN' = %d and 'SEWT' = %d and 'SGNM' = %d and 'GSTA' = %d and 'GHTG' = %d and 'GATG' = %d and 'GHSC' = %d"
        " and 'GASC' = %d and 'GTOD' = %d and 'GDAT' = %d and 'SGID' = %d and 'GFHU' = %d and 'CPCK' = %d and 'HPCK' = %d",
        { r.week, playoff ? BOWLS : r.week, uint32_t(number), !played ? 1u : r.homeScore > r.awayScore ? 3u : 2u, r.home, r.away, uint32_t(played ? r.homeScore : 0),
          uint32_t(played ? r.awayScore : 0), time, final ? 0u : 5u, stadium, 0, ~0u, ~0u });
    if (!e && played)
    {
        const auto home = Quarters(r.homeScore, r.week * 977 + r.home), away = Quarters(r.awayScore, r.week * 977 + r.away);
        for (uint32_t i = 0; i < 4; i++)
            db.Run("insert into 'WQSC' set 'GHSC' = %d and 'GASC' = %d and 'GQTR' = %d and 'SGNM' = %d and 'SEWN' = %d", { uint32_t(home[i]), uint32_t(away[i]), i + 1, uint32_t(number), r.week });
    }
    if (e) fprintf(stderr, "[fcs] schedule, week %u: no room for %u at %u (error %u)\n", r.week, r.away, r.home, e);
    return !e;
}
bool Insert(Db& db, const fcs::Result& r, int number)
{
    if (!PutIn(db, r, number)) return false;
    g_guests.push_back({ r, number });
    return true;
}
void PutIn(Db& db, const Visit& v)
{
    if (const uint32_t e = db.Run("insert into 'TSCH' set 'TGID' = %d and 'OGID' = %d and 'SEWN' = %d and 'SGNM' = %d and 'THOA' = %d", { v.team, v.other, v.week, v.number, v.home }))
        fprintf(stderr, "[fcs] schedule of %u: error %u\n", v.team, e);
}
// Out and in again. The page remembers where its rows lie: new rows take the places that became free last, so after a first time in which the
// places may change, each row gets its own one back every time.
void PutBack(Db& db)
{
    for (const Guest& g : g_guests) PutIn(db, g.game, g.number);
    for (const Visit& v : g_visits) PutIn(db, v);
}
void Settle(Db& db) { TakeOut(db); PutBack(db); }
bool Records(uint32_t team) { const uint32_t page = g_page; return g_records && (page == WEEK_PAGE || page == TEAM_PAGE) && FcsSchool(team); }
fcs::Bracket Season(Db& db) { return FcsPlay(db, FcsWeek(db), Full(db)); }
}

// what the menu says: the page it is on (a question over it, DIALOG, is one too) and the game with the focus
static void ScheduleFocus(PPCContext& ctx, uint8_t* base, const char* call, uint32_t argument, uint32_t value)
{
    const bool enter = argument == 0 && !strcmp(call, "GameOnScreenEnter"), exit = argument == 0 && !strcmp(call, "GameOnScreenExit");
    const bool schedule = value == WEEK_PAGE || value == TEAM_PAGE;
    if (enter && schedule) { g_page = value; g_focus = 0; }     // (after a simulation nothing else says it)
    else if ((exit && schedule) || (enter && value != DIALOG))
    {
        g_page = 0; g_focus = 0;
        Db db(ctx, base);
        Leave(db);
    }
    else if (argument == 0 && !strcmp(call, "GameOnScreenEnumChange"))
    {
        g_last[0] = g_week; g_last[1] = g_page == WEEK_PAGE ? g_focus.load() : 255;
        g_page = value; g_focus = 0;
    }
    else if (!strcmp(call, "Global_GetGameInfoForWeekAndGame")) { if (argument == 1) g_focus = value; else if (argument == 0) g_week = value; }
}
// The Dynasty cannot play games among FCS schools: A does nothing on them
bool host::MenuDead() { const uint32_t page = g_page; return (page == WEEK_PAGE || page == TEAM_PAGE) && int(g_focus.load()) >= GUEST && int(g_focus.load()) <= LAST_GUEST; }

// the conferences to choose from (r3: the source; +888 its table): "FCS" behind All, Top 25 and one's own
extern "C" PPC_FUNC(__imp__sub_828EA0D8);
PPC_FUNC(sub_828EA0D8)
{
    if (g_page == WEEK_PAGE)
    {
        Db db(ctx, base);
        Leave(db); TakeOut(db);                             // (should there be any in the save)
        const uint32_t week = FcsWeek(db);
        if (week && week < fcs::FIRST_WEEK + fcs::ROUNDS && FcsInstalled(db)) FcsRecords(db, week);     // (a save from before has the old ones)
    }
    host::g_moreRows = g_page == WEEK_PAGE ? 1 : 0;
    __imp__sub_828EA0D8(ctx, base);
    host::g_moreRows = 0;
}
extern "C" PPC_FUNC(__imp__sub_828DDD80);
PPC_FUNC(sub_828DDD80)
{
    const uint32_t source = ctx.r3.u32;
    host::g_moreRows = 0;
    __imp__sub_828DDD80(ctx, base);
    Db db(ctx, base);
    if (g_page != WEEK_PAGE || !FcsInstalled(db)) return;
    const uint32_t table = host::Load32(source + 888);
    db.Run("select 'CGID' into %d from # where 'CGID' != %d and 'CGID' != %d", { db.Out(0, ALL), table, ALL, TOP_25 });
    const uint32_t own = db.In(0);
    std::vector<uint32_t> others;                           // in the order they have there
    if (Full(db) != NOBODY) others.push_back(own);          // (the independents, where the full FCS school is: the FCS comes first)
    for (uint32_t c = 0; c < TOP_25; c++)
    {
        db.Run("select 'LGID' into %d from 'CONF' where 'CGID' = %d", { db.Out(0, 99), c });
        if (c != own && db.In(0) == 0) others.push_back(c);
    }
    // the rows are shown as they lie there, so each one moves a place down
    auto put = [&](uint32_t c, uint32_t place)
    {
        memset(host::Ptr(db.out), 0, 32);
        if (c == FCS_CONFERENCE) strcpy((char*)host::Ptr(db.out), "FCS");
        else db.Run("select 'CNAM' into $ from 'CONF' where 'CGID' = %d", { db.out, c });
        const uint32_t e = place == NOBODY ? db.Run("insert into # set 'CNAM' = $ and 'CGID' = %d", { table, db.out, c })
                                           : db.Run("update # set 'CNAM' = $ and 'CGID' = %d where 'CGID' = %d", { table, db.out, c, place });
        if (e) fprintf(stderr, "[fcs] list %u of the schedule: error %u\n", c, e);
    };
    uint32_t next = FCS_CONFERENCE;
    for (uint32_t c : others) { put(next, c); next = c; }
    put(next, NOBODY);
}

// The games of a week (r3: the source; +764 its table: a row for each of SCHD with the conferences of the two teams, as many as SCHD had)
extern "C" PPC_FUNC(__imp__sub_828B4BC8);
PPC_FUNC(sub_828B4BC8)
{
    Db db(ctx, base);
    Leave(db);
    __imp__sub_828B4BC8(ctx, base);
}
extern "C" PPC_FUNC(__imp__sub_828B5038);
PPC_FUNC(sub_828B5038)
{
    const uint32_t source = ctx.r3.u32, table = host::Load32(source + 764);
    Db db(ctx, base);
    uint32_t conference = ALL, week = NOBODY;
    if (g_page == WEEK_PAGE) Filter(db, source, 0x44494743, conference);        // CGID
    g_records = FcsInstalled(db);
    g_fcsList = conference == FCS_CONFERENCE && g_records;
    if (g_fcsList && Filter(db, source, 0x54574553, week))                      // SEWT
    {
        const uint32_t full = Full(db);
        std::lock_guard lock(g_guestLock);
        db.Run("delete from # where 'SGNM' < %d", { table, 0 });
        Leave(db);
        for (uint32_t w = 0; full != NOBODY && w < fcs::FIRST_WEEK + fcs::ROUNDS; w++)
        {
            db.Run("select 'SGNM' into %d from 'SCHD' where 'SEWN' = %d and ('GHTG' = %d or 'GATG' = %d)", { db.Out(0, 255), w, full, full });
            if (db.In(0) != 255) db.Run("update # set 'SBHP' = %d where 'SEWN' = %d and 'SGNM' = %d", { table, FCS_CONFERENCE, w, db.In(0) });
        }
        db.Run("delete from # where 'SBHP' != %d and 'SBAP' != %d", { table, FCS_CONFERENCE, FCS_CONFERENCE });      // room for the others
        int number = GUEST;
        const fcs::Bracket season = Season(db);
        const bool playoff = week == BOWLS;                 // all of its rounds
        for (uint32_t w = playoff ? fcs::FIRST_WEEK : week; w <= (playoff ? fcs::FIRST_WEEK + fcs::ROUNDS - 1 : week) && w < BOWLS; w++)
            for (const fcs::Result& r : Others(db, season, w))
            {
                if (number > LAST_GUEST || !Insert(db, r, number)) break;
                if (const uint32_t e = db.Run("insert into # set 'SEWN' = %d and 'SEWT' = %d and 'SGNM' = %d and 'TCRK' = %d and 'SBAP' = %d and 'SBHP' = %d and 'GFHU' = %d",
                                              { table, w, week, uint32_t(number), NO_GAME, FCS_CONFERENCE, FCS_CONFERENCE, 0 })) { fprintf(stderr, "[fcs] schedule, week %u: error %u\n", w, e); break; }
                number++;
            }
        Settle(db);
        fprintf(stderr, "[fcs] schedule, week %u: %d games among FCS schools\n", week, number - GUEST);
    }
    __imp__sub_828B5038(ctx, base);
}

// The teams to choose from (r3: the source; +612 its table). Coming from the FCS list, only its schools are there, the two of the
// game that had the focus first; otherwise they are behind the FBS teams.
extern "C" PPC_FUNC(__imp__sub_828F3A00);
PPC_FUNC(sub_828F3A00)
{
    host::g_moreRows = g_page == TEAM_PAGE ? uint32_t(fcs::Schools().size()) + 1 : 0;
    __imp__sub_828F3A00(ctx, base);
    host::g_moreRows = 0;
}
extern "C" PPC_FUNC(__imp__sub_828DD898);
PPC_FUNC(sub_828DD898)
{
    const uint32_t table = host::Load32(ctx.r3.u32 + 612);
    Db db(ctx, base);
    if (g_page != TEAM_PAGE || !FcsInstalled(db)) { __imp__sub_828DD898(ctx, base); return; }
    if (!g_fcsList) __imp__sub_828DD898(ctx, base);
    const uint32_t full = Full(db);
    PPCContext c = ctx;
    c.r1.u64 = db.frame;
    sub_82946028(c, base);
    const uint32_t own = c.r3.u32;                          // the player's team
    db.Run("select 'GHTG' into %d and 'GATG' into %d from 'SCHD' where 'SEWN' = %d and 'SGNM' = %d", { db.Out(0, NOBODY), db.Out(1, NOBODY), g_last[0], g_last[1] });
    const uint32_t home = db.In(0), away = db.In(1);
    std::vector<std::pair<std::string, uint32_t>> schools;
    if (g_fcsList && own != NOBODY) schools.push_back({ "", own });
    for (uint32_t t : fcs::Schools())
    {
        db.Run("select 'TTYP' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 0), t });
        if (t == own || (t == full ? !g_fcsList : db.In(0) != 1)) continue;       // (not 1: moved up)
        schools.push_back({ (!g_fcsList ? "" : t == home ? " 0" : t == away ? " 1" : "") + Name(db, t), t });
    }
    std::sort(schools.begin(), schools.end());
    for (size_t i = 0; i < schools.size(); i++)             // (they are shown as they lie there)
    {
        const uint32_t t = schools[i].second;
        db.Run("select 'CGID' into %d and 'DGID' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, FCS_CONFERENCE), db.Out(1, 30), t });
        const uint32_t conference = db.In(0), division = db.In(1);
        strcpy((char*)host::Ptr(db.out), Name(db, t).c_str());
        if (const uint32_t e = db.Run("insert into # set 'TGID' = %d and 'TDNA' = $ and 'TORD' = %d and 'CGID' = %d and 'DGID' = %d", { table, t, db.out, uint32_t(1000 + i), conference, division }))
        { fprintf(stderr, "[fcs] schedule: no school %u, error %u\n", t, e); break; }
    }
}

// The games of a team (vtable 8208F188): an FCS school gets the rows every FBS team has, one for each week
extern "C" PPC_FUNC(__imp__sub_82CB6DE0);
PPC_FUNC(sub_82CB6DE0)
{
    const uint32_t source = ctx.r3.u32;
    if (g_page == TEAM_PAGE && host::Load32(source) == 0x8208F188)
    {
        Db db(ctx, base);
        uint32_t team = NOBODY;
        Leave(db);
        if (Filter(db, source, 0x44494754, team) && team != NOBODY && FcsInstalled(db) && FcsSchool(team))       // TGID
        {
            db.Run("select 'TTYP' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 0), team });
            if (db.In(0) == 1)
            {
                const fcs::Bracket season = Season(db);
                std::lock_guard lock(g_guestLock);
                db.Run("delete from 'TSCH' where 'TGID' = %d", { team });
                for (uint32_t week = 0; week < WEEKS; week++)
                {
                    db.Run("select 'SGNM' into %d and 'GHTG' into %d and 'GATG' into %d from 'SCHD' where 'SEWN' = %d and ('GHTG' = %d or 'GATG' = %d)",
                           { db.Out(0, NO_GAME), db.Out(1, NOBODY), db.Out(2, NOBODY), week, team, team });
                    uint32_t number = db.In(0), home = db.In(1), away = db.In(2);
                    if (number == NO_GAME)
                        for (const fcs::Result& r : Others(db, season, week))
                            if ((r.home == team || r.away == team) && Insert(db, r, GUEST)) { number = uint32_t(GUEST); home = r.home; away = r.away; break; }
                    g_visits.push_back({ team, home == team ? away : home, week, number, uint32_t(home == team) });
                    PutIn(db, g_visits.back());
                }
                Settle(db);
            }
        }
    }
    __imp__sub_82CB6DE0(ctx, base);
}

// the opponent's record in a team's games: "---" for one from a conference that is not in the FBS
namespace { thread_local bool t_record = false; }
extern "C" PPC_FUNC(__imp__sub_828226C8);
PPC_FUNC(sub_828226C8)
{
    t_record = g_records && g_page == TEAM_PAGE;
    __imp__sub_828226C8(ctx, base);
    t_record = false;
}
extern "C" PPC_FUNC(__imp__sub_82945D00);
PPC_FUNC(sub_82945D00)
{
    __imp__sub_82945D00(ctx, base);
    if (t_record && ctx.r3.u32 == 1) ctx.r3.u64 = 0;
}

// the record of all opponents together (r3, r4: where wins and losses go, r5: team); the game leaves out the FCS schools
extern "C" PPC_FUNC(__imp__sub_829A1C30);
PPC_FUNC(sub_829A1C30)
{
    const uint32_t wins = ctx.r3.u32, losses = ctx.r4.u32, team = ctx.r5.u32;
    __imp__sub_829A1C30(ctx, base);
    if (!g_records || g_page != TEAM_PAGE) return;
    Db db(ctx, base);
    uint32_t w = 0, l = 0;
    for (uint32_t week = 0; week < WEEKS; week++)
    {
        db.Run("select 'OGID' into %d from 'TSCH' where 'TGID' = %d and 'SEWN' = %d", { db.Out(0, NOBODY), team, week });
        const uint32_t other = db.In(0);
        if (other == NOBODY) continue;
        db.Run("select 'TSWI' into %d and 'TSLO' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 0), db.Out(1, 0), other });
        w += db.In(0); l += db.In(1);
    }
    host::Store32(wins, w); host::Store32(losses, l);
}

// The Dynasty is written into its save file, or for the league's server (the other two): without the guests
template <class Write> static void WithoutGuests(PPCContext& ctx, uint8_t* base, Write write)
{
    std::lock_guard lock(g_guestLock);
    const bool guests = !g_guests.empty() || !g_visits.empty();
    if (guests) { Db db(ctx, base); TakeOut(db); }
    write(ctx, base);
    if (guests) { Db db(ctx, base); PutBack(db); fprintf(stderr, "[fcs] saved without the %zu games of the schedule page\n", g_guests.size()); }
}
extern "C" PPC_FUNC(__imp__sub_82878478);
PPC_FUNC(sub_82878478) { WithoutGuests(ctx, base, __imp__sub_82878478); }
extern "C" PPC_FUNC(__imp__sub_82909398);
PPC_FUNC(sub_82909398) { WithoutGuests(ctx, base, __imp__sub_82909398); }
extern "C" PPC_FUNC(__imp__sub_82948C80);
PPC_FUNC(sub_82948C80) { WithoutGuests(ctx, base, __imp__sub_82948C80); }
