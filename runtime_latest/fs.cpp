// NCAA 14 recompiled runtime: file system.
// Personal project; not for redistribution.
//
// The game disc is read straight from the user's ISO (XDVDFS, as on the Xbox 360), so nothing is extracted.
// Writable devices (cache, hard disk partitions) map to folders under ncaa14_data/ in the working directory.
// Device names follow the Xbox kernel: game: / d: -> \Device\Cdrom0, plus any links the game creates itself.
#include "host.h"
#include "bracket.h"
#include "fcs_season.h"

#include <chrono>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

using namespace host;
namespace fsys = std::filesystem;

static constexpr uint32_t STATUS_SUCCESS = 0;
static constexpr uint32_t STATUS_NO_MORE_FILES = 0x80000006;
static constexpr uint32_t STATUS_END_OF_FILE = 0xC0000011;
static constexpr uint32_t STATUS_INVALID_HANDLE = 0xC0000008;
static constexpr uint32_t STATUS_INVALID_PARAMETER = 0xC000000D;
static constexpr uint32_t STATUS_ACCESS_DENIED = 0xC0000022;
static constexpr uint32_t STATUS_OBJECT_NAME_NOT_FOUND = 0xC0000034;
static constexpr uint32_t STATUS_OBJECT_NAME_COLLISION = 0xC0000035;
static constexpr uint32_t STATUS_OBJECT_PATH_NOT_FOUND = 0xC000003A;
static constexpr uint32_t STATUS_NOT_A_DIRECTORY = 0xC0000103;
static constexpr uint32_t STATUS_FILE_IS_A_DIRECTORY = 0xC00000BA;

static constexpr uint32_t FILE_ATTRIBUTE_READONLY = 0x01;
static constexpr uint32_t FILE_ATTRIBUTE_DIRECTORY = 0x10;
static constexpr uint32_t FILE_ATTRIBUTE_NORMAL = 0x80;

#define IMPL(name) LogImport(#name, ctx, true)

// ---------------------------------------------------------------- disc (XDVDFS inside the ISO)

struct DiscEntry
{
    std::string name;          // original case
    uint64_t offset = 0;       // byte offset in the ISO
    uint64_t size = 0;
    bool dir = false;
    std::vector<std::string> children; // lower-case full paths (directories only)
};

static FILE* g_iso = nullptr;
static std::mutex g_isoLock;
static uint64_t g_discBase = 0;
static std::unordered_map<std::string, DiscEntry> g_disc; // lower-case path ("" = root, "data\\xenon") -> entry

static std::string Lower(std::string s)
{
    for (auto& c : s) c = char(tolower((unsigned char)c));
    return s;
}

// Which team field the game is using: ncaa14_data\fields\index.txt lists where each team's field package sits in the
// disc image ("ISOOFFSET LENGTH NAME", hex); when the game reads inside one, that is the field it is about to draw
struct FieldPkg { uint64_t start, end; std::string name; };
static std::vector<FieldPkg> g_fieldPkgs;
static bool g_fieldPkgsLoaded = false;
static std::mutex g_fieldLock;
static std::string g_currentField;
static void NoteFieldRead(uint64_t offset, size_t size)
{
    if (!g_fieldPkgsLoaded)
    {
        g_fieldPkgsLoaded = true;
        if (FILE* f = fopen((std::filesystem::path(host::DataRoot()) / "fields" / "index.txt").string().c_str(), "r"))
        {
            unsigned long long a, n; char nm[64];
            while (fscanf(f, "%llx %llx %63s", &a, &n, nm) == 3) g_fieldPkgs.push_back({ a, a + n, nm });
            fclose(f);
            std::sort(g_fieldPkgs.begin(), g_fieldPkgs.end(), [](const FieldPkg& x, const FieldPkg& y) { return x.start < y.start; });
            fprintf(stderr, "[fs] %zu team fields indexed\n", g_fieldPkgs.size());
        }
    }
    if (g_fieldPkgs.empty()) return;
    uint64_t end = offset + size;
    // log reads inside qkl_fe2ig.AST (where the fields live), to see how the game reads it
    static int logged = 0;
    if (offset < 0x1C0000000ull && end > 0xE99D0000ull && logged < 400)
    { logged++; fprintf(stderr, "[fs] fe2ig read %llX +%zX\n", (unsigned long long)offset, size); }
    // the field package that overlaps this read the most (reads can start before a package and cover several)
    auto it = std::upper_bound(g_fieldPkgs.begin(), g_fieldPkgs.end(), end, [](uint64_t o, const FieldPkg& p) { return o <= p.start; });
    const FieldPkg* best = nullptr; uint64_t bestLen = 0; int hits = 0;
    while (it != g_fieldPkgs.begin())
    {
        --it;
        if (it->end <= offset) { if (offset - it->end > 0x4000000) break; continue; }
        uint64_t lo = std::max(offset, it->start), hi = std::min(end, it->end);
        if (hi > lo) { hits++; if (hi - lo > bestLen) { bestLen = hi - lo; best = &*it; } }
    }
    if (!best || hits > 2) return;
    it = g_fieldPkgs.begin() + (best - g_fieldPkgs.data());
    std::lock_guard l(g_fieldLock);
    if (g_currentField != it->name) { g_currentField = it->name; fprintf(stderr, "[fs] game loaded field %s\n", it->name.c_str()); }
}
std::string host::CurrentField() { std::lock_guard l(g_fieldLock); return g_currentField; }

static bool IsoRead(uint64_t offset, void* out, size_t size)
{
    std::lock_guard lock(g_isoLock);
    NoteFieldRead(offset, size);
#ifdef _WIN32
    if (_fseeki64(g_iso, int64_t(offset), SEEK_SET)) return false;
#else
    if (fseeko(g_iso, off_t(offset), SEEK_SET)) return false;
#endif
    if (host::WatchActive())
    {
        // the debug write-watch makes guest pages read-only; the OS can't read a file into those, so bounce
        std::vector<uint8_t> tmp(size);
        if (fread(tmp.data(), 1, size, g_iso) != size) return false;
        memcpy(out, tmp.data(), size);
        return true;
    }
    return fread(out, 1, size, g_iso) == size;
}

// ---------------------------------------------------------------- mods (archive overlays)
// NCAA_MODS=name[,name...] loads ncaa14_data\mods\<name>\<archive>.ovl, made by mods/build_mod.py. An overlay replaces
// the start of one disc archive (its header and table of contents) and appends new data after the archive's original
// end, so the game sees a patched archive while the ISO stays untouched. A mod folder can also hold a whole Xbox 360
// archive (<archive>.ast), served from that file instead of the disc's (an overlay made for that file, see
// mods/add_fcs.py, then goes on top of it), and add-on content in dlc\<package>\ (the
// unpacked files of one content package; see xam.cpp).
using Changes = std::vector<std::pair<uint64_t, std::vector<uint8_t>>>;     // archive offset -> bytes, in order
static std::mutex g_changesLock;
struct Overlay
{
    FILE* whole = nullptr;      // a complete replacement archive; the fields below are empty unless it has an overlay itself
    std::unique_ptr<std::mutex> lock;
    uint64_t origSize = 0;
    std::vector<uint8_t> head;
    FILE* tail = nullptr;       // the .ovl file; its appended data (hundreds of MB with many schools) is read when needed
    std::unique_ptr<std::mutex> tailLock;
    uint64_t tailOff = 0, tailSize = 0;
    FILE* extra = nullptr;      // one more file after the appended data (see LoadIntro)
    uint64_t extraSize = 0;
    std::shared_ptr<const Changes> changes; // laid over the appended data (see SetFcsSchool); behind g_changesLock
};
static std::unordered_map<uint64_t, Overlay> g_overlays; // ISO offset of the archive -> overlay

// The year of the first season, used by the generated code (recomp/fix_first_year.py). A mod with rosters of another
// year says so in its firstyear.txt.
extern "C" int g_firstYear;
int g_firstYear = 2013;

static std::vector<std::string> g_modContent; // folders of the loaded mods' add-on packages

std::vector<std::string> host::ModContentFolders() { return g_modContent; }

static bool IsoRead(uint64_t offset, void* out, size_t size);

