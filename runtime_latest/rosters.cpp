// The rosters of an online match, which must be the same for both players: with other teams on the other side the two games would drift
// apart. So NCAA 14 goes back to the rosters it came with when a match begins, and keeps only the players' names of a saved one. Those must
// be the same, then, which the league server sees from numbers of them (MarkTeams, online/games.py). To play with a saved roster or edited
// players, one player takes the other's: the server carries them from one game to the other, and they stay in memory until the game is
// closed. Where both have the same, the match uses them (sub_825AE008). The game writes and reads them itself, as it does for a saved
// roster (class SavedGameRoster); nothing is stored on either PC
// (sub_82873B98), unless the player saves them in the menu.
#include "netreal.h"
#include "query.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <vector>

PPC_FUNC(sub_8328ED18);         // a database by name
PPC_FUNC(sub_83282FC0);         // enters the databases' lock
PPC_FUNC(sub_83282FD0);         // leaves it
PPC_FUNC(sub_83292728);         // writes a database into a buffer: database, buffer object, 0
PPC_FUNC(sub_8329B160);         // reads one from it: database, 0, buffer object
PPC_FUNC(sub_83282ED0);         // a table of a database by name, 0 if it has none
PPC_FUNC(sub_829608A0);         // renews the lists of teams and conferences the game has made from them
PPC_FUNC(sub_82950108);         // back to the rosters that came with the game
PPC_FUNC(sub_82877408);         // a saved roster has been read from its file (1) and goes into the database
PPC_FUNC(sub_825AE008);         // an online match begins: the rosters of the game, with the names of those in use
PPC_FUNC(sub_82873B98);         // has what this save holds changed since it was saved or loaded? If so, the game saves it by itself
PPC_FUNC(sub_82878E70);         // the rosters are made ready to be saved, also after the menus that change them

static constexpr uint32_t kLeague = 0x4741454C;     // LEAG
static constexpr uint32_t kRoom = 4 << 20;          // the 2026 season needs 2.4 MB

