// The FCS schools on the wheel "Choose your first job" of a new Dynasty, among the FBS teams.
//
// Only one of them at a time can be a full team (mods/fcs_dynasty.py), and which one it is changes the files the game reads (fs.cpp). So all
// of them are in the wheel's list, and the one whose job is taken gets its place then: the Dynasty is made once more with it, as it was when
// "Begin Dynasty" was pressed, and the game makes the coaches, contracts and schedule again. The wheel's contracts are numbers of our
// own (team and position), because the game's change with that.
//
// They are also in the list "Add Team" of Custom Conferences: one can move up to the FBS. On that page it only takes a free place of the
// conference (STTM); when the page is left, the Dynasty is made again with it as the full team, and it stays the one (see host::MovedUp).
#include "host.h"
#include "fcs_career.h"
#include "query.h"
#include "render.h"
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <vector>

PPC_FUNC(sub_825D1808); // changes the mode
PPC_FUNC(sub_825BF690); // leaves it
PPC_FUNC(sub_829C6130); // drops the roster's database
PPC_FUNC(sub_829814A8); // reads it if there is none
PPC_FUNC(sub_825C23A0); // on to the next stage of the season (r3: how often)
PPC_FUNC(sub_8290B448); // the stage
PPC_FUNC(sub_82593E28); // two teams change places (r4, r5; ids of no team are empty places): Custom Conferences
PPC_FUNC(sub_82935A88); PPC_FUNC(sub_82935220);         // a free place in conference r3, division r4 (r5: where to, 0: found); who is in place r3
PPC_FUNC(sub_8328E690); PPC_FUNC(sub_8328ED18); PPC_FUNC(sub_829BB720); PPC_FUNC(sub_83295398);    // databases: make, find, close what reads it, drop

