#include "fcs_season.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace
{
struct Game { uint32_t week, home, away; };         // away 0: a school of a lower division
std::vector<uint32_t> g_schools;
std::map<uint32_t, int> g_league;
std::map<int, bool> g_bid;                          // conference -> its champion is in the playoff
std::vector<Game> g_games;
uint32_t g_final = fcs::NOBODY;

// a number from 0 to 1 that depends on nothing but these
double Chance(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    uint64_t h = 0x9E3779B97F4A7C15ull;
    for (uint32_t x : { a, b, c, d })
    {
        h ^= x;
        h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ull;
        h = (h ^ (h >> 27)) * 0x94D049BB133111EBull;
        h ^= h >> 31;
    }
    return double(h >> 11) / double(1ull << 53);
}
double Normal(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    const double u = std::max(1e-12, Chance(a, b, c, d)), v = Chance(b, c, d, a ^ 0x5A5A5A5A);
    return std::sqrt(-2 * std::log(u)) * std::cos(6.283185307179586 * v);
}
bool Real(int points) { return points != 1 && points != 2 && points != 4 && points != 5 && points != 8 && points != 11; }  // (rare ones left out)
}

bool fcs::Loaded() { return g_schools.size() >= 24; }
const std::vector<uint32_t>& fcs::Schools() { return g_schools; }
uint32_t fcs::FinalStadium() { return g_final; }

void fcs::Load(const char* path)
{
    FILE* f = fopen(path, "r");
    if (!f) return;
    g_schools.clear(); g_league.clear(); g_bid.clear(); g_games.clear();
    char line[256];
    while (fgets(line, sizeof line, f))
    {
        unsigned a, b, c;
        if (sscanf(line, "final %u", &a) == 1) g_final = a;
        else if (sscanf(line, "league %u %u", &a, &b) == 2) g_bid[int(a)] = b != 0;
        else if (sscanf(line, "team %u %u", &a, &b) == 2) { g_schools.push_back(a); g_league[a] = int(b); }
        else if (sscanf(line, "game %u %u %u", &a, &b, &c) == 3) g_games.push_back({ a, b, c });
    }
    fclose(f);
    fprintf(stderr, "[mods] FCS season: %zu schools, %zu games\n", g_schools.size(), g_games.size());
}

