// First person: the picture is seen through the eyes of the player the user controls.
// Personal project; not for redistribution.
//
// During a match the picture's camera is chosen by a "director" ([83EF2354]); 835E2168 names the kind of shot, 2 being the play itself.
// Everything that draws asks two functions for the camera: 824FEA88 for the view matrix and 824FE9F0 for the projection. Their answers are
// replaced here while a play is shown, and nothing else is touched: the game's own cameras run on, and close-ups, replays, the play call and
// matches with nobody at the controls look as always. The stick means directions on the field to the game (up: away from its own camera), so it
// is turned by as much as the view differs from that camera. Not in online matches, where both games must see the same.
#include "host.h"
#include "firstperson.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
    std::atomic<bool> g_on{ getenv("NCAA_FIRSTPERSON") && atoi(getenv("NCAA_FIRSTPERSON")) != 0 };
    std::atomic<uint32_t> g_state{ 0 };
    std::atomic<bool> g_paused{ false }, g_steering{ false };
    std::atomic<float> g_turn{ 0 };     // how far the view is turned from the game's camera

    // NCAA_FPLOG=1 (tests): these can be changed while the game runs, in ncaa14_data\fp.txt
    const bool g_log = getenv("NCAA_FPLOG") != nullptr;
    struct
    {
        float forward = 0.1f, up = 0.02f;                       // from the middle of the eyes, in yards: just outside the face mask
        float nearPlane = 0.05f, fov = 1.66f;                   // horizontal, 95 degrees
        float turn = 0.45f, nod = 0.2f, bob = 0.08f;            // smoothing, in seconds
        float runner = 0.35f, passer = 0.5f;                    // how much of the head's own turning is seen
    } g_set;

    float LoadF(uint32_t a) { uint32_t v = host::Load32(a); float f; memcpy(&f, &v, 4); return f; }
    void StoreF(uint32_t a, float f) { uint32_t v; memcpy(&v, &f, 4); host::Store32(a, v); }
    struct V { float x, y, z; };
    V LoadV(uint32_t a) { return { LoadF(a), LoadF(a + 4), LoadF(a + 8) }; }
    constexpr float kPi = 3.14159265f;
    float Wrap(float a) { return std::remainder(a, 2 * kPi); }
    float Mix(float a, float b, float t) { return a + (b - a) * t; }
    float Ease(float dt, float tau) { return 1 - expf(-dt / tau); }
    double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

    constexpr uint32_t kGameCamera = 0x83E48274, kDirector = 0x83EF2354, kPlayers = 0x83EEE7E0, kSkeletons = 0x83EEF528, kPlayerClass = 0x820392B8, kBalls = 0x83EEF544;

    // The player a user controls: +2736 holds the user's number, 255 for the computer. Nobody when two people play on this PC.
    uint32_t Controlled()
    {
        uint32_t found = 0;
        for (uint32_t i = 0; i < 22; i++)
        {
            uint32_t p = host::Load32(kPlayers + 4 * i);
            if (!p || host::Load32(p) != kPlayerClass) return 0;
            if ((host::Load32(p + 2736) & 0xFF) < 4) { if (found) return 0; found = p; }
        }
        return found && host::Load32(found + 860) && host::Load32(kSkeletons) ? found : 0;
    }
    // A body part's matrix: x axis, y axis, z axis, place, 16 bytes each. 0 the whole body (z: where it faces), 4 the head (y: where it looks), 7 and 8 the eyes.
    uint32_t Part(uint32_t player, uint32_t part)
    {
        uint32_t map = host::Load32(host::Load32(host::Load32(kSkeletons) + 12) + 4 * host::Load32(player + 856));
        return host::Load32(player + 860) + 64 * host::Load16(map + 2 * (part + 4));
    }
    uint32_t Ball() { uint32_t m = host::Load32(kBalls); return m ? host::Load32(m + 4 * (host::Load32(m + 36) + 1)) : 0; }

    struct Pose { V pos{}; float yaw = 0, pitch = 0; };
    struct
    {
        bool on = false;
        uint32_t player = 0, snapper = 0, state = 0;    // snapper: who was controlled at the snap, near the ball
        float line = 0;                                 // where the ball was then
        float base = 0, aside = 0;                      // the view's direction: where the body goes, and the head's part
        Pose eyes, from, now;                           // the player's; the view when control changed; what is shown
        float glide = 1, height = 0;
        double last = 0;
        float game = 0; bool known = false;             // direction of the game's own camera: along the field, one way or the other
    } g_view;

    // Once per picture: where the player's eyes are and where they look.
    void Look(bool allowed)
    {
        auto& v = g_view;
        double now = Now(); float dt = float(now - v.last); v.last = now;
        uint32_t player = allowed ? Controlled() : 0;
        if (!player) { v.on = false; g_steering = false; return; }
        bool cut = !v.on || dt > 0.5f, other = player != v.player;
        dt = std::clamp(dt, 0.001f, 0.1f);

        V left = LoadV(Part(player, 7) + 48), right = LoadV(Part(player, 8) + 48), look = LoadV(Part(player, 4) + 16), body = LoadV(Part(player, 0) + 32), place = LoadV(player + 80);
        float head = atan2f(look.x, look.z), heading = atan2f(body.x, body.z);
        uint32_t state = g_state, ball = Ball();
        if (state != v.state)
        {
            v.state = state; v.snapper = 0;
            if (state == 3 && ball) { v.line = LoadF(ball + 88); if (fabsf(place.z - v.line) < 17) v.snapper = player; }
        }
        bool has = host::Load32(player + 928) == 2, flying = state == 3 && ball && !host::Load32(ball + 316);
        // a passer (or punter) looks downfield as long as he stays behind the line
        bool passer = state == 3 && has && player == v.snapper && v.known && (place.z - v.line) * cosf(v.game) < 0.5f;
        float base = passer ? v.game : flying ? head : heading;
        float aside = flying && !passer ? 0 : std::clamp(Wrap(head - base), -1.2f, 1.2f) * (passer ? g_set.passer : g_set.runner);
        float pitch = atan2f(look.y, sqrtf(look.x * look.x + look.z * look.z)); pitch = std::clamp(pitch < 0 ? pitch * 0.5f : pitch, -0.4f, 0.6f);
        float height = (left.y + right.y) / 2 + look.y * g_set.forward + g_set.up;
        if (cut || other) { v.base = base; v.aside = aside; v.eyes.pitch = pitch; v.height = height; }
        else
        {
            float step = Wrap(base - v.base) * Ease(dt, g_set.turn), most = 2.0f * dt;     // no faster than 115 degrees a second
            v.base = Wrap(v.base + std::clamp(step, -most, most));
            v.aside = Mix(v.aside, aside, Ease(dt, g_set.turn));
            v.eyes.pitch = Mix(v.eyes.pitch, pitch, Ease(dt, g_set.nod));
            v.height = Mix(v.height, height, Ease(dt, g_set.bob));
        }
        v.eyes.yaw = Wrap(v.base + v.aside);
        v.eyes.pos = { (left.x + right.x) / 2 + look.x * g_set.forward, v.height, (left.z + right.z) / 2 + look.z * g_set.forward };

        // control went to another player: glide over to him
        if (cut) v.glide = 1; else if (other) { v.from = v.now; v.glide = 0; }
        v.now = v.eyes;
        if (v.glide < 1)
        {
            v.glide = std::min(1.0f, v.glide + dt / 0.35f);
            float t = v.glide * v.glide * (3 - 2 * v.glide);
            v.now.pos = { Mix(v.from.pos.x, v.eyes.pos.x, t), Mix(v.from.pos.y, v.eyes.pos.y, t), Mix(v.from.pos.z, v.eyes.pos.z, t) };
            v.now.yaw = Wrap(v.from.yaw + Wrap(v.eyes.yaw - v.from.yaw) * t); v.now.pitch = Mix(v.from.pitch, v.eyes.pitch, t);
        }
        v.on = true; v.player = player;
        g_turn = Wrap(v.game - v.base); g_steering = v.known;
        if (g_log) { static int n = 0; if (n++ % 6 == 0) fprintf(stderr, "[fp] state %u %08X%s%s%s base %.0f aside %.0f pitch %.0f, game %.0f\n", state, player, has ? " has" : "", flying ? " flying" : "", passer ? " passer" : "", v.base * 57.3f, v.aside * 57.3f, v.now.pitch * 57.3f, v.game * 57.3f); }
    }
}

