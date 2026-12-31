// The playoff bracket as a picture over the menus (bracket.cpp). Without a mod's bracket.bin (mods/bracket_art.py) there is none.
#pragma once
#include <string>
#include <vector>

namespace bracket
{
    struct Team { int logo = -1, wins = 0, losses = 0, score = -1; std::string name; };     // logo < 0: not known; score < 0: not played
    struct Page
    {
        // 0-3 seeds 1-4, 4-11 seeds 5-12; 12-15 winners of 8/9, 5/12, 7/10, 6/11; 16-19 winners of the games of seeds 1, 4, 2, 3; 20-21 finalists
        Team teams[22];
        Team champion;
        std::string title, status, city, stadium, date;
    };
    struct Page24                       // the FCS playoff, drawn from scratch
    {
        struct Line { Team team; int seed = 0; };       // seed 0: not known
        Line first[16], second[16], quarter[8], semi[4], final[2];      // two lines per game, from the top left down and then the top right down
        Team champion;
        std::string title, status, place, date;
    };
    struct Career                       // Road to Glory (portal.cpp): schools, statistics and earnings
    {
        struct Line { std::string year, rating, games, stats, awards, deal, bonus, earned; Team school; bool current = false; };
        std::vector<Line> lines;
        std::vector<Team> schools;      // in the order he was there
        std::string title, status, total, season, deal, games;
    };
    struct Portal                       // Road to Glory: the schools that want him
    {
        struct Line { Team school; std::string rating, conference, role, deal, bonus; bool stay = false; };
        std::vector<Line> lines;
        std::string title, status, note;
        int focus = 0, chosen = -1;     // chosen: where he plays next season
        bool open = false, asking = false, popup = false;
    };
    void Load(const char* path);        // a mod's bracket.bin
    bool Available();
    void Show(const Page& page);
    void Show(const Page24& page);
    void Show(const Career& page);
    void Show(const Portal& page);
    void Hide();
    void Label(const std::string& text);        // a heading above the match-up screens; empty: none
    bool Visible();                     // the pad only gets B through while it is
}
