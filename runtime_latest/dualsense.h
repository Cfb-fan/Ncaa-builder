// The PS5 controller (DualSense and DualSense Edge), by USB cable or Bluetooth. Windows gives games only Xbox controllers (XInput); this reads
// the DualSense itself and makes the same state of it. Used by the game (xam.cpp) and by the launcher's "Controls" window.
// Everything comes from Windows' own DLLs; hid.dll is loaded at run time, so nothing has to be linked.
//
// Its reports (sizes as Windows has them, the first byte is the report's number):
//   in,  USB        01: sticks at 1-4, triggers 5-6, buttons 8-10
//   in,  Bluetooth  31: the same one byte further. Until its calibration (feature 05) has been asked for it sends a short 01 instead:
//                   sticks at 1-4, buttons 5-7, triggers 8-9, and no rumble is possible
//   out, USB        02: flags at 1, motors 3 (right, light) and 4 (left, heavy)
//   out, Bluetooth  31: a counter, 10, then the same from 3 on, and a CRC-32 in 74-77 that begins with the byte A2
#pragma once
#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "controls.h"

namespace dualsense
{
    constexpr int kMost = 4;
    constexpr uint16_t SONY = 0x054C, PAD = 0x0CE6, EDGE = 0x0DF2;

    // What the buttons are called on it, in the order of controls::kControls
    constexpr const wchar_t* kNames[controls::kCount] = {
        L"D-pad up", L"D-pad down", L"D-pad left", L"D-pad right", L"Options", L"Create", L"L3", L"R3", L"L1", L"R1", L"Cross", L"Circle", L"Square", L"Triangle", L"L2", L"R2",
        L"Left stick up", L"Left stick down", L"Left stick right", L"Left stick left", L"Right stick up", L"Right stick down", L"Right stick right", L"Right stick left" };

    // A report as the state of an Xbox controller. false: not one with buttons in it
    inline bool Parse(const uint8_t* r, size_t size, bool bluetooth, controls::Pad& pad)
    {
        const uint8_t *axes, *buttons; uint8_t l2, r2;
        if (!bluetooth && size >= 11 && r[0] == 0x01) { axes = r + 1; buttons = r + 8; l2 = r[5]; r2 = r[6]; }
        else if (bluetooth && size >= 12 && r[0] == 0x31) { axes = r + 2; buttons = r + 9; l2 = r[6]; r2 = r[7]; }
        else if (bluetooth && size >= 10 && r[0] == 0x01) { axes = r + 1; buttons = r + 5; l2 = r[8]; r2 = r[9]; }
        else return false;
        // 0 to 255 with 128 in the middle; down is the larger number, on an Xbox controller the smaller
        auto stick = [](int v) { v -= 128; return int16_t(v >= 0 ? v * 32767 / 127 : v * 32768 / 128); };
        auto flipped = [&](int v) { const int s = stick(v); return int16_t(s == -32768 ? 32767 : -s); };
        pad = {};
        pad.lx = stick(axes[0]); pad.ly = flipped(axes[1]); pad.rx = stick(axes[2]); pad.ry = flipped(axes[3]);
        pad.lt = l2; pad.rt = r2;
        static constexpr uint16_t around[8] = { 0x1, 0x9, 0x8, 0xA, 0x2, 0x6, 0x4, 0x5 };        // the D-pad, clockwise from up
        const uint8_t d = buttons[0] & 15, a = buttons[0], b = buttons[1], c = buttons[2];
        uint16_t w = d < 8 ? around[d] : 0;
        if (a & 0x10) w |= 0x4000;      // square: X
        if (a & 0x20) w |= 0x1000;      // cross: A
        if (a & 0x40) w |= 0x2000;      // circle: B
        if (a & 0x80) w |= 0x8000;      // triangle: Y
        if (b & 0x01) w |= 0x100;       // L1
        if (b & 0x02) w |= 0x200;       // R1
        if (b & 0x10) w |= 0x20;        // create: Back
        if (b & 0x20) w |= 0x10;        // options: Start
        if (b & 0x40) w |= 0x40;        // L3
        if (b & 0x80) w |= 0x80;        // R3
        if (c & 0x02) w |= 0x20;        // a click of the touchpad: Back, too
        pad.buttons = w;
        return true;
    }