static bool HostRead(FILE* f, std::mutex& m, uint64_t pos, void* out, size_t size)
{
    std::lock_guard lock(m);
#ifdef _WIN32
    if (_fseeki64(f, int64_t(pos), SEEK_SET)) return false;
#else
    if (fseeko(f, off_t(pos), SEEK_SET)) return false;
#endif
    if (host::WatchActive()) // see IsoRead
    {
        std::vector<uint8_t> tmp(size);
        if (fread(tmp.data(), 1, size, f) != size) return false;
        memcpy(out, tmp.data(), size);
        return true;
    }
    return fread(out, 1, size, f) == size;
}

static bool WholeRead(const Overlay& o, uint64_t pos, void* out, size_t size) { return HostRead(o.whole, *o.lock, pos, out, size); }

// read from a disc file, through its overlay if it has one
static bool DiscReadPlain(uint64_t fileOffset, uint64_t pos, void* out, size_t size)
{
    auto it = g_overlays.find(fileOffset);
    if (it == g_overlays.end()) return IsoRead(fileOffset + pos, out, size);
    const Overlay& o = it->second;
    if (o.whole && !o.origSize) return WholeRead(o, pos, out, size);
    auto* dst = static_cast<uint8_t*>(out);
    while (size)
    {
        size_t n;
        if (pos < o.head.size())
        {
            n = std::min<uint64_t>(size, o.head.size() - pos);
            memcpy(dst, o.head.data() + pos, n);
        }
        else if (pos < o.origSize)
        {
            n = std::min<uint64_t>(size, o.origSize - pos);
            if (!(o.whole ? WholeRead(o, pos, dst, n) : IsoRead(fileOffset + pos, dst, n))) return false;
        }
        else
        {
            uint64_t t = pos - o.origSize;
            if (t >= o.tailSize + o.extraSize) return false;
            const bool extra = t >= o.tailSize;
            n = std::min<uint64_t>(size, (extra ? o.tailSize + o.extraSize : o.tailSize) - t);
            if (!HostRead(extra ? o.extra : o.tail, *o.tailLock, extra ? t - o.tailSize : o.tailOff + t, dst, n)) return false;
        }
        dst += n; pos += n; size -= n;
    }
    return true;
}

static bool DiscRead(uint64_t fileOffset, uint64_t pos, void* out, size_t size)
{
    if (!DiscReadPlain(fileOffset, pos, out, size)) return false;
    auto it = g_overlays.find(fileOffset);
    if (it == g_overlays.end() || pos + size <= it->second.origSize) return true;
    std::shared_ptr<const Changes> now;
    { std::lock_guard lock(g_changesLock); now = it->second.changes; }
    if (!now) return true;
    const Changes& all = *now;
    auto c = std::upper_bound(all.begin(), all.end(), pos, [](uint64_t p, const auto& x) { return p < x.first; });
    if (c != all.begin()) --c;      // the one before may reach into this range
    for (; c != all.end() && c->first < pos + size; ++c)
    {
        const uint64_t from = std::max(pos, c->first), to = std::min(pos + size, c->first + c->second.size());
        if (from < to) memcpy(static_cast<uint8_t*>(out) + (from - pos), c->second.data() + (from - c->first), size_t(to - from));
    }
    return true;
}

// where an archive's table of contents says that a file is
static bool FindEntry(const std::vector<uint8_t>& head, const uint8_t* key, uint64_t& pos, uint64_t& size)
{
    auto le = [](const uint8_t* p, int n) { uint64_t v = 0; while (n--) v = v << 8 | p[n]; return v; };
    if (head.size() < 64 || memcmp(head.data(), "BGFA", 4)) return false;
    const uint64_t count = le(&head[12], 4), table = le(&head[16], 4), length = le(&head[24], 4);
    const int type = head[33], k = head[34], o = head[35], z = head[36], s = head[37], shift = head[38], name = head[44];
    const uint64_t entry = 1 + type + k + o + z + s + name;
    if (k != 8 || o > 8 || z > 8 || table + length > head.size() || count * entry > length) return false;
    for (uint64_t i = 0; i < count; i++)
    {
        const uint8_t* e = &head[table + length - (count - i) * entry] + 1 + type;
        if (memcmp(e, key, 8)) continue;
        pos = le(&e[k], o) << (shift & 31);
        size = le(&e[k + o], z);
        return true;
    }
    return false;
}

// One FCS school can be a full team, so Dynasty offers it: the launcher's choice (NCAA_FCS=team id) or the one made in the game
// (fcs_menu.cpp). fcs_dynasty.bin (made by mods/fcs_dynasty.py, format there) says which bytes of the mod's overlays differ for each school.
// They are laid over what the game reads from then on; the caller has to have the roster read again (sub_829814A8).
struct SchoolData { uint32_t team, offset, size; char name[36]; };
static_assert(sizeof(SchoolData) == 48);
static std::string g_schoolFile;
static std::vector<SchoolData> g_schoolData;
static std::vector<host::School> g_schools;
static uint32_t g_school = 0;           // 0: none
// The packed Dynasty template is read once, at start-up, and stays in memory: where it is in qkl_boot and in memory
static uint64_t g_templateArchive = 0, g_templatePos = 0, g_templateSize = 0;
struct TemplatePiece { uint64_t pos; uint32_t guest, size; };
static std::vector<TemplatePiece> g_template;

static void NoteTemplate(uint64_t archive, uint64_t pos, uint32_t guest, uint32_t size)
{
    if (!g_templateSize || archive != g_templateArchive || pos >= g_templatePos + g_templateSize || pos + size <= g_templatePos) return;
    std::lock_guard lock(g_changesLock);
    std::erase_if(g_template, [&](const TemplatePiece& p) { return p.guest < guest + size && guest < p.guest + p.size; });
    g_template.push_back({ pos, guest, size });
}

const std::vector<host::School>& host::FcsSchools() { return g_schools; }
uint32_t host::FcsSchool() { return g_school; }

bool host::SetFcsSchool(uint32_t team)
{
    static std::mutex one;
    std::lock_guard only(one);
    if (team == g_school) return true;
    static const char* const kArchives[] = { "qkl_boot.ast", "qkl_fe2ig.ast", "qkl_misc.ast", "qkl_stream.ast" };
    std::vector<uint8_t> data;
    if (team)
    {
        auto s = std::find_if(g_schoolData.begin(), g_schoolData.end(), [&](const SchoolData& x) { return x.team == team; });
        FILE* f = s == g_schoolData.end() || s->size > (64u << 20) ? nullptr : fopen(g_schoolFile.c_str(), "rb");
        if (f)
        {
            data.resize(s->size);
            if (fseek(f, long(s->offset), SEEK_SET) || fread(data.data(), 1, data.size(), f) != data.size()) data.clear();
            fclose(f);
        }
    }
    // all or nothing: the files refer to each other
    Changes changes[4];
    Overlay* over[4] = {};
    bool ok = !team || !data.empty();
    for (int k = 0; k < 4 && ok; k++)
    {
        auto d = g_disc.find(kArchives[k]);
        auto o = d == g_disc.end() ? g_overlays.end() : g_overlays.find(d->second.offset);
        if (ok = o != g_overlays.end() && o->second.tail; ok) over[k] = &o->second;
    }
    for (size_t at = 0; ok && at < data.size();)
    {
        uint32_t head[2];
        uint64_t pos;
        if (ok = data.size() - at >= 16; !ok) break;
        memcpy(head, &data[at], 8);
        memcpy(&pos, &data[at + 8], 8);
        at += 16;
        ok = head[0] < 4 && head[1] <= data.size() - at && pos >= over[head[0]]->origSize && pos + head[1] <= over[head[0]]->origSize + over[head[0]]->tailSize;
        if (!ok) break;
        changes[head[0]].emplace_back(pos, std::vector<uint8_t>(&data[at], &data[at] + head[1]));
        at += head[1];
    }
    std::vector<TemplatePiece> pieces;
    { std::lock_guard lock(g_changesLock); pieces = g_template; }
    std::vector<uint8_t> bytes;
    for (const TemplatePiece& p : pieces)       // still there?
    {
        bytes.resize(p.size);
        ok = ok && DiscRead(g_templateArchive, p.pos, bytes.data(), p.size) && !memcmp(bytes.data(), Ptr(p.guest), p.size);
    }
    if (!ok) { fprintf(stderr, "[mods] FCS school %u can't be used (%zu bytes of data, template in %zu pieces)\n", team, data.size(), pieces.size()); return false; }
    {
        std::lock_guard lock(g_changesLock);
        for (int k = 0; k < 4; k++)
        {
            std::sort(changes[k].begin(), changes[k].end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            over[k]->changes = team ? std::make_shared<const Changes>(std::move(changes[k])) : nullptr;
        }
    }
    for (const TemplatePiece& p : pieces)
    {
        bytes.resize(p.size);
        if (DiscRead(g_templateArchive, p.pos, bytes.data(), p.size)) memcpy(Ptr(p.guest), bytes.data(), p.size);
    }
    g_school = team;
    if (team) fprintf(stderr, "[mods] FCS school %u is a full team for Dynasty (%zu KB of changes, template in %zu pieces)\n", team, data.size() / 1024, pieces.size());
    else fprintf(stderr, "[mods] no FCS school is a full team\n");
    return true;
}

static void LoadSchools(const std::string& path)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return;
    char magic[8];
    uint32_t count = 0;
    std::vector<SchoolData> all;
    if (fread(magic, 1, 8, f) == 8 && !memcmp(magic, "NCAAFCS1", 8) && fread(&count, 4, 1, f) == 1 && count <= 1024)
    {
        all.resize(count);
        if (fread(all.data(), sizeof(SchoolData), count, f) != count) all.clear();
    }
    fclose(f);
    auto boot = g_disc.find("qkl_boot.ast");
    if (all.empty() || boot == g_disc.end()) return;
    g_schoolFile = path;
    g_schoolData = all;
    g_schools.clear();
    for (SchoolData& s : all) { s.name[35] = 0; g_schools.push_back({ s.team, s.name }); }
    static const uint8_t key[8] = { 0x90, 0xf4, 0x79, 0x64, 0x04, 0xd3, 0x60, 0x46 };
    g_templateArchive = boot->second.offset;
    if (auto o = g_overlays.find(g_templateArchive); o == g_overlays.end() || !FindEntry(o->second.head, key, g_templatePos, g_templateSize)) g_templateSize = 0;
    if (const char* want = getenv("NCAA_FCS")) host::SetFcsSchool(uint32_t(strtoul(want, nullptr, 10)));
}

