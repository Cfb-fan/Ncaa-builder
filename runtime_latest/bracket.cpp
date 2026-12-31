// Draws the playoff bracket: the look and the places of the NCAA 14 Dynasty Tool's 12-team page (1600 x 900), at 1920 x 1080.
#include "bracket.h"
#include "render.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

namespace
{
constexpr int W = 1920, H = 1080;
constexpr float SCALE = 1.2f, TOP = 44;                 // the tool's page starts below its title bar
struct Picture { int w = 0, h = 0; std::vector<uint32_t> px; };     // BGRA, colours multiplied by alpha
std::map<std::string, Picture> g_pictures;
std::vector<uint8_t> g_font;
const char* g_face = "Bahnschrift SemiBold Condensed";   // one of Windows', if bracket.bin has no font
std::vector<uint32_t> g_page;
std::atomic<bool> g_visible{ false }, g_label{ false };

int At(float v) { return int(v * SCALE + 0.5f); }

void Blend(int x, int y, uint32_t s)
{
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    const uint32_t a = 255 - (s >> 24);
    uint32_t& d = g_page[y * W + x];
    uint32_t r = 0xFF000000;
    for (int c = 0; c < 24; c += 8) r |= std::min(255u, (s >> c & 255) + (d >> c & 255) * a / 255) << c;
    d = r;
}
// centre x and top (or the middle) on the tool's page
void Put(const std::string& name, float x, float y, bool middle = false)
{
    const auto it = g_pictures.find(name);
    if (it == g_pictures.end()) return;
    const Picture& p = it->second;
    const int left = At(x) - p.w / 2, top = At(y + TOP) - (middle ? p.h / 2 : 0);
    for (int j = 0; j < p.h; j++) for (int i = 0; i < p.w; i++) if (const uint32_t s = p.px[j * p.w + i]) Blend(left + i, top + j, s);
}
void Fill(int x0, int y0, int x1, int y1, uint32_t c)
{
    for (int y = y0; y < y1; y++) std::fill(&g_page[y * W + x0], &g_page[y * W + x0] + (x1 - x0), 0xFF000000 | c);
}

// the same picture smaller: h high at most and 36 wide, its middle at x, y (in the picture itself, not the tool's page)
void PutSmall(const std::string& name, int x, int y, int h)
{
    const auto it = g_pictures.find(name);
    if (it == g_pictures.end() || !it->second.h) return;
    const Picture& p = it->second;
    if (p.w * h > 36 * p.h) h = std::max(1, 36 * p.h / p.w);
    const int w = std::max(1, p.w * h / p.h);
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++)
    {
        const int x0 = i * p.w / w, x1 = std::max(x0 + 1, (i + 1) * p.w / w), y0 = j * p.h / h, y1 = std::max(y0 + 1, (j + 1) * p.h / h);
        uint32_t sum[4] = {}, s = 0;
        for (int v = y0; v < y1; v++) for (int u = x0; u < x1; u++) for (int c = 0; c < 4; c++) sum[c] += p.px[v * p.w + u] >> 8 * c & 255;
        for (int c = 0; c < 4; c++) s |= sum[c] / uint32_t((x1 - x0) * (y1 - y0)) << 8 * c;
        if (s) Blend(x - w / 2 + i, y - h / 2 + j, s);
    }
}

enum Align { Left, Centre, Right };
// y: the middle of the line, from the top of the picture
void Text(const std::string& s, float x, float y, float size, Align align = Centre, uint32_t colour = 0xEEEEEE, bool shadow = true)
{
#ifdef _WIN32
    if (s.empty()) return;
    static HDC dc = CreateCompatibleDC(nullptr);
    static std::map<int, HFONT> fonts;
    const int px = At(size);
    HFONT& font = fonts[px];
    if (!font) font = CreateFontA(-px, 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, g_face);
    SelectObject(dc, font);
    SetTextCharacterExtra(dc, 1);
    SIZE z{};
    GetTextExtentPoint32A(dc, s.c_str(), int(s.size()), &z);
    BITMAPINFO bi{};
    bi.bmiHeader = { sizeof(BITMAPINFOHEADER), z.cx + 4, -z.cy, 1, 32, BI_RGB };
    uint32_t* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**)&bits, nullptr, 0);
    if (!bmp) return;
    HGDIOBJ old = SelectObject(dc, bmp);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    TextOutA(dc, 1, 0, s.c_str(), int(s.size()));
    GdiFlush();
    const int left = At(x) - (align == Centre ? z.cx / 2 : align == Right ? z.cx : 0), top = At(y) - z.cy / 2, w = z.cx + 4;
    for (int pass = shadow ? 0 : 1; pass < 2; pass++)
        for (int j = 0; j < z.cy; j++)
            for (int i = 0; i < w; i++)
                if (uint32_t a = bits[j * w + i] & 255)
                {
                    uint32_t c = a << 24;
                    if (pass) for (int k = 0; k < 24; k += 8) c |= (colour >> k & 255) * a / 255 << k;
                    Blend(left + i + (pass ? 0 : 1), top + j + (pass ? 0 : 2), c);
                }
    SelectObject(dc, old);
    DeleteObject(bmp);