fcs::Bracket fcs::Play(const Input& in)
{
    Bracket out;
    if (!Loaded()) return out;
    auto school = [&](uint32_t t) { return t != in.gone && g_league.count(t) != 0; };
    std::vector<uint32_t> schools = g_schools;
    std::erase(schools, in.gone);
    // how good a team is this season: its rating, and some years are better than others
    auto rated = [&](uint32_t t) { const auto r = in.rating.find(t); return r == in.rating.end() ? 60.0 : double(r->second); };
    auto strength = [&](uint32_t t) { return t == in.full || !school(t) ? rated(t) : rated(t) + 3.5 * Normal(in.seed, t, 77, 1); };
    auto simulate = [&](uint32_t week, uint32_t home, uint32_t away, bool neutral)
    {
        double by = 0.85 * (strength(home) - strength(away)) + (neutral ? 0 : 2.5) + 12 * Normal(in.seed, week, home, away);
        int margin = std::max(1, int(std::lround(std::fabs(by))));
        int low = int(std::max(0.0, 20 - margin * 0.25 + 8 * Normal(in.seed, away, week, home)));
        while (!Real(low)) low++;
        while (!Real(low + margin)) margin++;
        const bool won = by > 0;
        return Result{ week, home, away, won ? low + margin : low, won ? low : low + margin };
    };

    // the regular season: what the Dynasty played, and the other games among FCS schools
    std::vector<Result> all;
    std::map<uint32_t, Entry> table;
    for (uint32_t t : schools) table[t].id = t;
    for (const Result& r : in.played) if (r.week < FIRST_WEEK && r.week < in.week && (school(r.home) || school(r.away))) all.push_back(r);
    // The game gives FCS schools to FBS teams as opponents without asking whether they have a game in that week, or gives one to two teams.
    // A school has one game a week: that of the full school, then the first one played, then the one of the real schedule.
    std::stable_partition(all.begin(), all.end(), [&](const Result& r) { return r.home == in.full || r.away == in.full; });
    std::set<std::pair<uint32_t, uint32_t>> busy;              // week, school
    std::vector<std::pair<bool, bool>> counts;                 // of each game: does it count for the home team, for the other one
    for (const Result& r : all)
    {
        const bool home = busy.insert({ r.week, r.home }).second, away = busy.insert({ r.week, r.away }).second;
        counts.push_back({ home, away });
    }
    std::set<uint32_t> booked;
    for (const Result& r : in.coming)
        if (school(r.home) || school(r.away))
            for (uint32_t t : { r.home, r.away }) if (booked.insert(t).second) out.next[t] = r;
    for (const Game& g : g_games)
        if (g.week == in.week && g.away && g.home != in.full && g.away != in.full && g.home != in.gone && g.away != in.gone && !booked.count(g.home) && !booked.count(g.away))
        {
            const uint32_t home = in.season % 2 ? g.away : g.home;
            out.next[g.home] = out.next[g.away] = Result{ g.week, home, home == g.home ? g.away : g.home, 0, 0 };
        }
    for (const Game& g : g_games)
    {
        if (g.home == in.full || g.away == in.full || g.home == in.gone || g.away == in.gone) continue;
        if (g.week >= in.week)
        {
            if (g.away) out.others.push_back({ g.week, in.season % 2 ? g.away : g.home, in.season % 2 ? g.home : g.away, -1, -1 });
            continue;
        }
        if (busy.count({ g.week, g.home }) || (g.away && busy.count({ g.week, g.away }))) continue;
        busy.insert({ g.week, g.home });
        if (g.away) busy.insert({ g.week, g.away });
        if (!g.away) { table[g.home].wins++; continue; }
        all.push_back(in.season % 2 ? simulate(g.week, g.away, g.home, false) : simulate(g.week, g.home, g.away, false));
        out.others.push_back(all.back());
    }
    std::map<uint32_t, Entry> inLeague;
    std::map<uint32_t, std::vector<std::pair<uint32_t, double>>> met;      // opponent, worth of the result
    counts.resize(all.size(), { true, true });
    for (size_t i = 0; i < all.size(); i++)
    {
        const Result& r = all[i];
        const bool home = r.homeScore > r.awayScore, same = school(r.home) && school(r.away) && g_league[r.home] == g_league[r.away];
        const double worth = (home ? 8 : -8) + std::clamp(r.homeScore - r.awayScore, -24, 24) * 0.5;
        for (int side = 0; side < 2; side++)
        {
            const uint32_t t = side ? r.away : r.home, o = side ? r.home : r.away;
            if (!school(t) || !(side ? counts[i].second : counts[i].first)) continue;
            const bool won = side ? !home : home;
            if (r.week + 1 == in.week) out.last[t] = r;
            (won ? table[t].wins : table[t].losses)++;
            if (same) (won ? inLeague[t].wins : inLeague[t].losses)++;
            met[t].push_back({ o, side ? -worth : worth });
        }
    }
    // the ranking: results and how good the opponents were
    std::map<uint32_t, double> rank;
    for (uint32_t t : schools) rank[t] = (strength(t) - 60) * 0.5;
    for (int pass = 0; pass < 40; pass++)
    {
        std::map<uint32_t, double> next;
        for (uint32_t t : schools)
        {
            double sum = (strength(t) - 60) * 0.5 * 2;       // (counts like two games: nothing else is known before the season)
            for (const auto& [o, worth] : met[t])
            {
                const auto r = in.rating.find(o);
                sum += worth + (school(o) ? rank[o] : r == in.rating.end() ? 10 : (r->second - 60) * 0.9);
            }
            next[t] = sum / double(met[t].size() + 2);
        }
        rank.swap(next);
    }
    auto better = [&](uint32_t a, uint32_t b) { return rank[a] != rank[b] ? rank[a] > rank[b] : a < b; };

    // conference champions, then the best of the others
    std::map<int, uint32_t> champion;
    auto share = [&](uint32_t t) { const Entry& e = inLeague[t]; return e.wins + e.losses ? double(e.wins) / (e.wins + e.losses) : 0.0; };
    for (uint32_t t : schools)
    {
        const auto c = champion.find(g_league[t]);
        if (c == champion.end() || share(t) > share(c->second) || (share(t) == share(c->second) && better(t, c->second))) champion[g_league[t]] = t;
    }
    std::set<uint32_t> field, elsewhere;
    for (const auto& [league, t] : champion)
        if (g_bid[league]) field.insert(t);
        else if (t != in.full) elsewhere.insert(t);          // in the Celebration Bowl
    std::vector<uint32_t> order = schools;
    std::sort(order.begin(), order.end(), better);
    out.ranking = order;
    for (int least : { 2, 0, -99 })                          // 7-5 is enough, 6-5 only when nobody better is left
        for (uint32_t t : order)
            if (field.size() < 24 && !elsewhere.count(t) && table[t].wins - table[t].losses >= least) field.insert(t);
    std::vector<uint32_t> seeds(field.begin(), field.end());
    std::sort(seeds.begin(), seeds.end(), better);
    std::map<uint32_t, int> place;
    for (int i = 0; i < 24; i++) { out.seeds[i] = table[seeds[i]]; place[seeds[i]] = i; }

    uint32_t winner[23];
    std::fill(std::begin(winner), std::end(winner), NOBODY);
    for (int round = 0; round < ROUNDS; round++)
        for (int n = 0; n < GAMES_IN[round]; n++)
        {
            const int g = FIRST_OF[round] + n;
            uint32_t a, b;
            if (round == 0) { a = seeds[15 + HOSTS[n]]; b = seeds[16 - HOSTS[n]]; }
            else if (round == 1) { a = seeds[HOSTS[n] - 1]; b = winner[n]; }
            else { a = winner[FIRST_OF[round - 1] + 2 * n]; b = winner[FIRST_OF[round - 1] + 2 * n + 1]; }
            Match& m = out.games[g];
            if (a != NOBODY && b != NOBODY && place[b] < place[a]) std::swap(a, b);     // the better seed is at home
            m.home = a; m.away = b;
            const uint32_t week = FIRST_WEEK + round;
            if (a != NOBODY && b != NOBODY && week == in.week) out.next[a] = out.next[b] = Result{ week, a, b, 0, 0 };
            if (a == NOBODY || b == NOBODY || week >= in.week) continue;
            if (a == in.full || b == in.full)
            {
                for (const Result& r : in.played)
                    if (r.week == week && (r.home == in.full || r.away == in.full))
                    {
                        const bool turned = r.home != a;
                        m.homeScore = turned ? r.awayScore : r.homeScore; m.awayScore = turned ? r.homeScore : r.awayScore;
                    }
                if (m.homeScore < 0) continue;
            }
            else
            {
                const Result r = simulate(week, a, b, round == ROUNDS - 1);
                m.homeScore = r.homeScore; m.awayScore = r.awayScore;
            }
            winner[g] = m.homeScore > m.awayScore ? a : b;
            if (week + 1 == in.week) out.last[a] = out.last[b] = Result{ week, a, b, m.homeScore, m.awayScore };
            rank[winner[g]] += 3;
            table[winner[g]].wins++;
            table[winner[g] == a ? b : a].losses++;
        }
    out.champion = winner[22];
    for (int round = 0; round < ROUNDS; round++)
        for (int n = 0; n < GAMES_IN[round]; n++)
        {
            const Match& m = out.games[FIRST_OF[round] + n];
            if (in.week >= FIRST_WEEK && m.home != NOBODY && m.away != NOBODY && m.home != in.full && m.away != in.full)
                out.others.push_back({ FIRST_WEEK + round, m.home, m.away, m.homeScore, m.awayScore });
        }

    // the poll: every voter sees the schools a little differently, but the same all season. What kind of year a school has shows only in its results.
    for (uint32_t t : schools) rank[t] += (rated(t) - strength(t)) / double(met[t].size() + 2);
    if (out.champion != NOBODY)
    {
        double top = 0;
        for (const auto& [t, r] : rank) top = std::max(top, r);
        rank[out.games[22].home] = rank[out.games[22].away] = top + 5;
        rank[out.champion] = top + 10;
    }
    std::map<uint32_t, Vote> votes;
    for (uint32_t t : schools) votes[t] = { t, 0, 0 };
    for (uint32_t voter = 0; voter < 56; voter++)
    {
        std::vector<std::pair<double, uint32_t>> list;
        for (uint32_t t : schools) list.push_back({ -rank[t] - 1.2 * Normal(in.seed, voter, t, 313), t });
        std::partial_sort(list.begin(), list.begin() + std::min<size_t>(25, list.size()), list.end());
        votes[list[0].second].first++;
        for (int i = 0; i < 25 && i < int(list.size()); i++) votes[list[i].second].points += 25 - i;
    }
    for (const auto& [t, v] : votes) out.poll.push_back(v);
    std::sort(out.poll.begin(), out.poll.end(), [&](const Vote& a, const Vote& b) { return a.points != b.points ? a.points > b.points : better(a.id, b.id); });
    out.season = table;
    out.league = inLeague;
    return out;
}