static void IndexDirectory(uint32_t sector, uint32_t size, const std::string& path)
{
    if (!size) return;
    std::vector<uint8_t> data(size);
    if (!IsoRead(g_discBase + uint64_t(sector) * 2048, data.data(), size)) return;
    std::vector<uint32_t> stack{ 0 };
    std::vector<bool> seen(size / 4 + 1);
    while (!stack.empty())
    {
        uint32_t off = stack.back();
        stack.pop_back();
        if (off + 14 > size || seen[off / 4]) continue;
        seen[off / 4] = true;
        uint16_t left = uint16_t(data[off] | data[off + 1] << 8), right = uint16_t(data[off + 2] | data[off + 3] << 8);
        if (left == 0xFFFF && right == 0xFFFF) continue;
        uint32_t start, len;
        memcpy(&start, &data[off + 4], 4);
        memcpy(&len, &data[off + 8], 4);
        uint8_t attr = data[off + 12], nameLen = data[off + 13];
        if (off + 14 + nameLen > size) continue;
        std::string name((const char*)&data[off + 14], nameLen);
        if (left) stack.push_back(left * 4u);
        if (right) stack.push_back(right * 4u);

        std::string full = path.empty() ? Lower(name) : path + "\\" + Lower(name);
        DiscEntry e;
        e.name = name;
        e.offset = g_discBase + uint64_t(start) * 2048;
        e.size = len;
        e.dir = (attr & 0x10) != 0;
        g_disc[path].children.push_back(full);
        g_disc[full] = e;
        if (e.dir) IndexDirectory(start, len, full);
    }
}

static bool OpenDisc(const std::string& isoPath)
{
    g_iso = fopen(isoPath.c_str(), "rb");
#ifdef _WIN32
    if (!g_iso)     // the path may be UTF-8 (disc.txt)
        try { g_iso = _wfopen(fsys::path(reinterpret_cast<const char8_t*>(isoPath.c_str())).c_str(), L"rb"); } catch (const std::exception&) {}
#endif
    if (!g_iso) return false;
    static const uint64_t bases[] = { 0, 0xFD90000, 0x2080000, 0x18300000 };
    for (uint64_t base : bases)
    {
        char magic[20];
        if (IsoRead(base + 32 * 2048, magic, 20) && !memcmp(magic, "MICROSOFT*XBOX*MEDIA", 20))
        {
            g_discBase = base;
            uint32_t rootSector, rootSize;
            IsoRead(base + 32 * 2048 + 20, &rootSector, 4);
            IsoRead(base + 32 * 2048 + 24, &rootSize, 4);
            DiscEntry root;
            root.dir = true;
            root.size = rootSize;
            g_disc[""] = root;
            IndexDirectory(rootSector, rootSize, "");
            return true;
        }
    }
    fclose(g_iso);
    g_iso = nullptr;
    return false;
}

// ---------------------------------------------------------------- paths and devices

static fsys::path g_dataRoot;                         // ncaa14_data/
static std::mutex g_linkLock;
static std::map<std::string, std::string> g_links;    // lower-case "game:" -> "\device\cdrom0"
static std::map<std::string, fsys::path> g_hostMounts; // "\\device\\hostmount\\N" -> host folder
static int g_nextMount = 0;

static std::string Normalize(std::string p)
{
    std::replace(p.begin(), p.end(), '/', '\\');
    p = Lower(p);
    // the kernel treats repeated separators as one ("d:\\\\data\\" == "d:\\data")
    p.erase(std::unique(p.begin(), p.end(), [](char a, char b) { return a == '\\' && b == '\\'; }), p.end());
    if (p.rfind("\\??\\", 0) == 0) p = p.substr(4);
    while (p.size() > 1 && p.back() == '\\') p.pop_back();
    return p;
}

enum class Device { None, Disc, Host };

struct Resolved
{
    Device device = Device::None;
    std::string discPath;   // for Disc: lower-case path inside the disc ("" = root)
    fsys::path hostPath;    // for Host
};

static Resolved Resolve(std::string path)
{
    path = Normalize(path);
    // follow symbolic links (game:, d:, cache:, and anything the game created), longest prefix first
    for (int depth = 0; depth < 8; depth++)
    {
        std::lock_guard lock(g_linkLock);
        std::string best;
        for (auto& [link, target] : g_links)
            if (path.rfind(link, 0) == 0 && (path.size() == link.size() || path[link.size()] == '\\') && link.size() > best.size())
                best = link;
        if (best.empty()) break;
        path = g_links[best] + path.substr(best.size());
    }

    Resolved r;
    auto under = [&](const char* root, std::string& rest)
        {
            size_t n = strlen(root);
            if (path.rfind(root, 0) != 0 || (path.size() > n && path[n] != '\\')) return false;
            rest = path.size() > n ? path.substr(n + 1) : "";
            return true;
        };
    std::string rest;
    if (under("\\device\\cdrom0", rest)) { r.device = Device::Disc; r.discPath = rest; return r; }
    {
        std::lock_guard lock(g_linkLock);
        for (auto& [dev, folder] : g_hostMounts)
            if (under(dev.c_str(), rest))
            {
                r.device = Device::Host;
                r.hostPath = folder;
                if (!rest.empty()) { std::replace(rest.begin(), rest.end(), '\\', '/'); r.hostPath /= rest; }
                return r;
            }
    }
    static const std::pair<const char*, const char*> hostDevices[] = {
        { "\\device\\harddisk0\\cache0", "cache0" },
        { "\\device\\harddisk0\\cache1", "cache1" },
        { "\\device\\harddisk0\\partition1", "hdd" },
        { "\\device\\harddisk0\\systempartition", "system" },
        { "\\device\\mu0", "mu0" },
        { "\\device\\mu1", "mu1" },
    };
    for (auto& [dev, folder] : hostDevices)
        if (under(dev, rest))
        {
            r.device = Device::Host;
            r.hostPath = g_dataRoot / folder;
            fsys::create_directories(r.hostPath);
            if (!rest.empty())
            {
                std::replace(rest.begin(), rest.end(), '\\', '/');
                r.hostPath /= rest;
            }
            return r;
        }
    return r;
}

