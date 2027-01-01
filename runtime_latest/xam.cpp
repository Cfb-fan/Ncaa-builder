// NCAA 14 recompiled runtime: XAM (the Xbox system layer) -- notifications, the local profile, save content,
// controllers, enumerators, system UI, tasks and voice.
// Personal project; not for redistribution.
//
// The console is offline with one local profile signed in on controller 1. Save games ("content") live in host
// folders under ncaa14_data/content. System UI (message boxes, keyboard, device selector) answers immediately with
// the default choice and prints what it would have shown.
#include "host.h"
#include "netreal.h"
#include "tunnel.h"
#include "bracket.h"
#include "portal.h"
#include "controls.h"
#include "dualsense.h"
#include "firstperson.h"
#include "fcs_season.h"
#include "render.h"

#include <algorithm>
#include <chrono>
#include <atomic>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace host;
namespace fsys = std::filesystem;

#define IMPL(name) LogImport(#name, ctx, true)

static constexpr uint32_t X_ERROR_SUCCESS = 0;
static constexpr uint32_t X_ERROR_FILE_NOT_FOUND = 2;
static constexpr uint32_t X_ERROR_PATH_NOT_FOUND = 3;
static constexpr uint32_t X_ERROR_ACCESS_DENIED = 5;
static constexpr uint32_t X_ERROR_INVALID_HANDLE = 6;
static constexpr uint32_t X_ERROR_NO_MORE_FILES = 18;
static constexpr uint32_t X_ERROR_INSUFFICIENT_BUFFER = 122;
static constexpr uint32_t X_ERROR_ALREADY_EXISTS = 183;
static constexpr uint32_t X_ERROR_IO_INCOMPLETE = 996;
static constexpr uint32_t X_ERROR_IO_PENDING = 997;
static constexpr uint32_t X_ERROR_FUNCTION_FAILED = 1627;
static constexpr uint32_t X_ERROR_DEVICE_NOT_CONNECTED = 1167;
static constexpr uint32_t X_ERROR_NO_SUCH_USER = 1317;
static constexpr uint32_t X_ERROR_NOT_LOGGED_ON = 1245;
static constexpr uint32_t X_ERROR_EMPTY = 4306;
static constexpr uint32_t X_E_FAIL = 0x80004005;
static constexpr uint32_t X_ONLINE_E_LOGON_NOT_LOGGED_ON = 0x80151802;
// The online test (NCAA_ONLINE=1): signed in to a stand-in for Live
static constexpr uint32_t kLogonEstablished = 0x001510F0; // X_ONLINE_S_LOGON_CONNECTION_ESTABLISHED

static constexpr uint64_t kLocalXuid = 0xE000000004E43414ull; // offline XUIDs start with 0xE0
static constexpr uint32_t kHddDeviceId = 1;

// Completes an XOVERLAPPED (if given) and returns what the API should return: IO_PENDING with an overlapped
// (the result is read back through XGetOverlappedResult), else the result itself.
static uint32_t Finish(uint32_t overlapped, uint32_t result, uint32_t length = 0)
{
    if (!overlapped) return result;
    CompleteOverlapped(overlapped, result == 0 ? 0 : X_ERROR_FUNCTION_FAILED, result, length);
    if (Load32(overlapped + 16))
    {
        static bool once = false;
        if (!once) { once = true; fprintf(stderr, "        XOVERLAPPED completion routines not supported yet\n"); }
    }
    return X_ERROR_IO_PENDING;
}

// ---------------------------------------------------------------- UTF-16 helpers (declared in host.h)

std::u16string host::ReadWString(uint32_t guest, size_t maxChars)
{
    std::u16string s;
    if (!guest) return s;
    for (size_t i = 0; i < maxChars; i++)
    {
        char16_t c = char16_t(Load16(guest + uint32_t(i) * 2));
        if (!c) break;
        s += c;
    }
    return s;
}

void host::WriteWString(uint32_t guest, const std::u16string& s, size_t maxChars)
{
    if (!guest || !maxChars) return;
    size_t n = std::min(s.size(), maxChars - 1);
    for (size_t i = 0; i < n; i++) Store16(guest + uint32_t(i) * 2, uint16_t(s[i]));
    Store16(guest + uint32_t(n) * 2, 0);
}

