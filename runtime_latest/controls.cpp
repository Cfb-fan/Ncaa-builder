// Custom controls (controls.h): the game's side. controls.txt is read again when it changes, so the launcher can be used while the game runs.
//
//   [controller]        the game's button = the one on the player's controller; those not named stay as they are
//   A=X
//   X=NONE
//   [keyboard]          the game's button = Windows' number of the key; 0: none
//   A=32
//   [options]
//   menus=1             the controller's part counts in the menus too
//
// Without menus=1 the menus keep the usual buttons, since their pictures of buttons mean the ones on the controller. That includes the
// screens during a match (play call, pause): see OnField in hooks.cpp.
#include "controls.h"
#include "host.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace
{
std::mutex g_lock;
controls::Layout g_layout;
bool g_field = false;
// held: pressed since before the field or menu came, not counted until released; changes: how often one came (the game may skip a state with the same number)
struct Player { bool field = false; uint32_t held = 0, changes = 0; } g_players[4];

int Find(const std::string& name)
{
    for (int i = 0; i < controls::kCount; i++) if (name == controls::kControls[i].name) return i;
    return -1;
}

controls::Layout Read(const std::filesystem::path& path)
{
    controls::Layout l;
    std::ifstream f(path);
    std::string line, part;
    int changed = 0;
    while (std::getline(f, line))
    {
        line.erase(std::remove_if(line.begin(), line.end(), [](unsigned char c) { return c <= 32; }), line.end());
        if (line.empty() || line[0] == ';') continue;
        if (line[0] == '[') { part = line; continue; }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string name = line.substr(0, eq), value = line.substr(eq + 1);
        if (part == "[options]") { if (name == "menus") l.menus = value == "1"; continue; }
        const int i = Find(name);
        if (i < 0) continue;
        if (part == "[controller]" && (value == "NONE" || Find(value) >= 0)) l.pad[i] = Find(value);
        else if (part == "[keyboard]") { const int k = atoi(value.c_str()); if (k >= 0 && k < 256) l.key[i] = k; }
    }
    for (int i = 0; i < controls::kCount; i++) changed += (l.pad[i] != i) + (l.key[i] != controls::kControls[i].key);
    if (changed) fprintf(stderr, "[input] own controls: %d changed%s\n", changed, l.menus ? ", in the menus too" : "");
    return l;
}
}

controls::Layout controls::Now()
{
    using namespace std::chrono;
    static steady_clock::time_point next{};
    static std::filesystem::file_time_type seen{};
    std::lock_guard lock(g_lock);
    if (const auto now = steady_clock::now(); now >= next)
    {
        next = now + seconds(1);
        const std::filesystem::path path = std::filesystem::path(host::DataRoot()) / "controls.txt";
        std::error_code ec;
        auto t = std::filesystem::last_write_time(path, ec);
        if (ec) t = {};
        if (t != seen) { seen = t; g_layout = Read(path); }
    }
    return g_layout;
}

void controls::OnField(bool on)
{
    std::lock_guard lock(g_lock);
    g_field = on;
}

controls::Pad controls::Map(uint32_t player, const Pad& real, uint32_t& packet)
{
    const Layout l = Now();
    std::lock_guard lock(g_lock);
    const bool field = g_field || l.menus;
    bool own = false;
    for (int i = 0; i < kCount; i++) own |= l.pad[i] != i;
    Player& p = g_players[player & 3];
    // A button that is still down when the play begins or ends means something else from then on: it picked a play, and must not snap the ball
    uint32_t down = 0;
    for (int i = 0; i < kCount; i++) if (Down(real, i)) down |= 1u << i;
    if (field != p.field) { p.field = field; p.held = own ? down : 0; p.changes++; }
    packet += p.changes;
    p.held &= down;
    if (!own || (!field && !p.held)) return real;

    int v[kCount];
    for (int i = 0; i < kCount; i++)
    {
        const int from = field ? l.pad[i] : i;
        v[i] = from < 0 || (p.held >> from & 1 && l.pad[from] != from) ? 0 : Level(real, from);
        if (from >= LSUP && i < LSUP && v[i] <= 16000) v[i] = 0;            // a stick at rest is never quite still
        else if (from >= LT && from <= RT && i < LT && !Down(real, from)) v[i] = 0;
    }
    Pad r{};
    for (int i = 0; i < LT; i++) if (v[i]) r.buttons |= kBits[i];
    r.lt = uint8_t((v[LT] * 255 + 16383) / 32767); r.rt = uint8_t((v[RT] * 255 + 16383) / 32767);
    r.ly = int16_t(v[LSUP] - v[LSDOWN]); r.lx = int16_t(v[LSRIGHT] - v[LSLEFT]);
    r.ry = int16_t(v[RSUP] - v[RSDOWN]); r.rx = int16_t(v[RSRIGHT] - v[RSLEFT]);
    return r;
}