// ncaa14_data\intro.vp6 (made by mods/intro_video.py) is the first start-up video, with any mod or none: the movie's entry in
// qkl_stream.ast points past the archive's end, where this file follows (after the data of the mod's qkl_stream.ast.ovl, if it has one: the FCS rosters are in
// Revamped's). Only an overlay with an intro of its own goes first.
static void LoadIntro()
{
    const uint8_t key[8] = { 0x37, 0xe9, 0x11, 0x81, 0xdc, 0xeb, 0xc6, 0x77 };
    const std::string path = (g_dataRoot / "intro.vp6").string();
    auto it = g_disc.find("qkl_stream.ast");
    FILE* fp = fopen(path.c_str(), "rb");
    if (!fp) return;
    std::error_code ec;
    const uint64_t movie = fsys::file_size(path, ec);
    char magic[4] = {};
    bool ok = !ec && fread(magic, 1, 4, fp) == 4 && !memcmp(magic, "MVhd", 4) && it != g_disc.end() && !it->second.dir;
    if (ok)
    {
        const uint64_t at = it->second.offset;
        uint64_t size = it->second.size;
        auto over = g_overlays.find(at);
        const bool behind = over != g_overlays.end() && over->second.tail;
        auto le = [](const uint8_t* p, int n) { uint64_t v = 0; while (n--) v = v << 8 | p[n]; return v; };
        std::vector<uint8_t> head(64);
        ok = DiscRead(at, 0, head.data(), 64) && !memcmp(head.data(), "BGFA", 4);
        const uint64_t count = le(&head[12], 4), table = le(&head[16], 4), length = le(&head[24], 4);
        const int type = head[33], k = head[34], o = head[35], z = head[36], s = head[37], shift = head[38], name = head[44];
        const uint64_t entry = 1 + type + k + o + z + s + name;
        ok = ok && k == 8 && o <= 8 && z <= 8 && length < (64 << 20) && table < (64 << 20) && count * entry <= length;
        if (ok) { head.resize(table + length); ok = DiscRead(at, 0, head.data(), head.size()); }
        // places are multiples of 16 bytes on the disc; what follows an archive there is never looked at
        const uint64_t step = (1ull << (shift & 31)) - 1;
        if (over == g_overlays.end()) size = (size + step) & ~step;
        const uint64_t place = size >> (shift & 31);
        ok = ok && !(size & step) && (o == 8 || !(place >> 8 * o)) && (z == 8 || !(movie >> 8 * z));
        bool found = false;
        for (uint64_t i = 0; ok && !found && i < count; i++)
        {
            uint8_t* e = &head[table + length - (count - i) * entry] + 1 + type;
            if (memcmp(e, key, 8)) continue;
            found = true;
            if (behind && le(&e[k], o) << (shift & 31) >= over->second.origSize) { fprintf(stderr, "[intro] the mod has its own\n"); fclose(fp); return; }
            for (int b = 0; b < o; b++) e[k + b] = uint8_t(place >> 8 * b);
            for (int b = 0; b < z; b++) e[k + o + b] = uint8_t(movie >> 8 * b);
        }
        if (ok = ok && found; ok)
        {
            Overlay& v = g_overlays[at];    // over the mod's whole archive, if it has one
            v.head = std::move(head);
            if (behind) { v.extra = fp; v.extraSize = movie; }
            else
            {
                v.origSize = size;
                v.tail = fp;
                v.tailLock = std::make_unique<std::mutex>();
                v.tailSize = movie;
            }
            it->second.size = size + movie;
            fprintf(stderr, "[intro] intro.vp6 (%llu bytes)\n", (unsigned long long)movie);
            return;
        }
    }
    fprintf(stderr, "[intro] intro.vp6 can't be used\n");
    fclose(fp);
}

static void LoadMods()
{
    const char* list = getenv("NCAA_MODS");
    if (!list || !*list) return;
    std::string names = list;
    for (size_t a = 0; a <= names.size();)
    {
        size_t b = names.find(',', a);
        if (b == std::string::npos) b = names.size();
        std::string mod = names.substr(a, b - a);
        a = b + 1;
        if (mod.empty()) continue;
        fsys::path dir = g_dataRoot / "mods" / mod;
        std::error_code ec;
        if (!fsys::is_directory(dir, ec)) { fprintf(stderr, "[mods] %s: no folder %s\n", mod.c_str(), dir.string().c_str()); continue; }
        if (FILE* fp = fopen((dir / "firstyear.txt").string().c_str(), "r"))
        {
            int year = 0;
            if (fscanf(fp, "%d", &year) == 1 && year >= 1950 && year <= 2200) g_firstYear = year;
            fclose(fp);
            fprintf(stderr, "[mods] %s: first season %d\n", mod.c_str(), g_firstYear);
        }
        host::LoadConferences((dir / "conferences.txt").string().c_str());
        bracket::Load((dir / "bracket.bin").string().c_str());
        fcs::Load((dir / "fcs_season.txt").string().c_str());
        size_t packages = 0;
        for (auto& f : fsys::directory_iterator(dir / "dlc", ec))
            if (f.is_directory()) { g_modContent.push_back(f.path().string()); packages++; }
        if (packages) fprintf(stderr, "[mods] %s: %zu add-on packages\n", mod.c_str(), packages);
        ec.clear();
        std::vector<fsys::directory_entry> files; // whole archives first, their overlays after them
        for (auto& f : fsys::directory_iterator(dir, ec)) files.push_back(f);
        std::stable_partition(files.begin(), files.end(), [](const fsys::directory_entry& f) { return Lower(f.path().extension().string()) == ".ast"; });
        for (auto& f : files)
        {
            if (Lower(f.path().extension().string()) == ".ast")
            {
                std::string name = Lower(f.path().filename().string());
                auto it = g_disc.find(name);
                char magic[4] = {};
                FILE* fp = fopen(f.path().string().c_str(), "rb");
                if (fp && fread(magic, 1, 4, fp) == 4 && !memcmp(magic, "BGFA", 4) && it != g_disc.end() && !it->second.dir && !g_overlays.count(it->second.offset))
                {
                    Overlay o;
                    o.whole = fp;
                    o.lock = std::make_unique<std::mutex>();
                    it->second.size = f.file_size(ec);
                    fprintf(stderr, "[mods] %s: %s replaced (%llu bytes)\n", mod.c_str(), name.c_str(), (unsigned long long)it->second.size);
                    g_overlays[it->second.offset] = std::move(o);
                }
                else
                {
                    fprintf(stderr, "[mods] %s: skipped %s (not an archive of this disc, or already replaced)\n", mod.c_str(), name.c_str());
                    if (fp) fclose(fp);
                }
                continue;
            }
            if (f.path().extension() != ".ovl") continue;
            std::string archive = Lower(f.path().stem().string());
            auto it = g_disc.find(archive);
            FILE* fp = fopen(f.path().string().c_str(), "rb");
            if (!fp) continue;
            char magic[8];
            uint64_t sizes[3];
            bool ok = fread(magic, 1, 8, fp) == 8 && !memcmp(magic, "NCAAOVL1", 8) && fread(sizes, 8, 3, fp) == 3;
            if (ok && it != g_disc.end() && !it->second.dir && it->second.size == sizes[0] && (!g_overlays.count(it->second.offset) || (g_overlays[it->second.offset].whole && !g_overlays[it->second.offset].origSize)))
            {
                Overlay o;
                o.origSize = sizes[0];
                o.head.resize(sizes[1]);
                o.tailOff = 32 + sizes[1];
                o.tailSize = sizes[2];
                std::error_code sizeError;
                ok = fread(o.head.data(), 1, o.head.size(), fp) == o.head.size() && f.file_size(sizeError) >= o.tailOff + o.tailSize && !sizeError;
                if (ok)
                {
                    if (auto below = g_overlays.find(it->second.offset); below != g_overlays.end()) { o.whole = below->second.whole; o.lock = std::move(below->second.lock); }
                    o.tail = fp;
                    o.tailLock = std::make_unique<std::mutex>();
                    fp = nullptr;
                    it->second.size = o.origSize + o.tailSize;
                    fprintf(stderr, "[mods] %s: %s overlaid (%zu bytes of table, %zu bytes added)\n", mod.c_str(), archive.c_str(), o.head.size(), size_t(o.tailSize));
                    g_overlays[it->second.offset] = std::move(o);
                }
            }
            else fprintf(stderr, "[mods] %s: skipped %s (not an overlay for this disc, or archive already overlaid)\n", mod.c_str(), f.path().filename().string().c_str());
            if (fp) fclose(fp);
        }
        LoadSchools((dir / "fcs_dynasty.bin").string());
    }
}