#endif
}

// text that has to fit: smaller letters if it is too long
void TextIn(const std::string& s, float x, float y, float size, float room, uint32_t colour)
{
#ifdef _WIN32
    static HDC dc = CreateCompatibleDC(nullptr);
    for (; size > 9; size -= 1)
    {
        HFONT font = CreateFontA(-At(size), 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, g_face);
        HGDIOBJ old = SelectObject(dc, font);
        SetTextCharacterExtra(dc, 1);
        SIZE z{};
        GetTextExtentPoint32A(dc, s.c_str(), int(s.size()), &z);
        SelectObject(dc, old);
        DeleteObject(font);
        if (z.cx <= room * SCALE) break;
    }
#endif
    Text(s, x, y, size, Left, colour);
}

std::string Caption(const bracket::Team& t) { return t.name + " (" + std::to_string(t.wins) + "-" + std::to_string(t.losses) + ")"; }

void Header(const std::string& title, const std::string& status)
{
    Fill(0, 0, W, At(TOP) - 2, 0x2A2A2A);
    Fill(0, At(TOP) - 2, W, At(TOP), 0x404040);
    Text(title, 30, 21, 21, Left);
    Text(status, 800, 21, 17, Centre, 0xBBBBBB);
    Text("Back", 1570, 21, 17, Right);
    const float bx = (1570 - 52) * SCALE, by = 21 * SCALE, r = 14.5f;
    for (int y = int(by - r - 1); y < by + r + 1; y++)
        for (int x = int(bx - r - 1); x < bx + r + 1; x++)
        {
            const float d = std::sqrt((x - bx) * (x - bx) + (y - by) * (y - by));
            const uint32_t a = uint32_t(std::clamp(r - d + 0.5f, 0.0f, 1.0f) * 255);
            if (a) Blend(x, y, a << 24 | 0xC8 * a / 255 << 16 | 0x20 * a / 255 << 8 | 0x20 * a / 255);
        }
    Text("B", 1570 - 51.5f, 21, 15);
}

struct Place { float x, y; };                           // centre, top
constexpr Place PLACES[22] = {
    { 365, 215 }, { 1235, 215 }, { 1235, 695 }, { 365, 695 },
    { 112, 501.25f }, { 1488, 501.25f }, { 1488, 313.75f }, { 112, 313.75f }, { 112, 403.75f }, { 1488, 403.75f }, { 1488, 596.25f }, { 112, 596.25f },
    { 365, 358.75f }, { 365, 548.75f }, { 1235, 358.75f }, { 1235, 548.75f },
    { 585, 348.75f }, { 585, 558.75f }, { 1015, 348.75f }, { 1015, 558.75f },
    { 700, 453.75f }, { 900, 453.75f } };
}

void bracket::Load(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f) return;
    char magic[4]; uint32_t n = 0;
    bool ok = fread(magic, 1, 4, f) == 4 && !memcmp(magic, "BRKT", 4) && fread(&n, 4, 1, f) == 1 && n < 4096;
    g_pictures.clear();
    for (uint32_t i = 0; ok && i < n; i++)
    {
        char name[17] = {}; uint32_t v[3];
        ok = fread(name, 1, 16, f) == 16 && fread(v, 4, 3, f) == 3 && v[0] <= W && v[1] <= H && v[2] <= W * H * 4 && (!v[0] || v[2] == v[0] * v[1] * 4);
        if (!ok) break;
        if (!v[0]) { g_font.resize(v[2]); ok = fread(g_font.data(), 1, v[2], f) == v[2]; continue; }
        Picture& p = g_pictures[name];
        p.w = v[0]; p.h = v[1]; p.px.resize(v[0] * v[1]);
        ok = fread(p.px.data(), 1, v[2], f) == v[2];
    }
    fclose(f);
    if (!ok) { g_pictures.clear(); fprintf(stderr, "[mods] %s is damaged: no bracket\n", path); return; }