namespace
{
constexpr uint32_t COLLEGES = 172;                     // the wheel with the college choices of a Road to Glory
constexpr uint32_t SETUP = 247, OFFER = 264, BUSY = 386, CONFERENCES = 179, BOWLS = 180;     // the menus' screens
constexpr uint32_t GENERIC = 17;                        // the conference all FCS teams are in
constexpr uint32_t CONTRACT = 1000000;                  // + 4 * team + position: the wheel's contracts
constexpr uint32_t MORE = 128;                          // rows
constexpr uint32_t NOBODY = 1023;
constexpr uint32_t INDEPENDENT = 5, NO_DIVISION = 30;
constexpr uint32_t FBS = 0, SMALL = 1, FREE = 9;        // STTM.TTYP: who has the place; FREE: nobody
constexpr uint32_t NO_PLACE = 511;                      // SLNU
constexpr uint32_t MOVED = 54;                          // the BOWL row whose BCR1 is 1 when the FCS school has moved up

struct { uint32_t manager = 0, a = 0, online = 0, b = 0, lastCoach = 0; bool edited = false; } g_mode;      // how the Dynasty was made
bool g_hiring = false;                                  // from Begin Dynasty until the contract is signed
bool g_again = false;                                   // the Dynasty is being made again
bool g_coach = false;                                   // the user has made a new coach
uint32_t g_first = 0;                                   // the FCS school that is a full team whoever gets hired; 0: none
uint32_t g_hired = 0;                                   // the one that is because of the wheel
uint32_t g_picked = NOBODY;                             // the team whose job was picked on the wheel
bool g_setup = false;                                   // a new Dynasty is being set up: before Begin Dynasty
uint32_t g_screen = 0;                                  // the page, not counting the one that is over others for a while (BUSY)
uint32_t g_up = 0;                                      // the FCS school that moves up; 0: none
struct Seat { uint32_t place = NO_PLACE, type = FREE, conference = 31, division = NO_DIVISION; };
struct Move { uint32_t team[2]; Seat seat[2]; };
std::vector<Move> g_moves;                              // in Custom Conferences, in order
uint32_t g_answer = NOBODY;                             // the team an answer to the menus is about, when it is made with another one's contract

uint32_t Call(Db& db, PPCFunc* f, uint32_t r3, uint32_t r4 = 0, uint32_t r5 = 0, uint32_t r6 = 0, uint32_t r7 = 0)
{
    PPCContext c = db.ctx;
    c.r1.u64 = db.frame;
    c.r3.u64 = r3; c.r4.u64 = r4; c.r5.u64 = r5; c.r6.u64 = r6; c.r7.u64 = r7;
    f(c, db.base);
    return c.r3.u32;
}
constexpr uint32_t Id(const char* s) { return uint32_t(s[3]) << 24 | uint32_t(s[2]) << 16 | uint32_t(s[1]) << 8 | uint32_t(s[0]); }
constexpr uint32_t DYNASTY = 2, LEAG = Id("LEAG"), ASIDE = Id("FCSX");

bool IsFcs(uint32_t team)
{
    for (const host::School& s : host::FcsSchools()) if (s.team == team) return true;
    return false;
}
// the FCS school that is a full team in the roster; 0: none
uint32_t InRoster(Db& db)
{
    for (const host::School& s : host::FcsSchools())
    {
        db.Run("use 'LEAG' select 'TTYP' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 1), s.team });
        if (db.In(0) == 0) return s.team;
    }
    return 0;
}
// a team's place in the conferences
Seat Sits(Db& db, uint32_t team)
{
    Seat s;
    db.Run("use 'DYND' select 'SLNU' into %d and 'TTYP' into %d and 'CGID' into %d and 'DGID' into %d from 'STTM' where 'TGID' = %d",
           { db.Out(0, s.place), db.Out(1, s.type), db.Out(2, s.conference), db.Out(3, s.division), team });
    return { db.In(0), db.In(1), db.In(2), db.In(3) };
}
bool There(Db& db, uint32_t team) { const Seat s = Sits(db, team); return s.place != NO_PLACE && s.type != FREE && s.type != SMALL; }
void Sit(Db& db, uint32_t place, uint32_t team, uint32_t type)
{
    db.Run("use 'DYND' update 'STTM' set 'TGID' = %d and 'TOID' = %d and 'TTYP' = %d where 'SLNU' = %d", { team, team, type, place });
}
// who has a free place there (free places have ids like teams)
uint32_t FreePlace(Db& db, uint32_t conference, uint32_t division)
{
    for (uint32_t d : { division, NO_DIVISION })
        if (!Call(db, sub_82935A88, conference, d, db.Out(0, NO_PLACE)) && db.In(0) != NO_PLACE) return Call(db, sub_82935220, db.In(0));
    db.Run("use 'DYND' select 'SLNU' into %d from 'STTM' where 'CGID' = %d and 'TTYP' = %d", { db.Out(0, NO_PLACE), conference, FREE });
    return db.In(0) != NO_PLACE ? Call(db, sub_82935220, db.In(0)) : NOBODY;
}
void Belongs(Db& db, uint32_t place, uint32_t conference, uint32_t division)
{
    db.Run("use 'DYND' update 'STTM' set 'CGID' = %d and 'DGID' = %d where 'SLNU' = %d", { conference, division, place });
}
// An FCS school that is no full team has a place among its own kind. To go to another one it is an independent for that moment. Returns the place.
Seat Invite(Db& db, uint32_t school)
{
    const Seat own = Sits(db, school);
    if (own.place == NO_PLACE) return own;
    Sit(db, own.place, school, FBS);
    Belongs(db, own.place, INDEPENDENT, NO_DIVISION);
    return own;
}
// all FCS schools but this one go back
void Dismiss(Db& db, uint32_t but)
{
    for (const host::School& s : host::FcsSchools())
    {
        if (s.team == but || !There(db, s.team)) continue;
        const uint32_t place = Sits(db, s.team).place;
        db.Run("use 'DYND' select 'SLNU' into %d and 'TGID' into %d from 'STTM' where 'CGID' = %d and 'TTYP' = %d", { db.Out(0, NO_PLACE), db.Out(1, NOBODY), GENERIC, FREE });
        const uint32_t own = db.In(0);
        uint32_t id = db.In(1);
        if (own == NO_PLACE)                            // the full team never had one
        {
            db.Run("use 'DYND' select maximum('TGID') into %d from 'STTM' where 'TTYP' = %d", { db.Out(0, 800), FREE });
            id = db.In(0) + 1;
        }
        Sit(db, place, id, FREE);
        if (own != NO_PLACE) Sit(db, own, s.team, SMALL);
    }
}
uint32_t LastCoach(Db& db) { db.Run("use 'DYND' select maximum('CCID') into %d from 'COCH'", { db.Out(0, 0) }); return db.In(0); }
void Forget(Db& db)
{
    if (!Call(db, sub_8328ED18, ASIDE)) return;
    Call(db, sub_829BB720, ASIDE);
    if (const uint32_t p = Call(db, sub_8328ED18, ASIDE)) Call(db, sub_83295398, p);
}

enum { COACH, EMPTY, RULES };                           // only the coach's rows; made with the first coach; takes the place of the row that is there
constexpr struct { const char *name, *aside; int kind; } TABLES[] = {
    { "COCH", "ZZX1", COACH }, { "CSKL", "ZZX2", COACH }, { "CPRF", "ZZX3", COACH }, { "CACP", "ZZX4", EMPTY }, { "CAPX", "ZZX5", EMPTY },
    { "CSKT", "ZZX6", EMPTY }, { "CSRD", "ZZX7", EMPTY }, { "GOPT", "ZZX8", RULES }, { "MOPT", "ZZX9", RULES } };
// What the pages for custom conferences and bowl tie-ins change besides the moves: names, rules and rivals, divisions, bowls. Nothing of an FCS school is in there.
constexpr struct { const char *name, *aside; } EDITS[] = { { "CSST", "ZZY2" }, { "CNFR", "ZZY3" }, { "DIVI", "ZZY4" }, { "BOWL", "ZZY5" } };
std::string Query(const char* a, const char* b, const char* c, const char* d, const char* e) { return std::string(a) + b + c + d + e; }

// all there is before Begin Dynasty is the user's coach and the rules
void Keep(Db& db)
{
    Forget(db);
    db.Out(0, 0);
    Call(db, sub_8328E690, ASIDE, db.out);
    uint32_t bad = db.In(0);
    g_coach = LastCoach(db) > g_mode.lastCoach;         // no: an existing one gets the job, later
    for (const auto& t : TABLES)
        if (g_coach || t.kind == RULES) bad |= db.Run(Query("use 'DYND' select into 'FCSX'.'", t.aside, "' * from '", t.name, "'").c_str(), {});
    if (g_mode.edited)
        for (const auto& t : EDITS) bad |= db.Run(Query("use 'DYND' select into 'FCSX'.'", t.aside, "' * from '", t.name, "'").c_str(), {});
    if (bad) fprintf(stderr, "[mods] the new Dynasty could not be kept: errors %X\n", bad);
}
// Begin Dynasty
void Save(Db& db)
{
    Keep(db);
    if (const uint32_t full = host::FcsSchool(); full && host::MovedUp(db.ctx, db.base, full)) g_up = full;       // (the launcher's school, moved)
    const char* launcher = getenv("NCAA_FCS");
    g_first = g_up ? g_up : host::FcsSchool() != g_hired ? host::FcsSchool() : launcher ? uint32_t(strtoul(launcher, nullptr, 10)) : 0;
    g_hiring = true;
    g_setup = false;
}

// That Dynasty once more, with another FCS school (0: none), up to where the wheel is
bool Again(Db& db, uint32_t school)
{
    const auto start = std::chrono::steady_clock::now();
    if (!host::SetFcsSchool(school)) return false;
    const auto mode = g_mode;
    const uint32_t stage = Call(db, sub_8290B448, 0);
    g_again = true;
    std::string text = "Setting up your Dynasty - please wait";
    for (const host::School& s : host::FcsSchools()) if (school == g_up && s.team == school) text = "Moving " + s.name + " up to the FBS - please wait";
    render::SetNotice(text);      // it takes some seconds on an empty page
    uint32_t bad = Call(db, sub_825BF690, mode.manager, 1);
    bad |= Call(db, sub_829C6130, 0);
    bad |= Call(db, sub_829814A8, 0);
    bad |= Call(db, sub_825D1808, mode.manager, DYNASTY, mode.a, mode.online, mode.b);
    const uint32_t full = InRoster(db), last = LastCoach(db);
    bad |= db.Run("use 'DYND' select 'OFNT' into %d from 'MOPT'", { db.Out(0, 0) });     // the team it starts with: the old one may be gone
    const uint32_t team = db.In(0);
    for (const auto& t : TABLES)
    {
        if (!g_coach && t.kind != RULES) continue;
        const std::string q = Query("use 'FCSX' insert into 'DYND'.'", t.name, "' * select * from '", t.aside, t.kind == COACH ? "' where 'CCID' > %d" : "'");
        if (t.kind == RULES) bad |= db.Run(Query("use 'DYND' delete from '", t.name, "'", "", "").c_str(), {});
        bad |= t.kind == COACH ? db.Run(q.c_str(), { mode.lastCoach }) : db.Run(q.c_str(), {});
    }
    bad |= db.Run("use 'DYND' update 'MOPT' set 'OFNT' = %d", { team });
    if (mode.edited)
    {
        for (const Move& m : g_moves)
        {
            uint32_t id[2];                             // free places are not numbered as before: any one there will do, also for an FCS school that is gone
            for (int i = 0; i < 2; i++) id[i] = m.seat[i].type != FREE && There(db, m.team[i]) ? m.team[i] : FreePlace(db, m.seat[i].conference, m.seat[i].division);
            if (id[0] != NOBODY && id[1] != NOBODY && (There(db, id[0]) || There(db, id[1]))) Call(db, sub_82593E28, 0, id[0], id[1]);
        }
        for (const auto& t : EDITS)
        {
            bad |= db.Run(Query("use 'DYND' delete from '", t.name, "'", "", "").c_str(), {});
            bad |= db.Run(Query("use 'FCSX' insert into 'DYND'.'", t.name, "' * select * from '", t.aside, "'").c_str(), {});
        }
    }
    if (g_up) bad |= db.Run("use 'DYND' update 'BOWL' set 'BCR1' = %d where 'BIDX' = %d", { school == g_up, MOVED });
    for (int i = 0; i < 4 && Call(db, sub_8290B448, 0) != stage; i++) Call(db, sub_825C23A0, 1);
    g_again = false;
    g_mode.lastCoach = last;
    g_hired = school;
    render::SetNotice("");
    fprintf(stderr, "[mods] the Dynasty was made again: FCS school %u (chosen %u), last coach %u after %u, stage %u (was %u), errors %X, %lld ms\n",
            full, school, LastCoach(db), mode.lastCoach, Call(db, sub_8290B448, 0), stage, bad, (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    return true;
}

// one of the two wheels is open that have all FCS schools (if one moved up, the Dynasty has no room for another)
bool Wheel() { return (g_hiring && !g_up) || (g_screen == COLLEGES && !g_hiring && !host::FcsSchools().empty()); }

bool Full(Db& db, uint32_t team)
{
    db.Run("select count(*) into %d from 'CONT' where 'TGID' = %d", { db.Out(0, 0), team });
    return db.In(0) != 0;
}
// any team that has contracts, for what is the same everywhere
uint32_t SomeTeam(Db& db) { db.Run("select minimum('TGID') into %d from 'CONT'", { db.Out(0, 0) }); return db.In(0); }
}

// Has this FCS school, a full team in this Dynasty, moved up to the FBS? In a conference it always has, as an independent it depends on how it came there.
bool host::MovedUp(PPCContext& ctx, uint8_t* base, uint32_t school)
{
    Db db(ctx, base);
    const Seat s = Sits(db, school);
    if (s.place == NO_PLACE || s.type == FREE || s.type == SMALL) return false;
    if (s.conference != INDEPENDENT) return true;
    db.Run("use 'DYND' select 'BCR1' into %d from 'BOWL' where 'BIDX' = %d", { db.Out(0, 0), MOVED });
    return db.In(0) == 1;
}

uint32_t host::MenuNumber(PPCContext& ctx, uint8_t* base, uint32_t call, uint32_t argument, uint32_t value)
{
    if (!call || FcsSchools().empty()) return value;
    const char* name = (const char*)Ptr(call);
    if (!argument && !strcmp(name, "GameOnScreenEnter"))
    {
        if (value == SETUP)
        {
            g_hiring = false;
            if (g_screen == CONFERENCES && g_up && g_up != FcsSchool() && g_mode.manager && !g_mode.online)      // the page with the lists is closed now
            {
                Db db(ctx, base);
                Keep(db);
                if (Again(db, g_up)) g_hired = 0;
            }
        }
        else if (value == CONFERENCES || value == BOWLS)
        {
            g_mode.edited = true;
            if (g_screen == SETUP) { g_setup = g_mode.manager != 0; g_hiring = false; }
        }
        else if (value == BUSY && g_mode.manager && !g_mode.online)
        {
            Db db(ctx, base);
            if (g_screen == SETUP) Save(db);                            // (twice when it asks first whether to use the name of another Dynasty)
            else if (g_hiring) { g_hiring = false; Forget(db); }        // signed
        }
        else if (value == OFFER && g_hiring && g_picked != NOBODY)      // not while the wheel is there: it reads the Dynasty's tables
        {
            if (const uint32_t school = IsFcs(g_picked) ? g_picked : g_first; school != FcsSchool()) { Db db(ctx, base); Again(db, school); }
            g_picked = NOBODY;
        }
        if (value != BUSY) g_screen = value;
    }
    if (value < CONTRACT || value >= CONTRACT + 4 * 1024) return value;
    Db db(ctx, base);
    uint32_t team = (value - CONTRACT) / 4;
    const uint32_t position = value & 3;
    if (g_hiring && !strcmp(name, "GetContractInfo")) g_picked = team;
    if (!Full(db, team))
    {
        if (!strcmp(name, "GetContractInfo")) g_answer = team;
        team = SomeTeam(db);
    }
    db.Run("select 'CNID' into %d from 'CONT' where 'TGID' = %d and 'COPS' = %d", { db.Out(0, 0), team, position });
    return db.In(0);
}

// --- the wheel's lists --------------------------------------------------------------------------------------------------
// The teams (r3: the list, its table at +608; r4: the most stars)
extern "C" PPC_FUNC(__imp__sub_8289D178);
PPC_FUNC(sub_8289D178)
{
    const uint32_t table = ctx.r3.u32 + 608, most = ctx.r4.u32;
    PPCContext before = ctx;
    __imp__sub_8289D178(ctx, base);
    if (!Wheel()) return;
    Db db(before, base);
    const uint32_t conference = db.text + 1200, user = conference + 16;
    strcpy((char*)host::Ptr(conference), "FCS");
    host::Store32(user, 0);
    uint32_t bad = 0;
    for (const host::School& s : host::FcsSchools())
    {
        if (s.team == host::FcsSchool()) continue;      // it is there already
        db.Run("select 'TPRX' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 1), s.team });
        if (const uint32_t stars = db.In(0); stars <= most)
            bad |= db.Run("insert into # set 'TGID' = %d and 'CNAM' = $ and 'PSun' = $ and 'TPRX' = %d", { host::Load32(table), s.team, conference, user, stars });
    }
    if (bad) fprintf(stderr, "[mods] FCS schools for the first job: errors %X\n", bad);
}
// Their table has a row per FBS team
namespace
{
bool Editing() { return g_setup && g_screen == CONFERENCES && !g_hiring && !g_mode.online && !host::FcsSchools().empty(); }
}
thread_local uint32_t host::g_moreRows = 0;
extern "C" PPC_FUNC(__imp__sub_828AA670);
PPC_FUNC(sub_828AA670)
{
    host::g_moreRows = Wheel() ? MORE : 0;
    __imp__sub_828AA670(ctx, base);
    host::g_moreRows = 0;
}
extern "C" PPC_FUNC(__imp__sub_8328E770);
PPC_FUNC(sub_8328E770)
{
    ctx.r6.u64 = ctx.r6.u32 + host::g_moreRows;
    __imp__sub_8328E770(ctx, base);
}
// Custom Conferences: the teams (+612: 1 only those in a conference, +616: only the users' or the others, +608: free places too, +609: in two tables)
extern "C" PPC_FUNC(__imp__sub_828E38E0);
PPC_FUNC(sub_828E38E0)
{
    host::g_moreRows = Editing() ? MORE : 0;
    __imp__sub_828E38E0(ctx, base);
    host::g_moreRows = 0;
}
extern "C" PPC_FUNC(__imp__sub_828DCA78);
PPC_FUNC(sub_828DCA78)
{
    if (!Editing()) { __imp__sub_828DCA78(ctx, base); return; }
    const uint32_t list = ctx.r3.u32;
    PPCContext before = ctx;
    Db db(before, base);
    const bool guest = g_up && g_up != host::FcsSchool();       // it has a place, but is no FBS team yet
    if (guest) db.Run("update 'TEAM' set 'TTYP' = %d where 'TGID' = %d", { 0, g_up });
    __imp__sub_828DCA78(ctx, base);
    if (guest) db.Run("update 'TEAM' set 'TTYP' = %d where 'TGID' = %d", { 1, g_up });
    if (host::Load32(list + 612) != 1 || host::Load32(list + 616) || host::Load32(list + 608) >> 16) return;
    // the list "Add Team"
    const uint32_t name = db.text + 1200;
    uint32_t bad = 0;
    for (const host::School& s : host::FcsSchools())
    {
        if (There(db, s.team)) continue;
        memset(host::Ptr(name), 0, 32);
        bad |= db.Run("select 'TDNA' into $ from 'TEAM' where 'TGID' = %d", { name, s.team });
        bad |= db.Run("insert into # set 'TGID' = %d and 'CGID' = %d and 'DGID' = %d and 'TDNA' = $", { host::Load32(list + 620), s.team, GENERIC, NO_DIVISION, name });
    }
    if (bad) fprintf(stderr, "[mods] FCS schools for Add Team: errors %X\n", bad);
}
// Can two teams (r4, r5) change places? An FCS school comes from a place of the independents.
extern "C" PPC_FUNC(__imp__sub_82593970);
PPC_FUNC(sub_82593970)
{
    uint32_t school = 0;
    for (uint32_t t : { ctx.r4.u32, ctx.r5.u32 }) if (Editing() && IsFcs(t)) school = t;
    PPCContext before = ctx;
    Db db(before, base);
    if (!school || There(db, school)) { __imp__sub_82593970(ctx, base); return; }
    const Seat own = Invite(db, school);
    __imp__sub_82593970(ctx, base);
    if (own.place == NO_PLACE) return;
    Sit(db, own.place, school, own.type);
    Belongs(db, own.place, own.conference, own.division);
}
// They do.
extern "C" PPC_FUNC(__imp__sub_82593E28);
PPC_FUNC(sub_82593E28)
{
    const uint32_t team[2] = { ctx.r4.u32, ctx.r5.u32 };
    PPCContext before = ctx;
    Db db(before, base);
    Seat own;
    if (!g_again && Editing())
    {
        for (uint32_t t : team)
            if (IsFcs(t) && !There(db, t))
            {
                Dismiss(db, t);                         // there is room for one
                own = Invite(db, t);
                g_up = t;
            }
        g_moves.push_back({ { team[0], team[1] }, { Sits(db, team[0]), Sits(db, team[1]) } });
    }
    __imp__sub_82593E28(ctx, base);
    if (own.place != NO_PLACE) Belongs(db, own.place, own.conference, own.division);       // kept free for its return
}
// All moves are taken back
extern "C" PPC_FUNC(__imp__sub_82593FA8);
PPC_FUNC(sub_82593FA8)
{
    PPCContext before = ctx;
    __imp__sub_82593FA8(ctx, base);
    g_moves.clear();
    if (!g_up) return;
    Db db(before, base);
    Dismiss(db, host::FcsSchool());
    g_up = 0;
}

// The conferences to look at only some of them (table at +608; r4: the division)
extern "C" PPC_FUNC(__imp__sub_828D98F0);
PPC_FUNC(sub_828D98F0)
{
    const uint32_t table = ctx.r3.u32 + 608;
    PPCContext before = ctx;
    __imp__sub_828D98F0(ctx, base);
    if (!Wheel() && !Editing()) return;
    Db db(before, base);
    const uint32_t name = db.text + 1200;
    strcpy((char*)host::Ptr(name), "FCS");
    db.Run("insert into # set 'CNAM' = $ and 'CGID' = %d", { host::Load32(table), name, GENERIC });
}
// a conference's name (r3; r4: the text, r5: its room)
extern "C" PPC_FUNC(__imp__sub_8291D418);
PPC_FUNC(sub_8291D418)
{
    const uint32_t text = ctx.r4.u32, room = ctx.r5.u32;
    const bool fcs = ctx.r3.u32 == GENERIC && room > 3 && (g_hiring || Wheel() || Editing() || career::On({ ctx, base }));
    __imp__sub_8291D418(ctx, base);
    if (fcs) strcpy((char*)host::Ptr(text), "FCS");
}
// The jobs of a team (r4) into r5, how many into r3: 76 bytes each, with its name, the position at +64, the contract at +68 and whether it is free at +72
extern "C" PPC_FUNC(__imp__sub_825A2100);
PPC_FUNC(sub_825A2100)
{
    if (!g_hiring) { __imp__sub_825A2100(ctx, base); return; }
    const uint32_t team = ctx.r4.u32, out = ctx.r5.u32;
    const bool full = [&] { Db db(ctx, base); if (Full(db, team)) return true; ctx.r4.u64 = SomeTeam(db); return false; }();
    __imp__sub_825A2100(ctx, base);
    for (uint32_t i = 0; i < ctx.r3.u32 && i < 3; i++)
    {
        const uint32_t job = out + 76 * i;
        host::Store32(job + 68, CONTRACT + 4 * team + (host::Load32(job + 64) & 3));
        if (!full) *(uint8_t*)host::Ptr(job + 72) = 1;
    }
}

// What the menus get to know about a contract: whose it is goes on to the page with the offer
extern "C" PPC_FUNC(__imp__sub_82E445D0);
PPC_FUNC(sub_82E445D0)
{
    g_answer = NOBODY;
    __imp__sub_82E445D0(ctx, base);
    g_answer = NOBODY;
}
// and about a conference (r5): "FCS" has no logo, it gets the one of the independents
namespace { thread_local bool g_noLogo = false; }
extern "C" PPC_FUNC(__imp__sub_8272F1C8);
PPC_FUNC(sub_8272F1C8)
{
    g_noLogo = ctx.r5.u32 == GENERIC && !host::FcsSchools().empty();
    __imp__sub_8272F1C8(ctx, base);
    g_noLogo = false;
}
// a number (r5) with its name (r4) for an answer
extern "C" PPC_FUNC(__imp__sub_82A33528);
PPC_FUNC(sub_82A33528)
{
    if (g_answer != NOBODY && !strcmp((const char*)host::Ptr(ctx.r4.u32), "teamId")) ctx.r5.u64 = g_answer;
    if (g_noLogo && !strcmp((const char*)host::Ptr(ctx.r4.u32), "logoId")) ctx.r5.u64 = INDEPENDENT;
    __imp__sub_82A33528(ctx, base);
}

// --- the mode -----------------------------------------------------------------------------------------------------------
// A mode is about to be made from the roster (r3: 2 Dynasty). The files have to go with it: it may be one the user has loaded.
extern "C" PPC_FUNC(__imp__sub_82A07428);
PPC_FUNC(sub_82A07428)
{
    if (!host::FcsSchools().empty())
        if (Db db(ctx, base); Call(db, sub_8328ED18, LEAG))
            if (const uint32_t have = InRoster(db); have != host::FcsSchool()) host::SetFcsSchool(have);
    __imp__sub_82A07428(ctx, base);
}
// the mode changes (r4: to which, r6: online)
extern "C" PPC_FUNC(__imp__sub_825D1808);
PPC_FUNC(sub_825D1808)
{
    const uint32_t manager = ctx.r3.u32, mode = ctx.r4.u32, a = ctx.r5.u32, online = ctx.r6.u32, b = ctx.r7.u32;
    PPCContext before = ctx;
    __imp__sub_825D1808(ctx, base);
    if (g_again) return;
    g_mode = {};
    g_hiring = g_setup = false;
    g_up = 0;
    g_moves.clear();
    if (mode != DYNASTY || ctx.r3.u32 || host::FcsSchools().empty()) return;
    Db db(before, base);
    g_mode = { manager, a, online, b, LastCoach(db), false };
}
// it ends
extern "C" PPC_FUNC(__imp__sub_825BF690);
PPC_FUNC(sub_825BF690)
{
    if (!g_again) g_hiring = false;
    __imp__sub_825BF690(ctx, base);
}
