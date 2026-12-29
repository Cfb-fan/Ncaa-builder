// First person: the picture is seen through the eyes of the player the user controls (firstperson.cpp).
#pragma once
#include <cstdint>

namespace firstperson
{
    void Toggle();                              // F7 in the game; NCAA_FIRSTPERSON=1 starts with it on
    void Match(uint32_t state, bool paused);    // from hooks.cpp: 1 before the snap, 3 the play, 4 after it, 5 the play call
    bool Steer(uint16_t buttons, int16_t& x, int16_t& y);   // the left stick as the game needs it, so that up is where the player looks; true if it was turned
}