void host::InitFileSystem(const char* isoPath)
{
    g_dataRoot = fsys::current_path() / "ncaa14_data";
    fsys::create_directories(g_dataRoot);
    {
        std::lock_guard lock(g_linkLock);
        g_links["game:"] = "\\device\\cdrom0";
        g_links["d:"] = "\\device\\cdrom0";
        g_links["cache:"] = "\\device\\harddisk0\\cache0";
        g_links["hdd:"] = "\\device\\harddisk0\\partition1";
    }
    if (isoPath && OpenDisc(isoPath))
        fprintf(stderr, "[fs] disc image %s: %zu files and folders\n", isoPath, g_disc.size() - 1);
    else
        fprintf(stderr, "[fs] no disc image (%s) -- game:\\ will be empty\n", isoPath ? isoPath : "none given");
    fprintf(stderr, "[fs] writable data in %s\n", g_dataRoot.string().c_str());
    LoadMods();
    LoadIntro();
}

// ---------------------------------------------------------------- open files

struct FileObject
{
    Device device = Device::None;
    bool dir = false;
    std::string discPath;
    uint64_t discOffset = 0;
    fsys::path hostPath;
    FILE* host = nullptr;
    uint64_t size = 0;
    uint64_t pos = 0;
    std::vector<std::pair<std::string, bool>> listing; // directory enumeration (name, isDir)
    size_t listPos = 0;
    bool listed = false;
    std::mutex lock;
};

static std::mutex g_filesLock;
static std::unordered_map<uint32_t, std::shared_ptr<FileObject>> g_files;

static std::shared_ptr<FileObject> FileFromHandle(uint32_t h)
{
    std::lock_guard lock(g_filesLock);
    auto it = g_files.find(h);
    return it == g_files.end() ? nullptr : it->second;
}

bool host::CloseFileHandle(uint32_t handle)
{
    std::shared_ptr<FileObject> f;
    {
        std::lock_guard lock(g_filesLock);
        auto it = g_files.find(handle);
        if (it == g_files.end()) return false;
        f = it->second;
        g_files.erase(it);
    }
    std::lock_guard lock(f->lock);
    if (f->host) { fclose(f->host); f->host = nullptr; }
    return true;
}

bool host::IsFileHandle(uint32_t handle) { return FileFromHandle(handle) != nullptr; }

// Object name relative to an optional RootDirectory handle
static std::string FullName(uint32_t objectAttributes)
{
    uint32_t root = Load32(objectAttributes);
    std::string name = ReadObjectName(objectAttributes);
    if (root)
        if (auto dir = FileFromHandle(root))
        {
            if (dir->device == Device::Disc) return "\\device\\cdrom0" + (dir->discPath.empty() ? "" : "\\" + dir->discPath) + "\\" + name;
            // host directories: rebuild through the data root
            return dir->hostPath.string() + "\\" + name;
        }
    return name;
}

struct OpenResult { uint32_t status; uint32_t information; std::shared_ptr<FileObject> file; };

// disposition: 0 supersede, 1 open, 2 create, 3 open-if, 4 overwrite, 5 overwrite-if
static OpenResult Open(const std::string& name, uint32_t disposition, uint32_t options, bool write)
{
    Resolved r;
    // host paths handed back from FullName() for relative opens
    if (name.find("ncaa14_data") != std::string::npos) { r.device = Device::Host; std::string p = name; std::replace(p.begin(), p.end(), '\\', '/'); r.hostPath = p; }
    else r = Resolve(name);

    const bool wantDir = options & 1; // FILE_DIRECTORY_FILE
    auto f = std::make_shared<FileObject>();
    f->device = r.device;

    if (r.device == Device::Disc)
    {
        auto it = g_disc.find(r.discPath);
        if (it == g_disc.end()) return { STATUS_OBJECT_NAME_NOT_FOUND, 0, nullptr };
        if (disposition == 2) return { STATUS_OBJECT_NAME_COLLISION, 0, nullptr };
        if (write && disposition != 1 && disposition != 3) return { STATUS_ACCESS_DENIED, 0, nullptr };
        if (wantDir && !it->second.dir) return { STATUS_NOT_A_DIRECTORY, 0, nullptr };
        f->dir = it->second.dir;
        f->discPath = r.discPath;
        f->discOffset = it->second.offset;
        f->size = f->dir ? 0 : it->second.size;
        return { STATUS_SUCCESS, 1 /* FILE_OPENED */, f };
    }

    if (r.device == Device::Host)
    {
        std::error_code ec;
        bool exists = fsys::exists(r.hostPath, ec);
        f->hostPath = r.hostPath;
        if (exists && fsys::is_directory(r.hostPath, ec))
        {
            if (disposition == 2) return { STATUS_OBJECT_NAME_COLLISION, 0, nullptr };
            f->dir = true;
            return { STATUS_SUCCESS, 1, f };
        }
        if (!exists)
        {
            if (disposition == 1 || disposition == 4)
                return { fsys::exists(r.hostPath.parent_path(), ec) ? STATUS_OBJECT_NAME_NOT_FOUND : STATUS_OBJECT_PATH_NOT_FOUND, 0, nullptr };
            if (wantDir)
            {
                fsys::create_directories(r.hostPath, ec);
                f->dir = true;
                return { STATUS_SUCCESS, 2 /* FILE_CREATED */, f };
            }
            fsys::create_directories(r.hostPath.parent_path(), ec);
            f->host = fopen(r.hostPath.string().c_str(), "w+b");
            if (!f->host) return { STATUS_ACCESS_DENIED, 0, nullptr };
            return { STATUS_SUCCESS, 2, f };
        }
        if (disposition == 2) return { STATUS_OBJECT_NAME_COLLISION, 0, nullptr };
        if (wantDir) return { STATUS_NOT_A_DIRECTORY, 0, nullptr };
        bool truncate = disposition == 0 || disposition == 4 || disposition == 5;
        f->host = fopen(r.hostPath.string().c_str(), truncate ? "w+b" : "r+b");
        if (!f->host) f->host = fopen(r.hostPath.string().c_str(), "rb");
        if (!f->host) return { STATUS_ACCESS_DENIED, 0, nullptr };
        f->size = truncate ? 0 : uint64_t(fsys::file_size(r.hostPath, ec));
        return { STATUS_SUCCESS, truncate ? 3u /* FILE_OVERWRITTEN */ : 1u, f };
    }

    return { STATUS_OBJECT_PATH_NOT_FOUND, 0, nullptr };
}

static uint32_t Register(const std::shared_ptr<FileObject>& f)
{
    uint32_t h = NewHandle();
    std::lock_guard lock(g_filesLock);
    g_files[h] = f;
    return h;
}

static void SetIoStatus(uint32_t iosb, uint32_t status, uint32_t information)
{
    if (!iosb) return;
    Store32(iosb, status);
    Store32(iosb + 4, information);
}

static void LogOpen(const char* what, const std::string& name, uint32_t status)
{
    static std::mutex m;
    static std::unordered_map<std::string, int> counts;
    std::lock_guard lock(m);
    if (++counts[name] <= 2)
        fprintf(stderr, "        %s \"%s\" -> %s\n", what, name.c_str(), status == STATUS_SUCCESS ? "ok" : (status == STATUS_OBJECT_NAME_NOT_FOUND || status == STATUS_OBJECT_PATH_NOT_FOUND) ? "not found" : "error");
}

// NtCreateFile(u32* handle, access, OBJECT_ATTRIBUTES*, IO_STATUS_BLOCK*, allocationSize*, attributes, share, disposition, options)
HOST_IMPORT(NtCreateFile)
{
    IMPL(NtCreateFile);
    std::string name = FullName(ctx.r5.u32);
    uint32_t options = Load32(ctx.r1.u32 + 0x54);
    bool write = (ctx.r4.u32 & 0x40000116) != 0; // GENERIC_WRITE / FILE_WRITE_DATA / APPEND / WRITE_ATTRIBUTES
    auto res = Open(name, ctx.r10.u32, options, write);
    LogOpen("create", name, res.status);
    SetIoStatus(ctx.r6.u32, res.status, res.information);
    if (res.file) Store32(ctx.r3.u32, Register(res.file));
    ctx.r3.u64 = res.status;
}

