// Road to Glory at an FCS school.
//
// As in a Dynasty only one FCS school can be a full team (mods/fcs_dynasty.py), but here nothing has to be made again: when the player signs
// (or moves there, see portal.cpp) the school gets its rows in the career's database, and the one he leaves loses them.
// Until then all 128 are only names in the lists: the wheel with the college choices (fcs_menu.cpp) and the walk-ons of signing day.
#include "fcs_career.h"
#include "query.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <vector>

PPC_FUNC(sub_829C6130); PPC_FUNC(sub_829814A8);                         // drops the roster's database, reads it
PPC_FUNC(sub_8328E690); PPC_FUNC(sub_8328ED18); PPC_FUNC(sub_829BB720); PPC_FUNC(sub_83295398);    // databases: make, find, close what reads it, drop
PPC_FUNC(sub_829CD2A8); PPC_FUNC(sub_829BB500);                         // a table of the game's files: open, close
PPC_FUNC(sub_8263A018); PPC_FUNC(sub_82674F60); PPC_FUNC(sub_82931C90);     // the career; how good he would be in college at position r4; how many of position r3 a depth chart has
PPC_FUNC(sub_8291D918);                                                 // counts the FBS teams

namespace
{
constexpr uint32_t ROAD_TO_GLORY = 20, NOBODY = 1023, INDEPENDENT = 5, GENERIC = 17, NO_DIVISION = 30, NO_PLACE = 511;
constexpr uint32_t LOOK = 211;                          // the team whose rows a school without any gets, as in mods/fcs_dynasty.py
constexpr uint32_t FIRST_COACH = 460;
constexpr uint32_t FBS = 0, SMALL = 1;

uint32_t Call(Db& db, PPCFunc* f, uint32_t r3, uint32_t r4 = 0, uint32_t r5 = 0)
{
    PPCContext c = db.ctx;
    c.r1.u64 = db.frame;
    c.r3.u64 = r3; c.r4.u64 = r4; c.r5.u64 = r5;
    f(c, db.base);
    return c.r3.u32;
}
constexpr uint32_t Id(const char* s) { return uint32_t(s[3]) << 24 | uint32_t(s[2]) << 16 | uint32_t(s[1]) << 8 | uint32_t(s[0]); }
constexpr uint32_t ASIDE = Id("FCSY"), PLST = Id("PLST");

void Forget(Db& db)
{
    if (!Call(db, sub_8328ED18, ASIDE)) return;
    Call(db, sub_829BB720, ASIDE);
    if (const uint32_t p = Call(db, sub_8328ED18, ASIDE)) Call(db, sub_83295398, p);
}
std::string Put(std::string q, const char* name, const char* aside = "")
{
    for (const auto& [mark, text] : { std::pair<const char*, const char*>{ "TTTT", name }, { "AAAA", aside } })
        for (size_t at; (at = q.find(mark)) != std::string::npos;) q.replace(at, 4, text);
    return q;
}
uint32_t Count(Db& db, const char* q, uint32_t a) { db.Run(q, { db.Out(0, 0), a }); return db.In(0); }

// the files with this school as a full team (0: none), and the roster read from them
bool Files(Db& db, uint32_t school)
{
    if (!host::SetFcsSchool(school)) return false;
    Call(db, sub_829C6130, 0);
    Call(db, sub_829814A8, 0);
    return true;
}
// a team sits at this place; who was there gets its old one
void Place(Db& db, uint32_t team, uint32_t type)
{
    db.Run("use 'DYND' select count(*) into %d from 'TEAM' where 'TTYP' = %d and 'TGID' != %d", { db.Out(0, 0), FBS, team });
    const uint32_t place = db.In(0);                    // right behind the other FBS teams, as in a new career
    db.Run("use 'DYND' select 'SLNU' into %d from 'STTM' where 'TGID' = %d", { db.Out(0, NO_PLACE), team });
    const uint32_t own = db.In(0);
    db.Run("use 'DYND' select 'TGID' into %d from 'STTM' where 'SLNU' = %d", { db.Out(0, NOBODY), place });
    const uint32_t other = db.In(0);
    if (type == FBS && own != place && own != NO_PLACE && other != NOBODY)
    {
        db.Run("use 'DYND' update 'STTM' set 'SLNU' = %d where 'TGID' = %d", { own, other });
        db.Run("use 'DYND' update 'STTM' set 'SLNU' = %d where 'TGID' = %d", { place, team });
    }
    db.Run("use 'DYND' update 'STTM' set 'TTYP' = %d and 'CGID' = %d and 'DGID' = %d where 'TGID' = %d", { type, type == FBS ? INDEPENDENT : GENERIC, NO_DIVISION, team });
}

// The school becomes a full team. The files have to be the ones with it
uint32_t In(Db& db, uint32_t school)
{
    Forget(db);
    db.Out(0, 0);
    Call(db, sub_8328E690, ASIDE, db.out);
    uint32_t bad = db.In(0);
    // the team, its players and their depth chart
    db.Run("use 'DYND' select maximum('TCRK') into %d and maximum('TMRK') into %d from 'TEAM' where 'TTYP' = %d", { db.Out(0, 138), db.Out(1, 138), FBS });
    const uint32_t rank = std::max(db.In(0), db.In(1)) + 1;
    for (const char* t : { "TEAM", "PLAY", "DCHT" })
    {
        bad |= db.Run(Put("use 'DYND' delete from 'TTTT' where 'TGID' = %d", t).c_str(), { school });
        bad |= db.Run(Put("use 'LEAG' insert into 'DYND'.'TTTT' * select * from 'TTTT' where 'TGID' = %d", t).c_str(), { school });
    }
    bad |= db.Run("use 'DYND' update 'TEAM' set 'TCRK' = %d and 'TMRK' = %d where 'TGID' = %d", { rank, rank, school });
    db.Run("use 'DYND' select 'SGID' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, NOBODY), school });
    const uint32_t stadium = db.In(0);
    bad |= db.Run("use 'DYND' delete from 'STAD' where 'SGID' = %d", { stadium });
    bad |= db.Run("use 'LEAG' insert into 'DYND'.'STAD' * select * from 'STAD' where 'SGID' = %d", { stadium });
    // the coaches: numbers nobody has in this career
    bad |= db.Run("use 'LEAG' select into 'FCSY'.'ZZA1' * from 'COCH' where 'TGID' = %d", { school });
    const bool work = Count(db, "use 'DYND' select count(*) into %d from 'CONT' where 'TGID' = %d", LOOK) != 0;
    const bool fame = Count(db, "use 'DYND' select count(*) into %d from 'CPRF' where 'CCID' >= %d", 0) != 0;
    db.Run("use 'DYND' select maximum('CNID') into %d from 'CONT'", { db.Out(0, 0) });
    uint32_t contract = db.In(0), next = FIRST_COACH;
    for (uint32_t job = 0; job < 3; job++)
    {
        db.Run("use 'FCSY' select 'CCID' into %d from 'ZZA1' where 'COPS' = %d", { db.Out(0, 0), job });
        const uint32_t was = db.In(0);
        db.Run("use 'DYND' select 'CCID' into %d from 'COCH' where 'TGID' = %d and 'COPS' = %d", { db.Out(0, 0), LOOK, job });
        const uint32_t like = db.In(0);
        if (!was) continue;
        while (Count(db, "use 'DYND' select count(*) into %d from 'COCH' where 'CCID' = %d", next)) next++;
        const uint32_t now = next++;
        const char* const own[] = { "ZZB1", "ZZB2", "ZZB3" }, * const skill[] = { "ZZC1", "ZZC2", "ZZC3" }, * const past[] = { "ZZD1", "ZZD2", "ZZD3" }, * const deal[] = { "ZZE1", "ZZE2", "ZZE3" };
        bad |= db.Run(Put("use 'LEAG' select into 'FCSY'.'AAAA' * from 'COCH' where 'CCID' = %d", "", own[job]).c_str(), { was });
        bad |= db.Run(Put("use 'LEAG' select into 'FCSY'.'AAAA' * from 'CSKL' where 'CCID' = %d", "", skill[job]).c_str(), { was });
        auto add = [&](const char* aside, const char* table)
        {
            bad |= db.Run(Put("use 'FCSY' update 'AAAA' set 'CCID' = %d", "", aside).c_str(), { now });
            bad |= db.Run(Put("use 'FCSY' insert into 'DYND'.'TTTT' * select * from 'AAAA'", table, aside).c_str(), {});
        };
        add(own[job], "COCH");
        add(skill[job], "CSKL");
        if (fame)
        {
            bad |= db.Run(Put("use 'DYND' select into 'FCSY'.'AAAA' * from 'CPRF' where 'CCID' = %d", "", past[job]).c_str(), { like });
            add(past[job], "CPRF");
        }
        if (work)
        {
            bad |= db.Run(Put("use 'DYND' select into 'FCSY'.'AAAA' * from 'CONT' where 'TGID' = %d and 'COPS' = %d", "", deal[job]).c_str(), { LOOK, job });
            bad |= db.Run(Put("use 'FCSY' update 'AAAA' set 'TGID' = %d and 'CNID' = %d", "", deal[job]).c_str(), { school, ++contract });
            add(deal[job], "CONT");
        }
        if (!job) bad |= db.Run("use 'DYND' update 'TEAM' set 'TMCP' = %d where 'TGID' = %d", { now, school });
    }
    // what every full team has: the schools' records, the needs at each position, the players drafted
    const struct { const char *name, *aside, *key; } LIKE[] = { { "RBKS", "ZZF1", "RCDM" }, { "TPDA", "ZZF2", "TGID" }, { "TPHS", "ZZF3", "TGID" } };
    for (const auto& t : LIKE)
    {
        const std::string key = std::string("'") + t.key + "' = %d";
        bad |= db.Run((Put("use 'DYND' delete from 'TTTT' where ", t.name) + key).c_str(), { school });
        bad |= db.Run((Put("use 'DYND' select into 'FCSY'.'AAAA' * from 'TTTT' where ", t.name, t.aside) + key).c_str(), { LOOK });
        bad |= db.Run((Put("use 'FCSY' update 'AAAA' set ", "", t.aside) + key).c_str(), { school });
    }
    const uint32_t text = db.text + 1200, none = text + 32;
    strcpy((char*)host::Ptr(text), "Not on record");
    host::Store32(none, 0);
    bad |= db.Run("use 'FCSY' update 'ZZF1' set 'RCDH' = $ and 'RCDO' = $ and 'RCDD' = %d", { text, none, 0 });
    bad |= db.Run("use 'FCSY' update 'ZZF3' set 'PDR1' = %d and 'PDR2' = %d and 'PDR3' = %d and 'PDRL' = %d", { 0, 0, 0, 0 });
    for (const auto& t : LIKE) bad |= db.Run(Put("use 'FCSY' insert into 'DYND'.'TTTT' * select * from 'AAAA'", t.name, t.aside).c_str(), {});
    // its places among the independents
    if (!Count(db, "use 'DYND' select count(*) into %d from 'SCRT' where 'TGID' = %d", school))
    {
        db.Run("use 'DYND' select minimum('SLNU') into %d from 'SCRT' where 'CGID' = %d and 'TGID' = %d", { db.Out(0, NO_PLACE), INDEPENDENT, 0 });
        if (const uint32_t at = db.In(0); at != NO_PLACE)
            bad |= db.Run("use 'DYND' update 'SCRT' set 'TGID' = %d and 'TIDR' = %d where 'CGID' = %d and 'SLNU' = %d", { school, school, INDEPENDENT, at });
    }
    Place(db, school, FBS);
    Forget(db);
    return bad;
}

// It is an opponent from the generic roster again. The files have to be ones without it
uint32_t Out(Db& db, uint32_t school)
{
    uint32_t bad = 0;
    db.Run("use 'DYND' select 'SGID' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, NOBODY), school });
    const uint32_t stadium = db.In(0);
    for (;;)                                            // the coaches
    {
        db.Run("use 'DYND' select 'CCID' into %d from 'COCH' where 'TGID' = %d", { db.Out(0, 0), school });
        const uint32_t coach = db.In(0);
        if (!coach) break;
        for (const char* t : { "COCH", "CSKL", "CPRF", "CONT" }) bad |= db.Run(Put("use 'DYND' delete from 'TTTT' where 'CCID' = %d", t).c_str(), { coach });
        if (Count(db, "use 'DYND' select count(*) into %d from 'COCH' where 'CCID' = %d", coach)) break;
    }
    // (the numbers of its players are team * 70 + 0..69; who has left has another one)
    for (const char* t : { "PSOF", "PSDE", "PSKI", "PSKP", "PSOL", "AAPL", "OSPA", "INJY", "HEIS" })
        bad |= db.Run(Put("use 'DYND' delete from 'TTTT' where 'PGID' >= %d and 'PGID' < %d", t).c_str(), { school * 70, school * 70 + 70 });
    for (const char* t : { "TEAM", "PLAY", "DCHT", "TPDA", "TPHS", "CONT" }) bad |= db.Run(Put("use 'DYND' delete from 'TTTT' where 'TGID' = %d", t).c_str(), { school });
    bad |= db.Run("use 'DYND' delete from 'RBKS' where 'RCDM' = %d", { school });
    bad |= db.Run("use 'LEAG' insert into 'DYND'.'TEAM' * select * from 'TEAM' where 'TGID' = %d", { school });
    bad |= db.Run("use 'DYND' update 'SCRT' set 'TGID' = %d and 'TIDR' = %d where 'TGID' = %d", { 0, 0, school });
    if (!Count(db, "use 'DYND' select count(*) into %d from 'TEAM' where 'SGID' = %d", stadium)) bad |= db.Run("use 'DYND' delete from 'STAD' where 'SGID' = %d", { stadium });
    Place(db, school, SMALL);
    return bad;
}

// nobody at the school may have the player's number
void Numbers(Db& db, uint32_t school, uint32_t player)
{
    db.Run("use 'DYND' select 'PJEN' into %d from 'PLAY' where 'PGID' = %d", { db.Out(0, 255), player });
    const uint32_t his = db.In(0);
    for (uint32_t i = 0; i < 70; i++)
    {
        const uint32_t other = school * 70 + i;
        db.Run("use 'DYND' select 'PJEN' into %d from 'PLAY' where 'PGID' = %d", { db.Out(0, 254), other });
        if (other == player || db.In(0) != his) continue;
        for (uint32_t d = 1; d < 100; d++)              // the nearest that is free
        {
            bool done = false;
            for (const int n : { int(his + d), int(his) - int(d) })
            {
                if (done || n < 1 || n > 99) continue;
                db.Run("use 'DYND' select count(*) into %d from 'PLAY' where 'TGID' = %d and 'PJEN' = %d", { db.Out(0, 1), school, uint32_t(n) });
                if (!db.In(0)) { db.Run("use 'DYND' update 'PLAY' set 'PJEN' = %d where 'PGID' = %d", { uint32_t(n), other }); done = true; }
            }
            if (done) break;
        }
    }
}
}

bool career::On(Db2 d)
{
    Db db(d.ctx, d.base);
    if (host::FcsSchools().empty() || !Call(db, sub_8328ED18, Id("DYND"))) return false;
    db.Run("use 'DYND' select 'MTYP' into %d from 'MOIN'", { db.Out(0, 0) });
    return db.In(0) == ROAD_TO_GLORY;
}
bool career::IsFcs(uint32_t team)
{
    const auto& all = host::FcsSchools();
    return std::any_of(all.begin(), all.end(), [&](const host::School& s) { return s.team == team; });
}
uint32_t career::Full(Db2 d)
{
    Db db(d.ctx, d.base);
    for (const host::School& s : host::FcsSchools())
    {
        db.Run("use 'DYND' select 'TTYP' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, SMALL), s.team });
        if (db.In(0) == FBS) return s.team;
    }
    return 0;
}

bool career::Exchange(Db2 d, uint32_t in, uint32_t out)
{
    const auto start = std::chrono::steady_clock::now();
    Db db(d.ctx, d.base);
    // (leaving for the FBS: the files without any; otherwise they are the newcomer's)
    if (!Files(db, in ? in : host::FcsSchool() == out ? 0 : host::FcsSchool())) return false;
    uint32_t bad = 0;
    if (out) bad |= Out(db, out);
    if (in) bad |= In(db, in);
    Call(db, sub_8291D918, 1);
    fprintf(stderr, "[career] FCS school %u comes, %u goes: errors %X, %lld ms\n", in, out, bad,
            (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    return true;
}

std::vector<std::vector<uint32_t>> career::Ratings(Db2 d, uint32_t position, uint32_t lastYear)
{
    Db db(d.ctx, d.base);
    std::vector<std::vector<uint32_t>> all;
    Call(db, sub_829CD2A8, 0, PLST);
    for (const host::School& s : host::FcsSchools())
    {
        std::vector<uint32_t>& r = all.emplace_back();
        for (uint32_t i = 0; i < 70; i++)
        {
            db.Run("select 'POVR' into %d and 'PPOS' into %d and 'PYEA' into %d from 'PLST' where 'PGID' = %d", { db.Out(0, 0), db.Out(1, 99), db.Out(2, 0), s.team * 70 + i });
            if (db.In(1) == position && db.In(2) <= lastYear) r.push_back(db.In(0));
        }
    }
    Call(db, sub_829BB500, 0, PLST);
    return all;
}

// --- the menus ----------------------------------------------------------------------------------------------------------
void career::Number(PPCContext& ctx, uint8_t* base, const char* name, uint32_t argument, uint32_t value)
{
    if (argument || host::FcsSchools().empty()) return;
    if (!strcmp(name, "GameOnScreenEnter") && value == 163)     // the career's menu: a loaded one may have another school than the files
    {
        if (!On({ ctx, base })) return;
        if (const uint32_t full = Full({ ctx, base }); full && full != host::FcsSchool()) host::SetFcsSchool(full);
    }
    if (strcmp(name, "GameSetLegendSchool") || !On({ ctx, base })) return;
    const uint32_t full = Full({ ctx, base });
    if (!IsFcs(value) || full == value) return;
    if (!Exchange({ ctx, base }, value, full)) return;
    Db db(ctx, base);
    db.Run("use 'DYND' select 'PGID' into %d from 'LGPL'", { db.Out(0, 65535) });
    Numbers(db, value, db.In(0));
}

// "Generic", the conference of the FCS schools, in the lists of schools (table at +616)
static void Conference(PPCContext& ctx, uint8_t* base, uint32_t list)
{
    Db db(ctx, base);
    const uint32_t name = db.text + 1200;
    strcpy((char*)host::Ptr(name), "FCS");
    db.Run("update # set 'CNAM' = $ where 'CGID' = %d", { host::Load32(list + 616), name, GENERIC });
}
extern "C" PPC_FUNC(__imp__sub_8289FF48);
PPC_FUNC(sub_8289FF48)                                  // the college choices and the scholarships
{
    const uint32_t list = ctx.r3.u32;
    PPCContext before = ctx;
    __imp__sub_8289FF48(ctx, base);
    if (!host::FcsSchools().empty()) Conference(before, base, list);
}

// Signing day, the schools where he can walk on: all of the league "1A" (r3: the list, its table at +616)
extern "C" PPC_FUNC(__imp__sub_828B8420);
PPC_FUNC(sub_828B8420)
{
    const uint32_t list = ctx.r3.u32;
    PPCContext before = ctx;
    if (!career::On({ before, base })) { __imp__sub_828B8420(ctx, base); return; }
    Db db(before, base);
    const auto& schools = host::FcsSchools();
    auto league = [&](uint32_t to) { for (const host::School& s : schools) db.Run("use 'DYND' update 'TEAM' set 'LGID' = %d where 'TGID' = %d and 'TTYP' = %d", { to, s.team, SMALL }); };
    league(0);
    __imp__sub_828B8420(ctx, base);
    league(1);
    // where he would be in the depth chart: their players are not in the career
    const uint32_t me = Call(db, sub_8263A018, 0), table = host::Load32(list + 616);
    Conference(before, base, list);
    for (uint32_t position = 0; position < 21; position++)
    {
        db.Run("select count(*) into %d from # where 'PPOS' = %d", { db.Out(0, 0), table, position });
        if (!db.In(0)) continue;
        const auto all = career::Ratings({ before, base }, position, 3);
        const uint32_t rating = Call(db, sub_82674F60, me, position), last = std::max(1u, Call(db, sub_82931C90, position) & 0xFFFF) - 1;
        for (size_t i = 0; i < schools.size(); i++)
        {
            db.Run("select 'TTYP' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, FBS), schools[i].team });
            if (db.In(0) == FBS) continue;
            const uint32_t better = uint32_t(std::count_if(all[i].begin(), all[i].end(), [&](uint32_t r) { return r > rating; }));
            db.Run("update # set 'ddep' = %d where 'TGID' = %d and 'PPOS' = %d", { table, std::min(better, last), schools[i].team, position });
        }
    }
}

// The high school playoffs draw 15 opponents from the schools of the player's state (r4: where the first number goes, r5: how many) and never
// come to an end if it has fewer. The state is the one of the school chosen on the page before, or what an earlier career has left there.
extern "C" PPC_FUNC(__imp__sub_82661BA0);
PPC_FUNC(sub_82661BA0)
{
    constexpr uint32_t STATE = 256, NORTH_CAROLINA = 32, ENOUGH = 20;       // (schools have the numbers from 256 * state on)
    const uint32_t first = ctx.r4.u32, count = ctx.r5.u32;
    PPCContext before = ctx;
    __imp__sub_82661BA0(ctx, base);
    if (host::Load32(count) >= ENOUGH) return;
    fprintf(stderr, "[career] only %u high schools from %u on: North Carolina's instead\n", host::Load32(count), host::Load32(first));
    Db db(before, base);
    db.Run("select count(*) into %d from 'RCHT' where 'RCHD' >= %d and 'RCHD' < %d", { db.Out(0, 0), NORTH_CAROLINA * STATE, (NORTH_CAROLINA + 1) * STATE });
    if (db.In(0) < ENOUGH) return;
    host::Store32(first, NORTH_CAROLINA * STATE);
    host::Store32(count, db.In(0));
}
