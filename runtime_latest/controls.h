// Custom controls: which button of the player's controller, and which key, is which button of the game. The launcher's window
// (launcher/controls.h) writes ncaa14_data\controls.txt, the game reads it (controls.cpp). Both use the list below.
#pragma once
#include <cstdint>

namespace controls
{
    constexpr int kCount = 24;
    // in the order of the console's own pad keys (xam.cpp, kPadKeys): the buttons, the triggers, the sticks' directions
    enum { UP, DOWN, LEFT, RIGHT, START, BACK, LS, RS, LB, RB, A, B, X, Y, LT, RT, LSUP, LSDOWN, LSRIGHT, LSLEFT, RSUP, RSDOWN, RSRIGHT, RSLEFT };
    constexpr uint16_t kBits[] = { 0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x1000, 0x2000, 0x4000, 0x8000 };  // of the buttons, as XInput has them
    struct Control
    {
        const char* name;       // in controls.txt
        const wchar_t* text;    // in the launcher
        int key;                // the usual key (Windows' number for it); 0: none
    };
    constexpr Control kControls[kCount] = {
        { "UP", L"D-pad up", 0x68 }, { "DOWN", L"D-pad down", 0x62 }, { "LEFT", L"D-pad left", 0x64 }, { "RIGHT", L"D-pad right", 0x66 },
        { "START", L"Start", 0x1B }, { "BACK", L"Back", 0x09 }, { "LS", L"Left stick click", 0 }, { "RS", L"Right stick click", 0 },
        { "LB", L"LB", 'Q' }, { "RB", L"RB", 'E' }, { "A", L"A", 0x0D }, { "B", L"B", 0x08 }, { "X", L"X", 'X' }, { "Y", L"Y", 'Y' },
        { "LT", L"LT", 'Z' }, { "RT", L"RT", 'C' },
        { "LSUP", L"Left stick up", 'W' }, { "LSDOWN", L"Left stick down", 'S' }, { "LSRIGHT", L"Left stick right", 'D' }, { "LSLEFT", L"Left stick left", 'A' },
        { "RSUP", L"Right stick up", 'I' }, { "RSDOWN", L"Right stick down", 'K' }, { "RSRIGHT", L"Right stick right", 'L' }, { "RSLEFT", L"Right stick left", 'J' },
    };
    // The arrow keys move the left stick as well, unless they are used for something else
    struct Arrow { int key, control; };
    constexpr Arrow kArrows[4] = { { 0x26, LSUP }, { 0x28, LSDOWN }, { 0x27, LSRIGHT }, { 0x25, LSLEFT } };

    struct Pad { uint16_t buttons; uint8_t lt, rt; int16_t lx, ly, rx, ry; };                      // as XInput has it
    // How far one control is pressed, 0 to 32767
    inline int Level(const Pad& p, int control)
    {
        if (control < 0 || control >= kCount) return 0;
        if (control < LT) return p.buttons & kBits[control] ? 32767 : 0;
        if (control <= RT) return (control == LT ? p.lt : p.rt) * 32767 / 255;
        const int v[] = { p.ly, -p.ly, p.lx, -p.lx, p.ry, -p.ry, p.rx, -p.rx };
        return v[control - LSUP] < 0 ? 0 : v[control - LSUP] > 32767 ? 32767 : v[control - LSUP];
    }
    // ... and whether that counts as pressed: a trigger past its rest, a stick halfway
    inline bool Down(const Pad& p, int control) { return Level(p, control) > (control <= Y ? 0 : control <= RT ? 30 * 32767 / 255 : 16000); }

    struct Layout
    {
        int pad[kCount], key[kCount];   // for each button of the game: the controller's (-1: none), the key's number (0: none)
        bool menus = false;             // the controller's part counts in the menus too
        Layout() { for (int i = 0; i < kCount; i++) { pad[i] = i; key[i] = kControls[i].key; } }
        bool Arrow(int i) const { for (int k : key) if (k == kArrows[i].key) return false; return true; }
    };

    // --- the game's side (controls.cpp) ---
    Layout Now();                               // as controls.txt has it at the moment
    Pad Map(uint32_t player, const Pad& real, uint32_t& packet);    // what the game gets for the state of a controller; packet: its number
    void OnField(bool on);                      // a play is on, rather than a menu
}
