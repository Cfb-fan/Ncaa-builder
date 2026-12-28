// The season and the 24-team playoff of the FCS schools. The game only plays the games of the one school that is a full team (and those
// against FBS teams); all others are worked out here, always the same way from a number that is kept in the Dynasty. No database in here:
// playoff.cpp reads and writes it.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace fcs
{
    constexpr uint32_t NOBODY = 1023;
    constexpr uint32_t FIRST_WEEK = 17;             // SEWN of the first round; the title game is four weeks later
    constexpr int ROUNDS = 5;

    struct Result { uint32_t week, home, away; int homeScore, awayScore; };      // a game that was played in the Dynasty
    struct Input
    {
        uint32_t seed = 0, week = 0, full = NOBODY;  // week: those before it are over; full: the school that is a full team
        uint32_t gone = NOBODY;                     // the one that is an FBS team now
        int season = 0;                             // 0: the first
        std::map<uint32_t, int> rating;             // overall, all teams
        std::vector<Result> played;
        std::vector<Result> coming;                 // the Dynasty's games of this week, without scores
    };
    struct Entry { uint32_t id = NOBODY; int wins = 0, losses = 0; };
    struct Vote { uint32_t id; int points, first; };                             // first: votes for the first place
    struct Match { uint32_t home = NOBODY, away = NOBODY; int homeScore = -1, awayScore = -1; };   // no score: not played
    struct Bracket
    {
        Entry seeds[24];
        // 0-7 first round, 8-15 second (HOSTS: the seed that waits there), 16-19 quarterfinals, 20-21 semifinals, 22 final; game n of a
        // round is played by the winners of games 2n and 2n+1 of the one before
        Match games[23];
        uint32_t champion = NOBODY;
        std::vector<uint32_t> ranking;              // all schools, best first, by the regular season
        std::vector<Vote> poll;                     // the same after 56 voters have named their 25 best; with the playoff
        std::map<uint32_t, Result> last, next;      // every school's game last week and this week
        std::map<uint32_t, Entry> season, league;   // every school's games so far (with the playoff), and those in its conference
        // All games of the season that are not the Dynasty's own, the playoff's too as far as it is known; to be played: -1. The ones of this
        // week and later are those of the real schedule: a school may have been given to somebody else in the Dynasty.
        std::vector<Result> others;
    };
    constexpr int HOSTS[8] = { 1, 8, 5, 4, 3, 6, 7, 2 };
    constexpr int FIRST_OF[ROUNDS] = { 0, 8, 16, 20, 22 }, GAMES_IN[ROUNDS] = { 8, 8, 4, 2, 1 };

    void Load(const char* path);                    // a mod's fcs_season.txt
    bool Loaded();
    const std::vector<uint32_t>& Schools();
    uint32_t FinalStadium();                        // SGID of the title game
    Bracket Play(const Input& in);
}