    // The report that sets the motors, 0 to 255 (left: the heavy one), at least size bytes long as Windows wants it
    inline std::vector<uint8_t> Motors(bool bluetooth, size_t size, uint8_t left, uint8_t right, uint8_t count)
    {
        std::vector<uint8_t> r(std::max<size_t>(size, bluetooth ? 78 : 48));
        uint8_t* p = &r[1];
        if (bluetooth) { r[0] = 0x31; r[1] = uint8_t(count << 4); r[2] = 0x10; p = &r[3]; }
        else r[0] = 0x02;
        p[0] = 0x03;                    // the motors are meant, as on older controllers
        p[2] = right / 2; p[3] = left / 2;      // (at full power they are far stronger than an Xbox controller's)
        if (bluetooth)
        {
            uint32_t crc = ~0u;
            auto add = [&](uint8_t v) { crc ^= v; for (int i = 0; i < 8; i++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0); };
            add(0xA2);
            for (int i = 0; i < 74; i++) add(r[i]);
            crc = ~crc;
            for (int i = 0; i < 4; i++) r[74 + i] = uint8_t(crc >> i * 8);
        }
        return r;
    }

    struct Device
    {
        std::wstring path;
        std::mutex lock;
        controls::Pad pad{};
        uint32_t packet = 0;
        bool used = false, ready = false;       // a thread has this place; the first state is there
        bool bluetooth = false;
        std::atomic<uint32_t> motors{ 0 };      // left << 8 | right, as wanted
    };
    inline Device g_devices[kMost];

    struct Hid
    {
        struct Caps { USHORT usage, page, in, out, feature, more[27]; };
        BOOLEAN(WINAPI* Preparsed)(HANDLE, void**) = nullptr;
        BOOLEAN(WINAPI* Free)(void*) = nullptr;
        LONG(WINAPI* GetCaps)(void*, Caps*) = nullptr;
        BOOLEAN(WINAPI* Feature)(HANDLE, void*, ULONG) = nullptr;
        Hid()
        {
            HMODULE m = LoadLibraryW(L"hid.dll");
            if (!m) return;
            Preparsed = (decltype(Preparsed))(void*)GetProcAddress(m, "HidD_GetPreparsedData");
            Free = (decltype(Free))(void*)GetProcAddress(m, "HidD_FreePreparsedData");
            GetCaps = (decltype(GetCaps))(void*)GetProcAddress(m, "HidP_GetCaps");
            Feature = (decltype(Feature))(void*)GetProcAddress(m, "HidD_GetFeature");
        }
        bool There() const { return Preparsed && Free && GetCaps && Feature; }
    };
    inline const Hid& HidDll() { static const Hid h; return h; }