#ifdef _WIN32
    DWORD count = 0;
    if (!g_font.empty() && AddFontMemResourceEx(g_font.data(), DWORD(g_font.size()), nullptr, &count)) g_face = "Endzone Sans Cond Medium";
#endif
    fprintf(stderr, "[mods] playoff bracket: %zu pictures\n", g_pictures.size());
}

bool bracket::Available() { return !g_pictures.empty(); }
bool bracket::Visible() { return g_visible; }

void bracket::Show(const Page& page)
{
    if (!Available()) return;
    g_page.assign(W * H, 0xFF181818);
    const Picture& back = g_pictures["page"];
    for (int y = 0; y < back.h && y + At(TOP) < H; y++) std::copy_n(&back.px[y * back.w], std::min(back.w, W), &g_page[(y + At(TOP)) * W]);

    Header(page.title, page.status);
    Put("cfp", 800, 40);
    Text(page.city, 800, TOP + 290, 20);
    Text(page.stadium, 800, TOP + 316, 17, Centre, 0xBBBBBB);
    Text(page.date, 800, TOP + 340, 17, Centre, 0xBBBBBB);

    static const struct { const char* name; float x, y; } bowls[] = {
        { "bowl28", 577, 450 }, { "bowl27", 1023, 450 }, { "bowl12", 420, 290 }, { "bowl25", 420, 627.5f }, { "bowl26", 1180, 290 }, { "bowl17", 1180, 627.5f } };
    for (const auto& b : bowls) Put(b.name, b.x, b.y);

    for (int i = 0; i < 22; i++)
    {
        const Team& t = page.teams[i];
        const Place at = PLACES[i];
        if (t.logo < 0) continue;
        Put("logo" + std::to_string(t.logo), at.x, at.y + 28, true);
        if (t.score >= 0)
        {
            const float x = at.x + (at.x < 800 ? 1 : -1) * 62.0f;           // towards the middle
            Put("plate", x, at.y + 28, true);
            Text(std::to_string(t.score), x, TOP + at.y + 28, 19, Centre, 0xEEEEEE);
        }
    }
    for (int i = 0; i < 22; i++)
        if (page.teams[i].logo >= 0) Text(Caption(page.teams[i]), PLACES[i].x, TOP + PLACES[i].y + 66, 15);
    if (page.champion.logo >= 0)
    {
        Put("big" + std::to_string(page.champion.logo), 800, 682, true);
        Text(Caption(page.champion), 800, TOP + 738, 18);
        Put("champions", 800, 758);
    }
    render::SetOverlay(g_page.data(), W, H);
    g_visible = true;
}