void firstperson::Toggle() { g_on = !g_on; fprintf(stderr, "[fp] %s\n", g_on ? "on" : "off"); }
void firstperson::Match(uint32_t state, bool paused) { g_state = state; g_paused = paused; }
bool firstperson::Steer(uint16_t buttons, int16_t& x, int16_t& y)
{
    uint32_t state = g_state;
    // before the snap the stick also answers the choices behind the D-pad, X and Y (shifts, hot routes): up is up then
    static std::atomic<double> choosing{ 0 };
    if (buttons & 0xC00F) choosing = Now() + 2.5;
    if (state == 1 && Now() < choosing) return false;
    if (!g_steering || g_paused || (state != 1 && state != 3) || (!x && !y)) return false;
    float a = g_turn, s = sinf(a), c = cosf(a), nx = x * c + y * s, ny = y * c - x * s;
    x = int16_t(std::clamp(nx, -32767.0f, 32767.0f)); y = int16_t(std::clamp(ny, -32767.0f, 32767.0f));
    return true;
}

extern "C" PPC_FUNC(__imp__sub_824F5D88); extern "C" PPC_FUNC(__imp__sub_835E2168); extern "C" PPC_FUNC(__imp__sub_825577F8);
static bool Playing(PPCContext& ctx, uint8_t* base)
{
    if (!g_on || !host::Load32(kGameCamera) || !host::Load32(kDirector)) return false;
    PPCContext c = ctx; __imp__sub_825577F8(c, base); if (c.r3.u32 & 255) return false;                         // online
    c = ctx; c.r3.u64 = host::Load32(kGameCamera); __imp__sub_824F5D88(c, base); if (!(c.r3.u32 & 255)) return false;   // no director
    c = ctx; c.r3.u64 = host::Load32(kDirector); __imp__sub_835E2168(c, base); return c.r3.u32 == 2;
}
// The scene of one picture.
extern "C" PPC_FUNC(__imp__sub_8283DF80);
PPC_FUNC(sub_8283DF80)
{
    if (static double next = 0; g_log && Now() > next)
    {
        next = Now() + 0.5; float* v = &g_set.forward;
        if (FILE* f = fopen("ncaa14_data/fp.txt", "r")) { for (size_t i = 0; i < sizeof g_set / 4; i++) if (fscanf(f, "%f", v + i) != 1) break; fclose(f); }
    }
    Look(Playing(ctx, base));
    __imp__sub_8283DF80(ctx, base);
}
// The view: the camera's axes in columns (right, up, back), and its place in the last row.
extern "C" PPC_FUNC(__imp__sub_824FEA88);
PPC_FUNC(sub_824FEA88)
{
    uint32_t out = ctx.r4.u32;
    __imp__sub_824FEA88(ctx, base);
    if (!g_view.on) return;
    if (float x = -LoadF(out + 8), z = -LoadF(out + 40); fabsf(x) < fabsf(z)) { g_view.game = z > 0 ? 0 : kPi; g_view.known = true; }
    const Pose& p = g_view.now;
    float sy = sinf(p.yaw), cy = cosf(p.yaw), sp = sinf(p.pitch), cp = cosf(p.pitch);
    const V axes[3]{ { -cy, 0, sy }, { -sy * sp, cp, -cy * sp }, { -sy * cp, -sp, -cy * cp } };
    for (int c = 0; c < 3; c++)
    {
        const V& a = axes[c];
        StoreF(out + 4 * c, a.x); StoreF(out + 16 + 4 * c, a.y); StoreF(out + 32 + 4 * c, a.z);
        StoreF(out + 48 + 4 * c, -(p.pos.x * a.x + p.pos.y * a.y + p.pos.z * a.z));
    }
    for (int r = 0; r < 4; r++) StoreF(out + 16 * r + 12, r == 3 ? 1.0f : 0.0f);
}
// The projection: as wide as eyes see, and starting right in front of the face.
extern "C" PPC_FUNC(__imp__sub_824FE9F0);
PPC_FUNC(sub_824FE9F0)
{
    uint32_t out = ctx.r4.u32;
    __imp__sub_824FE9F0(ctx, base);
    if (!g_view.on) return;
    float x = LoadF(out), y = LoadF(out + 20), a = LoadF(out + 40), b = LoadF(out + 56);
    if (!(x > 0) || a >= -1) return;                                        // (-far / (far - near), -far * near / (far - near))
    float end = b / (a + 1), wide = 1 / tanf(g_set.fov / 2), n = g_set.nearPlane;
    StoreF(out, wide); StoreF(out + 20, wide * y / x); StoreF(out + 40, end / (n - end)); StoreF(out + 56, n * end / (n - end));
}