// NtOpenFile(u32* handle, access, OBJECT_ATTRIBUTES*, IO_STATUS_BLOCK*, share, options)
HOST_IMPORT(NtOpenFile)
{
    IMPL(NtOpenFile);
    std::string name = FullName(ctx.r5.u32);
    auto res = Open(name, 1, ctx.r8.u32, false);
    LogOpen("open", name, res.status);
    SetIoStatus(ctx.r6.u32, res.status, res.information);
    if (res.file) Store32(ctx.r3.u32, Register(res.file));
    ctx.r3.u64 = res.status;
}

// ---------------------------------------------------------------- read / write

static constexpr uint64_t kUseFilePointer = 0xFFFFFFFFFFFFFFFEull;

// NtReadFile(handle, event, apcRoutine, apcContext, IO_STATUS_BLOCK*, buffer, length, LARGE_INTEGER* byteOffset)
HOST_IMPORT(NtReadFile)
{
    IMPL(NtReadFile);
    auto f = FileFromHandle(ctx.r3.u32);
    uint32_t event = ctx.r4.u32, iosb = ctx.r7.u32, buffer = ctx.r8.u32, length = ctx.r9.u32;
    if (!f || f->dir) { ctx.r3.u64 = f ? STATUS_INVALID_PARAMETER : STATUS_INVALID_HANDLE; return; }
    if (ctx.r5.u32)
    {
        static bool once = false;
        if (!once) { once = true; fprintf(stderr, "        NtReadFile completion routine %08X not supported yet\n", ctx.r5.u32); }
    }

    uint32_t status = STATUS_SUCCESS, done = 0;
    {
        std::lock_guard lock(f->lock);
        uint64_t offset = f->pos;
        if (ctx.r10.u32)
        {
            uint64_t o = Load64(ctx.r10.u32);
            if (o != kUseFilePointer) offset = o;
        }
        if (offset >= f->size) status = STATUS_END_OF_FILE;
        else
        {
            uint32_t n = uint32_t(std::min<uint64_t>(length, f->size - offset));
            bool ok;
            CommitGuest(buffer, n);
            if (f->device == Device::Disc) { ok = DiscRead(f->discOffset, offset, Ptr(buffer), n); if (ok) NoteTemplate(f->discOffset, offset, buffer, n); }
            else
            {
#ifdef _WIN32
                _fseeki64(f->host, int64_t(offset), SEEK_SET);
#else
                fseeko(f->host, off_t(offset), SEEK_SET);
#endif
                if (host::WatchActive())
                {
                    std::vector<uint8_t> tmp(n);
                    ok = fread(tmp.data(), 1, n, f->host) == n;
                    if (ok) memcpy(Ptr(buffer), tmp.data(), n);
                }
                else ok = fread(Ptr(buffer), 1, n, f->host) == n;
            }
            FileIoDone();
            if (!ok) status = 0xC0000185; // STATUS_IO_DEVICE_ERROR
            else { done = n; f->pos = offset + n; }
        }
    }
    SetIoStatus(iosb, status, done);
    if (event) SignalHandle(event);
    ctx.r3.u64 = status;
    // NCAA_IOLOG=<seconds>: log every read made after that many seconds
    static const double ioLogAfter = getenv("NCAA_IOLOG") ? atof(getenv("NCAA_IOLOG")) : -1;
    if (ioLogAfter >= 0)
    {
        static const auto t0 = std::chrono::steady_clock::now();
        double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (t >= ioLogAfter)
            fprintf(stderr, "[io %.1f] read %s @%llx len %x -> %08X (%x) lr=%08X\n", t, (f->discPath.empty() ? f->hostPath.string() : f->discPath).c_str(),
                    (unsigned long long)(f->pos - done), length, status, done, uint32_t(ctx.lr));
        if (t >= ioLogAfter && getenv("NCAA_IOSTACK"))
        {
            fprintf(stderr, "      stack:");
            uint32_t sp = ctx.r1.u32;
            for (int i = 0; i < 16; i++)
            {
                uint32_t next = Load32(sp);
                if (next <= sp || next - sp > 0x100000) break;
                fprintf(stderr, " %08X", Load32(next - 8));
                sp = next;
            }
            fprintf(stderr, "\n");
        }
    }
}

// NtWriteFile(handle, event, apcRoutine, apcContext, IO_STATUS_BLOCK*, buffer, length, LARGE_INTEGER* byteOffset)
HOST_IMPORT(NtWriteFile)
{
    IMPL(NtWriteFile);
    auto f = FileFromHandle(ctx.r3.u32);
    uint32_t event = ctx.r4.u32, iosb = ctx.r7.u32, buffer = ctx.r8.u32, length = ctx.r9.u32;
    if (!f || f->dir) { ctx.r3.u64 = f ? STATUS_INVALID_PARAMETER : STATUS_INVALID_HANDLE; return; }
    if (!f->host) { SetIoStatus(iosb, STATUS_ACCESS_DENIED, 0); ctx.r3.u64 = STATUS_ACCESS_DENIED; return; }
    uint32_t status = STATUS_SUCCESS, done = 0;
    {
        std::lock_guard lock(f->lock);
        uint64_t offset = f->pos;
        if (ctx.r10.u32)
        {
            uint64_t o = Load64(ctx.r10.u32);
            if (o == 0xFFFFFFFFFFFFFFFFull) offset = f->size; // FILE_WRITE_TO_END_OF_FILE
            else if (o != kUseFilePointer) offset = o;
        }
#ifdef _WIN32
        _fseeki64(f->host, int64_t(offset), SEEK_SET);
#else
        fseeko(f->host, off_t(offset), SEEK_SET);
#endif
        CommitGuest(buffer, length);
        done = uint32_t(fwrite(Ptr(buffer), 1, length, f->host));
        if (done != length) status = 0xC000007F; // STATUS_DISK_FULL
        f->pos = offset + done;
        f->size = std::max(f->size, f->pos);
    }
    SetIoStatus(iosb, status, done);
    if (event) SignalHandle(event);
    ctx.r3.u64 = status;
}

HOST_IMPORT(NtFlushBuffersFile)
{
    IMPL(NtFlushBuffersFile);
    if (auto f = FileFromHandle(ctx.r3.u32); f && f->host) { std::lock_guard lock(f->lock); fflush(f->host); }
    SetIoStatus(ctx.r4.u32, STATUS_SUCCESS, 0);
    ctx.r3.u64 = STATUS_SUCCESS;
}

// ---------------------------------------------------------------- information

static uint64_t FileTime(const fsys::path& p)
{
    std::error_code ec;
    auto t = fsys::last_write_time(p, ec);
    if (ec) return 0;
    using namespace std::chrono;
    auto sys = time_point_cast<system_clock::duration>(t - fsys::file_time_type::clock::now() + system_clock::now());
    return uint64_t(duration_cast<nanoseconds>(sys.time_since_epoch()).count() / 100) + 116444736000000000ull;
}

static uint32_t Attributes(const FileObject& f)
{
    if (f.dir) return FILE_ATTRIBUTE_DIRECTORY | (f.device == Device::Disc ? FILE_ATTRIBUTE_READONLY : 0);
    return f.device == Device::Disc ? FILE_ATTRIBUTE_READONLY : FILE_ATTRIBUTE_NORMAL;
}

static uint64_t TimeOf(const FileObject& f) { return f.device == Device::Host ? FileTime(f.hostPath) : 0x01C9F2A3B4C5D600ull; }

// FILE_NETWORK_OPEN_INFORMATION: 4 times, AllocationSize, EndOfFile, FileAttributes
static void WriteNetworkOpenInfo(uint32_t p, const FileObject& f)
{
    uint64_t t = TimeOf(f);
    for (int i = 0; i < 4; i++) Store64(p + i * 8, t);
    Store64(p + 32, (f.size + 0xFFF) & ~0xFFFull);
    Store64(p + 40, f.size);
    Store32(p + 48, Attributes(f));
    Store32(p + 52, 0);
}