namespace
{
struct Field { std::string name; uint32_t bit, bits; };
struct Table { std::string name, fields; uint32_t length = 0, rows = 0; size_t data = 0; std::vector<Field> field; std::vector<bool> gone; };
struct Rosters
{
    std::string b; std::vector<Table> tables; std::vector<uint32_t> teams;
    const Table* Find(const char* name) const { for (const Table& t : tables) if (t.name == name) return &t; return nullptr; }
    uint32_t Get(const Table& t, uint32_t row, const Field& f) const
    {
        uint64_t v = 0;                             // up to 32 bits, from up to five bytes
        const size_t at = t.data + size_t(row) * t.length + f.bit / 8;
        for (size_t i = 0; i < 5; i++) v = v << 8 | (at + i < b.size() ? uint8_t(b[at + i]) : 0);
        return uint32_t(v >> (40 - f.bit % 8 - f.bits) & ((uint64_t(1) << f.bits) - 1));
    }
};

// What is in a roster (EA's database format, see mods/tdb.py); false if anything in it points outside
bool Read(std::string data, Rosters& r)
{
    r = {}; r.b = std::move(data);
    const std::string& b = r.b;
    auto u32 = [&](size_t at) { return at + 4 <= b.size() ? uint32_t(uint8_t(b[at])) << 24 | uint8_t(b[at + 1]) << 16 | uint8_t(b[at + 2]) << 8 | uint8_t(b[at + 3]) : 0u; };
    auto name = [&](size_t at) { std::string n = b.substr(at, 4); std::reverse(n.begin(), n.end()); return n; };
    const size_t count = u32(16), base = 24 + 8 * count;
    if (b.size() < 1024 || u32(0) != 0x44420008 || u32(8) != b.size() || !count || count > 64) return false;
    for (size_t i = 0; i < count; i++)
    {
        Table t;
        const size_t head = base + u32(28 + 8 * i);
        if (head + 40 > b.size()) return false;
        const uint32_t fields = u32(head + 28) >> 24, most = u32(head + 20) >> 16;
        t.name = name(24 + 8 * i);
        t.length = u32(head + 8); t.rows = u32(head + 20) & 0xFFFF;
        t.data = head + 40 + 16 * size_t(fields);
        if (t.rows > most || t.length > 4096 || t.data + size_t(t.length) * t.rows > b.size()) return false;
        t.fields = b.substr(head + 40, 16 * size_t(fields)) + b.substr(head + 28, 2);
        for (uint32_t f = 0; f < fields; f++)
        {
            const size_t d = head + 40 + 16 * f;
            const uint32_t bit = u32(d + 4), bits = u32(d + 12);
            if (size_t(bit) + bits > size_t(t.length) * 8) return false;
            if (bits && bits <= 32) t.field.push_back({ name(d + 8), bit, bits });
        }
        t.gone.resize(t.rows);                      // deleted rows stay, each with the number of the next one
        for (uint32_t n = u32(head + 24) >> 16, row = u32(head + 24) & 0xFFFF; n && row < t.rows && !t.gone[row]; n--)
        {
            t.gone[row] = true;
            row = u32(t.data + size_t(row) * t.length) >> 16;
        }
        r.tables.push_back(std::move(t));
    }
    if (const Table* t = r.Find("TEAM"))
        for (const Field& f : t->field)
            if (f.name == "TGID") for (uint32_t row = 0; row < t->rows; row++) if (!t->gone[row]) r.teams.push_back(r.Get(*t, row, f));
    std::sort(r.teams.begin(), r.teams.end());
    return !r.teams.empty();
}

// In a Dynasty the same database has its games, recruits and so on as well
bool Alone(const Rosters& r) { return r.tables.size() == 10; }

enum class Kind { None, Take, Give };
std::mutex g_lock;
std::condition_variable g_done;
Kind g_kind = Kind::None;       // what the game's own thread is asked to do
std::string g_data, g_error;

// The game's database into the buffer or back
template <class Step> bool WithBuffer(PPCContext& ctx, uint8_t* base, uint32_t size, Step step)
{
    static const uint32_t buffer = host::HeapAlloc(kRoom);
    PPCContext c = ctx;
    c.r1.u64 = (ctx.r1.u32 - 2048) & ~15u;
    const uint32_t object = c.r1.u32 + 320;
    c.r3.u64 = kLeague;
    sub_8328ED18(c, base);
    const uint32_t db = c.r3.u32;
    if (!db) return false;
    host::Store32(object, 0x820259E0); host::Store32(object + 4, size); host::Store32(object + 8, buffer); host::Store32(object + 12, buffer); host::Store32(object + 16, 0);
    sub_83282FC0(c, base);
    c.r3.u64 = db; c.r4.u64 = 0x49414553;           // SEAI: a Dynasty is open, which does not fit in here
    sub_83282ED0(c, base);
    const bool free = base[db + 28] != 1 && !c.r3.u32;
    if (free) { base[db + 28] = 1; step(c, db, object, buffer); }
    sub_83282FD0(c, base);
    return free;
}

std::string Write(PPCContext& ctx, uint8_t* base)
{
    std::string b;
    WithBuffer(ctx, base, kRoom, [&](PPCContext& c, uint32_t db, uint32_t object, uint32_t buffer)
    {
        memset(host::Ptr(buffer), 0, 24);
        c.r3.u64 = db; c.r4.u64 = object; c.r5.u64 = 0;
        sub_83292728(c, base);
        const uint32_t size = host::Load32(buffer + 8);
        if (host::Load32(buffer) == 0x44420008 && size <= kRoom) b.assign((const char*)host::Ptr(buffer), size);
    });
    return b;
}

// The ratings of a team, and what stands for its players and depth chart. Leaving Edit Rosters or Auto Re-order makes the game work out all
// ratings anew, a point or two from the mod's own, and save them: somebody who had only looked at the rosters could not play anybody else any
// more. So a team whose players are still those of the mod gets the mod's ratings back.
const char* const kRatings[] = { "TROV", "TROF", "TRDE", "TRST", "TRQB", "TRRB", "TWRR", "TROL", "TRDL", "TRLB", "TRDB" };
struct Team { uint32_t rating[11]{}; uint32_t players = 0; };
using TeamMap = std::map<uint32_t, Team>;
TeamMap g_own;                    // those of the mod, or of the player whose rosters are in use
TeamMap g_mod;                    // those of the mod

TeamMap Look(const Rosters& r)
{
    TeamMap all;
    auto mix = [](uint32_t h, uint32_t v) { h = (h ^ v) * 16777619u; return h ^ h >> 15; };
    if (const Table* t = r.Find("TEAM"))
        for (uint32_t row = 0; row < t->rows; row++)
        {
            Team team; uint32_t id = 1023;
            for (const Field& f : t->field)
                if (f.name == "TGID") id = r.Get(*t, row, f);
                else for (int i = 0; i < 11; i++) if (f.name == kRatings[i]) team.rating[i] = r.Get(*t, row, f);
            if (!t->gone[row]) all[id] = team;
        }
    for (const char* name : { "PLAY", "DCHT", "COCH" })
        if (const Table* t = r.Find(name))
        {
            std::vector<Field> use;                 // everything but a player's name, which may differ
            for (const Field& f : t->field) if (*name != 'P' || (f.name != "PFNA" && f.name != "PLNA")) use.push_back(f);
            for (uint32_t row = 0; row < t->rows; row++)
            {
                if (t->gone[row]) continue;
                uint32_t h = 2166136261u, id = 1023;
                for (const Field& f : use) { const uint32_t v = r.Get(*t, row, f); h = mix(h, v); if (f.name == "TGID") id = v; }
                if (auto it = all.find(id); it != all.end()) it->second.players += h; // whatever the order
            }
        }
    return all;
}

std::string Load(PPCContext& ctx, uint8_t* base, const std::string& b) // -> what to tell the player if it went wrong
{
    Rosters mine, theirs;
    if (!Read(b, theirs) || !Alone(theirs) || b.size() > kRoom) return "Those rosters could not be read.";
    if (!Read(Write(ctx, base), mine) || !Alone(mine)) return "Leave your Dynasty first, then get the rosters.";
    bool same = mine.tables.size() == theirs.tables.size() && mine.teams == theirs.teams;
    for (size_t i = 0; same && i < mine.tables.size(); i++)
        same = mine.tables[i].name == theirs.tables[i].name && mine.tables[i].length == theirs.tables[i].length && mine.tables[i].fields == theirs.tables[i].fields;
    if (!same) return "Those rosters are from another mod.";
    uint32_t result = ~0u;
    const bool ran = WithBuffer(ctx, base, uint32_t(b.size()), [&](PPCContext& c, uint32_t db, uint32_t object, uint32_t buffer)
    {
        memcpy(host::Ptr(buffer), b.data(), b.size());
        c.r3.u64 = db; c.r4.u64 = 0; c.r5.u64 = object;
        sub_8329B160(c, base);
        result = c.r3.u32;
    });
    PPCContext c = ctx;
    c.r1.u64 = (ctx.r1.u32 - 2048) & ~15u;
    if (ran && result) sub_82950108(c, base);
    c.r3.u64 = 1;
    sub_829608A0(c, base);
    if (ran && !result) g_own = Look(theirs);
    netreal::Teams = 0;                             // to be worked out again
    fprintf(stderr, "[live] rosters in use: %zu bytes, %zu teams, result %d\n", b.size(), theirs.teams.size(), int(ran ? result : -1));
    return ran && !result ? "" : "Those rosters could not be loaded.";
}

std::string Ask(Kind kind, std::string data, std::string& out)
{
    std::unique_lock l(g_lock);
    g_data = std::move(data); g_error.clear(); g_kind = kind;
    const bool done = g_done.wait_for(l, std::chrono::seconds(10), [] { return g_kind == Kind::None; });
    g_kind = Kind::None;
    out = done ? std::move(g_data) : std::string();
    g_data.clear();
    return done ? g_error : "The rosters could not be changed right now.";
}
}

