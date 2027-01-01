// Road to Glory: a transfer portal, the schools a player has been at, and what he has earned.
//
// The move itself is the game's own: at the end of every season 829AE368 ("Transferring Athletes") moves the players of table TRAN to other
// schools, with a new number (PGID), a free jersey, and their statistics and awards. The player's own row is put in just before. The game
// lets nobody play in the year after a transfer (a TRAN row says so); today's rules do, so the row is taken out again.
//
// What has to be remembered is kept in the save, in table CAMW (what coaches have achieved, which only the Dynasty uses; its neighbour CACG
// is emptied after every season): two rows per season.
//   CCID 61000 + 2 * season: CTIE school, GOID the deal in dollars; the next CCID: CTIE his rating, GOID the signing bonus
//   CCID 60998 and 60999: the same for the school he goes to when this season is over
#include "portal.h"
#include "bracket.h"
#include "fcs_career.h"
#include "query.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <vector>

extern "C" int g_firstYear;
PPC_FUNC(sub_825D1678); PPC_FUNC(sub_8290AB30); PPC_FUNC(sub_82973610);

namespace
{
constexpr uint32_t ROAD_TO_GLORY = 20, SEASON_ROW = 61000, NEXT_ROW = 60998, NOBODY = 1023, SENIOR = 3;
constexpr uint32_t PORTAL_PAGE = 75, CAREER_PAGE = 146, DIALOG = 386, CAREER_MENU = 163;      // the injury report and the formations' substitutions: Road to Glory has neither
constexpr uint32_t REGULAR_WEEKS = 16, ALL_AMERICAN = 14;
constexpr uint32_t PLAY = 0x59414C50, DCHT = 0x54484344;                    // tables, as the game's functions want them
constexpr size_t OFFERS = 7, SMALL_OFFERS = 2;             // as many of them from the FCS, more if the others do not want him

struct Player { uint32_t id = 65535, team = NOBODY, position = 0, rating = 0, year = 0, season = 0, week = 0; bool over = false; };
struct Offer { uint32_t team = 0, deal = 0, bonus = 0; bool starter = false; };

const char* const POSITIONS[] = { "QB", "HB", "FB", "WR", "TE", "LT", "LG", "C", "RG", "RT", "LE", "RE", "DT", "LOLB", "MLB", "ROLB", "CB", "FS", "SS", "K", "P" };
const char* const YEARS[] = { "Freshman", "Sophomore", "Junior", "Senior" };
uint32_t Starters(uint32_t position) { return position == 3 ? 3 : position == 12 || position == 16 ? 2 : 1; }

// what is remembered of a season
struct Kept { uint32_t team = NOBODY, deal = 0, bonus = 0, rating = 0; };
Kept Read(Db& db, uint32_t row)
{
    Kept k;
    db.Run("select 'CTIE' into %d and 'GOID' into %d from 'CAMW' where 'CCID' = %d", { db.Out(0, NOBODY), db.Out(1, 0), row });
    k.team = db.In(0); k.deal = db.In(1);
    db.Run("select 'CTIE' into %d and 'GOID' into %d from 'CAMW' where 'CCID' = %d", { db.Out(0, 0), db.Out(1, 0), row + 1 });
    k.rating = db.In(0); k.bonus = db.In(1);
    return k;
}
void Forget(Db& db, uint32_t row) { for (uint32_t i = 0; i < 2; i++) db.Run("delete from 'CAMW' where 'CCID' = %d", { row + i }); }
void Write(Db& db, uint32_t row, const Kept& k)
{
    Forget(db, row);
    db.Run("insert into 'CAMW' set 'CCID' = %d and 'GOID' = %d and 'CTIE' = %d", { row, k.deal, k.team });
    db.Run("insert into 'CAMW' set 'CCID' = %d and 'GOID' = %d and 'CTIE' = %d", { row + 1, k.bonus, k.rating });
}
uint32_t Row(uint32_t season) { return SEASON_ROW + 2 * season; }

// the player of a Road to Glory who is in college; false: something else is played
bool Get(Db& db, Player& p)
{
    db.Run("use 'DYND' select 'MTYP' into %d from 'MOIN'", { db.Out(0, 0) });
    if (db.In(0) != ROAD_TO_GLORY) return false;
    db.Run("select 'PGID' into %d and 'TGID' into %d from 'LGPL'", { db.Out(0, 65535), db.Out(1, NOBODY) });
    p.id = db.In(0); p.team = db.In(1);
    db.Run("select 'TTYP' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 99), p.team });
    if (db.In(0) > 1) return false;                     // still in high school
    db.Run("select 'PPOS' into %d and 'POVR' into %d and 'PYEA' into %d and 'TGID' into %d from 'PLAY' where 'PGID' = %d", { db.Out(0, 99), db.Out(1, 0), db.Out(2, 0), db.Out(3, NOBODY), p.id });
    p.position = db.In(0); p.rating = db.In(1); p.year = db.In(2);
    if (p.position > 20 || db.In(3) != p.team) return false;
    db.Run("select 'SEYR' into %d and 'SEWN' into %d and 'SEOW' into %d from 'SEAI'", { db.Out(0, 0), db.Out(1, 0), db.Out(2, 99) });
    p.season = db.In(0); p.week = db.In(1);
    p.over = p.week >= db.In(2);
    return true;
}

uint32_t Hash(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t h = a * 2654435761u ^ (b + 0x9E3779B9u) * 2246822519u ^ (c + 77) * 3266489917u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return h;
}

// What a school pays for a season. A quarterback rated 99 at the best school gets about five million dollars, a backup rated 70 at a small one a few thousand
uint32_t Deal(Db& db, uint32_t team, uint32_t position, uint32_t rating, bool starter)
{
    static const double PLACE[] = { 1.6, 1.05, 0.5, 1.1, 0.8, 1.15, 0.85, 0.85, 0.85, 1.0, 1.1, 1.1, 1.0, 0.9, 0.9, 0.9, 1.05, 0.85, 0.85, 0.25, 0.2 };
    db.Run("select 'TROV' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 75), team });
    double v = 15000 * std::pow(1.145, double(rating) - 65) * PLACE[position] * std::pow(1.05, double(db.In(0)) - 80);
    if (career::IsFcs(team)) v *= 0.35;
    if (!starter) v *= 0.45;
    const double step = v >= 1e6 ? 25000 : v >= 1e5 ? 5000 : 500;
    return uint32_t(std::clamp(std::round(v / step) * step, 1000.0, 12e6));
}

bool Starter(Db& db, const Player& p)
{
    db.Run("select 'ddep' into %d from 'DCHT' where 'PGID' = %d and 'PPOS' = %d", { db.Out(0, 99), p.id, p.position });
    return db.In(0) < Starters(p.position);
}

// Between two seasons the game puts the new players of a school into its depth chart, but not the user's own: he gets the place he is good enough for
void DepthChart(Db& db, const Player& p)
{
    db.Run("select count(*) into %d from 'DCHT' where 'PGID' = %d and 'PPOS' = %d", { db.Out(0, 1), p.id, p.position });
    if (db.In(0)) return;
    db.Run("select count(*) into %d from 'DCHT' where 'TGID' = %d and 'PPOS' = %d", { db.Out(0, 0), p.team, p.position });
    uint32_t place = db.In(0);
    for (uint32_t i = place; i-- > 0;)
    {
        db.Run("select 'PGID' into %d from 'DCHT' where 'TGID' = %d and 'PPOS' = %d and 'ddep' = %d", { db.Out(0, 65535), p.team, p.position, i });
        const uint32_t other = db.In(0);
        db.Run("select 'POVR' into %d from 'PLAY' where 'PGID' = %d", { db.Out(0, 0), other });
        if (db.In(0) <= p.rating) place = i;
    }
    PPCContext c = db.ctx;
    c.r1.u64 = db.frame;
    c.r3.u64 = PLAY; c.r4.u64 = DCHT; c.r5.u64 = p.team; c.r6.u64 = p.id; c.r7.u64 = p.position; c.r8.u64 = place;
    sub_82973610(c, db.base);
    fprintf(stderr, "[portal] place %u in the depth chart\n", place + 1);
}

// this season's rows, and those of the seasons before if the career began without them
void Remember(Db& db, const Player& p)
{
    if (p.over || Read(db, Row(p.season)).team != NOBODY) return;       // (over: the season to come is not there yet)
    if (!p.season) for (uint32_t s = 1; s < 8; s++) Forget(db, Row(s));
    for (uint32_t s = 0; s < p.season && s < 8; s++)
        if (Read(db, Row(s)).team == NOBODY) Write(db, Row(s), { p.team, Deal(db, p.team, p.position, p.rating, true), 0, p.rating });
    Kept k = Read(db, NEXT_ROW);
    if (p.season) DepthChart(db, p);
    if (k.team != p.team) k = { p.team, Deal(db, p.team, p.position, p.rating, Starter(db, p)), 0, 0 };
    k.rating = p.rating;
    Write(db, Row(p.season), k);
    Forget(db, NEXT_ROW);
}

// --- the pages ----------------------------------------------------------------------------------------------------------
std::string Number(int64_t v)
{
    std::string s = std::to_string(v < 0 ? -v : v);
    for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(i, ",");
    return (v < 0 ? "-" : "") + s;
}
std::string Dollars(int64_t v) { return "$" + Number(v); }

bracket::Team School(Db& db, uint32_t team)
{
    bracket::Team t;
    PPCContext c = db.ctx;
    c.r1.u64 = db.frame; c.r3.u64 = team; c.r4.u64 = db.out; c.r5.u64 = 23;
    sub_8290AB30(c, db.base);
    t.name.assign((const char*)host::Ptr(db.out), strnlen((const char*)host::Ptr(db.out), 23));
    db.Run("select 'TLGL' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 255), team });
    t.logo = int(db.In(0));
    return t;
}

std::string PlayerName(Db& db, uint32_t id)
{
    std::string name;
    for (const char* q : { "select 'PFNA' into $ from 'PLAY' where 'PGID' = %d", "select 'PLNA' into $ from 'PLAY' where 'PGID' = %d" })
    {
        memset(db.base + db.out, 0, 64);
        db.Run(q, { db.out, id });
        const std::string part((const char*)db.base + db.out, strnlen((const char*)db.base + db.out, 40));
        name += (name.empty() || part.empty() ? "" : " ") + part;
    }
    return name;
}

struct Season { uint32_t games = 0; int64_t bonus = 0; std::string line, awards; };

// a season's statistics as a line, and the bonuses that come with them
Season Played(Db& db, const Player& p, uint32_t season, bool over)
{
    Season s;
    const uint32_t id = p.id;
    db.Run("select 'sgmp' into %d and 'saya' into %d and 'satd' into %d and 'sain' into %d and 'suya' into %d and 'sutd' into %d and 'scca' into %d and 'scya' into %d and 'sctd' into %d from 'PSOF' where 'PGID' = %d and 'SEYR' = %d",
        { db.Out(0, 0), db.Out(1, 0), db.Out(2, 0), db.Out(3, 0), db.Out(4, 0), db.Out(5, 0), db.Out(6, 0), db.Out(7, 0), db.Out(8, 0), id, season });
    int o[9]; for (int i = 0; i < 9; i++) o[i] = int(db.In(i));
    for (int i : { 1, 4, 7 }) if (o[i] >= 8192 && o[i] < 16384) o[i] -= 16384;     // yards lost
    db.Run("select 'sgmp' into %d and 'sdta' into %d and 'sdht' into %d and 'slsk' into %d and 'slhs' into %d and 'ssin' into %d and 'ssit' into %d from 'PSDE' where 'PGID' = %d and 'SEYR' = %d",
        { db.Out(0, 0), db.Out(1, 0), db.Out(2, 0), db.Out(3, 0), db.Out(4, 0), db.Out(5, 0), db.Out(6, 0), id, season });
    int d[7]; for (int i = 0; i < 7; i++) d[i] = int(db.In(i));
    db.Run("select 'sgmp' into %d and 'skfm' into %d and 'skfa' into %d and 'spya' into %d and 'spat' into %d from 'PSKI' where 'PGID' = %d and 'SEYR' = %d", { db.Out(0, 0), db.Out(1, 0), db.Out(2, 0), db.Out(3, 0), db.Out(4, 0), id, season });
    int k[5]; for (int i = 0; i < 5; i++) k[i] = int(db.In(i));
    db.Run("select 'sgmp' into %d and 'sopa' into %d and 'sosa' into %d from 'PSOL' where 'PGID' = %d and 'SEYR' = %d", { db.Out(0, 0), db.Out(1, 0), db.Out(2, 0), id, season });
    const int l[3] = { int(db.In(0)), int(db.In(1)), int(db.In(2)) };
    s.games = uint32_t(std::max({ o[0], d[0], k[0], l[0] }));
    auto add = [&](const std::string& t) { s.line += (s.line.empty() ? "" : ", ") + t; };
    if (o[1] || p.position == 0) { add(Number(o[1]) + " pass yds"); add(std::to_string(o[2]) + " TD"); add(std::to_string(o[3]) + " INT"); }
    if (o[4] || p.position == 1 || p.position == 2) { add(Number(o[4]) + " rush yds"); add(std::to_string(o[5]) + " TD"); }
    if (o[6] || p.position == 3 || p.position == 4) { add(std::to_string(o[6]) + " rec"); add(Number(o[7]) + " yds"); add(std::to_string(o[8]) + " TD"); }
    if (p.position >= 5 && p.position <= 9) { add(std::to_string(l[1]) + " pancakes"); add(std::to_string(l[2]) + " sacks allowed"); }
    if (p.position >= 10 && p.position <= 18)
    {
        const int sacks = 2 * d[3] + d[4];
        add(std::to_string(d[1] + d[2]) + " tackles"); add(std::to_string(sacks / 2) + (sacks & 1 ? ".5 sacks" : " sacks")); add(std::to_string(d[5]) + " INT");
    }
    if (p.position == 19) add(std::to_string(k[1]) + "-" + std::to_string(k[2]) + " FG");
    if (p.position == 20) add(std::to_string(k[4]) + " punts, " + Number(k[3]) + " yds");
    s.bonus = 2500ll * (o[2] + o[5] + o[8] + d[6]) + 1250ll * (2 * d[3] + d[4]) + 5000ll * d[5] + 2500ll * k[1];
    if (!over) return s;                                // (the preseason's teams and the candidates are in the same tables)
    auto award = [&](const char* name, uint32_t n, int64_t money)
    {
        if (!n) return;
        s.awards += (s.awards.empty() ? "" : ", ") + (n > 1 ? std::to_string(n) + " " + name + "s" : std::string(name));
        s.bonus += n * money;
    };
    auto count = [&](const char* q, std::initializer_list<uint32_t> a) { db.Run(q, a); return db.In(0); };
    award("Heisman Trophy", count("select count(*) into %d from 'OSPA' where 'PGID' = %d and 'SEYR' = %d and 'POAR' = %d and 'POAT' = %d", { db.Out(0, 0), id, season, 0, 0 }), 500000);
    award("national award", count("select count(*) into %d from 'OSPA' where 'PGID' = %d and 'SEYR' = %d and 'POAR' = %d and 'POAT' > %d", { db.Out(0, 0), id, season, 0, 0 }), 100000);
    auto team = [&](bool nation, uint32_t type)
    {
        return nation ? count("select count(*) into %d from 'AAPL' where 'PGID' = %d and 'SEYR' = %d and 'TTYP' = %d and 'CGID' = %d", { db.Out(0, 0), id, season, type, ALL_AMERICAN })
                      : count("select count(*) into %d from 'AAPL' where 'PGID' = %d and 'SEYR' = %d and 'TTYP' = %d and 'CGID' != %d", { db.Out(0, 0), id, season, type, ALL_AMERICAN });
    };
    if (team(true, 0)) award("All-American", 1, 100000);
    else if (team(true, 1)) award("2nd team All-American", 1, 50000);
    if (team(true, 2)) award("Freshman All-American", 1, 50000);
    if (team(false, 0)) award("All-Conference", 1, 25000);
    else if (team(false, 1)) award("2nd team All-Conference", 1, 10000);
    return s;
}

std::string Title(const Player& p)
{
    return std::string(YEARS[std::min(p.year, SENIOR)]) + " " + POSITIONS[p.position] + ", " + std::to_string(p.rating) + " overall";
}

bracket::Career CareerPage(Db& db, const Player& p)
{
    bracket::Career c;
    c.title = "Career - " + PlayerName(db, p.id);
    c.status = Title(p);
    int64_t total = 0, now = 0;
    uint32_t last = NOBODY, games = 0;
    for (uint32_t s = 0; s <= p.season && s < 8; s++)
    {
        const auto [team, deal, signing, rating] = Read(db, Row(s));
        if (team == NOBODY) continue;
        const bool over = s < p.season || p.over;
        const Season done = Played(db, p, s, over);
        const int64_t paid = over ? deal : int64_t(deal) * std::min(p.week, REGULAR_WEEKS) / REGULAR_WEEKS, earned = paid + signing + done.bonus;
        bracket::Career::Line l;
        l.year = std::to_string(g_firstYear + int(s));
        l.school = School(db, team);
        l.rating = std::to_string(rating); l.games = std::to_string(done.games);
        l.stats = done.line; l.awards = done.awards;
        l.deal = Dollars(deal); l.bonus = Dollars(signing + done.bonus); l.earned = Dollars(earned);
        l.current = s == p.season;
        c.lines.push_back(l);
        if (team != last) c.schools.push_back(l.school);
        last = team; games += done.games;
        total += earned;
        if (l.current) { now = earned; c.deal = Dollars(deal); }
    }
    c.total = Dollars(total); c.season = Dollars(now);
    c.games = std::to_string(games);
    return c;
}

// next: the school he has chosen already
std::vector<Offer> Offers(Db& db, const Player& p, uint32_t next_)
{
    std::vector<uint32_t> teams;
    for (uint32_t next = 0; teams.size() < 200;)        // the FBS in the order of the numbers
    {
        db.Run("select count(*) into %d from 'TEAM' where 'TGID' >= %d and 'TTYP' = %d", { db.Out(0, 0), next, 0 });
        if (!db.In(0)) break;
        uint32_t t = next;
        for (; t < NOBODY; t++)
        {
            db.Run("select 'TTYP' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 99), t });
            if (db.In(0) == 0) break;
        }
        if (t >= NOBODY) break;
        teams.push_back(t); next = t + 1;
    }
    struct Choice { uint32_t team; int score; bool starter, keen, small; };
    std::vector<Choice> all;
    const uint32_t places = Starters(p.position);
    auto add = [&](uint32_t t, uint32_t better, bool small)
    {
        if (better > places) return;
        db.Run("select 'TROV' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 0), t });
        const uint32_t h = Hash(p.id * 8 + p.season, t, p.position);
        const bool starter = better < places;
        all.push_back({ t, int(db.In(0)) + int(h >> 8) % 7, starter, h % 100 < (starter ? 45u : 20u), small });
    };
    for (uint32_t t : teams)
    {
        if (t == p.team || career::IsFcs(t)) continue;
        db.Run("select count(*) into %d from 'PLAY' where 'TGID' = %d and 'PPOS' = %d and 'POVR' > %d and 'PYEA' < %d", { db.Out(0, 99), t, p.position, p.rating, SENIOR });
        add(t, db.In(0), false);
    }
    const auto& schools = host::FcsSchools();           // the FCS: only the one he may be at has its players in the career; their seniors stay
    const auto ratings = career::Ratings({ db.ctx, db.base }, p.position, SENIOR);
    for (size_t i = 0; i < schools.size(); i++)
        if (schools[i].team != p.team) add(schools[i].team, uint32_t(std::count_if(ratings[i].begin(), ratings[i].end(), [&](uint32_t r) { return r > p.rating; })), true);
    std::sort(all.begin(), all.end(), [](const Choice& a, const Choice& b) { return a.score != b.score ? a.score > b.score : a.team < b.team; });
    std::vector<Offer> offers;
    int benches = 0;
    auto take = [&](const Choice& c)
        {
            Offer o;
            o.team = c.team; o.starter = c.starter;
            const uint32_t h = Hash(p.id * 8 + p.season, c.team, 1000), full = Deal(db, c.team, p.position, p.rating, c.starter), step = full >= 100000 ? 5000 : 500;
            o.deal = std::max(1000u, uint32_t(uint64_t(full) * (95 + h % 21) / 100) / step * step);
            o.bonus = std::min(4000000u, o.deal / 10 / 500 * 500);
            offers.push_back(o);
        };
    for (const Choice& c : all) if (c.team == next_) take(c);
    auto fill = [&](bool small, size_t until)
    {
        for (const bool keen : { true, false })
            for (const Choice& c : all)
            {
                if (offers.size() >= until || c.small != small || c.keen != keen || c.team == next_ || (!c.starter && (!keen || ++benches > 2))) continue;
                take(c);
            }
    };
    fill(false, schools.empty() ? OFFERS : OFFERS - SMALL_OFFERS);
    fill(true, OFFERS);
    fill(false, OFFERS);
    std::stable_sort(offers.begin(), offers.end(), [](const Offer& a, const Offer& b) { return a.deal > b.deal; });
    return offers;
}

// What is on the screen. The pad moves in it (Pad, from the game's input calls); the database is only used when a menu's script calls
std::mutex g_lock;
bool g_open = false, g_popup = false, g_portal = false;
bracket::Portal g_page;
std::vector<Offer> g_offers;                            // behind g_page.lines[1..]
int g_chosen = -1;                                      // the line to be written into the save
std::atomic<int64_t> g_seen{ -1 };                      // the season the portal has opened by itself in
uint32_t g_before[4]{}, g_held[4]{};
bool g_careerAsked = false;
std::atomic<uint32_t> g_from{ NOBODY }, g_to{ NOBODY };   // after a move, until the career's menu is opened anew: its script still has the old school's number

void OpenPortal(Db& db, const Player& p, bool popup)
{
    bracket::Portal page;
    page.title = "Transfer Portal - " + PlayerName(db, p.id);
    page.status = Title(p);
    page.open = p.over && p.year < SENIOR;
    page.popup = popup;
    const uint32_t next = Read(db, NEXT_ROW).team;
    page.note = page.open ? "Choose a school for next season. You can play there right away, and your statistics and awards go with you."
        : p.year >= SENIOR ? "This is your last season: a senior cannot transfer." : "The portal opens when the season is over. These schools would want you today.";
    std::vector<Offer> offers;
    if (p.year < SENIOR)
    {
        auto line = [&](uint32_t team, uint32_t deal, uint32_t bonus, bool starter)
        {
            bracket::Portal::Line l;
            l.school = School(db, team);
            db.Run("select 'TROV' into %d and 'CGID' into %d from 'TEAM' where 'TGID' = %d", { db.Out(0, 0), db.Out(1, 0), team });
            l.rating = std::to_string(db.In(0));
            const uint32_t conference = db.In(1);
            memset(db.base + db.out, 0, 64);
            db.Run("select 'CNAM' into $ from 'CONF' where 'CGID' = %d", { db.out, conference });
            l.conference.assign((const char*)db.base + db.out, strnlen((const char*)db.base + db.out, 32));
            if (career::IsFcs(team)) l.conference = "FCS";
            l.role = starter ? "Starter" : "Backup";
            l.deal = Dollars(deal); l.bonus = bonus ? Dollars(bonus) : "-";
            page.lines.push_back(l);
        };
        const bool starter = Starter(db, p);
        line(p.team, Deal(db, p.team, p.position, p.rating, starter), 0, starter);
        page.lines[0].stay = true;
        offers = Offers(db, p, next);
        for (const Offer& o : offers) line(o.team, o.deal, o.bonus, o.starter);
        for (size_t i = 0; i < offers.size(); i++) if (offers[i].team == next) page.chosen = page.focus = int(i) + 1;
        if (page.open && page.chosen < 0) page.chosen = 0;
    }
    std::lock_guard lock(g_lock);
    g_page = page; g_offers = offers; g_chosen = -1;
    g_open = g_portal = true; g_popup = popup;
    bracket::Show(g_page);
}

void Close()
{
    if (!g_open) return;
    g_open = g_portal = g_popup = false;
    bracket::Hide();
}

void WriteChoice(Db& db)
{
    int line; Offer offer;
    {
        std::lock_guard lock(g_lock);
        line = g_chosen; g_chosen = -1;
        if (line > 0 && line <= int(g_offers.size())) offer = g_offers[line - 1];
    }
    if (line < 0) return;
    if (!line) Forget(db, NEXT_ROW);
    else Write(db, NEXT_ROW, { offer.team, offer.deal, offer.bonus, 0 });
    fprintf(stderr, "[portal] next season: %s\n", line ? "another school" : "the same school");
}
}

bool portal::Pad(uint32_t index, uint16_t& buttons, int16_t& lx, int16_t& ly)
{
    if (index >= 4) return false;
    constexpr uint16_t UP = 1, DOWN = 2, A = 0x1000, B = 0x2000;
    const uint16_t now = uint16_t(buttons | (ly > 16000 ? UP : 0) | (ly < -16000 ? DOWN : 0));
    std::lock_guard lock(g_lock);
    const uint16_t pressed = uint16_t(now & ~g_before[index]);
    g_before[index] = now;
    if (!g_open)                                        // a button that closed the page counts only once
    {
        g_held[index] &= now;
        buttons = uint16_t(buttons & ~g_held[index]);
        return false;
    }
    lx = ly = 0;
    buttons = 0;
    if (!g_portal) { buttons = now & B; return true; }
    auto& page = g_page;
    const bool list = page.open && !page.lines.empty();
    if (page.asking)
    {
        if (pressed & (A | B))
        {
            g_held[index] |= A | B;
            page.asking = false;
            if (pressed & A)
            {
                g_chosen = page.chosen = page.focus;
                if (g_popup) { Close(); return true; }
            }
            bracket::Show(page);
        }
        return true;
    }
    g_held[index] &= now;
    if (list && (pressed & (UP | DOWN)))
    {
        const int n = int(page.lines.size());
        page.focus = (page.focus + (pressed & UP ? n - 1 : 1)) % n;
        bracket::Show(page);
    }
    else if (list && (pressed & A))
    {
        g_held[index] |= A;
        if (page.focus != page.chosen) { page.asking = true; bracket::Show(page); }
    }
    else if (g_popup) { if (pressed & B) { g_held[index] |= B; Close(); } }
    else buttons = uint16_t(now & B & ~g_held[index]);
    return true;
}

void portal::ScriptCall(PPCContext& ctx, uint8_t* base, const char* name)
{
    if (g_chosen >= 0) { Db db(ctx, base); WriteChoice(db); }
    if (!strcmp(name, "GetLegendMeterInfo"))            // the career's menu
    {
        Db db(ctx, base); Player p;
        if (Get(db, p)) Remember(db, p);
    }
    if (!strcmp(name, "GetIsLegendCareerOver")) g_careerAsked = true;       // the next is the question whether to go on to the next season
    else if (strcmp(name, "GameOnScreenEnter")) g_careerAsked = false;
}

uint32_t portal::Number(const char* name, uint32_t argument, uint32_t value)
{
    if (value != g_from || value == NOBODY) return value;
    return (argument == 1 && !strcmp(name, "Global_GetGameForWeekAndTeam")) || (argument == 0 && !strcmp(name, "GetTeamInfo")) ? g_to.load() : value;
}

void portal::Focus(PPCContext& ctx, uint8_t* base, const char* name, uint32_t argument, uint32_t value)
{
    if (argument) return;
    if (!strcmp(name, "GameOnScreenExit"))
    {
        if (value == CAREER_MENU) g_from = NOBODY;
        if (value != DIALOG) { std::lock_guard lock(g_lock); if (!g_popup) Close(); } return; }
    if (strcmp(name, "GameOnScreenEnter")) return;
    if (value == PORTAL_PAGE || value == CAREER_PAGE)
    {
        Db db(ctx, base); Player p;
        if (!Get(db, p)) return;
        Remember(db, p);
        if (value == PORTAL_PAGE) { OpenPortal(db, p, false); return; }
        const bracket::Career page = CareerPage(db, p);
        std::lock_guard lock(g_lock);
        g_open = true; g_portal = g_popup = false;
        bracket::Show(page);
    }
    else if (value == DIALOG && g_careerAsked)
    {
        g_careerAsked = false;
        Db db(ctx, base); Player p;
        if (!Get(db, p) || !p.over || p.year >= SENIOR || g_seen == (int64_t(p.season) << 32 | p.id)) return;
        g_seen = int64_t(p.season) << 32 | p.id;
        OpenPortal(db, p, true);
    }
}

// MY CAREER: two rows more, below the statistics
extern "C" PPC_FUNC(__imp__sub_825D36C8);
PPC_FUNC(sub_825D36C8)
{
    constexpr uint32_t SIZE = 48, SCREEN = 32;
    const uint32_t list = ctx.r3.u32 + 20;
    __imp__sub_825D36C8(ctx, base);
    Db db(ctx, base); Player p;
    if (!Get(db, p)) return;
    uint32_t begin = host::Load32(list), end = host::Load32(list + 4);
    if (begin == end) return;
    static const struct { const char* name; uint32_t page; } ROWS[] = { { "Career & Earnings", CAREER_PAGE }, { "Transfer Portal", PORTAL_PAGE } };
    uint32_t at = SIZE;
    for (const auto& r : ROWS)
    {
        uint8_t row[SIZE];
        memcpy(row, base + begin, SIZE);
        memset(row, 0, 32);
        strcpy((char*)row, r.name);
        memcpy(base + db.out, row, SIZE);
        host::Store32(db.out + SCREEN, r.page);
        PPCContext c = ctx;
        c.r1.u64 = db.frame; c.r3.u64 = list; c.r4.u64 = db.out;
        sub_825D1678(c, base);
        begin = host::Load32(list); end = host::Load32(list + 4);
        std::rotate(base + begin + at, base + end - SIZE, base + end);
        at += SIZE;
    }
}

// "Transferring Athletes", between two seasons
extern "C" PPC_FUNC(__imp__sub_829AE368);
PPC_FUNC(sub_829AE368)
{
    Db db(ctx, base); Player p;
    uint32_t to = NOBODY;
    if (Get(db, p)) to = Read(db, NEXT_ROW).team;
    if (to >= NOBODY || to == p.team) { __imp__sub_829AE368(ctx, base); return; }

    static const char* LOOKS = "select 'PPOS' into %d and 'POVR' into %d and 'PHGT' into %d and 'PWGT' into %d and 'PSPD' into %d and 'PAWR' into %d and 'PTHP' into %d and 'PGHE' into %d from 'PLAY' where 'PGID' = %d";
    using Looks = std::vector<uint32_t>;
    auto looks = [&](uint32_t id)
    {
        db.Run(LOOKS, { db.Out(0, 9999), db.Out(1, 0), db.Out(2, 0), db.Out(3, 0), db.Out(4, 0), db.Out(5, 0), db.Out(6, 0), db.Out(7, 0), id });
        Looks v; for (int i = 0; i < 8; i++) v.push_back(db.In(i));
        return v;
    };
    if (career::IsFcs(to) && !career::Exchange({ db.ctx, db.base }, to, 0)) { __imp__sub_829AE368(ctx, base); Forget(db, NEXT_ROW); return; }
    // His new team mates are those of this season, and everybody is made a year older after this: the FCS schools' seniors stay, as they do
    // at all the others of them, whose players never change.
    if (career::IsFcs(to)) for (uint32_t year = 1; year <= SENIOR; year++) db.Run("update 'PLAY' set 'PYEA' = %d where 'TGID' = %d and 'PYEA' = %d", { year - 1, to, year });
    const Looks he = looks(p.id);
    const std::string name = PlayerName(db, p.id);
    bool there[70];
    for (uint32_t i = 0; i < 70; i++) there[i] = looks(to * 70 + i)[0] != 9999;
    db.Run("delete from 'TRAN' where 'PGID' = %d", { p.id });
    db.Run("insert into 'TRAN' set 'PGID' = %d and 'PTID' = %d and 'TRYR' = %d and 'TRAC' = %d", { p.id, to, 0, 1 });
    db.Run("update 'PLAY' set 'PTYP' = %d where 'PGID' = %d", { 1, p.id });
    __imp__sub_829AE368(ctx, base);

    uint32_t now = 65535;                               // his new number: a place that was free, with the same man
    for (uint32_t i = 0; i < 70 && now == 65535; i++) if (!there[i] && looks(to * 70 + i) == he && PlayerName(db, to * 70 + i) == name) now = to * 70 + i;
    if (now == 65535)                                   // no room there: he stays
    {
        fprintf(stderr, "[portal] the move to team %u did not happen\n", to);
        db.Run("update 'PLAY' set 'PTYP' = %d where 'PGID' = %d", { 0, p.id });
        db.Run("delete from 'TRAN' where 'PGID' = %d", { p.id });
        Forget(db, NEXT_ROW);
        if (career::IsFcs(to)) career::Exchange({ db.ctx, db.base }, 0, to);
        if (career::IsFcs(p.team)) host::SetFcsSchool(p.team);
        return;
    }
    db.Run("delete from 'TRAN' where 'PGID' = %d", { now });
    db.Run("update 'LGPL' set 'PGID' = %d", { now });
    db.Run("update 'LGPL' set 'TGID' = %d", { to });
    db.Run("update 'STTM' set 'CFUC' = %d where 'TGID' = %d", { 0, p.team });
    db.Run("update 'STTM' set 'CFUC' = %d where 'TGID' = %d", { 1, to });
    if (career::IsFcs(p.team)) career::Exchange({ db.ctx, db.base }, 0, p.team);
    g_to = to; g_from = p.team;
    fprintf(stderr, "[portal] player %u of team %u is now %u of team %u\n", p.id, p.team, now, to);
}