std::string host::Narrow(const std::u16string& s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); i++)
    {
        uint32_t c = s[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.size()) c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
        if (c < 0x80) out += char(c);
        else if (c < 0x800) { out += char(0xC0 | (c >> 6)); out += char(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { out += char(0xE0 | (c >> 12)); out += char(0x80 | ((c >> 6) & 0x3F)); out += char(0x80 | (c & 0x3F)); }
        else { out += char(0xF0 | (c >> 18)); out += char(0x80 | ((c >> 12) & 0x3F)); out += char(0x80 | ((c >> 6) & 0x3F)); out += char(0x80 | (c & 0x3F)); }
    }
    return out;
}

std::u16string host::Widen(const std::string& s)
{
    std::u16string out;
    for (size_t i = 0; i < s.size();)
    {
        uint8_t b = uint8_t(s[i]);
        uint32_t c; int n;
        if (b < 0x80) { c = b; n = 1; }
        else if ((b >> 5) == 6) { c = b & 0x1F; n = 2; }
        else if ((b >> 4) == 14) { c = b & 0x0F; n = 3; }
        else { c = b & 0x07; n = 4; }
        for (int k = 1; k < n && i + k < s.size(); k++) c = (c << 6) | (uint8_t(s[i + k]) & 0x3F);
        i += n;
        if (c >= 0x10000) { c -= 0x10000; out += char16_t(0xD800 + (c >> 10)); out += char16_t(0xDC00 + (c & 0x3FF)); }
        else out += char16_t(c);
    }
    return out;
}

// ---------------------------------------------------------------- notifications

// Area bits of a listener mask; ids carry their area in bits 16-24
static uint64_t AreaBit(uint32_t id)
{
    uint32_t area = (id >> 16) & 0x1FF;
    // XNID(version, area, index): area 0 = system, 1 = live, 2 = friends, 3 = custom, 5 = xmp, 6 = messenger, 7 = party
    static const uint8_t areaToBit[] = { 0, 1, 2, 3, 4, 5, 6, 7 };
    return area < 8 ? (1ull << areaToBit[area]) : 0;
}

struct Listener
{
    uint64_t mask;
    uint32_t event; // kernel event, signalled while notifications are queued
    std::deque<std::pair<uint32_t, uint32_t>> queue;
};

static std::mutex g_notifyLock;
static std::map<uint32_t, std::shared_ptr<Listener>> g_listeners; // by event handle (what the game waits on)

static void Enqueue(Listener& l, uint32_t id, uint32_t param)
{
    l.queue.emplace_back(id, param);
    SignalHandle(l.event);
}

void host::BroadcastNotification(uint32_t id, uint32_t param)
{
    std::lock_guard lock(g_notifyLock);
    for (auto& [h, l] : g_listeners)
        if (l->mask & AreaBit(id)) Enqueue(*l, id, param);
}

// Notification ids
static constexpr uint32_t XN_SYS_UI = 0x00000009;
static constexpr uint32_t XN_SYS_SIGNINCHANGED = 0x0000000A;
static constexpr uint32_t XN_SYS_STORAGEDEVICESCHANGED = 0x0000000B;
static constexpr uint32_t XN_SYS_INPUTDEVICESCHANGED = 0x00000012;
static constexpr uint32_t XN_LIVE_CONNECTIONCHANGED = 0x02010001;
static constexpr uint32_t XN_LIVE_LINKSTATE_CHANGED = 0x02010003;

// XamNotifyCreateListener(u64 areaMask, isSystem, maxVersion) -> waitable handle.
// A new listener immediately gets the current state, as on a console: who is signed in, which storage and
// controllers are present, and that Live is not connected.
HOST_IMPORT(XamNotifyCreateListener)
{
    IMPL(XamNotifyCreateListener);
    auto l = std::make_shared<Listener>();
    l->mask = ctx.r3.u64;
    l->event = CreateEventHandle(true, false);
    {
        std::lock_guard lock(g_notifyLock);
        if (l->mask & 1)
        {
            Enqueue(*l, XN_SYS_SIGNINCHANGED, 1);       // bit per signed-in user: user 0
            Enqueue(*l, XN_SYS_STORAGEDEVICESCHANGED, 0);
            Enqueue(*l, XN_SYS_INPUTDEVICESCHANGED, 0);
        }
        if (l->mask & 2)
        {
            Enqueue(*l, XN_LIVE_LINKSTATE_CHANGED, 1);  // cable connected
            Enqueue(*l, XN_LIVE_CONNECTIONCHANGED, netreal::On() ? kLogonEstablished : X_ONLINE_E_LOGON_NOT_LOGGED_ON);
        }
        g_listeners[l->event] = l;
    }
    ctx.r3.u64 = l->event;
}

// XNotifyGetNext(handle, matchId, u32* id, u32* param) -> TRUE if a notification was returned
HOST_IMPORT(XNotifyGetNext)
{
    IMPL(XNotifyGetNext);
    uint32_t handle = ctx.r3.u32, match = ctx.r4.u32, idOut = ctx.r5.u32, paramOut = ctx.r6.u32;
    std::lock_guard lock(g_notifyLock);
    auto it = g_listeners.find(handle);
    ctx.r3.u64 = 0;
    if (it == g_listeners.end()) return;
    auto& q = it->second->queue;
    auto pick = q.end();
    if (match) pick = std::find_if(q.begin(), q.end(), [&](auto& e) { return e.first == match; });
    else if (!q.empty()) pick = q.begin();
    if (pick != q.end())
    {
        if (idOut) Store32(idOut, pick->first);
        if (paramOut) Store32(paramOut, pick->second);
        q.erase(pick);
        ctx.r3.u64 = 1;
    }
    if (q.empty()) ResetHandle(handle);
}

// System UI opens and closes immediately; games watch XN_SYS_UI to pause while it is up.
static void ShowUi(const char* what)
{
    fprintf(stderr, "        [system UI] %s\n", what);
    BroadcastNotification(XN_SYS_UI, 1);
    BroadcastNotification(XN_SYS_UI, 0);
}

// ---------------------------------------------------------------- the local profile

static std::string PlayerName()
{
    const char* env = getenv("NCAA_PLAYER_NAME");
    std::string n = netreal::On() && tunnel::On() ? tunnel::Player() : env && *env ? env : "Player"; // a join code holds the name
    if (n.size() > 15) n.resize(15);
    return n;
}

// The online account number, from the name: each player on the league server needs their own (the default name keeps 1)
static uint64_t OnlineXuid(const std::string& n)
{
    if (n == "Player") return 0x0009000000000001ull;
    uint64_t h = 14695981039346656037ull; // FNV-1a
    for (unsigned char c : n) h = (h ^ (uint64_t)tolower(c)) * 1099511628211ull;
    return 0x0009000000000000ull | (h & 0xFFFFFFFFFFFFull);
}

static uint64_t OnlineXuid() { return OnlineXuid(PlayerName()); }
uint64_t netreal::Xuid() { return OnlineXuid(); }

static bool ValidUser(uint32_t index) { return index == 0; }

// XUSER_SIGNIN_INFO: u64 xuid; u32 infoFlags; u32 signinState; u32 guestNumber; u32 sponsorUserIndex; char name[16]
// XamUserGetSigninInfo(userIndex, flags, info*)
HOST_IMPORT(XamUserGetSigninInfo)
{
    IMPL(XamUserGetSigninInfo);
    uint32_t info = ctx.r5.u32;
    if (info) memset(Ptr(info), 0, 40);
    if (!ValidUser(ctx.r3.u32)) { ctx.r3.u64 = X_ERROR_NO_SUCH_USER; return; }
    Store64(info, netreal::On() && !(ctx.r4.u32 & 1) ? OnlineXuid() : kLocalXuid); // flag 1 asks for the offline one
    Store32(info + 12, netreal::On() ? 2 : 1); // eXUserSigninState_SignedInLocally
    strncpy((char*)Ptr(info + 24), PlayerName().c_str(), 15);
    ctx.r3.u64 = 0;
}

// XamUserGetXUID(userIndex, typeMask, u64* xuid)
HOST_IMPORT(XamUserGetXUID)
{
    IMPL(XamUserGetXUID);
    if (!ValidUser(ctx.r3.u32)) { ctx.r3.u64 = X_ERROR_NO_SUCH_USER; return; }
    if (ctx.r5.u32) Store64(ctx.r5.u32, netreal::On() && (ctx.r4.u32 & 2) ? OnlineXuid() : kLocalXuid);
    ctx.r3.u64 = 0;
}

// XamUserGetName(userIndex, char* buffer, bufferLength)
HOST_IMPORT(XamUserGetName)
{
    IMPL(XamUserGetName);
    if (!ValidUser(ctx.r3.u32)) { ctx.r3.u64 = X_ERROR_NO_SUCH_USER; return; }
    uint32_t len = ctx.r5.u32;
    if (ctx.r4.u32 && len)
    {
        std::string n = PlayerName();
        n.resize(std::min<size_t>(n.size(), len - 1));
        memcpy(Ptr(ctx.r4.u32), n.c_str(), n.size() + 1);
    }
    ctx.r3.u64 = 0;
}

// XamUserCheckPrivilege(userIndex, privilegeType, BOOL* result): everything local is allowed, nothing online
HOST_IMPORT(XamUserCheckPrivilege)
{
    IMPL(XamUserCheckPrivilege);
    if (!ValidUser(ctx.r3.u32) && ctx.r3.u32 != 0xFF) { ctx.r3.u64 = X_ERROR_NO_SUCH_USER; return; }
    if (ctx.r5.u32) Store32(ctx.r5.u32, 1);
    ctx.r3.u64 = 0;
}

HOST_IMPORT(XamUserGetCachedUserFlags) { IMPL(XamUserGetCachedUserFlags); ctx.r3.u64 = 0; }
HOST_IMPORT(XamUserGetMembershipTierFromXUID) { IMPL(XamUserGetMembershipTierFromXUID); ctx.r3.u64 = netreal::On() ? 6 : 3; /* gold : silver */ }
HOST_IMPORT(XamUserGetOnlineCountryFromXUID) { IMPL(XamUserGetOnlineCountryFromXUID); ctx.r3.u64 = 103; /* United States */ }

// XamUserAreUsersFriends(userIndex, xuids*, count, BOOL* results, overlapped): no friends list offline
HOST_IMPORT(XamUserAreUsersFriends)
{
    IMPL(XamUserAreUsersFriends);
    if (ctx.r6.u32) for (uint32_t i = 0; i < ctx.r5.u32; i++) Store32(ctx.r6.u32 + i * 4, 0);
    ctx.r3.u64 = Finish(ctx.r7.u32, X_ERROR_NOT_LOGGED_ON);
}

// XamUserGetDeviceContext(userIndex, unknown, u32* context): the controller the user is on
HOST_IMPORT(XamUserGetDeviceContext)
{
    IMPL(XamUserGetDeviceContext);
    if (!ValidUser(ctx.r3.u32)) { ctx.r3.u64 = X_ERROR_NO_SUCH_USER; return; }
    if (ctx.r5.u32) Store32(ctx.r5.u32, 0);
    ctx.r3.u64 = 0;
}

// Profile settings. Setting ids encode (type << 28) | (size << 16) | id. Binary settings the title stores in the
// profile (title-specific 1-3) persist to host files; everything else reads back its default.
static fsys::path ProfileDir() { return fsys::path(DataRoot()) / "profile"; }

static std::vector<uint8_t> ReadSetting(uint32_t settingId)
{
    std::vector<uint8_t> data;
    char name[32];
    snprintf(name, sizeof(name), "%08X.bin", settingId);
    std::ifstream in(ProfileDir() / name, std::ios::binary);
    if (in) data.assign(std::istreambuf_iterator<char>(in), {});
    return data;
}

static uint32_t SettingDefault(uint32_t id)
{
    switch (id)
    {
    case 0x10040003: return 3; // XPROFILE_OPTION_CONTROLLER_VIBRATION: on
    case 0x10040015: return 1; // XPROFILE_GAMER_DIFFICULTY: normal
    case 0x10040018: return 0; // XPROFILE_GAMER_CONTROL_SENSITIVITY: medium
    default: return 0;
    }
}

// XUSER_PROFILE_SETTING (40 bytes): u32 source; pad; u64 user (index or xuid); u32 settingId; pad;
// XUSER_DATA { u8 type; pad[7]; union { s32; s64; double; { u32 size; u32 ptr } } }
// XamUserReadProfileSettings(titleId, userIndex, xuidCount, xuids*, settingCount, settingIds*, u32* bufferSize,
//                            buffer*, overlapped [stack])
HOST_IMPORT(XamUserReadProfileSettings)
{
    IMPL(XamUserReadProfileSettings);
    uint32_t userIndex = ctx.r4.u32, xuidCount = ctx.r5.u32, count = ctx.r7.u32, ids = ctx.r8.u32;
    uint32_t xuids = ctx.r6.u32, sizePtr = ctx.r9.u32, buffer = ctx.r10.u32, overlapped = StackArg(ctx, 9);
    uint32_t users = xuidCount ? xuidCount : 1;

    uint32_t needed = 8 + users * count * 40;
    std::vector<std::vector<uint8_t>> blobs(count);
    for (uint32_t i = 0; i < count; i++)
    {
        uint32_t id = Load32(ids + i * 4);
        uint32_t type = id >> 28;
        if (type == 6 || type == 4) { blobs[i] = ReadSetting(id); needed += users * ((uint32_t(blobs[i].size()) + 7) & ~7u); }
    }
    if (!buffer || Load32(sizePtr) < needed)
    {
        Store32(sizePtr, needed);
        ctx.r3.u64 = Finish(overlapped, X_ERROR_INSUFFICIENT_BUFFER);
        return;
    }
    memset(Ptr(buffer), 0, needed);
    Store32(buffer, users * count);
    Store32(buffer + 4, buffer + 8);
    uint32_t extra = buffer + 8 + users * count * 40;
    for (uint32_t u = 0; u < users; u++)
        for (uint32_t i = 0; i < count; i++)
        {
            uint32_t s = buffer + 8 + (u * count + i) * 40;
            uint32_t id = Load32(ids + i * 4);
            uint32_t type = id >> 28;
            Store32(s + 0, 1); // XSOURCE_DEFAULT
            if (xuidCount) Store64(s + 8, Load64(xuids + u * 8));
            else Store32(s + 8, userIndex);
            Store32(s + 16, id);
            *Ptr(s + 24) = uint8_t(type);
            if (type == 6 || type == 4)
            {
                auto& b = blobs[i];
                if (b.empty()) Store32(s + 0, 0); // XSOURCE_NO_VALUE: the title writes its own defaults
                Store32(s + 32, uint32_t(b.size()));
                Store32(s + 36, b.empty() ? 0 : extra);
                if (!b.empty()) { memcpy(Ptr(extra), b.data(), b.size()); extra += (uint32_t(b.size()) + 7) & ~7u; }
            }
            else
            {
                auto saved = ReadSetting(id); // written by XamUserWriteProfileSettings: the 8 value bytes as stored
                if (saved.size() == 8) memcpy(Ptr(s + 32), saved.data(), 8);
                else if (type == 2 || type == 3 || type == 7) Store64(s + 32, SettingDefault(id));
                else Store32(s + 32, SettingDefault(id));
            }
        }
    ctx.r3.u64 = Finish(overlapped, 0);
}

// XamUserWriteProfileSettings(titleId, userIndex, settingCount, XUSER_PROFILE_SETTING* settings, overlapped):
// each setting is kept as ncaa14_data/profile/<settingId>.bin (binary and string settings: their bytes; numbers:
// the 8 value bytes) and read back by XamUserReadProfileSettings
HOST_IMPORT(XamUserWriteProfileSettings)
{
    IMPL(XamUserWriteProfileSettings);
    uint32_t count = ctx.r5.u32, settings = ctx.r6.u32;
    std::error_code ec;
    fsys::create_directories(ProfileDir(), ec);
    for (uint32_t i = 0; i < count; i++)
    {
        uint32_t s = settings + i * 40;
        uint32_t id = Load32(s + 16);
        uint8_t type = *Ptr(s + 24);
        char name[32];
        snprintf(name, sizeof(name), "%08X.bin", id);
        std::ofstream out(ProfileDir() / name, std::ios::binary);
        if (type == 6 || type == 4)
        {
            uint32_t size = Load32(s + 32), ptr = Load32(s + 36);
            if (ptr && size) out.write((const char*)Ptr(ptr), size);
        }
        else out.write((const char*)Ptr(s + 32), 8);
        fprintf(stderr, "        profile setting %08X saved (type %u)\n", id, type);
    }
    ctx.r3.u64 = Finish(ctx.r7.u32, 0);
}

// ---------------------------------------------------------------- enumerators

struct Enumerator
{
    uint32_t itemSize = 0;
    std::vector<std::vector<uint8_t>> items;
    size_t next = 0;
    uint32_t privateData = 0; // XamCreateEnumeratorHandle's extra block
    bool titleServer = false; // the online test's server list
};

static std::mutex g_enumLock;
static std::map<uint32_t, std::shared_ptr<Enumerator>> g_enums;

static uint32_t AddEnumerator(std::shared_ptr<Enumerator> e)
{
    uint32_t h = NewHandle();
    std::lock_guard lock(g_enumLock);
    g_enums[h] = std::move(e);
    return h;
}

static std::shared_ptr<Enumerator> FindEnumerator(uint32_t h)
{
    std::lock_guard lock(g_enumLock);
    auto it = g_enums.find(h);
    return it == g_enums.end() ? nullptr : it->second;
}

// XamEnumerate(handle, flags, buffer, bufferSize, u32* itemsReturned, overlapped)
HOST_IMPORT(XamEnumerate)
{
    IMPL(XamEnumerate);
    uint32_t buffer = ctx.r5.u32, size = ctx.r6.u32, returned = ctx.r7.u32, overlapped = ctx.r8.u32;
    auto e = FindEnumerator(ctx.r3.u32);
    if (returned) Store32(returned, 0);
    if (!e) { ctx.r3.u64 = Finish(overlapped, X_ERROR_INVALID_HANDLE); return; }
    if (e->titleServer && e->privateData)
    {
        // the name the game asked for, at +24 of its private block
        std::string name = ReadCString(e->privateData + 24);
        fprintf(stderr, "[live] title servers wanted: \"%s\"\n", name.c_str());
        strncpy((char*)e->items[0].data() + 8, name.c_str(), 199);
    }
    uint32_t n = 0;
    while (e->next < e->items.size() && e->itemSize && (n + 1) * e->itemSize <= size)
    {
        memcpy(Ptr(buffer + n * e->itemSize), e->items[e->next].data(), e->itemSize);
        e->next++;
        n++;
    }
    if (returned) Store32(returned, n);
    if (overlapped)
    {
        CompleteOverlapped(overlapped, n ? 0 : X_ERROR_NO_MORE_FILES, n ? 0 : X_ERROR_NO_MORE_FILES, n);
        ctx.r3.u64 = X_ERROR_IO_PENDING;
    }
    else ctx.r3.u64 = n ? 0 : X_ERROR_NO_MORE_FILES;
}

// XamCreateEnumeratorHandle(userIndex, appId, openMessage, closeMessage, extraSize, itemCount, flags, u32* handle)
// Enumerators backed by a system app (Live lists etc.): always empty offline.
HOST_IMPORT(XamCreateEnumeratorHandle)
{
    IMPL(XamCreateEnumeratorHandle);
    if (netreal::On()) fprintf(stderr, "[live] enumerator app %X open %08X close %08X extra %u items %u\n", ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, ctx.r8.u32);
    auto e = std::make_shared<Enumerator>();
    e->itemSize = 1;
    if (ctx.r7.u32) e->privateData = HeapAlloc(ctx.r7.u32);
    if (netreal::On() && ctx.r5.u32 == 0x00058039)
    {
        // Live's list of the title's servers: XTITLE_SERVER_INFO { IN_ADDR; u32 flags; char info[200] }. One: this PC.
        e->itemSize = 208;
        e->items.emplace_back(208);
        const uint8_t ip[4] = { 127, 0, 0, 1 };
        memcpy(e->items[0].data(), ip, 4);
        e->titleServer = true;
    }
    if (ctx.r10.u32) Store32(ctx.r10.u32, AddEnumerator(e));
    ctx.r3.u64 = 0;
}

// XamGetPrivateEnumStructureFromHandle(handle, u32* out)
HOST_IMPORT(XamGetPrivateEnumStructureFromHandle)
{
    IMPL(XamGetPrivateEnumStructureFromHandle);
    auto e = FindEnumerator(ctx.r3.u32);
    if (!e) { ctx.r3.u64 = X_ERROR_INVALID_HANDLE; return; }
    if (ctx.r4.u32) Store32(ctx.r4.u32, e->privateData);
    ctx.r3.u64 = 0;
}

// XamUserCreateAchievementEnumerator(titleId, userIndex, xuid, flags, startingIndex, count, u32* bufferSize, u32* handle)
// Achievements aren't tracked; the list is empty.
HOST_IMPORT(XamUserCreateAchievementEnumerator)
{
    IMPL(XamUserCreateAchievementEnumerator);
    auto e = std::make_shared<Enumerator>();
    e->itemSize = 0x1C; // XACHIEVEMENT_DETAILS
    if (ctx.r9.u32) Store32(ctx.r9.u32, e->itemSize * std::max<uint32_t>(ctx.r8.u32, 1));
    if (ctx.r10.u32) Store32(ctx.r10.u32, AddEnumerator(e));
    ctx.r3.u64 = 0;
}

// ---------------------------------------------------------------- storage devices and save content

// XCONTENT_DATA (0x134): u32 deviceId; u32 contentType; wchar displayName[128]; char fileName[42]
static constexpr uint32_t kContentDataSize = 0x134;
// XDEVICE_DATA (0x50): u32 deviceId; u32 deviceType; u64 totalBytes; u64 freeBytes; wchar name[28]
static constexpr uint32_t kDeviceDataSize = 0x50;

static fsys::path ContentDir(uint32_t contentType)
{
    char t[16];
    snprintf(t, sizeof(t), "%08X", contentType);
    return fsys::path(DataRoot()) / "content" / t;
}

// The team numbers in a saved roster (56 bytes, then an EA database: TEAM.TGID); empty if it is not one we can read. cut: the end is missing
// (saved with the 2026 season up to 2026.12.27.4, see sub_8287CE60 in hooks.cpp)
static std::vector<uint32_t> RosterTeams(const fsys::path& dir, bool& cut)
{
    std::vector<uint32_t> ids;
    std::error_code ec;
    for (auto& entry : fsys::directory_iterator(dir, ec))
    {
        std::ifstream f(entry.path(), std::ios::binary);
        std::string b((std::istreambuf_iterator<char>(f)), {});
        auto u32 = [&](size_t at) { return at + 4 <= b.size() ? uint32_t(uint8_t(b[at])) << 24 | uint8_t(b[at + 1]) << 16 | uint8_t(b[at + 2]) << 8 | uint8_t(b[at + 3]) : 0u; };
        const size_t db = b.find(std::string("DB\0\x08", 4));
        if (db == std::string::npos || db > 1024) continue;
        if (u32(db + 8) > b.size() - db) { cut = true; return {}; }
        const size_t tables = u32(db + 16);
        for (size_t i = 0; i < tables && i < 256; i++)
        {
            if (u32(db + 24 + 8 * i) != 0x4D414554) continue;       // names are stored back to front
            const size_t t = db + 24 + 8 * tables + u32(db + 28 + 8 * i), length = u32(t + 8), rows = u32(t + 20) & 0xFFFF, fields = u32(t + 28) >> 24;
            for (size_t k = 0; k < fields; k++)
            {
                const size_t d = t + 40 + 16 * k, bit = u32(d + 4), bits = u32(d + 12);
                if (u32(d + 8) != 0x44494754 || bits > 32) continue;
                for (size_t r = 0; r < rows; r++)
                {
                    uint32_t v = 0;
                    for (size_t j = bit; j < bit + bits; j++)
                    {
                        const size_t at = t + 40 + 16 * fields + r * length + j / 8;
                        if (at >= b.size()) return {};
                        v = v << 1 | (uint8_t(b[at]) >> (7 - j % 8) & 1);
                    }
                    ids.push_back(v);
                }
            }
        }
    }
    return ids;
}

// A saved roster holds all teams and conferences, and the game loads the last one again at every start. One from before a mod with more
// schools was added would take them all away again, and the original game has no uniforms for a mod's schools: such a file is as good as
// not there, until the game it belongs to is played.
static bool OtherGames(const fsys::path& dir)
{
    if (dir.filename().string().rfind("ROSTER-", 0) != 0) return false;
    static std::mutex lock;
    static std::map<std::string, std::pair<fsys::file_time_type, bool>> known;
    std::error_code ec;
    fsys::file_time_type when{};
    for (auto& entry : fsys::directory_iterator(dir, ec)) when = std::max(when, entry.last_write_time(ec));
    std::lock_guard<std::mutex> l(lock);
    if (auto it = known.find(dir.string()); it != known.end() && it->second.first == when) return it->second.second;
    bool other = false;
    std::vector<uint32_t> ids = RosterTeams(dir, other);
    std::sort(ids.begin(), ids.end());
    if (!ids.empty() && fcs::Loaded())
        for (uint32_t s : fcs::Schools()) other |= !std::binary_search(ids.begin(), ids.end(), s);
    else
        for (uint32_t i : ids) other |= i >= 256 && i < 610;        // (the disc's own go to 235, and from 610 on)
    if (other) fprintf(stderr, "[save] %s: %zu teams, from another version of the game; not used\n", dir.filename().string().c_str(), ids.size());
    known[dir.string()] = { when, other };
    return other;
}

// Says once for each file (<name>.skipped remembers it) why the player's roster is not there: the game itself just goes on with the built-in one
static void SayOtherGames(const fsys::path& dir)
{
    std::error_code ec;
    const std::string told = dir.string() + ".skipped";
    if (fsys::exists(told, ec)) return;
    std::ofstream(told, std::ios::binary) << "The game has told the player about this roster (see OtherGames in xam.cpp).";
    std::thread([] {
        render::SetNotice("Your saved roster was not loaded. It is from another version.");
        std::this_thread::sleep_for(std::chrono::seconds(12));
        render::SetNotice("");
    }).detach();
}

// A new file with the name of such a roster: the old one stays, with a number behind its name
static void KeepOtherGames(const fsys::path& dir)
{
    std::error_code ec;
    for (int n = 2; n < 100; n++)
    {
        const std::string name = dir.filename().string().substr(0, 38) + " " + std::to_string(n);
        const fsys::path to = dir.parent_path() / name;
        if (fsys::exists(to, ec)) continue;
        fsys::rename(dir, to, ec);
        if (ec) return;
        fsys::rename(to / dir.filename(), to / name, ec);
        fsys::rename(dir.string() + ".thumbnail", to.string() + ".thumbnail", ec);
        fsys::rename(dir.string() + ".skipped", to.string() + ".skipped", ec);
        fsys::remove(dir.string() + ".displayname", ec);
        std::ofstream(to.string() + ".displayname", std::ios::binary) << name;
        return;
    }
}

// Every package of a type: the ones in content\<type>, and for add-ons (type 2) also the loaded mods' dlc folders
static std::vector<fsys::path> ContentPackages(uint32_t type)
{
    std::vector<fsys::path> all;
    std::error_code ec;
    for (auto& entry : fsys::directory_iterator(ContentDir(type), ec))
        if (entry.is_directory())
        {
            if (type == 1 && OtherGames(entry.path())) SayOtherGames(entry.path());
            else all.push_back(entry.path());
        }
    if (type == 2)
        for (auto& p : ModContentFolders()) all.push_back(p);
    return all;
}

// the mod folder that provides an add-on package, or empty
static fsys::path ModPackage(uint32_t type, const std::string& file)
{
    if (type == 2)
        for (auto& p : ModContentFolders())
            if (fsys::path(p).filename().string() == file) return p;
    return {};
}

static std::string ContentFileName(uint32_t data)
{
    char name[43] = {};
    memcpy(name, Ptr(data + 0x108), 42);
    return name;
}

static void FillDeviceData(uint32_t d)
{
    memset(Ptr(d), 0, kDeviceDataSize);
    Store32(d + 0, kHddDeviceId);
    Store32(d + 4, 1); // XCONTENTDEVICETYPE_HDD
    Store64(d + 8, 20ull << 30);
    Store64(d + 16, 16ull << 30);
    WriteWString(d + 24, u"Hard Drive", 27);
}

// XamContentGetDeviceState(deviceId, overlapped)
HOST_IMPORT(XamContentGetDeviceState)
{
    IMPL(XamContentGetDeviceState);
    uint32_t id = ctx.r3.u32;
    ctx.r3.u64 = Finish(ctx.r4.u32, (id == kHddDeviceId || id == 0) ? 0 : X_ERROR_DEVICE_NOT_CONNECTED);
}

// XamContentGetDeviceData(deviceId, XDEVICE_DATA*)
HOST_IMPORT(XamContentGetDeviceData)
{
    IMPL(XamContentGetDeviceData);
    if (ctx.r3.u32 != kHddDeviceId) { ctx.r3.u64 = X_ERROR_DEVICE_NOT_CONNECTED; return; }
    FillDeviceData(ctx.r4.u32);
    ctx.r3.u64 = 0;
}

// XamContentCreateDeviceEnumerator(contentType, contentFlags, maxCount, u32* bufferSize, u32* handle)
HOST_IMPORT(XamContentCreateDeviceEnumerator)
{
    IMPL(XamContentCreateDeviceEnumerator);
    auto e = std::make_shared<Enumerator>();
    e->itemSize = kDeviceDataSize;
    uint32_t tmp = HeapAlloc(kDeviceDataSize);
    FillDeviceData(tmp);
    e->items.emplace_back(Ptr(tmp), Ptr(tmp) + kDeviceDataSize);
    if (ctx.r6.u32) Store32(ctx.r6.u32, kDeviceDataSize * std::max<uint32_t>(ctx.r5.u32, 1));
    if (ctx.r7.u32) Store32(ctx.r7.u32, AddEnumerator(e));
    ctx.r3.u64 = 0;
}

// XamContentCreateEnumerator(userIndex, deviceId, contentType, contentFlags, itemsPerEnumerate, u32* bufferSize, u32* handle)
HOST_IMPORT(XamContentCreateEnumerator)
{
    IMPL(XamContentCreateEnumerator);
    uint32_t device = ctx.r4.u32, type = ctx.r5.u32, per = ctx.r7.u32;
    auto e = std::make_shared<Enumerator>();
    e->itemSize = kContentDataSize;
    std::error_code ec;
    if (device == 0 || device == kHddDeviceId)
        for (auto& path : ContentPackages(type))
        {
            uint32_t tmp = HeapAlloc(kContentDataSize);
            memset(Ptr(tmp), 0, kContentDataSize);
            Store32(tmp, kHddDeviceId);
            Store32(tmp + 4, type);
            std::string file = path.filename().string();
            std::u16string display = Widen(file);
            std::ifstream dn(path.string() + ".displayname", std::ios::binary);
            if (dn) { std::string u8((std::istreambuf_iterator<char>(dn)), {}); display = Widen(u8); }
            WriteWString(tmp + 8, display, 128);
            strncpy((char*)Ptr(tmp + 0x108), file.c_str(), 42);
            e->items.emplace_back(Ptr(tmp), Ptr(tmp) + kContentDataSize);
        }
    fprintf(stderr, "        content type %08X: %zu item(s)\n", type, e->items.size());
    if (ctx.r8.u32) Store32(ctx.r8.u32, kContentDataSize * std::max<uint32_t>(per, 1));
    if (ctx.r9.u32) Store32(ctx.r9.u32, AddEnumerator(e));
    ctx.r3.u64 = 0;
}

// XamContentAggregateCreateEnumerator(u64 xuid, deviceId, contentType, titleId, u32* handle): the game's own saves
// on the hard drive, as XCONTENT_AGGREGATE_DATA (XCONTENT_DATA, then u32 titleId at 0x134). The game looks this
// up by ordinal (0x279); without it the save scan fails and nothing is ever saved.
static uint32_t ExecutionInfo();
static constexpr uint32_t kAggregateDataSize = 0x138;
HOST_IMPORT(XamContentAggregateCreateEnumerator)
{
    IMPL(XamContentAggregateCreateEnumerator);
    uint32_t device = ctx.r4.u32, type = ctx.r5.u32, title = ctx.r6.u32, handlePtr = ctx.r7.u32;
    if (!handlePtr || (device != 0 && device != kHddDeviceId)) { ctx.r3.u64 = 0x57 /* ERROR_INVALID_PARAMETER */; return; }
    if (!title) { uint32_t i = ExecutionInfo(); title = i ? Load32(i + 12) : 0; }
    auto e = std::make_shared<Enumerator>();
    e->itemSize = kAggregateDataSize;
    std::error_code ec;
    for (auto& path : ContentPackages(type))
    {
        uint32_t tmp = HeapAlloc(kAggregateDataSize);
        memset(Ptr(tmp), 0, kAggregateDataSize);
        Store32(tmp, kHddDeviceId);
        Store32(tmp + 4, type);
        std::string file = path.filename().string();
        std::u16string display = Widen(file);
        std::ifstream dn(path.string() + ".displayname", std::ios::binary);
        if (dn) { std::string u8((std::istreambuf_iterator<char>(dn)), {}); display = Widen(u8); }
        WriteWString(tmp + 8, display, 128);
        strncpy((char*)Ptr(tmp + 0x108), file.c_str(), 42);
        Store32(tmp + 0x134, title);
        e->items.emplace_back(Ptr(tmp), Ptr(tmp) + kAggregateDataSize);
    }
    fprintf(stderr, "        aggregate content type %08X: %zu item(s)\n", type, e->items.size());
    Store32(handlePtr, AddEnumerator(e));
    ctx.r3.u64 = 0;
}

// Mounts a content package as "<rootName>:" on a host folder.
// flags: 1 create new, 2 create always, 3 open existing, 4 open always, 5 truncate existing.
// disposition: 1 created, 2 opened.
static uint32_t CreateContent(const std::string& root, uint32_t data, uint32_t flags, uint32_t dispositionPtr,
                              uint32_t licensePtr)
{
    uint32_t type = Load32(data + 4);
    std::string file = ContentFileName(data);
    fsys::path dir = ContentDir(type) / file;
    std::error_code ec;
    bool exists = fsys::is_directory(dir, ec);
    uint32_t mode = flags & 0xF;
    if (type == 1 && exists && OtherGames(dir))
    {
        if (mode != 3 && mode != 5) KeepOtherGames(dir);
        exists = false;
    }
    if (fsys::path mod = ModPackage(type, file); !exists && !mod.empty())
    {
        // a mod's add-on package can be opened, never created over
        fprintf(stderr, "        add-on \"%s\" as %s: mode %u\n", file.c_str(), root.c_str(), mode);
        if (mode != 3 && mode != 4) return mode == 1 ? X_ERROR_ALREADY_EXISTS : 5 /* ERROR_ACCESS_DENIED */;
        MountHostFolder(root, mod.string());
        if (dispositionPtr) Store32(dispositionPtr, 2);
        if (licensePtr) Store32(licensePtr, 0xFFFFFFFF);
        return 0;
    }
    fprintf(stderr, "        content \"%s\" (type %08X) as %s: mode %u, %s\n", file.c_str(), type, root.c_str(), mode,
            exists ? "exists" : "new");
    if (mode == 1 && exists) return X_ERROR_ALREADY_EXISTS;
    if ((mode == 3 || mode == 5) && !exists) return X_ERROR_PATH_NOT_FOUND;
    if (exists && (mode == 2 || mode == 5)) fsys::remove_all(dir, ec);
    fsys::create_directories(dir, ec);
    if (mode != 3)
    {
        std::ofstream dn(dir.string() + ".displayname", std::ios::binary);
        dn << Narrow(ReadWString(data + 8, 128));
    }
    MountHostFolder(root, dir.string());
    if (dispositionPtr) Store32(dispositionPtr, exists && mode != 2 && mode != 5 ? 2 : 1);
    if (licensePtr) Store32(licensePtr, 0xFFFFFFFF);
    return 0;
}

// XamContentCreateEx(userIndex, rootName, XCONTENT_DATA*, flags, u32* disposition, u32* license, cacheSize,
//                    u64 contentSize, overlapped [stack])
HOST_IMPORT(XamContentCreateEx)
{
    IMPL(XamContentCreateEx);
    uint32_t r = CreateContent(ReadCString(ctx.r4.u32), ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, ctx.r8.u32);
    ctx.r3.u64 = Finish(StackArg(ctx, 9), r);
}

// XamContentCreateInternal(rootName, XCONTENT_DATA*, flags, u32* disposition, u32* license, cacheSize, u64 contentSize,
//                          overlapped)
HOST_IMPORT(XamContentCreateInternal)
{
    IMPL(XamContentCreateInternal);
    uint32_t r = CreateContent(ReadCString(ctx.r3.u32), ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32);
    ctx.r3.u64 = Finish(ctx.r10.u32, r);
}

// XamContentOpenFile(userIndex, rootName, path, flags, u32* disposition, u32* license, overlapped): packages opened
// by file path aren't used for saves; report not found.
HOST_IMPORT(XamContentOpenFile) { IMPL(XamContentOpenFile); ctx.r3.u64 = Finish(ctx.r9.u32, X_ERROR_FILE_NOT_FOUND); }

// XamContentClose(rootName, overlapped) / XamContentFlush(rootName, overlapped)
HOST_IMPORT(XamContentClose)
{
    IMPL(XamContentClose);
    UnmountHostFolder(ReadCString(ctx.r3.u32));
    ctx.r3.u64 = Finish(ctx.r4.u32, 0);
}

HOST_IMPORT(XamContentFlush) { IMPL(XamContentFlush); ctx.r3.u64 = Finish(ctx.r4.u32, 0); }

static uint32_t DeleteContent(uint32_t data)
{
    fsys::path dir = ContentDir(Load32(data + 4)) / ContentFileName(data);
    std::error_code ec;
    if (!fsys::exists(dir, ec)) return X_ERROR_FILE_NOT_FOUND;
    fsys::remove_all(dir, ec);
    fsys::remove(dir.string() + ".displayname", ec);
    fsys::remove(dir.string() + ".thumbnail", ec);
    fsys::remove(dir.string() + ".skipped", ec);
    return 0;
}

// XamContentDelete(userIndex, XCONTENT_DATA*, overlapped) / XamContentDeleteInternal(XCONTENT_DATA*, overlapped)
HOST_IMPORT(XamContentDelete) { IMPL(XamContentDelete); ctx.r3.u64 = Finish(ctx.r5.u32, DeleteContent(ctx.r4.u32)); }
HOST_IMPORT(XamContentDeleteInternal) { IMPL(XamContentDeleteInternal); ctx.r3.u64 = Finish(ctx.r4.u32, DeleteContent(ctx.r3.u32)); }

// XamContentGetCreator(userIndex, XCONTENT_DATA*, BOOL* isCreator, u64* creatorXuid, overlapped)
HOST_IMPORT(XamContentGetCreator)
{
    IMPL(XamContentGetCreator);
    if (ctx.r5.u32) Store32(ctx.r5.u32, 1);
    if (ctx.r6.u32) Store64(ctx.r6.u32, kLocalXuid);
    ctx.r3.u64 = Finish(ctx.r7.u32, 0);
}

// XamContentSetThumbnail(userIndex, XCONTENT_DATA*, buffer, size, overlapped): kept next to the save folder.
// (This used to take the size as the overlapped pointer, which made every save report failure.)
HOST_IMPORT(XamContentSetThumbnail)
{
    IMPL(XamContentSetThumbnail);
    uint32_t data = ctx.r4.u32, buffer = ctx.r5.u32, size = ctx.r6.u32;
    fsys::path dir = ContentDir(Load32(data + 4)) / ContentFileName(data);
    std::error_code ec;
    uint32_t r = 0;
    if (!fsys::is_directory(dir, ec)) r = X_ERROR_FILE_NOT_FOUND;
    else if (buffer && size)
    {
        std::ofstream t(dir.string() + ".thumbnail", std::ios::binary);
        t.write((const char*)Ptr(buffer), size);
    }
    ctx.r3.u64 = Finish(ctx.r7.u32, r);
}

// XamContentGetThumbnail(userIndex, XCONTENT_DATA*, buffer, u32* bufferSize, overlapped)
HOST_IMPORT(XamContentGetThumbnail)
{
    IMPL(XamContentGetThumbnail);
    uint32_t data = ctx.r4.u32, buffer = ctx.r5.u32, sizePtr = ctx.r6.u32;
    fsys::path dir = ContentDir(Load32(data + 4)) / ContentFileName(data);
    std::ifstream t(dir.string() + ".thumbnail", std::ios::binary);
    uint32_t r = 0;
    if (!t) r = X_ERROR_FILE_NOT_FOUND;
    else
    {
        std::vector<char> b((std::istreambuf_iterator<char>(t)), {});
        uint32_t have = sizePtr ? Load32(sizePtr) : 0;
        if (buffer && have >= b.size()) memcpy(Ptr(buffer), b.data(), b.size());
        else if (buffer) r = 0x7A; // ERROR_INSUFFICIENT_BUFFER
        if (sizePtr) Store32(sizePtr, uint32_t(b.size()));
    }
    ctx.r3.u64 = Finish(ctx.r7.u32, r);
}

// XamContentGetDeviceName(deviceId, wchar* name, nameCount)
HOST_IMPORT(XamContentGetDeviceName)
{
    IMPL(XamContentGetDeviceName);
    if (ctx.r3.u32 != kHddDeviceId) { ctx.r3.u64 = X_ERROR_DEVICE_NOT_CONNECTED; return; }
    if (ctx.r4.u32 && ctx.r5.u32) WriteWString(ctx.r4.u32, u"Hard Drive", ctx.r5.u32 - 1);
    ctx.r3.u64 = 0;
}

// ---------------------------------------------------------------- overlapped results, tasks

// XamGetOverlappedResult(overlapped, u32* length, wait)
HOST_IMPORT(XamGetOverlappedResult)
{
    IMPL(XamGetOverlappedResult);
    uint32_t ov = ctx.r3.u32;
    uint32_t result = Load32(ov);
    if (result == X_ERROR_IO_PENDING)
    {
        if (!ctx.r5.u32) { ctx.r3.u64 = X_ERROR_IO_INCOMPLETE; return; }
        if (uint32_t ev = Load32(ov + 12)) WaitHandles(&ev, 1, false, -1);
        result = Load32(ov);
    }
    if (ctx.r4.u32) Store32(ctx.r4.u32, Load32(ov + 4));
    ctx.r3.u64 = result;
}

// XamTaskSchedule(callback, message, optional*, u32* handle): runs callback(message) on its own thread
HOST_IMPORT(XamTaskSchedule)
{
    IMPL(XamTaskSchedule);
    uint32_t h = CreateGuestThread(ctx.r3.u32, ctx.r4.u32, 0);
    if (ctx.r6.u32) Store32(ctx.r6.u32, h);
    ctx.r3.u64 = 0;
}

HOST_IMPORT(XamTaskCloseHandle) { IMPL(XamTaskCloseHandle); CloseKernelHandle(ctx.r3.u32); ctx.r3.u64 = 0; }


// ---------------------------------------------------------------- scripted presses (remote control / testing)
// Writing e.g. "A A DOWN DOWN START" or "hold:UP:1500 A" into ncaa14_data\pad.txt queues those presses on
// controller 1 (each tap 150 ms, 200 ms apart; "hold:A:50:30" is 50 ms and 30 ms apart); the file is deleted once read. Sticks and triggers: LSUP/LSDOWN/LSLEFT/
// LSRIGHT, RSUP/RSDOWN/RSLEFT/RSRIGHT (full deflection), LT, RT; e.g. "hold:RSDOWN:400 RSUP" swings the kick stick.
static std::mutex g_scriptLock;
static std::vector<std::pair<uint32_t, int>> g_scriptQueue; // button mask (0 = pause), duration ms
static uint32_t ScriptedButtons()
{
    using namespace std::chrono;
    static auto lastCheck = steady_clock::now();
    static auto stepEnd = steady_clock::now();
    static uint32_t current = 0;
    static bool gap = false;
    auto now = steady_clock::now();
    std::lock_guard lock(g_scriptLock);
    if (now - lastCheck > milliseconds(150))
    {
        lastCheck = now;
        std::filesystem::path req = std::filesystem::path(host::DataRoot()) / "pad.txt";
        std::error_code ec;
        if (std::filesystem::exists(req, ec))
        {
            std::string s;
            if (FILE* f = fopen(req.string().c_str(), "rb")) { char b[4096] = {}; fread(b, 1, sizeof(b) - 1, f); fclose(f); s = b; }
            std::filesystem::remove(req, ec);
            static const std::pair<const char*, uint32_t> names[] = { { "A", 0x1000 }, { "B", 0x2000 }, { "X", 0x4000 }, { "Y", 0x8000 },
                { "START", 0x10 }, { "BACK", 0x20 }, { "UP", 0x1 }, { "DOWN", 0x2 }, { "LEFT", 0x4 }, { "RIGHT", 0x8 }, { "LB", 0x100 }, { "RB", 0x200 },
                { "LS", 0x40 }, { "RS", 0x80 },
                { "RSUP", 0x10000 }, { "RSDOWN", 0x20000 }, { "RSLEFT", 0x40000 }, { "RSRIGHT", 0x80000 },
                { "LSUP", 0x100000 }, { "LSDOWN", 0x200000 }, { "LSLEFT", 0x400000 }, { "LSRIGHT", 0x800000 },
                { "LT", 0x1000000 }, { "RT", 0x2000000 } };
            size_t p = 0;
            while (p < s.size())
            {
                while (p < s.size() && strchr(" ,\r\n\t", s[p])) p++;
                size_t e = p; while (e < s.size() && !strchr(" ,\r\n\t", s[e])) e++;
                if (e == p) break;
                std::string tok = s.substr(p, e - p); p = e;
                for (auto& c : tok) c = char(toupper((unsigned char)c));
                int hold = 150, gap = 200;
                if (tok.rfind("HOLD:", 0) == 0) { size_t c2 = tok.find(':', 5); hold = c2 != std::string::npos ? atoi(tok.c_str() + c2 + 1) : 1000; if (c2 != std::string::npos && tok.find(':', c2 + 1) != std::string::npos) gap = atoi(tok.c_str() + tok.find(':', c2 + 1) + 1); tok = tok.substr(5, c2 - 5); }
                if (tok.rfind("WAIT:", 0) == 0) { g_scriptQueue.emplace_back(0, atoi(tok.c_str() + 5)); continue; }
                for (auto& [n, b] : names) if (tok == n) { g_scriptQueue.emplace_back(b, hold); g_scriptQueue.emplace_back(0, gap); }
            }
            fprintf(stderr, "[pad] queued %zu steps\n", g_scriptQueue.size());
        }
    }
    if (now >= stepEnd)
    {
        if (g_scriptQueue.empty()) current = 0;
        else { current = g_scriptQueue.front().first; stepEnd = now + milliseconds(g_scriptQueue.front().second); g_scriptQueue.erase(g_scriptQueue.begin()); }
    }
    return current;
}
static bool ScriptActive() { std::lock_guard lock(g_scriptLock); return !g_scriptQueue.empty(); }
// the stick/trigger bits of a scripted step (above the 16 button bits) as pad axes
template <typename P> static void ApplyScriptAxes(P& pad, uint32_t sb)
{
    if (sb & 0x10000) pad.ry = 32767;  if (sb & 0x20000) pad.ry = -32768;
    if (sb & 0x40000) pad.rx = -32768; if (sb & 0x80000) pad.rx = 32767;
    if (sb & 0x100000) pad.ly = 32767; if (sb & 0x200000) pad.ly = -32768;
    if (sb & 0x400000) pad.lx = -32768; if (sb & 0x800000) pad.lx = 32767;
    if (sb & 0x1000000) pad.lt = 255;  if (sb & 0x2000000) pad.rt = 255;
}

// NCAA_SCRIPTPAD=1: the presses of pad.txt go through the player's own controls, as a real controller's do
static bool ScriptMapped() { static const bool on = getenv("NCAA_SCRIPTPAD") != nullptr; return on; }

// ---------------------------------------------------------------- controllers (XInput on Windows, and the DualSense: dualsense.h)

using HostPad = controls::Pad;
#ifdef _WIN32
typedef DWORD(WINAPI* XInputGetStateFn)(DWORD, void*);
typedef DWORD(WINAPI* XInputSetStateFn)(DWORD, void*);
static XInputGetStateFn g_xiGet;
static XInputSetStateFn g_xiSet;

static void LoadXInput()
{
    static bool tried = false;
    if (tried) return;
    tried = true;
    for (const char* dll : { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" })
        if (HMODULE m = LoadLibraryA(dll))
        {
            g_xiGet = (XInputGetStateFn)GetProcAddress(m, "XInputGetState");
            g_xiSet = (XInputSetStateFn)GetProcAddress(m, "XInputSetState");
            if (g_xiGet) return;
        }
}

// For tests while somebody plays: their controller is not for this copy (NCAA_PADS=1: it is after all)
static bool NoPads() { return getenv("NCAA_QUIET") && !getenv("NCAA_PADS"); }
struct XiState { DWORD packet; HostPad pad; };
// Which DualSense is controller `index`, where no Xbox controller is; -1: none. Each keeps its place until it goes or an Xbox controller comes
// there. Within its first seconds it still moves to a lower one that is asked for later, so the order of the game's questions does not matter.
static std::atomic<bool> g_xbox[4];
static int DualSenseAt(uint32_t index)
{
    using namespace std::chrono;
    static std::mutex lock;
    static struct { int at = -1; steady_clock::time_point since; } place[dualsense::kMost];
    std::lock_guard guard(lock);
    dualsense::Start();
    const auto now = steady_clock::now();
    bool there[dualsense::kMost], bluetooth[dualsense::kMost] = {};
    int found = -1;
    for (int i = 0; i < dualsense::kMost; i++)
    {
        HostPad pad; uint32_t packet;
        there[i] = dualsense::Read(i, pad, packet, &bluetooth[i]);
        if (!there[i] || (place[i].at >= 0 && g_xbox[place[i].at])) place[i].at = -1;
        if (place[i].at == int(index)) found = i;
    }
    for (int i = 0; i < dualsense::kMost && found < 0; i++)
        if (there[i] && (place[i].at < 0 || (place[i].at > int(index) && now - place[i].since < seconds(5))))
        {
            if (place[i].at < 0) place[i].since = now;
            place[i].at = int(index);
            found = i;
            fprintf(stderr, "[input] DualSense by %s is controller %u\n", bluetooth[i] ? "Bluetooth" : "USB", index + 1);
        }
    return found;
}
// Controller `index` of the computer, whichever kind it is
static bool RealPad(uint32_t index, XiState& st)
{
    const bool xbox = g_xiGet && g_xiGet(index, &st) == 0;
    g_xbox[index] = xbox;
    if (xbox) return true;
    const int d = DualSenseAt(index);
    uint32_t packet = 0;
    if (d < 0 || !dualsense::Read(d, st.pad, packet)) return false;
    st.packet = packet;
    return true;
}

static bool ReadPadState(uint32_t index, uint32_t& packet, HostPad& pad)
{
    LoadXInput();
    if (index > 3) return false;
    XiState st{};
    static const bool quiet = NoPads();
    if (!quiet && RealPad(index, st))
    {
        packet = st.packet;
        pad = controls::Map(index, st.pad, packet);
        // the keyboard also drives controller 1 when a gamepad is connected
        HostPad kb{};
        if (index == 0 && KeyboardPad(kb.buttons, kb.lt, kb.rt, kb.lx, kb.ly, kb.rx, kb.ry) && (kb.buttons || kb.lt || kb.rt || kb.lx || kb.ly || kb.rx || kb.ry))
        {
            pad.buttons |= kb.buttons;
            pad.lt = std::max(pad.lt, kb.lt); pad.rt = std::max(pad.rt, kb.rt);
            if (kb.lx) pad.lx = kb.lx;
            if (kb.ly) pad.ly = kb.ly;
            if (kb.rx) pad.rx = kb.rx;
            if (kb.ry) pad.ry = kb.ry;
            static uint32_t kbPacket = 0x40000000;
            packet = ++kbPacket;
        }
        // pad.txt scripts replace controller 1's state while they run (a resting real pad can report held inputs)
        if (index == 0)
        {
            uint32_t sb = ScriptedButtons();
            static bool scripting = false;
            static uint32_t sp = 0x60000000;
            static uint32_t lastSb = 0xFFFFFFFF;
            if (sb || ScriptActive()) scripting = true;
            else if (scripting && !sb) { scripting = false; lastSb = 0xFFFFFFFF; }
            if (scripting) { pad = {}; pad.buttons = uint16_t(sb); ApplyScriptAxes(pad, sb); if (sb != lastSb) { lastSb = sb; ++sp; } packet = sp; if (ScriptMapped()) pad = controls::Map(index, pad, packet); }
        }
        static bool reported = false;
        if (!reported) { reported = true; fprintf(stderr, "[input] gamepad %u connected (keyboard also works)\n", index); }
        return true;
    }
    // No gamepad: the keyboard stands in for controller 1
    static uint32_t keyboardPacket = 0;
    if (index == 0 && KeyboardPad(pad.buttons, pad.lt, pad.rt, pad.lx, pad.ly, pad.rx, pad.ry))
    {
        const uint32_t sb = ScriptedButtons();
        if (ScriptMapped())
        {
            HostPad script{}; uint32_t n = 0;
            script.buttons = uint16_t(sb); ApplyScriptAxes(script, sb);
            script = controls::Map(index, script, n);
            if (sb) pad = script;
        }
        else { pad.buttons |= uint16_t(sb); ApplyScriptAxes(pad, sb); }
        // like a real controller, the packet number only changes when the state does
        static HostPad last{};
        if (memcmp(&last, &pad, sizeof(pad)) != 0 || !keyboardPacket) { last = pad; ++keyboardPacket; }
        packet = keyboardPacket;
        return true;
    }
    return false;
}
#else
// Headless test builds: NCAA_AUTOPRESS=1 connects a virtual controller 1 that taps START and A every 3 seconds;
// NCAA_AUTOPRESS="A@20,START@38,RIGHT@45" instead presses each button (A B X Y START BACK UP DOWN LEFT RIGHT LB RB)
// for 300 ms at the given number of seconds after start.
static bool ReadPadState(uint32_t index, uint32_t& packet, HostPad& pad)
{
    static const char* env = getenv("NCAA_AUTOPRESS");
    if (!env || index != 0) return false;
    using namespace std::chrono;
    static const auto start = steady_clock::now();
    auto ms = duration_cast<milliseconds>(steady_clock::now() - start).count();
    pad = {};
    static std::vector<std::pair<int64_t, uint16_t>> script = [] {
        std::vector<std::pair<int64_t, uint16_t>> v;
        static const std::pair<const char*, uint16_t> names[] = { { "A", 0x1000 }, { "B", 0x2000 }, { "X", 0x4000 }, { "Y", 0x8000 },
            { "START", 0x10 }, { "BACK", 0x20 }, { "UP", 0x1 }, { "DOWN", 0x2 }, { "LEFT", 0x4 }, { "RIGHT", 0x8 }, { "LB", 0x100 }, { "RB", 0x200 } };
        std::string s = env;
        size_t p = 0;
        while (p < s.size())
        {
            size_t e = s.find(',', p); if (e == std::string::npos) e = s.size();
            std::string item = s.substr(p, e - p);
            size_t at = item.find('@');
            if (at != std::string::npos)
                for (auto& [n, b] : names)
                    if (item.substr(0, at) == n) v.emplace_back(int64_t(atof(item.c_str() + at + 1) * 1000), b);
            p = e + 1;
        }
        return v;
    }();
    uint64_t phase;
    if (!script.empty())
    {
        for (auto& [t, b] : script) if (ms >= t && ms < t + 300) pad.buttons |= b;
        phase = uint64_t(ms / 100);
    }
    else
    {
        phase = ms / 250;
        if (ms > 5000 && phase % 12 == 0) pad.buttons = 0x0010;      // START
        else if (ms > 5000 && phase % 12 == 6) pad.buttons = 0x1000; // A
    }
    packet = uint32_t(phase);
    static uint16_t lastButtons = 0;
    if (pad.buttons != lastButtons) { lastButtons = pad.buttons; if (pad.buttons) fprintf(stderr, "[autopress] %04X at %.1f s\n", pad.buttons, ms / 1000.0); }
    return true;
}
#endif

// while the playoff bracket covers the menus, only B reaches them
static bool Invited(bool back);
static void StartInvites();
// While the menu does not know its row yet (host::MenuBusy) a new press of A is kept back, and given when it does, even if the button is up again
static void HoldA(uint32_t index, uint32_t& packet, HostPad& pad)
{
    using namespace std::chrono;
    struct State { bool down = false, waiting = false, given = false; steady_clock::time_point until{}; uint32_t changes = 0; };
    static State states[4];
    static std::mutex lock;
    std::lock_guard guard(lock);
    State& s = states[index & 3];
    if (host::MenuDead()) { pad.buttons &= ~0x1000; return; }
    const bool down = pad.buttons & 0x1000, busy = host::MenuBusy();
    if (down && !s.down && busy) { s.waiting = true; s.changes++; }
    s.down = down;
    if (s.waiting && !busy) { s.waiting = false; s.given = true; s.until = steady_clock::now() + milliseconds(60); s.changes++; }
    if (s.given && steady_clock::now() >= s.until) { s.given = false; s.changes++; }
    if (s.waiting) pad = {};
    else if (s.given) pad.buttons |= 0x1000;
    packet += s.changes;                                // the game sees that something is new
}

static bool ReadPad(uint32_t index, uint32_t& packet, HostPad& pad)
{
    StartInvites();
    if (!ReadPadState(index, packet, pad)) return false;
    if (netreal::On() && Invited(pad.buttons & 0x20)) pad.buttons &= ~0x20; // BACK answers the invite
    if (portal::Pad(index, pad.buttons, pad.lx, pad.ly)) { const uint16_t b = pad.buttons; pad = {}; pad.buttons = b; }
    else if (bracket::Visible()) { const uint16_t b = pad.buttons & 0x2000; pad = {}; pad.buttons = b; }
    HoldA(index, packet, pad);
    // First person: up on the stick is where the player looks. The view turns while the stick rests in one place, so the packet counts on by itself
    static uint32_t turned[4]; static int16_t lastX[4], lastY[4];
    if (index < 4)
    {
        if (firstperson::Steer(pad.buttons, pad.lx, pad.ly) && (pad.lx != lastX[index] || pad.ly != lastY[index])) { lastX[index] = pad.lx; lastY[index] = pad.ly; turned[index]++; }
        packet += turned[index];
    }
    return true;
}

// The start-up videos can be skipped: Start, A, B, X or Y ends the one that is playing. 826D7800 plays a list of videos and asks
// 82B87430 every frame whether the current one is over; saying so early ends it the way its last picture does. Only for the first
// list, the one at start-up.
static uint32_t g_firstVideos = 0;
static std::chrono::steady_clock::time_point g_videosSeen;
extern "C" PPC_FUNC(__imp__sub_826D7800);
PPC_FUNC(sub_826D7800)
{
    const auto now = std::chrono::steady_clock::now();
    if (!g_firstVideos) g_firstVideos = ctx.r3.u32;
    else if (g_firstVideos != ctx.r3.u32 || now - g_videosSeen > std::chrono::seconds(10)) g_firstVideos = ~0u;
    if (g_firstVideos != ~0u) g_videosSeen = now;
    __imp__sub_826D7800(ctx, base);
}
extern "C" PPC_FUNC(__imp__sub_82B87430);
PPC_FUNC(sub_82B87430)
{
    const bool list = uint32_t(ctx.lr) == 0x826D7848;
    __imp__sub_82B87430(ctx, base);
    if (!list || g_firstVideos == ~0u || ctx.r3.u32) return;
    static uint16_t held = 0xFFFF;
    uint16_t buttons = 0;
    uint32_t packet;
    for (uint32_t i = 0; i < 4; i++) { HostPad pad{}; if (ReadPadState(i, packet, pad)) buttons |= pad.buttons & 0xF010; }
    if (buttons & ~held) { fprintf(stderr, "[intro] skipped\n"); ctx.r3.u64 = 1; }
    held = buttons;
}

// XamInputGetCapabilities(userIndex, flags, XINPUT_CAPABILITIES*)
HOST_IMPORT(XamInputGetCapabilities)
{
    IMPL(XamInputGetCapabilities);
    uint32_t packet; HostPad pad;
    uint32_t index = ctx.r3.u32 == 0xFF ? 0 : ctx.r3.u32;
    if (!ReadPad(index, packet, pad)) { ctx.r3.u64 = X_ERROR_DEVICE_NOT_CONNECTED; return; }
    uint32_t c = ctx.r5.u32;
    memset(Ptr(c), 0, 20);
    *Ptr(c + 0) = 1;      // XINPUT_DEVTYPE_GAMEPAD
    *Ptr(c + 1) = 1;      // XINPUT_DEVSUBTYPE_GAMEPAD
    Store16(c + 4, 0xF3FF); // every button
    *Ptr(c + 6) = 0xFF; *Ptr(c + 7) = 0xFF;
    for (int i = 0; i < 4; i++) Store16(c + 8 + i * 2, 0xFFC0);
    Store16(c + 16, 0xFFFF); Store16(c + 18, 0xFFFF);
    ctx.r3.u64 = 0;
}

// XamInputGetState(userIndex, flags, XINPUT_STATE*): { u32 packet; u16 buttons; u8 lt, rt; s16 lx, ly, rx, ry }
HOST_IMPORT(XamInputGetState)
{
    IMPL(XamInputGetState);
    uint32_t packet; HostPad pad;
    uint32_t index = ctx.r3.u32 == 0xFF ? 0 : ctx.r3.u32;
    uint32_t s = ctx.r5.u32;
    if (!ReadPad(index, packet, pad)) { if (s) memset(Ptr(s), 0, 16); ctx.r3.u64 = X_ERROR_DEVICE_NOT_CONNECTED; return; }
    Store32(s, packet);
    Store16(s + 4, pad.buttons);
    *Ptr(s + 6) = pad.lt;
    *Ptr(s + 7) = pad.rt;
    Store16(s + 8, uint16_t(pad.lx)); Store16(s + 10, uint16_t(pad.ly));
    Store16(s + 12, uint16_t(pad.rx)); Store16(s + 14, uint16_t(pad.ry));
    ctx.r3.u64 = 0;
}

// XamInputSetState(userIndex, unknown, XINPUT_VIBRATION* { u16 left; u16 right })
HOST_IMPORT(XamInputSetState)
{
    IMPL(XamInputSetState);
#ifdef _WIN32
    LoadXInput();
    static const bool quiet = NoPads();
    if (ctx.r3.u32 <= 3 && ctx.r5.u32)
    {
        struct { WORD l, r; } v{ Load16(ctx.r5.u32), Load16(ctx.r5.u32 + 2) };
        if (g_xiSet && g_xiSet(ctx.r3.u32, &v) == 0) { ctx.r3.u64 = 0; return; }
        const int d = quiet ? -1 : DualSenseAt(ctx.r3.u32);
        if (d >= 0) { dualsense::Rumble(d, v.l, v.r); ctx.r3.u64 = 0; return; }
    }
#endif
    ctx.r3.u64 = X_ERROR_DEVICE_NOT_CONNECTED;
}

// XamInputGetKeystrokeEx(u32* userIndex, flags, XINPUT_KEYSTROKE*): controller buttons as VK_PAD_* keystrokes
// (menus read input this way). Generated from changes in the polled pad state, with auto-repeat while held.
// XINPUT_KEYSTROKE: { u16 VirtualKey; u16 Unicode; u16 Flags (1 down, 2 up, 4 repeat); u8 UserIndex; u8 HidCode }
namespace
{
    struct KeyState
    {
        uint32_t held = 0;                          // bitmask of "keys" (index into kPadKeys) currently down
        std::chrono::steady_clock::time_point next[32]{};
        std::deque<std::pair<uint16_t, uint16_t>> queue; // (virtual key, flags)
    };
    // bit index -> VK_PAD_*: buttons, then triggers and thumbstick directions
    const uint16_t kPadKeys[] = {
        0x5810, 0x5811, 0x5812, 0x5813, 0x5814, 0x5815, 0x5816, 0x5817, // dpad up/down/left/right, start, back, thumbs
        0x5805, 0x5804, 0x5800, 0x5801, 0x5802, 0x5803,                 // LB, RB, A, B, X, Y
        0x5806, 0x5807,                                                 // LT, RT
        0x5820, 0x5821, 0x5822, 0x5823,                                 // left stick up/down/right/left
        0x5830, 0x5831, 0x5832, 0x5833,                                 // right stick up/down/right/left
    };
    KeyState g_keyState[4];
    std::mutex g_keyLock;

    uint32_t PadKeyMask(const HostPad& p)
    {
        static const uint16_t bits[] = { 0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x1000, 0x2000, 0x4000, 0x8000 };
        uint32_t m = 0;
        for (int i = 0; i < 14; i++) if (p.buttons & bits[i]) m |= 1u << i;
        if (p.lt > 30) m |= 1u << 14;
        if (p.rt > 30) m |= 1u << 15;
        const int t = 16000;
        if (p.ly > t) m |= 1u << 16;
        if (p.ly < -t) m |= 1u << 17;
        if (p.lx > t) m |= 1u << 18;
        if (p.lx < -t) m |= 1u << 19;
        if (p.ry > t) m |= 1u << 20;
        if (p.ry < -t) m |= 1u << 21;
        if (p.rx > t) m |= 1u << 22;
        if (p.rx < -t) m |= 1u << 23;
        return m;
    }

    void UpdateKeys(uint32_t index, const HostPad& pad)
    {
        using namespace std::chrono;
        auto& k = g_keyState[index];
        auto now = steady_clock::now();
        uint32_t m = PadKeyMask(pad);
        for (uint32_t i = 0; i < 24; i++)
        {
            bool was = (k.held >> i) & 1, is = (m >> i) & 1;
            if (is && !was) { k.queue.emplace_back(kPadKeys[i], 1); k.next[i] = now + milliseconds(400); }
            else if (!is && was) k.queue.emplace_back(kPadKeys[i], 2);
            else if (is && now >= k.next[i]) { k.queue.emplace_back(kPadKeys[i], 1 | 4); k.next[i] = now + milliseconds(100); }
        }
        k.held = m;
        while (k.queue.size() > 32) k.queue.pop_front();
    }
}

HOST_IMPORT(XamInputGetKeystrokeEx)
{
    IMPL(XamInputGetKeystrokeEx);
    uint32_t userPtr = ctx.r3.u32, out = ctx.r5.u32;
    uint32_t want = userPtr ? Load32(userPtr) : 0xFF;
    bool any = false;
    std::lock_guard lock(g_keyLock);
    for (uint32_t i = 0; i < 4; i++)
    {
        if (want != 0xFF && want != i) continue;
        uint32_t packet; HostPad pad;
        if (!ReadPad(i, packet, pad)) continue;
        any = true;
        UpdateKeys(i, pad);
        auto& q = g_keyState[i].queue;
        if (q.empty()) continue;
        auto [vk, flags] = q.front();
        q.pop_front();
        if (flags & 1) host::MenuKey(vk);
        if (out)
        {
            Store16(out, vk); Store16(out + 2, 0); Store16(out + 4, flags);
            *Ptr(out + 6) = uint8_t(i); *Ptr(out + 7) = 0;
        }
        if (userPtr) Store32(userPtr, i);
        static int logged = 0;
        if (logged < 40) { logged++; fprintf(stderr, "[input] keystroke %04X %s user %u\n", vk, flags & 2 ? "up" : flags & 4 ? "repeat" : "down", i); }
        ctx.r3.u64 = 0;
        return;
    }
    ctx.r3.u64 = any ? X_ERROR_EMPTY : X_ERROR_DEVICE_NOT_CONNECTED;
}

// ---------------------------------------------------------------- system UI

static std::string ReadW(uint32_t p) { return Narrow(ReadWString(p, 1024)); }

// XamShowMessageBoxUI(userIndex, title, text, buttonCount, buttons**, activeButton, flags, u32* result, overlapped [stack])
HOST_IMPORT(XamShowMessageBoxUI)
{
    IMPL(XamShowMessageBoxUI);
    std::string msg = "message box \"" + ReadW(ctx.r4.u32) + "\": " + ReadW(ctx.r5.u32);
    for (uint32_t i = 0; i < ctx.r6.u32 && i < 3; i++)
        msg += std::string(i == ctx.r8.u32 ? " [*" : " [") + ReadW(Load32(ctx.r7.u32 + i * 4)) + "]";
    ShowUi(msg.c_str());
    if (ctx.r10.u32) Store32(ctx.r10.u32, ctx.r8.u32);
    ctx.r3.u64 = Finish(StackArg(ctx, 9), 0);
}

// XamShowMessageBoxUIEx(..., flags, unused, u32* result [stack 9], overlapped [stack 10])
HOST_IMPORT(XamShowMessageBoxUIEx)
{
    IMPL(XamShowMessageBoxUIEx);
    std::string msg = "message box \"" + ReadW(ctx.r4.u32) + "\": " + ReadW(ctx.r5.u32);
    ShowUi(msg.c_str());
    if (uint32_t r = StackArg(ctx, 9)) Store32(r, ctx.r8.u32);
    ctx.r3.u64 = Finish(StackArg(ctx, 10), 0);
}

// XamShowKeyboardUI(userIndex, flags, defaultText, title, description, buffer, bufferLength, overlapped):
// accepts the default text
HOST_IMPORT(XamShowKeyboardUI)
{
    IMPL(XamShowKeyboardUI);
    std::u16string def = ReadWString(ctx.r5.u32, 1024);
    std::string msg = "keyboard \"" + ReadW(ctx.r6.u32) + "\" -> \"" + Narrow(def) + "\"";
    ShowUi(msg.c_str());
    WriteWString(ctx.r8.u32, def, ctx.r9.u32);
    ctx.r3.u64 = Finish(ctx.r10.u32, 0);
}

// XamShowDeviceSelectorUI(userIndex, contentType, contentFlags, u64 totalRequested, u32* deviceId, overlapped)
HOST_IMPORT(XamShowDeviceSelectorUI)
{
    IMPL(XamShowDeviceSelectorUI);
    ShowUi("storage device selector -> Hard Drive");
    if (ctx.r7.u32) Store32(ctx.r7.u32, kHddDeviceId);
    ctx.r3.u64 = Finish(ctx.r8.u32, 0);
}

// XamShowSigninUI(paneCount, flags): the local profile is already signed in
HOST_IMPORT(XamShowSigninUI)
{
    IMPL(XamShowSigninUI);
    ShowUi("sign in");
    BroadcastNotification(XN_SYS_SIGNINCHANGED, 1);
    ctx.r3.u64 = 0;
}

HOST_IMPORT(XamShowDirtyDiscErrorUI)
{
    IMPL(XamShowDirtyDiscErrorUI);
    Exit(1, "the game reported a disc read error (XamShowDirtyDiscErrorUI)");
}

// Live / social UI that isn't available offline: shown and closed
#define UI_CLOSED(name, what) HOST_IMPORT(name) { IMPL(name); ShowUi(what " (unavailable offline)"); ctx.r3.u64 = 0; }
static void InviteEverybody();
HOST_IMPORT(XamShowFriendsUI) { IMPL(XamShowFriendsUI); InviteEverybody(); ShowUi("friends"); ctx.r3.u64 = 0; }
UI_CLOSED(XamShowGameInviteUI, "game invite")
UI_CLOSED(XamShowGamerCardUIForXUID, "gamer card")
UI_CLOSED(XamShowMarketplaceUI, "marketplace")
UI_CLOSED(XamShowMarketplaceDownloadItemsUI, "marketplace downloads")
UI_CLOSED(XamShowMessagesUI, "messages")
UI_CLOSED(XamShowMessageComposeUI, "compose message")
UI_CLOSED(XamShowPlayerReviewUI, "player review")
UI_CLOSED(XamShowCustomPlayerListUI, "player list")
UI_CLOSED(XamShowNuiTroubleshooterUI, "Kinect troubleshooter")

HOST_IMPORT(XamIsUIActive) { IMPL(XamIsUIActive); ctx.r3.u64 = 0; }
HOST_IMPORT(XamEnableInactivityProcessing) { IMPL(XamEnableInactivityProcessing); ctx.r3.u64 = 0; }
HOST_IMPORT(XamResetInactivity) { IMPL(XamResetInactivity); ctx.r3.u64 = 0; }

// ---------------------------------------------------------------- title information

static uint32_t ExecutionInfo()
{
    uint32_t count = Load32(g_xexHeader + 20);
    for (uint32_t i = 0; i < count && i < 64; i++)
        if (Load32(g_xexHeader + 24 + i * 8) == 0x00040006) return g_xexHeader + Load32(g_xexHeader + 28 + i * 8);
    return 0;
}

// XEX execution id: u32 mediaId; u32 version; u32 baseVersion; u32 titleId; ...
HOST_IMPORT(XamGetExecutionId)
{
    IMPL(XamGetExecutionId);
    uint32_t info = ExecutionInfo();
    if (ctx.r3.u32) Store32(ctx.r3.u32, info);
    ctx.r3.u64 = info ? 0 : 0xC0000225; // STATUS_NOT_FOUND
}

HOST_IMPORT(XamGetCurrentTitleId) { IMPL(XamGetCurrentTitleId); uint32_t i = ExecutionInfo(); ctx.r3.u64 = i ? Load32(i + 12) : 0; }
HOST_IMPORT(XamGetLanguage) { IMPL(XamGetLanguage); ctx.r3.u64 = 1; /* English */ }

HOST_IMPORT(XamLoaderLaunchTitle)
{
    IMPL(XamLoaderLaunchTitle);
    fprintf(stderr, "        launch \"%s\"\n", ReadCString(ctx.r3.u32).c_str());
    Exit(0, "game asked to launch another title (XamLoaderLaunchTitle)");
}

HOST_IMPORT(XamBackgroundDownloadGetMode) { IMPL(XamBackgroundDownloadGetMode); ctx.r3.u64 = 1; /* always */ }
HOST_IMPORT(XamBackgroundDownloadSetMode) { IMPL(XamBackgroundDownloadSetMode); ctx.r3.u64 = 0; }

// Sessions: a handle to a small zeroed object
static std::mutex g_sessionLock;
static std::map<uint32_t, uint32_t> g_sessions;

HOST_IMPORT(XamSessionCreateHandle)
{
    IMPL(XamSessionCreateHandle);
    uint32_t h = NewHandle();
    {
        std::lock_guard lock(g_sessionLock);
        g_sessions[h] = HeapAlloc(0x100);
    }
    if (ctx.r3.u32) Store32(ctx.r3.u32, h);
    ctx.r3.u64 = 0;
}

HOST_IMPORT(XamSessionRefObjByHandle)
{
    IMPL(XamSessionRefObjByHandle);
    std::lock_guard lock(g_sessionLock);
    auto it = g_sessions.find(ctx.r3.u32);
    if (it == g_sessions.end()) { ctx.r3.u64 = 0xC0000008; return; } // STATUS_INVALID_HANDLE
    if (ctx.r4.u32) Store32(ctx.r4.u32, it->second);
    ctx.r3.u64 = 0;
}

// ---------------------------------------------------------------- Kinect, voice, uploads: not present

HOST_IMPORT(XamNuiGetDeviceStatus)
{
    IMPL(XamNuiGetDeviceStatus);
    if (ctx.r3.u32) memset(Ptr(ctx.r3.u32), 0, 16);
    ctx.r3.u64 = 0;
}
HOST_IMPORT(XamNuiGetDeviceSerialNumber) { IMPL(XamNuiGetDeviceSerialNumber); ctx.r3.u64 = X_ERROR_DEVICE_NOT_CONNECTED; }

HOST_IMPORT(XamVoiceCreate) { IMPL(XamVoiceCreate); if (ctx.r5.u32) Store32(ctx.r5.u32, 0); ctx.r3.u64 = X_ERROR_ACCESS_DENIED; }
HOST_IMPORT(XamVoiceClose) { IMPL(XamVoiceClose); ctx.r3.u64 = 1; }
HOST_IMPORT(XamVoiceHeadsetPresent) { IMPL(XamVoiceHeadsetPresent); ctx.r3.u64 = 0; }
HOST_IMPORT(XamVoiceIsActiveProcess) { IMPL(XamVoiceIsActiveProcess); ctx.r3.u64 = 0; }
HOST_IMPORT(XamVoiceSubmitPacket) { IMPL(XamVoiceSubmitPacket); ctx.r3.u64 = X_ERROR_DEVICE_NOT_CONNECTED; }
HOST_IMPORT(XamVoiceGetMicArrayStatus) { IMPL(XamVoiceGetMicArrayStatus); if (ctx.r3.u32) memset(Ptr(ctx.r3.u32), 0, 8); ctx.r3.u64 = 0; }
HOST_IMPORT(XamVoiceGetMicArrayUnderrunStatus) { IMPL(XamVoiceGetMicArrayUnderrunStatus); ctx.r3.u64 = 0; }
HOST_IMPORT(XamVoiceGetMicArrayAudioEx) { IMPL(XamVoiceGetMicArrayAudioEx); ctx.r3.u64 = X_ERROR_DEVICE_NOT_CONNECTED; }

HOST_IMPORT(XamXlfsInitializeUploadQueue) { IMPL(XamXlfsInitializeUploadQueue); ctx.r3.u64 = 0; }
HOST_IMPORT(XamXlfsUninitializeUploadQueue) { IMPL(XamXlfsUninitializeUploadQueue); ctx.r3.u64 = 0; }
HOST_IMPORT(XamXlfsMountUploadQueueInstance) { IMPL(XamXlfsMountUploadQueueInstance); ctx.r3.u64 = X_ERROR_FUNCTION_FAILED; }
HOST_IMPORT(XamXlfsUnmountUploadQueueInstance) { IMPL(XamXlfsUnmountUploadQueueInstance); ctx.r3.u64 = 0; }

// ---------------------------------------------------------------- XMsg: requests to system apps
// App 0xFC is the Live base app, 0xFE XAM, 0xFA XMP (music), 0xFB XGI (stats/achievements).

static bool GuestPtr(uint32_t p) { return p >= 0x40000000 && p < 0xC0000000; }

// XMP (the system music player). Buffers start with the XMP client handle, followed by the message's arguments.
// No custom soundtrack is playing: the player is idle and the title controls music.
static uint32_t XmpMessage(uint32_t message, uint32_t buffer)
{
    static uint32_t volumeBits = 0x3F800000; // 1.0f
    switch (message)
    {
    case 0x00070009: // XMPGetStatus(client, u32* state): 0 = idle
        if (GuestPtr(Load32(buffer + 4))) Store32(Load32(buffer + 4), 0);
        return 0;
    case 0x0007000B: // XMPGetVolume(client, float* volume)
        if (GuestPtr(Load32(buffer + 4))) Store32(Load32(buffer + 4), volumeBits);
        return 0;
    case 0x0007000C: // XMPSetVolume(client, float volume)
        volumeBits = Load32(buffer + 4);
        return 0;
    case 0x0007001B: // XMPGetPlaybackController(client, u32* controller, u32* locked): the title has control
        if (GuestPtr(Load32(buffer + 4))) Store32(Load32(buffer + 4), 1);
        if (GuestPtr(Load32(buffer + 8))) Store32(Load32(buffer + 8), 0);
        return 0;
    default: // create/delete/play playlists, stop, pause, set behavior/controller: accepted
        return 0;
    }
}

// A Live game session (XSessionCreate and friends) for the online test. The host makes up the session: XSESSION_INFO =
// XNKID (8), XNADDR (36: ina, inaOnline, port, MAC, abOnline), XNKEY (16), plus a nonce; the league server passes it on
// to the other player, whose game creates its side with the same info.
static void NewSessionInfo(uint32_t info, uint32_t nonce)
{
    static std::mt19937_64 rng{ std::random_device{}() };
    static std::mutex m;
    std::lock_guard lock(m);
    if (info)
    {
        const uint32_t own = netreal::OwnAddress();
        memset(Ptr(info), 0, 60);
        Store64(info, (rng() & 0x00FFFFFFFFFFFFFFull) | 0xAE00000000000000ull); // 0xAE: an online session
        Store32(info + 8, own); Store32(info + 12, own); Store16(info + 16, 3074);
        static const uint8_t mac[4] = { 0x00, 0x22, 0x48, 0x4E };
        memcpy(Ptr(info + 18), mac, 4); *Ptr(info + 22) = uint8_t(own >> 8); *Ptr(info + 23) = uint8_t(own);
        Store64(info + 44, rng()); Store64(info + 52, rng());
    }
    if (nonce) Store64(nonce, rng());
}

static std::mutex g_inviteLock;
static std::string g_mySession;         // XSESSION_INFO of the match this player opened (a session with presence: flag 2)
static std::string g_accepted;          // the invite just accepted: inviter (8 bytes, big endian), then its XSESSION_INFO

static uint32_t SessionMessage(uint32_t message, uint32_t b)
{
    if (message == 0x000B0010) // create: object, flags (1 = host), public slots, private slots, user, info*, nonce*
    {
        if (Load32(b + 4) & 1) NewSessionInfo(Load32(b + 20), Load32(b + 24));
        if ((Load32(b + 4) & 3) == 3 && Load32(b + 20)) { std::lock_guard l(g_inviteLock); g_mySession.assign((const char*)Ptr(Load32(b + 20)), 60); }
    }
    else if (message == 0x000B001E && GuestPtr(Load32(b + 8)) && Load32(b + 4) != 0xFF) // the host left: this player takes over
        NewSessionInfo(Load32(b + 8), 0);
    fprintf(stderr, "[live] session message %08X:", message);
    for (int i = 0; i < 7; i++) fprintf(stderr, " %08X", Load32(b + i * 4));
    fprintf(stderr, "\n");
    return 0;
}

// Invites to a match. On a console Xbox Live carries them; here the league server does (online/games.py). The invited
// player sees a line on screen and holds BACK; the game is then told "invite accepted" and asks for the details.
// The same question brings what the server wants to say (eight zeros, a line) and moves rosters (rosters.cpp), each with the other player's
// name: ROST offers that player's to this one, who takes them by holding BACK, SEND asks for this player's, TAKE has the other's ready.
static std::atomic<bool> g_invited{ false }, g_answered{ false }; // g_answered: BACK is still down from the answer
static std::string TakeRosters(const std::string& name) // the line about it
{
    const std::string me = std::to_string(OnlineXuid());
    render::SetNotice("Getting " + name + "'s rosters...");
    std::string b = netreal::Http("GET", "/invite/rosters/get?me=" + me, "", 8 << 20);
    const std::string wrong = b.empty() ? name + "'s rosters did not arrive." : netreal::UseRosters(std::move(b));
    netreal::Http("POST", "/invite/rosters/done?from=" + me, wrong);
    fprintf(stderr, "[live] rosters of %s: %s\n", name.c_str(), wrong.empty() ? "in use" : wrong.c_str());
    return wrong.empty() ? "You have " + name + "'s rosters until you close the game. Search again." : wrong;
}
static void InviteThread()
{
    std::string answered; // session of the invite already accepted
    bool shown = false;
    std::chrono::steady_clock::time_point until{}; // a message of the server's is on screen until then
    int held = 0;
    auto next = std::chrono::steady_clock::now();
    std::string invite, offer; // offer: whose rosters this player can have
    auto say = [&](const std::string& line)
    {
        render::SetNotice(line);
        next = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        until = next + std::chrono::seconds(7);
        g_invited = shown = false;
        invite.clear(); offer.clear();
    };
    for (;;)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (std::chrono::steady_clock::now() >= next)
        {
            char teams[64]; snprintf(teams, sizeof(teams), "&teams=%08X&list=%08X&mod=%08X&all=%08X", netreal::Teams.load(), netreal::TeamList.load(), netreal::TeamsMod.load(), netreal::TeamsAll.load());
            invite = netreal::Http("GET", "/invite?me=" + std::to_string(OnlineXuid()) + (netreal::Teams ? teams : ""), "");
            next = std::chrono::steady_clock::now() + std::chrono::seconds(1);
            if (invite.size() > 8 && invite.compare(0, 4, std::string(4, '\0')) == 0) // no invite
            {
                const std::string what = invite.substr(4, 4), text = invite.substr(8);
                if (what == "TAKE") { say(TakeRosters(text)); continue; }
                if (what == "SEND")
                {
                    say("Sending your rosters to " + text + "...");
                    netreal::Http("POST", "/invite/rosters/put?from=" + std::to_string(OnlineXuid()), netreal::OwnRosters());
                    continue;
                }
                if (what != "ROST") { say(text); continue; }
                offer = text; invite.clear();
                g_invited = shown = true;
                until = {};
                render::SetNotice(offer + " has other rosters: hold BACK to get them");
            }
            else offer.clear();
            if (until != std::chrono::steady_clock::time_point{} && next > until) { until = {}; render::SetNotice(""); }
            if (invite.size() < 68) { invite.clear(); answered.clear(); } // over: the same match may invite again
            if (!invite.empty() && invite.compare(8, 60, answered) == 0) invite.clear();
            g_invited = !invite.empty() || !offer.empty();
            if (!invite.empty()) render::SetNotice(invite.substr(68) + " invites you to play: hold BACK to join");
            else if (shown && !g_invited) render::SetNotice("");
            shown = g_invited;
        }
        uint32_t packet; HostPad pad{};
        held = g_invited && ReadPadState(0, packet, pad) && (pad.buttons & 0x20) ? held + 1 : 0;
        if (held < 7) continue;
        held = 0;
        g_answered = true;
        if (!offer.empty())
        {
            const std::string name = offer;
            const bool asked = !netreal::Http("POST", "/invite/rosters/want?from=" + std::to_string(OnlineXuid()), "").empty();
            fprintf(stderr, "[live] wants the rosters of %s%s\n", name.c_str(), asked ? "" : ": too late");
            say(asked ? "Asking " + name + "'s game for the rosters..." : "Those rosters are not there any more.");
            continue;
        }
        answered = invite.substr(8, 60);
        { std::lock_guard l(g_inviteLock); g_accepted = invite.substr(0, 68); }
        invite.clear(); shown = false;
        render::SetNotice("");
        fprintf(stderr, "[live] invite accepted\n");
        std::lock_guard lock(g_notifyLock);
        for (auto& [h, l] : g_listeners) if (l->mask & 3) Enqueue(*l, 0x02000002 /* XN_LIVE_INVITE_ACCEPTED */, 0);
        g_invited = false;
    }
}
static bool Invited(bool back) // whether BACK is meant for the line on screen, not for the game
{
    if (!back) g_answered = false;
    return g_invited || g_answered;
}
static void StartInvites()
{
    static std::once_flag once;
    if (netreal::On()) std::call_once(once, [] { std::thread(InviteThread).detach(); });
}

// "Invite Friends" on the team screen opened the console's friends list. There is none here: the server invites everybody
// who is signed in and not playing, and answers with a line about it.
static void InviteEverybody()
{
    std::string session;
    { std::lock_guard l(g_inviteLock); session = g_mySession; }
    if (!netreal::On() || session.size() != 60) return;
    std::thread([session] {
        const std::string line = netreal::Http("POST", "/invite?from=" + std::to_string(OnlineXuid()) + "&to=0", session);
        render::SetNotice(line.empty() ? "Nobody to invite right now" : line);
        std::this_thread::sleep_for(std::chrono::seconds(5));
        render::SetNotice("");
    }).detach();
}

// XInviteSend(user, count, u64 xuids[], text, overlapped)
extern "C" PPC_FUNC(__imp__sub_83011A28);
PPC_FUNC(sub_83011A28)
{
    if (!netreal::On()) { __imp__sub_83011A28(ctx, base); return; }
    std::string session;
    { std::lock_guard l(g_inviteLock); session = g_mySession; }
    for (uint32_t i = 0; i < ctx.r4.u32 && i < 16 && ctx.r5.u32; i++)
    {
        const std::string path = "/invite?from=" + std::to_string(OnlineXuid()) + "&to=" + std::to_string(Load64(ctx.r5.u32 + i * 8));
        fprintf(stderr, "[live] invite %s\n", path.c_str());
        std::thread([path, session] { netreal::Http("POST", path, session); }).detach();
    }
    if (ctx.r7.u32) { CompleteOverlapped(ctx.r7.u32, 0, 0, 0); ctx.r3.u64 = X_ERROR_IO_PENDING; }
    else ctx.r3.u64 = 0;
}

// XUserFindUsers(u64 asker, count, FIND_USER_INFO[] { u64 xuid, char name[16] }, size, { u32 count, FIND_USER_INFO* }, overlapped):
// the game looks up the name of an account, or the account of a name
extern "C" PPC_FUNC(__imp__sub_830126C8);
PPC_FUNC(sub_830126C8)
{
    const uint32_t count = ctx.r4.u32, in = ctx.r5.u32, size = ctx.r6.u32, out = ctx.r7.u32, ov = ctx.r8.u32;
    if (!netreal::On() || !in || !out || count > 100 || size < 8 + count * 24) { __imp__sub_830126C8(ctx, base); return; }
    const uint32_t list = out + 8;
    Store32(out, count); Store32(out + 4, list);
    memmove(Ptr(list), Ptr(in), count * 24);
    if (ov) Store32(ov, X_ERROR_IO_PENDING);
    std::thread work([=] { // the league server knows the names; not on the game's thread
        for (uint32_t i = 0; i < count; i++)
        {
            const uint32_t p = list + i * 24;
            const char* c = (const char*)Ptr(p + 8);
            std::string name(c, strnlen(c, 15));
            if (!name.empty()) Store64(p, OnlineXuid(name));
            else
            {
                name = netreal::Http("GET", "/invite/name?me=" + std::to_string(Load64(p)), "").substr(0, 15);
                memset(Ptr(p + 8), 0, 16); memcpy(Ptr(p + 8), name.data(), name.size());
            }
            fprintf(stderr, "[live] player %016llX is \"%s\"\n", (unsigned long long)Load64(p), name.c_str());
        }
        if (ov) CompleteOverlapped(ov, 0, 0, size);
    });
    if (ov) { work.detach(); ctx.r3.u64 = X_ERROR_IO_PENDING; }
    else { work.join(); ctx.r3.u64 = 0; }
}

// XInviteGetAcceptedInfo(user, XINVITE_INFO*): u64 invited, u64 inviter, u32 title, XSESSION_INFO, u32 from a game invite
extern "C" PPC_FUNC(__imp__sub_830118F8);
PPC_FUNC(sub_830118F8)
{
    if (!netreal::On()) { __imp__sub_830118F8(ctx, base); return; }
    std::lock_guard l(g_inviteLock);
    const uint32_t p = ctx.r4.u32;
    if (g_accepted.size() < 68 || !p) { ctx.r3.u64 = 1168; return; } // ERROR_NOT_FOUND
    memset(Ptr(p), 0, 84);
    Store64(p, OnlineXuid());
    memcpy(Ptr(p + 8), g_accepted.data(), 8);
    Store32(p + 16, ExecutionInfo() ? Load32(ExecutionInfo() + 12) : 0);
    memcpy(Ptr(p + 20), g_accepted.data() + 8, 60);
    Store32(p + 80, 1);
    ctx.r3.u64 = 0;
}

static uint32_t DispatchAppMessage(uint32_t app, uint32_t message, uint32_t buffer, uint32_t length)
{
    static std::mutex m;
    static std::map<uint64_t, int> seen;
    {
        std::lock_guard lock(m);
        if (seen[(uint64_t(app) << 32) | message]++ < 2)
            fprintf(stderr, "        app %02X message %08X (buffer %08X, %u bytes)\n", app, message, buffer, length);
    }
    if (app == 0xFA && buffer) return XmpMessage(message, buffer);
    if (app == 0xFC && netreal::On())
    {
        fprintf(stderr, "[live] message %08X buffer %08X %u:", message, buffer, length);
        if (GuestPtr(buffer)) for (int i = 0; i < 12; i++) fprintf(stderr, " %08X", Load32(buffer + i * 4));
        fprintf(stderr, "\n");
        if (message == 0x00058003) return kLogonEstablished;                    // XOnlineGetLogonStatus
        if (message == 0x00058006 && GuestPtr(buffer)) { Store32(buffer, 1); return 0; } // NAT type: open
        if (message == 0x0005800E && GuestPtr(length)) { Store32(length, 0); return 0; } // is this player muted? no (chat was dropped without an answer)
    }
    if (app == 0xFC) return X_ONLINE_E_LOGON_NOT_LOGGED_ON; // Live: not signed in
    if (app == 0xFB && netreal::On() && message >= 0x000B0010 && message <= 0x000B0025 && GuestPtr(buffer)) return SessionMessage(message, buffer);
    if (app == 0xFB) return 0;                               // stats/achievement writes accepted
    return X_E_FAIL;
}

// XMsgInProcessCall(app, message, param1, param2)
HOST_IMPORT(XMsgInProcessCall)
{
    IMPL(XMsgInProcessCall);
    ctx.r3.u64 = DispatchAppMessage(ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32);
}

// XMsgStartIORequest(app, message, overlapped, buffer, bufferLength) / Ex(..., unknown)
static uint32_t StartIo(PPCContext& ctx)
{
    uint32_t r = DispatchAppMessage(ctx.r3.u32, ctx.r4.u32, ctx.r6.u32, ctx.r7.u32);
    uint32_t ov = ctx.r5.u32;
    if (!ov) return r;
    CompleteOverlapped(ov, r, r, 0);
    return X_ERROR_IO_PENDING;
}
HOST_IMPORT(XMsgStartIORequest) { IMPL(XMsgStartIORequest); ctx.r3.u64 = StartIo(ctx); }
HOST_IMPORT(XMsgStartIORequestEx) { IMPL(XMsgStartIORequestEx); ctx.r3.u64 = StartIo(ctx); }

// XMsgCancelIORequest(overlapped, wait): everything has already completed
HOST_IMPORT(XMsgCancelIORequest) { IMPL(XMsgCancelIORequest); ctx.r3.u64 = 0; }

// XMsgCompleteIORequest(overlapped, result, extendedError, length)
HOST_IMPORT(XMsgCompleteIORequest)
{
    IMPL(XMsgCompleteIORequest);
    CompleteOverlapped(ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32);
    ctx.r3.u64 = 0;
}

// XStringVerify(flags, locale, count, strings, resultBytes, results, overlapped): Live's bad-word check. EA's name
// filter runs it on every roster before an online dynasty is sent, and an error here ends the upload. Online mode has
// no Live to ask, so every string passes. Results: u16 count, then an unaligned pointer to count codes right behind it.
extern "C" PPC_FUNC(__imp__sub_83012488);
PPC_FUNC(sub_83012488)
{
    const uint32_t count = ctx.r5.u32, bytes = ctx.r7.u32, out = ctx.r8.u32, ov = ctx.r9.u32;
    if (!netreal::On() || !out || count > 10 || bytes < 6 + count * 4) { __imp__sub_83012488(ctx, base); return; }
    uint8_t* p = base + out;
    const uint32_t codes = out + 6;
    p[0] = uint8_t(count >> 8); p[1] = uint8_t(count);
    for (int i = 0; i < 4; i++) p[2 + i] = uint8_t(codes >> (24 - 8 * i));
    memset(p + 6, 0, count * 4);
    if (!ov) { ctx.r3.u64 = 0; return; } // the team name in Ultimate Team is checked without waiting
    CompleteOverlapped(ov, 0, 0, 6 + count * 4); // a size of 0 counts as an outage
    ctx.r3.u64 = X_ERROR_IO_PENDING;
}
