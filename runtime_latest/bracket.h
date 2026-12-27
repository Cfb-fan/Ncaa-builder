// The playoff bracket as a picture over the menus (bracket.cpp). Without a mod's bracket.bin (mods/bracket_art.py) there is none.
#pragma once
#include <string>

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
    void Load(const char* path);        // a mod's bracket.bin
    bool Available();
    void Show(const Page& page);
    void Show(const Page24& page);
    void Hide();
    void Label(const std::string& text);        // a heading above the match-up screens; empty: none
    bool Visible();                     // the pad only gets B through while it is
}