void bracket::Show(const Page24& page)
{
    if (!Available()) return;
    g_page.resize(W * H);
    for (int y = 0; y < H; y++)                         // dark, a little lighter in the middle
    {
        const float d = 1 - std::fabs(y - H / 2.0f) / (H / 2.0f);
        const uint32_t v = uint32_t(20 + 14 * d);
        std::fill_n(&g_page[y * W], W, 0xFF000000 | v << 16 | v << 8 | (v + 4));
    }
    Header(page.title, page.status);

    constexpr int BOX = 196, STEP = 208, LINE = 34, TOPMOST = 130, HIGH = 900;
    // column 0-4 from the edge to the middle; two lines at y (the middle of the game)
    auto box = [&](bool right, int column, int y, const Page24::Line* l)
    {
        const int x = right ? W - 12 - BOX - column * STEP : 12 + column * STEP;
        const bool over = l[0].team.score >= 0 && l[1].team.score >= 0;
        for (int i = 0; i < 2; i++)
        {
            const int top = y - LINE + i * (LINE + 1);
            const bool lost = over && l[i].team.score < l[1 - i].team.score;
            Fill(x, top, x + BOX, top + LINE, lost ? 0x2C2C30 : 0x3C3C44);
            if (!l[i].seed) continue;
            const float line = (top + LINE / 2) / SCALE;
            Text(std::to_string(l[i].seed), (x + 14) / SCALE, line, 12, Centre, 0xAAAAAA, false);
            PutSmall("logo" + std::to_string(l[i].team.logo), x + 44, top + LINE / 2, 28);
            TextIn(l[i].team.name, (x + 64) / SCALE, line, 14, (over ? 98 : 128) / SCALE, lost ? 0x999999 : 0xF0F0F0);
            if (over) Text(std::to_string(l[i].team.score), (x + BOX - 6) / SCALE, line, 15, Right, lost ? 0x999999 : 0xFFD24A, false);
        }
    };
    auto wire = [&](bool right, int column, int y, int to)      // from a game to the one of the next round
    {
        const int x = right ? W - 12 - BOX - column * STEP : 12 + column * STEP + BOX, mid = right ? x - 6 : x + 6;
        Fill(std::min(x, mid), y - 1, std::max(x, mid) + 1, y + 1, 0x707078);
        Fill(mid - 1, std::min(y, to) - 1, mid + 1, std::max(y, to) + 1, 0x707078);
        Fill(right ? mid - 6 : mid, to - 1, right ? mid : mid + 6, to + 1, 0x707078);
    };
    static const char* names[] = { "First Round", "Second Round", "Quarterfinals", "Semifinals" };
    for (int side = 0; side < 2; side++)
    {
        const bool right = side != 0;
        auto at = [&](int round, int n) { const int k = 4 >> std::max(0, round - 1); return TOPMOST + HIGH * (2 * n + 1) / (2 * k); };    // rounds 0 and 1: four games a side
        for (int c = 0; c < 4; c++) Text(names[c], (right ? W - 12 - BOX / 2 - c * STEP : 12 + BOX / 2 + c * STEP) / SCALE, 88 / SCALE, 15, Centre, 0xBBBBBB);
        for (int n = 0; n < 4; n++)
        {
            wire(right, 0, at(0, n), at(1, n)); wire(right, 1, at(1, n), at(2, n / 2));
            box(right, 0, at(0, n), &page.first[2 * (4 * side + n)]);
            box(right, 1, at(1, n), &page.second[2 * (4 * side + n)]);
        }
        for (int n = 0; n < 2; n++) { wire(right, 2, at(2, n), at(3, 0)); box(right, 2, at(2, n), &page.quarter[2 * (2 * side + n)]); }
        box(right, 3, at(3, 0), &page.semi[2 * side]);
    }
    const int middle = TOPMOST + HIGH / 2;
    // the title game: between the semifinals, above them
    const int x = W / 2 - BOX / 2, y = middle - 190;
    for (int i = 0; i < 2; i++)
    {
        const auto& l = page.final[i];
        const bool over = page.final[0].team.score >= 0 && page.final[1].team.score >= 0, lost = over && l.team.score < page.final[1 - i].team.score;
        const int top = y - LINE + i * (LINE + 1);
        Fill(x - 20, top, x + BOX + 20, top + LINE, lost ? 0x2C2C30 : 0x4A4430);
        if (!l.seed) continue;
        const float line = (top + LINE / 2) / SCALE;
        Text(std::to_string(l.seed), (x - 6) / SCALE, line, 12, Centre, 0xAAAAAA, false);
        PutSmall("logo" + std::to_string(l.team.logo), x + 26, top + LINE / 2, 28);
        TextIn(l.team.name, (x + 48) / SCALE, line, 15, 130 / SCALE, lost ? 0x999999 : 0xF0F0F0);
        if (over) Text(std::to_string(l.team.score), (x + BOX + 12) / SCALE, line, 15, Right, lost ? 0x999999 : 0xFFD24A, false);
    }
    Text("FCS National", 800, (y - 150) / SCALE, 26);
    Text("Championship", 800, (y - 112) / SCALE, 26);
    Text(page.place, 800, (y - 74) / SCALE, 14, Centre, 0xBBBBBB);
    Text(page.date, 800, (y - 52) / SCALE, 14, Centre, 0xBBBBBB);
    if (page.champion.logo >= 0)
    {
        Put("big" + std::to_string(page.champion.logo), 800, (middle + 200) / SCALE - TOP, true);
        Text(Caption(page.champion), 800, (middle + 275) / SCALE, 20);
        Text("FCS Champions", 800, (middle + 310) / SCALE, 17, Centre, 0xFFD24A);
    }
    render::SetOverlay(g_page.data(), W, H);
    g_visible = true;
}