// NtQueryInformationFile(handle, IO_STATUS_BLOCK*, info, length, class)
HOST_IMPORT(NtQueryInformationFile)
{
    IMPL(NtQueryInformationFile);
    auto f = FileFromHandle(ctx.r3.u32);
    uint32_t iosb = ctx.r4.u32, info = ctx.r5.u32, length = ctx.r6.u32, cls = ctx.r7.u32;
    if (!f) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
    std::lock_guard lock(f->lock);
    memset(Ptr(info), 0, length);
    uint32_t written = 0;
    switch (cls)
    {
    case 4: // FileBasicInformation
        for (int i = 0; i < 4; i++) Store64(info + i * 8, TimeOf(*f));
        Store32(info + 32, Attributes(*f));
        written = 40;
        break;
    case 5: // FileStandardInformation
        Store64(info, (f->size + 0xFFF) & ~0xFFFull);
        Store64(info + 8, f->size);
        Store32(info + 16, 1);
        *Ptr(info + 21) = f->dir;
        written = 24;
        break;
    case 14: // FilePositionInformation
        Store64(info, f->pos);
        written = 8;
        break;
    case 34: // FileNetworkOpenInformation
        WriteNetworkOpenInfo(info, *f);
        written = 56;
        break;
    default:
        fprintf(stderr, "        NtQueryInformationFile class %u not supported\n", cls);
        SetIoStatus(iosb, STATUS_INVALID_PARAMETER, 0);
        ctx.r3.u64 = STATUS_INVALID_PARAMETER;
        return;
    }
    SetIoStatus(iosb, STATUS_SUCCESS, written);
    ctx.r3.u64 = STATUS_SUCCESS;
}

// NtSetInformationFile(handle, IO_STATUS_BLOCK*, info, length, class)
HOST_IMPORT(NtSetInformationFile)
{
    IMPL(NtSetInformationFile);
    auto f = FileFromHandle(ctx.r3.u32);
    uint32_t iosb = ctx.r4.u32, info = ctx.r5.u32, cls = ctx.r7.u32;
    if (!f) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
    std::lock_guard lock(f->lock);
    uint32_t status = STATUS_SUCCESS;
    switch (cls)
    {
    case 14: f->pos = Load64(info); break; // FilePositionInformation
    case 20: // FileEndOfFileInformation
    case 19: // FileAllocationInformation
        if (!f->host) { status = STATUS_ACCESS_DENIED; break; }
        if (cls == 20)
        {
            std::error_code ec;
            fflush(f->host);
            fsys::resize_file(f->hostPath, Load64(info), ec);
            f->size = Load64(info);
        }
        break;
    case 13: // FileDispositionInformation (delete on close)
        if (f->device != Device::Host) { status = STATUS_ACCESS_DENIED; break; }
        if (*Ptr(info))
        {
            if (f->host) { fclose(f->host); f->host = nullptr; }
            std::error_code ec;
            fsys::remove(f->hostPath, ec);
        }
        break;
    case 4: break; // FileBasicInformation (times/attributes): accepted, ignored
    default:
        fprintf(stderr, "        NtSetInformationFile class %u not supported\n", cls);
        break;
    }
    SetIoStatus(iosb, status, 0);
    ctx.r3.u64 = status;
}

// NtQueryFullAttributesFile(OBJECT_ATTRIBUTES*, FILE_NETWORK_OPEN_INFORMATION*)
HOST_IMPORT(NtQueryFullAttributesFile)
{
    IMPL(NtQueryFullAttributesFile);
    std::string name = FullName(ctx.r3.u32);
    auto res = Open(name, 1, 0, false);
    LogOpen("stat", name, res.status);
    if (res.file)
    {
        WriteNetworkOpenInfo(ctx.r4.u32, *res.file);
        if (res.file->host) fclose(res.file->host);
    }
    ctx.r3.u64 = res.status;
}

// NtQueryVolumeInformationFile(handle, IO_STATUS_BLOCK*, info, length, class)
HOST_IMPORT(NtQueryVolumeInformationFile)
{
    IMPL(NtQueryVolumeInformationFile);
    auto f = FileFromHandle(ctx.r3.u32);
    uint32_t iosb = ctx.r4.u32, info = ctx.r5.u32, length = ctx.r6.u32, cls = ctx.r7.u32;
    if (!f) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
    memset(Ptr(info), 0, length);
    uint32_t written = 0;
    switch (cls)
    {
    case 1: // FileFsVolumeInformation: creation time, serial, label length, supports objects, label
        Store64(info, 0x01C9F2A3B4C5D600ull);
        Store32(info + 8, f->device == Device::Disc ? 0x4E434141 : 0x48444430);
        written = 24;
        break;
    case 3: // FileFsSizeInformation: total units, available units, sectors per unit, bytes per sector
    {
        bool disc = f->device == Device::Disc;
        Store64(info, disc ? 0x3A0000 : 0x2000000);   // ~7.6 GB disc / 128 GB of 4 KB units
        Store64(info + 8, disc ? 0 : 0x1000000);
        Store32(info + 16, disc ? 1 : 8);
        Store32(info + 20, disc ? 2048 : 512);
        written = 24;
        break;
    }
    case 4: // FileFsDeviceInformation: device type, characteristics
        Store32(info, f->device == Device::Disc ? 0x02 /* CD_ROM */ : 0x07 /* DISK */);
        Store32(info + 4, f->device == Device::Disc ? 0x1 /* removable */ : 0);
        written = 8;
        break;
    case 5: // FileFsAttributeInformation: attributes, max name length, name length, name
    {
        const char* name = f->device == Device::Disc ? "GDFX" : "FATX";
        Store32(info, 0);
        Store32(info + 4, 255);
        Store32(info + 8, 4);
        if (length >= 16) memcpy(Ptr(info + 12), name, 4);
        written = 16;
        break;
    }
    default:
        fprintf(stderr, "        NtQueryVolumeInformationFile class %u not supported\n", cls);
        SetIoStatus(iosb, STATUS_INVALID_PARAMETER, 0);
        ctx.r3.u64 = STATUS_INVALID_PARAMETER;
        return;
    }
    SetIoStatus(iosb, STATUS_SUCCESS, written);
    ctx.r3.u64 = STATUS_SUCCESS;
}

// ---------------------------------------------------------------- directories

static bool WildcardMatch(const char* pattern, const char* name)
{
    if (!*pattern) return !*name;
    if (*pattern == '*') return WildcardMatch(pattern + 1, name) || (*name && WildcardMatch(pattern, name + 1));
    if (!*name) return false;
    if (*pattern == '?' || tolower((unsigned char)*pattern) == tolower((unsigned char)*name)) return WildcardMatch(pattern + 1, name + 1);
    return false;
}

// NtQueryDirectoryFile(handle, event, apcRoutine, apcContext, IO_STATUS_BLOCK*, info, length, ANSI_STRING* fileMask, restartScan)
// Fills one FILE_DIRECTORY_INFORMATION per call: NextEntryOffset, FileIndex, 4 times, EndOfFile, AllocationSize,
// FileAttributes, FileNameLength, FileName (ANSI).
HOST_IMPORT(NtQueryDirectoryFile)
{
    IMPL(NtQueryDirectoryFile);
    auto f = FileFromHandle(ctx.r3.u32);
    uint32_t event = ctx.r4.u32, iosb = ctx.r7.u32, info = ctx.r8.u32, length = ctx.r9.u32;
    if (!f || !f->dir) { ctx.r3.u64 = f ? STATUS_INVALID_PARAMETER : STATUS_INVALID_HANDLE; return; }
    std::string mask = ctx.r10.u32 ? ReadAnsiString(ctx.r10.u32) : "*";
    bool restart = Load32(ctx.r1.u32 + 0x54) & 0xFF;

    std::lock_guard lock(f->lock);
    if (!f->listed || restart)
    {
        f->listing.clear();
        if (f->device == Device::Disc)
        {
            for (auto& child : g_disc[f->discPath].children)
            {
                auto& e = g_disc[child];
                f->listing.push_back({ e.name, e.dir });
            }
        }
        else
        {
            std::error_code ec;
            for (auto& e : fsys::directory_iterator(f->hostPath, ec))
                f->listing.push_back({ e.path().filename().string(), e.is_directory() });
        }
        f->listPos = 0;
        f->listed = true;
    }

    while (f->listPos < f->listing.size())
    {
        auto [name, isDir] = f->listing[f->listPos++];
        if (!WildcardMatch(mask.c_str(), name.c_str())) continue;
        uint64_t size = 0, time = 0x01C9F2A3B4C5D600ull;
        if (f->device == Device::Disc)
        {
            auto& e = g_disc[f->discPath.empty() ? Lower(name) : f->discPath + "\\" + Lower(name)];
            size = e.size;
        }
        else
        {
            std::error_code ec;
            auto p = f->hostPath / name;
            if (!isDir) size = fsys::file_size(p, ec);
            time = FileTime(p);
        }
        uint32_t need = 64 + uint32_t(name.size());
        if (need > length) { f->listPos--; ctx.r3.u64 = 0x80000005; /* STATUS_BUFFER_OVERFLOW */ return; }
        memset(Ptr(info), 0, 64);
        for (int i = 0; i < 4; i++) Store64(info + 8 + i * 8, time);
        Store64(info + 40, size);
        Store64(info + 48, (size + 0xFFF) & ~0xFFFull);
        Store32(info + 56, isDir ? FILE_ATTRIBUTE_DIRECTORY : (f->device == Device::Disc ? FILE_ATTRIBUTE_READONLY : FILE_ATTRIBUTE_NORMAL));
        Store32(info + 60, uint32_t(name.size()));
        memcpy(Ptr(info + 64), name.data(), name.size());
        SetIoStatus(iosb, STATUS_SUCCESS, need);
        if (event) SignalHandle(event);
        ctx.r3.u64 = STATUS_SUCCESS;
        return;
    }
    SetIoStatus(iosb, STATUS_NO_MORE_FILES, 0);
    if (event) SignalHandle(event);
    ctx.r3.u64 = STATUS_NO_MORE_FILES;
}

