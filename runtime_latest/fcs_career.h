// Road to Glory at an FCS school (fcs_career.cpp)
#pragma once
#include "host.h"
#include <vector>

namespace career
{
    struct Db2 { PPCContext& ctx; uint8_t* base; };
    bool On(Db2 db);                                    // a Road to Glory is being played
    bool IsFcs(uint32_t team);
    uint32_t Full(Db2 db);                              // the FCS school that is a full team in the career; 0: none
    bool Exchange(Db2 db, uint32_t in, uint32_t out);   // one becomes a full team, another is none any more (0: nobody). Who goes, goes first
    std::vector<std::vector<uint32_t>> Ratings(Db2 db, uint32_t position, uint32_t lastYear);      // the players of every school of host::FcsSchools() there, up to this year of college
    void Number(PPCContext& ctx, uint8_t* base, const char* name, uint32_t argument, uint32_t value);      // a number a menu's script hands to the game
}