// --- Road to Glory ------------------------------------------------------------------------------------------------------
namespace
{
constexpr uint32_t GOLD = 0xFFD24A, GREY = 0x9A9AA2, WHITE = 0xF0F0F0;
void Dark()
{
    g_page.resize(W * H);
    for (int y = 0; y < H; y++)                         // dark, a little lighter in the middle
    {
        const float d = 1 - std::fabs(y - H / 2.0f) / (H / 2.0f);
        const uint32_t v = uint32_t(20 + 14 * d);
        std::fill_n(&g_page[y * W], W, 0xFF000000 | v << 16 | v << 8 | (v + 4));
    }
}
void Box(float x0, float y0, float x1, float y1, uint32_t c) { Fill(At(x0), At(y0), At(x1), At(y1), c); }
void Button(char letter, const std::string& what, float x, float y)
{
    const float bx = x * SCALE, by = y * SCALE, r = 14.5f;
    const uint32_t c = letter == 'A' ? 0x3FA535 : 0xC82020;
    for (int j = int(by - r - 1); j < by + r + 1; j++)
        for (int i = int(bx - r - 1); i < bx + r + 1; i++)
        {
            const uint32_t a = uint32_t(std::clamp(r - std::sqrt((i - bx) * (i - bx) + (j - by) * (j - by)) + 0.5f, 0.0f, 1.0f) * 255);
            if (a) Blend(i, j, a << 24 | (c >> 16 & 255) * a / 255 << 16 | (c >> 8 & 255) * a / 255 << 8 | (c & 255) * a / 255);
        }
    Text(std::string(1, letter), x + 0.5f, y, 15);
    Text(what, x + 20, y, 22, Left);
}
}

void bracket::Show(const Career& page)
{
    Dark();
    Header(page.title, page.status);
    const struct { const char* name; const std::string& value; } SUMS[] = { { "Career earnings", page.total }, { "This season so far", page.season }, { "This season's deal", page.deal }, { "Games played", page.games } };
    for (int i = 0; i < 4; i++)
    {
        const float x = 60 + i * 375.0f;
        Box(x, 80, x + 355, 180, 0x33333B);
        Box(x, 80, x + 355, 83, i ? 0x55555F : GOLD);
        Text(SUMS[i].name, x + 177, 104, 20, Centre, 0xBBBBBB);
        Text(SUMS[i].value, x + 177, 146, i ? 36 : 44, Centre, i ? WHITE : GOLD);
    }
    Text("Schools", 60, 222, 23, Left, 0xBBBBBB);
    float x = 175;
    for (size_t i = 0; i < page.schools.size() && i < 6; i++)
    {
        if (i) { Text(">", x - 14, 222, 23, Centre, GREY); }
        PutSmall("logo" + std::to_string(page.schools[i].logo), At(x + 16), At(222), 34);
        TextIn(page.schools[i].name, x + 40, 222, 23, 160, WHITE);
        x += 235;
    }
    constexpr float TOPMOST = 262, HIGH = 68;
    const struct { const char* name; float x; Align align; } HEADS[] = { { "Season", 72, Left }, { "School", 160, Left }, { "Ovr", 422, Centre }, { "Games", 495, Centre }, { "Statistics and awards", 545, Left },
        { "Deal", 1220, Right }, { "Bonuses", 1375, Right }, { "Earned", 1525, Right } };
    Box(60, TOPMOST, 1540, TOPMOST + 32, 0x45454F);
    for (const auto& h : HEADS) Text(h.name, h.x, TOPMOST + 16, 20, h.align, 0xDDDDDD);
    for (size_t i = 0; i < page.lines.size() && i < 8; i++)
    {
        const auto& l = page.lines[i];
        const float y0 = TOPMOST + 36 + i * (HIGH + 4), y = y0 + HIGH / 2;
        Box(60, y0, 1540, y0 + HIGH, l.current ? 0x3A3A46 : 0x2C2C32);
        if (l.current) Box(60, y0, 64, y0 + HIGH, GOLD);
        Text(l.year, 72, y, 23, Left);
        PutSmall("logo" + std::to_string(l.school.logo), At(178), At(y), 40);
        TextIn(l.school.name, 205, y, 23, 180, WHITE);
        Text(l.rating, 422, y, 23);
        Text(l.games, 495, y, 23);
        TextIn(l.stats, 545, l.awards.empty() ? y : y - 14, 22, 545, WHITE);
        TextIn(l.awards, 545, y + 16, 19, 545, GOLD);
        Text(l.deal, 1220, y, 23, Right);
        Text(l.bonus, 1375, y, 23, Right);
        Text(l.earned, 1525, y, 24, Right, GOLD);
    }
    Text("The deal is paid week by week. Bonuses: signing, touchdowns, sacks, interceptions, field goals and awards.", 800, 872, 18, Centre, GREY);
    render::SetOverlay(g_page.data(), W, H);
    g_visible = true;
}