    // One controller, until it goes
    inline void Follow(Device& d)
    {
        HANDLE h = CreateFileW(d.path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        Hid::Caps caps{};
        void* data = nullptr;
        if (h != INVALID_HANDLE_VALUE && HidDll().Preparsed(h, &data)) { HidDll().GetCaps(data, &caps); HidDll().Free(data); }
        if (caps.in >= 10)
        {
            const bool bluetooth = caps.in != 64;
            if (bluetooth && caps.feature)
            {
                std::vector<uint8_t> f(caps.feature);
                f[0] = 0x05;
                HidDll().Feature(h, f.data(), ULONG(f.size()));
            }
            HANDLE readDone = CreateEventW(nullptr, TRUE, FALSE, nullptr), writeDone = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            std::vector<uint8_t> in(caps.in), out;
            OVERLAPPED reading{}, writing{};
            bool writes = false;
            uint32_t sent = 0; uint8_t count = 0; ULONGLONG sentAt = 0;
            for (;;)
            {
                reading = {}; reading.hEvent = readDone;
                ResetEvent(readDone);
                if (!ReadFile(h, in.data(), DWORD(in.size()), nullptr, &reading) && GetLastError() != ERROR_IO_PENDING) break;
                DWORD n = 0;
                if (!GetOverlappedResult(h, &reading, &n, TRUE)) break;         // (comes some 250 times a second, or fails when it is gone)
                controls::Pad pad;
                if (Parse(in.data(), n, bluetooth, pad))
                {
                    std::lock_guard guard(d.lock);
                    if (!d.ready || memcmp(&pad, &d.pad, sizeof(pad))) { d.pad = pad; d.packet++; }
                    d.ready = true; d.bluetooth = bluetooth;
                }
                // the motors: when something changes, and now and then while they run
                if (writes && GetOverlappedResult(h, &writing, &n, FALSE)) writes = false;
                else if (writes && GetLastError() != ERROR_IO_INCOMPLETE) writes = false;
                const uint32_t want = d.motors;
                const ULONGLONG now = GetTickCount64();
                if (!writes && (want != sent || (want && now - sentAt > 1000)))
                {
                    out = Motors(bluetooth, caps.out, uint8_t(want >> 8), uint8_t(want), count++ & 15);
                    writing = {}; writing.hEvent = writeDone;
                    ResetEvent(writeDone);
                    writes = WriteFile(h, out.data(), DWORD(out.size()), nullptr, &writing) || GetLastError() == ERROR_IO_PENDING;
                    sent = want; sentAt = now;
                }
            }
            DWORD n = 0;
            if (writes) { CancelIoEx(h, &writing); GetOverlappedResult(h, &writing, &n, TRUE); }
            CloseHandle(readDone); CloseHandle(writeDone);
        }
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        Sleep(1000);                            // (one that can't be opened is not tried again at once)
        std::lock_guard guard(d.lock);
        d.used = d.ready = false; d.pad = {}; d.motors = 0; d.path.clear();
    }

    // Programs that turn the DualSense into an Xbox controller: then it would be there twice, and every button count double
    inline bool Converted()
    {
        char t[2048] = {};                      // Steam tells so the games it does this for
        if (GetEnvironmentVariableA("SDL_GAMECONTROLLER_IGNORE_DEVICES", t, sizeof(t)))
        {
            for (char& c : t) c = char(tolower((unsigned char)c));
            if (strstr(t, "0x054c/0x0ce6")) return true;
        }
        bool found = false;
        HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (s == INVALID_HANDLE_VALUE) return false;
        PROCESSENTRY32W e{}; e.dwSize = sizeof(e);
        for (BOOL more = Process32FirstW(s, &e); more && !found; more = Process32NextW(s, &e))
            for (const wchar_t* n : { L"DS4Windows.exe", L"DSX.exe", L"DualSenseX.exe" }) if (!_wcsicmp(e.szExeFile, n)) found = true;
        CloseHandle(s);
        return found;
    }

    inline std::vector<std::wstring> Paths()
    {
        std::vector<std::wstring> v;
        UINT n = 0;
        if (GetRawInputDeviceList(nullptr, &n, sizeof(RAWINPUTDEVICELIST)) || !n) return v;
        std::vector<RAWINPUTDEVICELIST> list(n + 8);
        n = UINT(list.size());
        const UINT got = GetRawInputDeviceList(list.data(), &n, sizeof(RAWINPUTDEVICELIST));
        if (got == UINT(-1)) return v;
        for (UINT i = 0; i < got; i++)
        {
            if (list[i].dwType != RIM_TYPEHID) continue;
            RID_DEVICE_INFO info{}; info.cbSize = sizeof(info);
            UINT size = sizeof(info);
            if (GetRawInputDeviceInfoW(list[i].hDevice, RIDI_DEVICEINFO, &info, &size) == UINT(-1)) continue;
            if (info.hid.dwVendorId != SONY || (info.hid.dwProductId != PAD && info.hid.dwProductId != EDGE) || info.hid.usUsagePage != 1 || info.hid.usUsage != 5) continue;
            wchar_t name[512] = {};
            size = 511;
            if (GetRawInputDeviceInfoW(list[i].hDevice, RIDI_DEVICENAME, name, &size) != UINT(-1) && name[0]) v.push_back(name);
        }
        return v;
    }

    // Looks for controllers every other second, in a thread of its own; called as often as you like
    inline void Start()
    {
        static std::once_flag once;
        // (a motor that runs when the program ends would run on)
        std::call_once(once, [] { atexit([] { bool on = false; for (Device& d : g_devices) if (d.motors.exchange(0)) on = true; if (on) Sleep(60); }); std::thread([]
        {
            if (!HidDll().There()) return;
            for (;; Sleep(2000))
            {
                const auto paths = Paths();
                if (paths.empty() || Converted()) continue;
                for (const auto& path : paths)
                {
                    Device* place = nullptr;
                    bool known = false;
                    for (Device& d : g_devices)
                    {
                        std::lock_guard guard(d.lock);
                        if (d.used && d.path == path) known = true;
                        else if (!d.used && !place) place = &d;
                    }
                    if (known || !place) continue;
                    { std::lock_guard guard(place->lock); place->used = true; place->path = path; }
                    std::thread([place] { Follow(*place); }).detach();
                }
            }
        }).detach(); });
    }

    // The state of one of them, 0 to kMost - 1. false: not there
    inline bool Read(int i, controls::Pad& pad, uint32_t& packet, bool* bluetooth = nullptr)
    {
        Device& d = g_devices[i];
        std::lock_guard guard(d.lock);
        if (!d.ready) return false;
        pad = d.pad; packet = d.packet;
        if (bluetooth) *bluetooth = d.bluetooth;
        return true;
    }
    inline void Rumble(int i, uint16_t left, uint16_t right) { g_devices[i].motors = uint32_t(left >> 8) << 8 | right >> 8; }
}
#endif