// ---------------------------------------------------------------- symbolic links

// ObCreateSymbolicLink(ANSI_STRING* link, ANSI_STRING* target)
HOST_IMPORT(ObCreateSymbolicLink)
{
    IMPL(ObCreateSymbolicLink);
    std::string link = Normalize(ReadAnsiString(ctx.r3.u32)), target = Normalize(ReadAnsiString(ctx.r4.u32));
    fprintf(stderr, "        link \"%s\" -> \"%s\"\n", link.c_str(), target.c_str());
    std::lock_guard lock(g_linkLock);
    g_links[link] = target;
    ctx.r3.u64 = STATUS_SUCCESS;
}

HOST_IMPORT(ObDeleteSymbolicLink)
{
    IMPL(ObDeleteSymbolicLink);
    std::lock_guard lock(g_linkLock);
    g_links.erase(Normalize(ReadAnsiString(ctx.r3.u32)));
    ctx.r3.u64 = STATUS_SUCCESS;
}

// NtOpenSymbolicLinkObject(u32* handle, OBJECT_ATTRIBUTES*) / NtQuerySymbolicLinkObject(handle, ANSI_STRING* target, u32* length)
static std::mutex g_linkHandleLock;
static std::unordered_map<uint32_t, std::string> g_linkHandles;

HOST_IMPORT(NtOpenSymbolicLinkObject)
{
    IMPL(NtOpenSymbolicLinkObject);
    std::string link = Normalize(ReadObjectName(ctx.r4.u32));
    std::string target;
    {
        std::lock_guard lock(g_linkLock);
        auto it = g_links.find(link);
        if (it == g_links.end()) { ctx.r3.u64 = STATUS_OBJECT_NAME_NOT_FOUND; return; }
        target = it->second;
    }
    uint32_t h = NewHandle();
    {
        std::lock_guard lock(g_linkHandleLock);
        g_linkHandles[h] = target;
    }
    Store32(ctx.r3.u32, h);
    ctx.r3.u64 = STATUS_SUCCESS;
}

HOST_IMPORT(NtQuerySymbolicLinkObject)
{
    IMPL(NtQuerySymbolicLinkObject);
    std::string target;
    {
        std::lock_guard lock(g_linkHandleLock);
        auto it = g_linkHandles.find(ctx.r3.u32);
        if (it == g_linkHandles.end()) { ctx.r3.u64 = STATUS_INVALID_HANDLE; return; }
        target = it->second;
    }
    uint32_t s = ctx.r4.u32;
    uint16_t max = Load16(s + 2);
    uint32_t buf = Load32(s + 4);
    uint16_t n = uint16_t(std::min<size_t>(target.size(), max));
    if (buf) memcpy(Ptr(buf), target.data(), n);
    Store16(s, n);
    if (ctx.r5.u32) Store32(ctx.r5.u32, uint32_t(target.size()));
    ctx.r3.u64 = n < target.size() ? 0xC0000023 /* STATUS_BUFFER_TOO_SMALL */ : STATUS_SUCCESS;
}

// ---------------------------------------------------------------- host folders as devices (save content etc.)

void host::MountHostFolder(const std::string& link, const std::string& hostFolder)
{
    std::error_code ec;
    fsys::create_directories(hostFolder, ec);
    std::lock_guard lock(g_linkLock);
    std::string dev = "\\device\\hostmount\\" + std::to_string(g_nextMount++);
    g_hostMounts[dev] = hostFolder;
    std::string l = Normalize(link);
    if (l.empty() || l.back() != ':') l += ':';
    g_links[l] = dev;
    fprintf(stderr, "[fs] mounted %s -> %s\n", l.c_str(), hostFolder.c_str());
}

void host::UnmountHostFolder(const std::string& link)
{
    std::lock_guard lock(g_linkLock);
    std::string l = Normalize(link);
    if (l.empty() || l.back() != ':') l += ':';
    g_links.erase(l);
}

std::string host::DataRoot() { return g_dataRoot.string(); }

// ---------------------------------------------------------------- scatter / gather I/O
// NtReadFileScatter / NtWriteFileGather(handle, event, apc, apcContext, iosb, segments*, length, LARGE_INTEGER* offset)
// segments: one 32-bit page address per 4 KB of the transfer.

static uint32_t ScatterGather(PPCContext& ctx, bool write)
{
    auto f = FileFromHandle(ctx.r3.u32);
    uint32_t event = ctx.r4.u32, iosb = ctx.r7.u32, segs = ctx.r8.u32, length = ctx.r9.u32;
    if (!f || f->dir) return f ? STATUS_INVALID_PARAMETER : STATUS_INVALID_HANDLE;
    uint32_t status = STATUS_SUCCESS, done = 0;
    {
        std::lock_guard lock(f->lock);
        uint64_t offset = f->pos;
        if (ctx.r10.u32) { uint64_t o = Load64(ctx.r10.u32); if (o != kUseFilePointer) offset = o; }
        if (!write && offset >= f->size) status = STATUS_END_OF_FILE;
        else if (write && f->device == Device::Disc) status = 0xC00000A2; // STATUS_MEDIA_WRITE_PROTECTED
        else
        {
            uint32_t n = write ? length : uint32_t(std::min<uint64_t>(length, f->size - offset));
            std::vector<uint8_t> tmp(n);
            bool ok = true;
            if (write)
                for (uint32_t i = 0; i < n; i += 4096)
                    memcpy(tmp.data() + i, Ptr(Load32(segs + (i / 4096) * 4)), std::min<uint32_t>(4096, n - i));
            if (f->device == Device::Disc) ok = DiscRead(f->discOffset, offset, tmp.data(), n);
            else
            {
#ifdef _WIN32
                _fseeki64(f->host, int64_t(offset), SEEK_SET);
#else
                fseeko(f->host, off_t(offset), SEEK_SET);
#endif
                ok = write ? fwrite(tmp.data(), 1, n, f->host) == n : fread(tmp.data(), 1, n, f->host) == n;
                if (write && ok) f->size = std::max<uint64_t>(f->size, offset + n);
            }
            if (!ok) status = 0xC0000185;
            else
            {
                if (!write)
                    for (uint32_t i = 0; i < n; i += 4096)
                        memcpy(Ptr(Load32(segs + (i / 4096) * 4)), tmp.data() + i, std::min<uint32_t>(4096, n - i));
                done = n;
                f->pos = offset + n;
            }
        }
    }
    SetIoStatus(iosb, status, done);
    if (event) SignalHandle(event);
    return status;
}

HOST_IMPORT(NtReadFileScatter) { IMPL(NtReadFileScatter); ctx.r3.u64 = ScatterGather(ctx, false); }
HOST_IMPORT(NtWriteFileGather) { IMPL(NtWriteFileGather); ctx.r3.u64 = ScatterGather(ctx, true); }