void bracket::Show(const Portal& page)
{
    Dark();
    Header(page.title, page.status);
    Text(page.note, 800, 82, 23, Centre, 0xCCCCCC);
    constexpr float TOPMOST = 116, HIGH = 74;
    if (!page.lines.empty())
    {
        const struct { const char* name; float x; Align align; } HEADS[] = { { "School", 130, Left }, { "Conference", 560, Left }, { "Team", 830, Centre }, { "Your place", 975, Centre }, { "Deal for the season", 1240, Right }, { "Signing bonus", 1410, Right } };
        Box(60, TOPMOST, 1540, TOPMOST + 32, 0x45454F);
        for (const auto& h : HEADS) Text(h.name, h.x, TOPMOST + 16, 20, h.align, 0xDDDDDD);
    }
    for (size_t i = 0; i < page.lines.size() && i < 9; i++)
    {
        const auto& l = page.lines[i];
        const bool focus = page.open && int(i) == page.focus, chosen = page.open && int(i) == page.chosen;
        const float y0 = TOPMOST + 36 + i * (HIGH + 4), y = y0 + HIGH / 2;
        if (focus) Box(56, y0 - 3, 1544, y0 + HIGH + 3, WHITE);
        Box(60, y0, 1540, y0 + HIGH, focus ? 0x474756 : 0x2C2C32);
        PutSmall("logo" + std::to_string(l.school.logo), At(95), At(y), 44);
        TextIn(l.school.name, 130, l.stay ? y - 13 : y, 27, 400, WHITE);
        if (l.stay) Text("Your school", 130, y + 18, 18, Left, GREY);
        TextIn(l.conference, 560, y, 22, 220, 0xCCCCCC);
        Text(l.rating, 830, y, 24);
        Text(l.role, 975, y, 22, Centre, l.role == "Starter" ? 0x8FE08F : 0xCCCCCC);
        Text(l.deal, 1240, y, 27, Right, GOLD);
        Text(l.bonus, 1410, y, 23, Right);
        if (chosen) Text(l.stay ? "Staying" : "Committed", 1478, y, 20, Centre, 0x8FE08F);
    }
    if (page.open && !page.asking)
    {
        Button('A', "Choose", 640, 868);
        Button('B', page.popup ? "Done" : "Back", 860, 868);
    }
    if (page.asking && page.focus < int(page.lines.size()))
    {
        const auto& l = page.lines[page.focus];
        Box(396, 326, 1204, 574, 0xE8E8E8);
        Box(400, 330, 1200, 570, 0x24242C);
        PutSmall("logo" + std::to_string(l.school.logo), At(800), At(376), 36);
        Text(l.stay ? "Stay at " + l.school.name + "?" : "Transfer to " + l.school.name + "?", 800, 428, 34);
        Text(l.stay ? "You take your name out of the portal." : l.deal + " for the season" + (l.bonus == "-" ? "" : " and " + l.bonus + " for signing") + ". You move when the next season begins.", 800, 474, 22, Centre, 0xCCCCCC);
        Button('A', "Yes", 690, 530);
        Button('B', "No", 860, 530);
    }
    render::SetOverlay(g_page.data(), W, H);
    g_visible = true;
}

void bracket::Hide()
{
    if (g_visible.exchange(false)) render::SetOverlay(nullptr, 0, 0);
}

// like the title of the mod's TV banners: dark letters on white
void bracket::Label(const std::string& text)
{
    if (g_visible) return;
    if (text.empty() || !Available()) { if (g_label.exchange(false)) render::SetOverlay(nullptr, 0, 0); return; }
    constexpr int TOPMOST = 40, HIGH = 44, EDGE = 16;
    g_page.assign(W * H, 0xFFE8E8E8);
    Text(text, 800, (TOPMOST + HIGH / 2) / SCALE, 28, Centre, 0x181818, false);
    int left = W, right = 0;                            // the letters
    for (int y = TOPMOST; y < TOPMOST + HIGH; y++) for (int x = 0; x < W; x++) if (g_page[y * W + x] != 0xFFE8E8E8) { left = std::min(left, x); right = std::max(right, x); }
    if (left > right) return;
    left = std::max(0, left - EDGE); right = std::min(W, right + 1 + EDGE);
    std::vector<uint32_t> box;
    for (int y = TOPMOST; y < TOPMOST + HIGH; y++) box.insert(box.end(), &g_page[y * W + left], &g_page[y * W + left] + (right - left));
    render::SetOverlay(box.data(), right - left, HIGH, left, TOPMOST, W, H);
    g_label = true;
}