// A number for the teams and what they are like. Without the FCS schools, unless they are asked for: one of them is a full team by choice.
static uint32_t Number(const TeamMap& teams, bool every, uint32_t& list, uint32_t& count)
{
    uint32_t mark = 2166136261u;
    list = uint32_t(host::FcsSchools().size()); count = 0;
    for (const auto& [id, team] : teams)
    {
        bool fcs = id == 1023;
        for (const host::School& s : host::FcsSchools()) fcs |= s.team == id;
        if (!every && (fcs || !team.rating[0])) continue;
        count++;
        list = (list ^ id) * 16777619u;
        mark = (mark ^ id) * 16777619u;
        for (uint32_t v : team.rating) mark = (mark ^ v) * 16777619u;
        mark = (mark ^ team.players) * 16777619u;
    }
    return mark;
}

// The numbers that go with every question to the server: for the rosters in use, for those of the mod, for which teams there are at all, and
// for the rosters in use with every team in them. In a Dynasty, which has its own teams, the last ones stay.
void netreal::MarkTeams(PPCContext& ctx, uint8_t* base)
{
    if (!On()) return;
    const auto start = std::chrono::steady_clock::now();
    Rosters r;
    if (!Read(Write(ctx, base), r) || !Alone(r)) return;
    TeamMap now = Look(r);
    if (g_mod.empty()) g_mod = now;
    if (g_own.empty()) g_own = g_mod;
    uint32_t back = 0, list = 0, teams = 0, all = 0, other = 0;
    Db db(ctx, base);
    for (auto& [id, team] : now)
        if (auto own = g_own.find(id); own != g_own.end() && own->second.players == team.players && memcmp(own->second.rating, team.rating, sizeof(team.rating)))
        {
            memcpy(team.rating, own->second.rating, sizeof(team.rating));
            for (int i = 0; i < 11; i++)
                db.Run(("use 'LEAG' update 'TEAM' set '" + std::string(kRatings[i]) + "' = %d where 'TGID' = %d").c_str(), { team.rating[i], id });
            back++;
        }
    TeamsAll = Number(now, true, other, all);
    TeamsMod = Number(g_mod, false, other, all);
    const uint32_t mark = Number(now, false, list, teams);
    if (!teams) return;
    TeamList = list; Teams = mark;
    fprintf(stderr, "[live] teams %08X (the mod's: %08X, all: %08X), %u of them (%08X), %u with the mod's ratings again, %.1f ms\n", mark, TeamsMod.load(), TeamsAll.load(), teams, list, back,
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}

static bool g_borrowed = false;   // another player's rosters are in use
static std::string g_kept;        // the player's own rosters while a match has others; they come back once the main menu has been open for a moment

// The teams of the mod are known before a saved roster takes their place
extern "C" PPC_FUNC(__imp__sub_82877408);
PPC_FUNC(sub_82877408)
{
    if (netreal::On() && g_own.empty() && ctx.r4.s32 == 1)
    {
        Rosters r;
        if (Read(Write(ctx, base), r) && Alone(r)) g_own = g_mod = Look(r);
    }
    if (ctx.r4.s32 == 1) { g_borrowed = false; g_kept.clear(); }
    __imp__sub_82877408(ctx, base);
    netreal::Teams = 0;                             // to be worked out again
}
extern "C" PPC_FUNC(__imp__sub_82878E70);
PPC_FUNC(sub_82878E70) { __imp__sub_82878E70(ctx, base); netreal::Teams = 0; }

// The game saves changed rosters by itself in the main menu and loads them again at every start: not those of somebody else
extern "C" PPC_FUNC(__imp__sub_82873B98);
PPC_FUNC(sub_82873B98)
{
    if ((g_borrowed || !g_kept.empty()) && host::Load32(ctx.r3.u32) == 0x82087978) { ctx.r3.u64 = 0; return; }
    __imp__sub_82873B98(ctx, base);
}

static bool g_home = false;
static std::chrono::steady_clock::time_point g_homeSince;

// Not for a match of a league, which brings its own teams. The server says the same to both players, whoever asks first; the game is loading
// here, so there is time for the question.
extern "C" PPC_FUNC(__imp__sub_825AE008);
PPC_FUNC(sub_825AE008)
{
    bool same = false;
    if (netreal::On() && netreal::Teams && netreal::Teams != netreal::TeamsMod) // others than those of the mod
    {
        same = netreal::Http("GET", "/invite/rosters/match?me=" + std::to_string(netreal::Xuid()), "") == "1";
        g_kept = Write(ctx, base);
    }
    __imp__sub_825AE008(ctx, base);
    if (!netreal::On()) return;
    netreal::Teams = 0; g_home = false;
    const std::string wrong = same ? Load(ctx, base, g_kept) : "";
    fprintf(stderr, "[live] match with %s rosters%s%s\n", same && wrong.empty() ? "the players'" : "the mod's", wrong.empty() ? "" : ": ", wrong.c_str());
}

// This player's rosters; empty while a Dynasty is open or nothing asks the game's thread
std::string netreal::OwnRosters() { std::string b; Ask(Kind::Take, {}, b); return b; }
// Puts another player's in their place; returns what to tell the player, empty if all is well
std::string netreal::UseRosters(std::string data) { std::string b; return Ask(Kind::Give, std::move(data), b); }

// On the game's thread, whenever a menu's script calls the game (hooks.cpp); r3: the name of what it calls
void netreal::RosterWork(PPCContext& ctx, uint8_t* base)
{
    if (!g_kept.empty())
    {
        const auto now = std::chrono::steady_clock::now();
        if (!strcmp((const char*)host::Ptr(ctx.r3.u32), "ShouldShowBotBuildOptions")) { g_home = true; g_homeSince = now; } // the main menu opens
        else if (g_home && now - g_homeSince > std::chrono::seconds(1))
        {
            g_home = false;                         // in a Dynasty not now, but when the main menu opens the next time
            if (Load(ctx, base, g_kept).empty()) g_kept.clear();
        }
    }
    std::unique_lock l(g_lock, std::try_to_lock);
    if (!l || g_kind == Kind::None) return;
    if (g_kind == Kind::Give) { g_error = Load(ctx, base, g_data); g_data.clear(); g_borrowed |= g_error.empty(); }
    else
    {
        Rosters r;
        g_data = Write(ctx, base);
        if (!Read(g_data, r) || !Alone(r)) g_data.clear();
        fprintf(stderr, "[live] own rosters for another player: %zu bytes, %zu tables, %zu teams\n", g_data.size(), r.tables.size(), r.teams.size());
    }
    g_kind = Kind::None;
    g_done.notify_all();
}
