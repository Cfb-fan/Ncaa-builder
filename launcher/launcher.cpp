// NCAA 14 launcher: pick a scorebug mod (or none) and start bin\ncaa14.exe.
// Personal project; not for redistribution.
//
// Lists every folder in ncaa14_data\mods that holds overlays (*.ovl, built by mods\build_mod.py) or whole archives (*.ast). A folder's display
// name is the first line of its mod.txt, or the folder name. The choice is passed to the game as NCAA_MODS (read by
// runtime_latest\fs.cpp) and remembered in launcher.ini. The game's log goes to run_log.txt, as with run.bat.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <algorithm>
#include <iterator>
#include <utility>

namespace
{
    struct Mod { std::wstring folder, name; };   // folder empty = no mod

    std::wstring g_dir;          // folder of this exe (bin\)
    std::vector<Mod> g_mods;
    HWND g_list, g_play, g_status, g_fps, g_fast, g_res, g_aa, g_air, g_mirror, g_first, g_borderless, g_online, g_code, g_school;
    HFONT g_font, g_title;

    enum { ID_LIST = 100, ID_PLAY, ID_QUIT, ID_LOG, ID_FPS, ID_FAST, ID_RES, ID_AA, ID_BORDERLESS, ID_ONLINE, ID_CODE, ID_HOST, ID_SCHOOL, ID_HOWTO, ID_GET, ID_BUILDER, ID_CONTROLS, ID_FIRST, ID_EDITOR, ID_AIR, ID_MIRROR };

    // without any mods the list is one line high, and below it stands how to get some
    bool NoMods() { return g_mods.size() < 2; }
    std::wstring Builder() { return g_dir.substr(0, g_dir.find_last_of(L"\\/")) + L"\\NCAA Builder.exe"; }

    // the most frames per second (NCAA_HZ; drawing only)
    struct Rate { int fps; const wchar_t *text, *hz; };
    const Rate kRates[] = { { 60, L"60 fps", nullptr }, { 120, L"Up to 120 fps (experimental)", L"120" }, { 165, L"Up to 165 fps (experimental)", L"165" } };

    // how large the game is drawn (NCAA_SCALE, times 1280x720)
    struct Res { int height; const wchar_t *text, *scale; };
    const Res kRes[] = { { 720, L"720p (original)", L"1" }, { 1080, L"1080p", L"1.5" }, { 1440, L"1440p", L"2" } };

    std::wstring Path(const std::wstring& rel) { return g_dir + L"\\" + rel; }
    bool Exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

    std::wstring ReadFirstLine(const std::wstring& p)
    {
        HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return L"";
        char buf[2048] = {};
        DWORD n = 0;
        ReadFile(f, buf, sizeof(buf) - 1, &n, nullptr);
        CloseHandle(f);
        std::string s(buf, n);
        if (s.size() >= 3 && (unsigned char)s[0] == 0xEF) s = s.substr(3);   // UTF-8 BOM
        s = s.substr(0, s.find_first_of("\r\n"));
        int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
        std::wstring w(len, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), len);
        return w;
    }

    void FindMods()
    {
        g_mods.clear();
        g_mods.push_back({ L"", L"Original game (no mod)" });
        std::vector<Mod> found;
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(Path(L"ncaa14_data\\mods\\*").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
                std::wstring dir = Path(L"ncaa14_data\\mods\\") + fd.cFileName;
                WIN32_FIND_DATAW od;
                HANDLE o = FindFirstFileW((dir + L"\\*.ovl").c_str(), &od);
                if (o == INVALID_HANDLE_VALUE) o = FindFirstFileW((dir + L"\\*.ast").c_str(), &od);
                if (o == INVALID_HANDLE_VALUE) continue;
                FindClose(o);
                std::wstring name = ReadFirstLine(dir + L"\\mod.txt");
                found.push_back({ fd.cFileName, name.empty() ? fd.cFileName : name });
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        std::sort(found.begin(), found.end(), [](const Mod& a, const Mod& b) { return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; });
        g_mods.insert(g_mods.end(), found.begin(), found.end());
    }

    // The FCS schools the chosen mod can make a full team for Dynasty, one at a time (mods\\fcs_dynasty.py; the game reads NCAA_FCS)
    std::vector<std::pair<int, std::wstring>> g_schools;    // team id, name
    void FillSchools()
    {
        const int sel = int(SendMessageW(g_list, LB_GETCURSEL, 0, 0));
        g_schools.assign(1, { 0, L"None" });
        if (sel > 0 && sel < int(g_mods.size()))
        {
            HANDLE f = CreateFileW(Path(L"ncaa14_data\\mods\\" + g_mods[sel].folder + L"\\fcs_dynasty.bin").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
            if (f != INVALID_HANDLE_VALUE)
            {
                struct { char magic[8]; DWORD count; } head{};
                struct { DWORD team, offset, size; char name[36]; } s{};
                DWORD n = 0;
                if (ReadFile(f, &head, sizeof(head), &n, nullptr) && n == sizeof(head) && !memcmp(head.magic, "NCAAFCS1", 8))
                    for (DWORD i = 0; i < head.count && i < 512 && ReadFile(f, &s, sizeof(s), &n, nullptr) && n == sizeof(s); i++)
                    {
                        std::wstring name;
                        for (char c : s.name) { if (!c) break; name += wchar_t((unsigned char)c); }     // Latin-1
                        g_schools.push_back({ int(s.team), name });
                    }
                CloseHandle(f);
            }
        }
        std::sort(g_schools.begin() + 1, g_schools.end(), [](const auto& a, const auto& b) { return _wcsicmp(a.second.c_str(), b.second.c_str()) < 0; });
        const int want = int(GetPrivateProfileIntW(L"launcher", L"fcs", 0, Path(L"launcher.ini").c_str()));
        int pick = 0;
        SendMessageW(g_school, CB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < g_schools.size(); i++)
        {
            SendMessageW(g_school, CB_ADDSTRING, 0, LPARAM(g_schools[i].second.c_str()));
            if (g_schools[i].first == want) pick = int(i);
        }
        SendMessageW(g_school, CB_SETCURSEL, pick, 0);
        EnableWindow(g_school, g_schools.size() > 1);
    }

    // The join code from the league's host (online\\accounts.py): NCAA14/address:port/name/32 hex digits. It is a password, so
    // it goes into the file the game reads and not into launcher.ini, and the box shows dots.
    std::wstring CodeFile() { return Path(L"ncaa14_data\\online.txt"); }
    std::wstring TypedCode()
    {
        wchar_t t[512] = {};
        GetWindowTextW(g_code, t, 512);
        std::wstring c = t;
        const wchar_t* blank = L" \t\r\n";
        const size_t a = c.find_first_not_of(blank);
        return a == std::wstring::npos ? L"" : c.substr(a, c.find_last_not_of(blank) - a + 1);
    }
    // What is wrong with an address others should connect to (IPv4 or a name, maybe with :port); empty when it can work.
    // Windows takes "1234" for 0.0.4.210, so a slip like that gave a code that led nowhere.
    std::wstring AddressProblem(std::wstring a)
    {
        const wchar_t* digits = L"0123456789";
        if (a.empty()) return L"The address is missing.";
        if (std::count(a.begin(), a.end(), L':') > 1) return L"That is an IPv6 address (the long kind with colons). It doesn't work here, the IPv4 address is needed.";
        if (const size_t p = a.find(L':'); p != std::wstring::npos)
        {
            const std::wstring port = a.substr(p + 1);
            if (port.empty() || port.size() > 5 || port.find_first_not_of(digits) != std::wstring::npos || _wtoi(port.c_str()) < 1 || _wtoi(port.c_str()) > 65535)
                return L"The part after the colon is not a port number.";
            a.resize(p);
        }
        std::vector<std::wstring> part(1);
        for (wchar_t c : a) if (c == L'.') part.emplace_back(); else part.back() += c;
        for (const auto& s : part) if (s.empty()) return L"\"" + a + L"\" is not a complete address.";
        const bool number = wcschr(digits, part.back()[0]) != nullptr;     // the last part of a name starts with a letter
        if (!number) return part.size() > 1 ? L"" : L"\"" + a + L"\" is not an address others can find.";
        if (part.size() != 4) return L"\"" + a + L"\" is not a complete address.";
        int v[4];
        for (int i = 0; i < 4; i++)
        {
            if (part[i].size() > 3 || part[i].find_first_not_of(digits) != std::wstring::npos || (v[i] = _wtoi(part[i].c_str())) > 255)
                return L"\"" + a + L"\" is not a real address: each of the four numbers goes from 0 to 255.";
            if (part[i].size() > 1 && part[i][0] == L'0') return L"\"" + a + L"\" is not a real address: a number can't start with 0.";
        }
        if (v[0] == 127) return a + L" always means the PC it is used on, so your friend would look for the league on their own PC.";
        if (v[0] == 203 && v[1] == 0 && v[2] == 113) return a + L" is only the example, not your address.";
        if (v[0] == 0 || v[0] > 223 || (v[0] == 169 && v[1] == 254)) return a + L" is not an address others can connect to.";
        return L"";
    }
    // an address that only works inside one home network
    bool HomeOnly(const std::wstring& a)
    {
        int x = 0, y = 0, z = 0, w = 0;
        return swscanf(a.c_str(), L"%d.%d.%d.%d", &x, &y, &z, &w) == 4 && (x == 10 || (x == 192 && y == 168) || (x == 172 && y > 15 && y < 32));
    }
    std::wstring CodeAddress(const std::wstring& c) { return c.substr(7, c.find(L'/', 7) - 7); }     // of a code that passed GoodCode
    bool GoodCode(const std::wstring& c)
    {
        const size_t a = c.find(L'/'), b = c.find(L'/', a + 1), d = b == std::wstring::npos ? b : c.find(L'/', b + 1);
        if (d == std::wstring::npos || c.substr(0, a) != L"NCAA14") return false;
        const std::wstring where = c.substr(a + 1, b - a - 1), name = c.substr(b + 1, d - b - 1), key = c.substr(d + 1);
        const size_t p = where.rfind(L':');
        if (p == std::wstring::npos || !p) return false;
        const std::wstring port = where.substr(p + 1);
        const wchar_t* digits = L"0123456789";
        return !port.empty() && port.size() < 6 && port.find_first_not_of(digits) == std::wstring::npos && _wtoi(port.c_str()) > 0 && _wtoi(port.c_str()) < 65536 &&
            c.find_first_of(L" \t\r\n") == std::wstring::npos && !name.empty() && name.size() < 16 && key.size() == 32 && key.find_first_not_of(L"0123456789abcdef") == std::wstring::npos;
    }
    bool SaveCode(const std::wstring& c)
    {
        if (ReadFirstLine(CodeFile()) == c) return true;
        const std::string b = std::string(c.begin(), c.end()) + "\n"; // GoodCode and the check below: plain letters only
        HANDLE f = CreateFileW(CodeFile().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return false;
        DWORD n = 0;
        const bool ok = WriteFile(f, b.data(), DWORD(b.size()), &n, nullptr) && n == b.size();
        CloseHandle(f);
        return ok;
    }

    std::wstring Ini() { return Path(L"launcher.ini"); }
}
#include "host.h"
#include "controls.h"
namespace
{

    void Launch(HWND wnd)
    {
        int sel = int(SendMessageW(g_list, LB_GETCURSEL, 0, 0));
        if (sel < 0 || sel >= int(g_mods.size())) return;
        const Mod& m = g_mods[sel];
        if (!Exists(Path(L"ncaa14.exe")))
        {
            MessageBoxW(wnd, L"ncaa14.exe is missing from this folder.", L"NCAA 14", MB_ICONERROR);
            return;
        }
        // default.xex and disc.txt (where the disc image is) lie beside the exe in a folder made by NCAA Builder
        const bool built = Exists(Path(L"default.xex"));
        if (!built && !Exists(Path(L"..\\work\\disc\\default.xex")))
        {
            MessageBoxW(wnd, L"Can't find default.xex, the game's program from your disc. Run NCAA Builder again.", L"NCAA 14", MB_ICONERROR);
            return;
        }
        if (const std::wstring disc = ReadFirstLine(Path(L"disc.txt")); !disc.empty() && !Exists(disc))
        {
            MessageBoxW(wnd, (L"Your disc image isn't there any more:\n\n" + disc + L"\n\nPut it back, or choose it again in NCAA Builder and press Build.").c_str(), L"NCAA 14", MB_ICONERROR);
            return;
        }
        const bool online = SendMessageW(g_online, BM_GETCHECK, 0, 0) == BST_CHECKED;
        if (online)
        {
            const std::wstring code = TypedCode();
            const bool plain = std::all_of(code.begin(), code.end(), [](wchar_t c) { return c > 32 && c < 127; });
            const wchar_t* wrong = code.empty() ? L"Paste the join code you got from the league's host, or turn off Play online."
                : !plain || !GoodCode(code) ? L"That is not a complete join code. Copy the whole line from the host; it starts with NCAA14/."
                : CodeAddress(code).rfind(L"127.", 0) != 0 && !AddressProblem(CodeAddress(code)).empty() ? L"This join code leads nowhere: the host's address in it is wrong. Ask the host for a new code."
                : !SaveCode(code) ? L"Couldn't save the join code in ncaa14_data\\online.txt." : nullptr;
            if (wrong)
            {
                MessageBoxW(wnd, wrong, L"NCAA 14", MB_ICONINFORMATION);
                SetFocus(g_code);
                return;
            }
        }
        WritePrivateProfileStringW(L"launcher", L"online", online ? L"1" : L"0", Ini().c_str());
        WritePrivateProfileStringW(L"launcher", L"scorebug", m.folder.empty() ? L"-" : m.folder.c_str(), Ini().c_str());

        bool fps = SendMessageW(g_fps, BM_GETCHECK, 0, 0) == BST_CHECKED;
        WritePrivateProfileStringW(L"launcher", L"fps", fps ? L"1" : L"0", Ini().c_str());
        int rate = int(SendMessageW(g_fast, CB_GETCURSEL, 0, 0));
        if (rate < 0 || rate >= int(std::size(kRates))) rate = 0;
        WritePrivateProfileStringW(L"launcher", L"framerate", std::to_wstring(kRates[rate].fps).c_str(), Ini().c_str());

        int res = int(SendMessageW(g_res, CB_GETCURSEL, 0, 0));
        if (res < 0 || res >= int(std::size(kRes))) res = 1;
        WritePrivateProfileStringW(L"launcher", L"resolution", std::to_wstring(kRes[res].height).c_str(), Ini().c_str());

        bool aa = SendMessageW(g_aa, BM_GETCHECK, 0, 0) == BST_CHECKED;
        WritePrivateProfileStringW(L"launcher", L"antialiasing", aa ? L"1" : L"0", Ini().c_str());

        bool borderless = SendMessageW(g_borderless, BM_GETCHECK, 0, 0) == BST_CHECKED;
        WritePrivateProfileStringW(L"launcher", L"borderless", borderless ? L"1" : L"0", Ini().c_str());

        bool air = SendMessageW(g_air, BM_GETCHECK, 0, 0) == BST_CHECKED;
        WritePrivateProfileStringW(L"launcher", L"volumetric", air ? L"1" : L"0", Ini().c_str());
        bool mirror = SendMessageW(g_mirror, BM_GETCHECK, 0, 0) == BST_CHECKED;
        WritePrivateProfileStringW(L"launcher", L"reflections", mirror ? L"1" : L"0", Ini().c_str());

        bool first = SendMessageW(g_first, BM_GETCHECK, 0, 0) == BST_CHECKED;
        WritePrivateProfileStringW(L"launcher", L"firstperson", first ? L"1" : L"0", Ini().c_str());

        int school = int(SendMessageW(g_school, CB_GETCURSEL, 0, 0));
        school = school > 0 && school < int(g_schools.size()) ? g_schools[school].first : 0;
        if (g_schools.size() > 1) WritePrivateProfileStringW(L"launcher", L"fcs", std::to_wstring(school).c_str(), Ini().c_str());  // (a mod without them: keep the choice)

        // the child inherits our environment: set or clear NCAA_MODS, NCAA_FCS, NCAA_FPS, NCAA_HZ, NCAA_SCALE, NCAA_AA, NCAA_VOLUMETRIC, NCAA_REFLECTIONS, NCAA_FIRSTPERSON, NCAA_BORDERLESS and NCAA_ONLINE for it
        SetEnvironmentVariableW(L"NCAA_MODS", m.folder.empty() ? nullptr : m.folder.c_str());
        SetEnvironmentVariableW(L"NCAA_FCS", school ? std::to_wstring(school).c_str() : nullptr);
        SetEnvironmentVariableW(L"NCAA_FPS", fps ? L"1" : nullptr);
        SetEnvironmentVariableW(L"NCAA_HZ", kRates[rate].hz);
        SetEnvironmentVariableW(L"NCAA_SCALE", kRes[res].scale);
        SetEnvironmentVariableW(L"NCAA_AA", aa ? L"1" : L"0");
        SetEnvironmentVariableW(L"NCAA_VOLUMETRIC", air ? L"1" : L"0");
        SetEnvironmentVariableW(L"NCAA_REFLECTIONS", mirror ? L"1" : L"0");
        SetEnvironmentVariableW(L"NCAA_FIRSTPERSON", first ? L"1" : nullptr);
        SetEnvironmentVariableW(L"NCAA_BORDERLESS", borderless ? L"1" : nullptr);
        SetEnvironmentVariableW(L"NCAA_ONLINE", online ? L"1" : nullptr);   // the game takes the server and player from the join code

        SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
        HANDLE log = CreateFileW(Path(L"run_log.txt").c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, nullptr);
        STARTUPINFOW si{ sizeof(si) };
        if (log != INVALID_HANDLE_VALUE)
        {
            si.dwFlags = STARTF_USESTDHANDLES;
            si.hStdOutput = si.hStdError = log;
            si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        }
        std::wstring cmd = L"\"" + Path(L"ncaa14.exe") + (built ? L"\" default.xex" : L"\" ..\\work\\disc\\default.xex");
        PROCESS_INFORMATION pi{};
        BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, log != INVALID_HANDLE_VALUE, CREATE_NO_WINDOW,
                                 nullptr, g_dir.c_str(), &si, &pi);
        if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
        if (!ok)
        {
            MessageBoxW(wnd, L"Couldn't start ncaa14.exe.", L"NCAA 14", MB_ICONERROR);
            return;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        DestroyWindow(wnd);   // the game runs on its own; its log is in run_log.txt
    }

    // the team editor (editor\editor.py): in the project beside bin, in a game made by NCAA Builder among the sources it was built from
    std::wstring EditorDir()
    {
        for (const wchar_t* p : { L"..\\editor", L"..\\build\\source\\editor" })
            if (Exists(Path(p) + L"\\editor.py")) return Path(p);
        return L"";
    }
    void OpenEditor(HWND wnd)
    {
        const std::wstring python = Python(), dir = EditorDir();
        if (python.empty()) { MessageBoxW(wnd, L"The team editor needs Python 3. Install it from python.org, then try again.", L"NCAA 14", MB_ICONINFORMATION); return; }
        std::wstring cmd = L"\"" + python + L"\" -B editor.py";
        STARTUPINFOW si{ sizeof(si) };
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi))
        {
            MessageBoxW(wnd, L"Couldn't start the team editor.", L"NCAA 14", MB_ICONERROR);
            return;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        SetWindowTextW(g_status, L"The team editor opens in a window of its own.");
    }

    void Layout(HWND wnd)
    {
        RECT r; GetClientRect(wnd, &r);
        UINT dpi = GetDpiForWindow(wnd);
        auto S = [&](int v) { return MulDiv(v, int(dpi), 96); };
        int w = r.right, h = r.bottom, pad = S(16), bh = S(34), bw = S(110);
        MoveWindow(GetDlgItem(wnd, 1), pad, pad, w - 2 * pad, S(30), TRUE);
        MoveWindow(GetDlgItem(wnd, 2), pad, pad + S(32), w - 2 * pad, S(20), TRUE);
        const int space = h - pad * 4 - bh - S(60) - S(306), line = NoMods() ? S(33) : space;
        MoveWindow(g_list, pad, pad + S(60), w - 2 * pad, line, TRUE);
        MoveWindow(GetDlgItem(wnd, ID_HOWTO), pad, pad + S(60) + line + S(10), w - 2 * pad, std::max(0, space - line - S(46)), TRUE);
        MoveWindow(GetDlgItem(wnd, ID_GET), pad, pad + S(60) + space - S(29), S(170), S(29), TRUE);
        MoveWindow(GetDlgItem(wnd, ID_BUILDER), pad + S(178), pad + S(60) + space - S(29), S(170), S(29), TRUE);
        MoveWindow(GetDlgItem(wnd, 5), pad, h - pad * 2 - bh - S(301), S(156), S(24), TRUE);
        MoveWindow(g_school, pad + S(156), h - pad * 2 - bh - S(306), S(210), S(330), TRUE);
        MoveWindow(GetDlgItem(wnd, 3), pad, h - pad * 2 - bh - S(267), S(90), S(24), TRUE);
        MoveWindow(g_res, pad + S(90), h - pad * 2 - bh - S(272), S(130), S(200), TRUE);   // (the height includes the open list)
        MoveWindow(GetDlgItem(wnd, ID_CONTROLS), w - pad - S(130), h - pad * 2 - bh - S(273), S(130), S(29), TRUE);
        MoveWindow(g_first, pad, h - pad * 2 - bh - S(204), w - 2 * pad, S(24), TRUE);
        MoveWindow(g_mirror, pad, h - pad * 2 - bh - S(180), w - 2 * pad, S(24), TRUE);
        MoveWindow(g_air, pad, h - pad * 2 - bh - S(156), w - 2 * pad, S(24), TRUE);
        MoveWindow(g_borderless, pad, h - pad * 2 - bh - S(132), w - 2 * pad, S(24), TRUE);
        MoveWindow(g_aa, pad, h - pad * 2 - bh - S(108), w - 2 * pad, S(24), TRUE);
        MoveWindow(g_fps, pad, h - pad * 2 - bh - S(84), w - 2 * pad, S(24), TRUE);
        MoveWindow(GetDlgItem(wnd, 6), pad, h - pad * 2 - bh - S(233), S(90), S(24), TRUE);
        const bool editor = GetDlgItem(wnd, ID_EDITOR) != nullptr;
        MoveWindow(g_fast, pad + S(90), h - pad * 2 - bh - S(238), editor ? std::min(S(240), w - 2 * pad - S(228)) : S(240), S(200), TRUE);
        MoveWindow(GetDlgItem(wnd, ID_EDITOR), w - pad - S(130), h - pad * 2 - bh - S(239), S(130), S(29), TRUE);
        MoveWindow(g_online, pad, h - pad * 2 - bh - S(60), w - 2 * pad - S(138), S(24), TRUE);
        MoveWindow(GetDlgItem(wnd, ID_HOST), w - pad - S(130), h - pad * 2 - bh - S(65), S(130), S(29), TRUE);
        MoveWindow(GetDlgItem(wnd, 4), pad + S(18), h - pad * 2 - bh - S(29), S(72), S(22), TRUE);
        MoveWindow(g_code, pad + S(90), h - pad * 2 - bh - S(32), w - 2 * pad - S(90), S(26), TRUE);
        MoveWindow(g_play, w - pad - bw, h - pad - bh, bw, bh, TRUE);
        MoveWindow(GetDlgItem(wnd, ID_QUIT), w - 2 * pad - 2 * bw + S(8), h - pad - bh, bw - S(8), bh, TRUE);
        MoveWindow(GetDlgItem(wnd, ID_LOG), pad, h - pad - bh, bw + S(20), bh, TRUE);
    }

    void MakeFonts(HWND wnd)
    {
        if (g_font) DeleteObject(g_font);
        if (g_title) DeleteObject(g_title);
        UINT dpi = GetDpiForWindow(wnd);
        NONCLIENTMETRICSW nm{ sizeof(nm) };
        SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(nm), &nm, 0, dpi);
        LOGFONTW lf = nm.lfMessageFont;
        lf.lfHeight = -MulDiv(11, int(dpi), 72);
        g_font = CreateFontIndirectW(&lf);
        lf.lfHeight = -MulDiv(16, int(dpi), 72); lf.lfWeight = FW_SEMIBOLD;
        g_title = CreateFontIndirectW(&lf);
        for (HWND c = GetWindow(wnd, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
            SendMessageW(c, WM_SETFONT, WPARAM(GetDlgCtrlID(c) == 1 ? g_title : g_font), TRUE);
        SendMessageW(g_list, LB_SETITEMHEIGHT, 0, MulDiv(28, int(dpi), 96));
    }

    LRESULT CALLBACK WndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        switch (msg)
        {
        case WM_CREATE:
        {
            HINSTANCE hi = ((CREATESTRUCTW*)lp)->hInstance;
            CreateWindowW(L"STATIC", L"NCAA Football 14", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, wnd, HMENU(1), hi, nullptr);
            g_status = CreateWindowW(L"STATIC", L"Choose a scorebug or mod, then Play.", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, wnd, HMENU(2), hi, nullptr);
            g_list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", nullptr,
                                     WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                                     0, 0, 0, 0, wnd, HMENU(ID_LIST), hi, nullptr);
            g_play = CreateWindowW(L"BUTTON", L"Play", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 0, 0, 0, 0, wnd, HMENU(ID_PLAY), hi, nullptr);
            CreateWindowW(L"BUTTON", L"Quit", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, wnd, HMENU(ID_QUIT), hi, nullptr);
            g_first = CreateWindowW(L"BUTTON", L"First person: see through your player's eyes (F7 in game)", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 0, 0, wnd, HMENU(ID_FIRST), hi, nullptr);
            if (GetPrivateProfileIntW(L"launcher", L"firstperson", 0, Ini().c_str())) SendMessageW(g_first, BM_SETCHECK, BST_CHECKED, 0);
            g_air = CreateWindowW(L"BUTTON", L"Volumetric lighting: beams and haze (F10 in game)", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 0, 0, wnd, HMENU(ID_AIR), hi, nullptr);
            if (GetPrivateProfileIntW(L"launcher", L"volumetric", 1, Ini().c_str())) SendMessageW(g_air, BM_SETCHECK, BST_CHECKED, 0);
            g_mirror = CreateWindowW(L"BUTTON", L"Ray traced reflections: helmets, wet field (Shift+F9)", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 0, 0, wnd, HMENU(ID_MIRROR), hi, nullptr);
            if (GetPrivateProfileIntW(L"launcher", L"reflections", 1, Ini().c_str())) SendMessageW(g_mirror, BM_SETCHECK, BST_CHECKED, 0);
            g_borderless = CreateWindowW(L"BUTTON", L"Borderless full screen (Alt+Enter in game switches)", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 0, 0, wnd, HMENU(ID_BORDERLESS), hi, nullptr);
            if (GetPrivateProfileIntW(L"launcher", L"borderless", 0, Ini().c_str())) SendMessageW(g_borderless, BM_SETCHECK, BST_CHECKED, 0);
            g_aa = CreateWindowW(L"BUTTON", L"Anti-aliasing: smooth edges (F8 in game turns it on or off)", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 0, 0, wnd, HMENU(ID_AA), hi, nullptr);
            if (GetPrivateProfileIntW(L"launcher", L"antialiasing", 1, Ini().c_str())) SendMessageW(g_aa, BM_SETCHECK, BST_CHECKED, 0);
            g_fps = CreateWindowW(L"BUTTON", L"Show FPS counter (F9 in game turns it on or off)", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 0, 0, wnd, HMENU(ID_FPS), hi, nullptr);
            g_online = CreateWindowW(L"BUTTON", L"Play online with a join code", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 0, 0, wnd, HMENU(ID_ONLINE), hi, nullptr);
            CreateWindowW(L"BUTTON", L"Host a league...", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, wnd, HMENU(ID_HOST), hi, nullptr);
            CreateWindowW(L"STATIC", L"Join code", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, wnd, HMENU(4), hi, nullptr);
            g_code = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", ReadFirstLine(CodeFile()).c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_PASSWORD, 0, 0, 0, 0, wnd, HMENU(ID_CODE), hi, nullptr);
            SendMessageW(g_code, EM_SETLIMITTEXT, 400, 0);
            {
                const bool on = GetPrivateProfileIntW(L"launcher", L"online", 0, Ini().c_str()) != 0;
                SendMessageW(g_online, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
                EnableWindow(g_code, on);
            }
            CreateWindowW(L"STATIC", L"FCS school in Dynasty", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, wnd, HMENU(5), hi, nullptr);
            g_school = CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, 0, 0, 0, 0, wnd, HMENU(ID_SCHOOL), hi, nullptr);
            CreateWindowW(L"STATIC", L"Resolution", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, wnd, HMENU(3), hi, nullptr);
            g_res = CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST, 0, 0, 0, 0, wnd, HMENU(ID_RES), hi, nullptr);
            {
                int want = int(GetPrivateProfileIntW(L"launcher", L"resolution", 1080, Ini().c_str())), pick = 0;
                for (int i = 0; i < int(std::size(kRes)); i++)
                {
                    SendMessageW(g_res, CB_ADDSTRING, 0, LPARAM(kRes[i].text));
                    if (kRes[i].height == want) pick = i;
                }
                SendMessageW(g_res, CB_SETCURSEL, pick, 0);
            }
            CreateWindowW(L"BUTTON", L"Controls...", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, wnd, HMENU(ID_CONTROLS), hi, nullptr);
            if (!EditorDir().empty()) CreateWindowW(L"BUTTON", L"Team editor...", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, wnd, HMENU(ID_EDITOR), hi, nullptr);
            CreateWindowW(L"STATIC", L"Frame rate", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, wnd, HMENU(6), hi, nullptr);
            g_fast = CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST, 0, 0, 0, 0, wnd, HMENU(ID_FAST), hi, nullptr);
            {
                // (above60: how it was kept when 120 was the only choice)
                const int old = GetPrivateProfileIntW(L"launcher", L"above60", 0, Ini().c_str()) ? 120 : 60;
                const int want = int(GetPrivateProfileIntW(L"launcher", L"framerate", old, Ini().c_str()));
                int pick = 0;
                for (int i = 0; i < int(std::size(kRates)); i++)
                {
                    SendMessageW(g_fast, CB_ADDSTRING, 0, LPARAM(kRates[i].text));
                    if (kRates[i].fps == want) pick = i;
                }
                SendMessageW(g_fast, CB_SETCURSEL, pick, 0);
            }
            CreateWindowW(L"BUTTON", L"Open last log", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, wnd, HMENU(ID_LOG), hi, nullptr);
            FindMods();
            wchar_t last[260] = {};
            GetPrivateProfileStringW(L"launcher", L"scorebug", L"-", last, 260, Ini().c_str());
            int pick = 0;
            for (size_t i = 0; i < g_mods.size(); i++)
            {
                SendMessageW(g_list, LB_ADDSTRING, 0, LPARAM(g_mods[i].name.c_str()));
                if (!g_mods[i].folder.empty() && _wcsicmp(g_mods[i].folder.c_str(), last) == 0) pick = int(i);
            }
            SendMessageW(g_list, LB_SETCURSEL, pick, 0);
            FillSchools();
            if (NoMods())
            {
                SetWindowTextW(g_status, L"No mods yet: this is the game as it is on the disc.");
                CreateWindowW(L"STATIC", L"To get the 2026 season, rosters and FCS schools:\n"
                                         L"1. Download College Football Revamped V21 for Xbox 360, the set with the new ESPN scorebug. Put all its files in one folder.\n"
                                         L"2. In NCAA Builder press \"Add mods...\" and choose qkl_boot.ast in that folder.",
                              WS_CHILD | WS_VISIBLE | SS_NOPREFIX, 0, 0, 0, 0, wnd, HMENU(ID_HOWTO), hi, nullptr);
                CreateWindowW(L"BUTTON", L"Download page", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, wnd, HMENU(ID_GET), hi, nullptr);
                if (Exists(Builder())) CreateWindowW(L"BUTTON", L"Open NCAA Builder", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, wnd, HMENU(ID_BUILDER), hi, nullptr);
            }
            if (GetPrivateProfileIntW(L"launcher", L"fps", 0, Ini().c_str())) SendMessageW(g_fps, BM_SETCHECK, BST_CHECKED, 0);
            MakeFonts(wnd);
            Layout(wnd);
            SetFocus(g_list);
            return 0;
        }
        case WM_MEASUREITEM:
            ((MEASUREITEMSTRUCT*)lp)->itemHeight = MulDiv(28, int(GetDpiForWindow(wnd)), 96);
            return TRUE;
        case WM_DRAWITEM:
        {
            auto* d = (DRAWITEMSTRUCT*)lp;
            if (d->itemID == UINT(-1)) return TRUE;
            bool sel = d->itemState & ODS_SELECTED;
            FillRect(d->hDC, &d->rcItem, GetSysColorBrush(sel ? COLOR_HIGHLIGHT : COLOR_WINDOW));
            SetBkMode(d->hDC, TRANSPARENT);
            SetTextColor(d->hDC, GetSysColor(sel ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
            SelectObject(d->hDC, g_font);
            RECT t = d->rcItem; t.left += MulDiv(10, int(GetDpiForWindow(wnd)), 96);
            const std::wstring& s = g_mods[d->itemID].name;
            DrawTextW(d->hDC, s.c_str(), int(s.size()), &t, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            if (d->itemState & ODS_FOCUS) DrawFocusRect(d->hDC, &d->rcItem);
            return TRUE;
        }
        case WM_COMMAND:
            if (LOWORD(wp) == ID_PLAY || LOWORD(wp) == IDOK || (LOWORD(wp) == ID_LIST && HIWORD(wp) == LBN_DBLCLK)) Launch(wnd);   // IDOK: Enter
            else if (LOWORD(wp) == ID_QUIT || LOWORD(wp) == IDCANCEL) DestroyWindow(wnd);   // IDCANCEL: Esc
            else if (LOWORD(wp) == ID_ONLINE)
            {
                const bool on = SendMessageW(g_online, BM_GETCHECK, 0, 0) == BST_CHECKED;
                EnableWindow(g_code, on);
                if (on && TypedCode().empty()) SetFocus(g_code);
            }
            else if (LOWORD(wp) == ID_LIST && HIWORD(wp) == LBN_SELCHANGE) FillSchools();
            else if (LOWORD(wp) == ID_HOST) OpenHost(wnd);
            else if (LOWORD(wp) == ID_CONTROLS) OpenControls(wnd);
            else if (LOWORD(wp) == ID_EDITOR) OpenEditor(wnd);
            else if (LOWORD(wp) == ID_GET) ShellExecuteW(wnd, L"open", L"https://www.collegefootballrevamped.com/", nullptr, nullptr, SW_SHOWNORMAL);
            else if (LOWORD(wp) == ID_BUILDER)
            {
                const std::wstring b = Builder();
                if (INT_PTR(ShellExecuteW(wnd, L"open", b.c_str(), nullptr, b.substr(0, b.find_last_of(L'\\')).c_str(), SW_SHOWNORMAL)) > 32) DestroyWindow(wnd);
            }
            else if (LOWORD(wp) == ID_LOG)
            {
                if (Exists(Path(L"run_log.txt"))) ShellExecuteW(wnd, L"open", Path(L"run_log.txt").c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                else MessageBoxW(wnd, L"No log yet: run_log.txt is written when the game runs.", L"NCAA 14", MB_ICONINFORMATION);
            }
            return 0;
        case WM_SIZE: Layout(wnd); return 0;
        case WM_DPICHANGED:
        {
            RECT* r = (RECT*)lp;
            SetWindowPos(wnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
            MakeFonts(wnd); Layout(wnd);
            return 0;
        }
        case WM_GETMINMAXINFO:
        {
            UINT dpi = GetDpiForWindow(wnd);
            ((MINMAXINFO*)lp)->ptMinTrackSize = { MulDiv(414, int(dpi), 96), MulDiv(NoMods() ? 712 : 632, int(dpi), 96) };
            return 0;
        }
        case WM_CTLCOLORSTATIC:
            SetBkMode(HDC(wp), TRANSPARENT);
            return LRESULT(GetSysColorBrush(COLOR_WINDOW));
        case WM_DESTROY: PostQuitMessage(0); return 0;
        }
        return DefWindowProcW(wnd, msg, wp, lp);
    }
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int show)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    g_dir = exe;
    g_dir = g_dir.substr(0, g_dir.find_last_of(L"\\/"));

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc; wc.hInstance = hi; wc.lpszClassName = L"NCAA14Launcher";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassW(&wc);
    UINT dpi = GetDpiForSystem();
    HWND wnd = CreateWindowW(wc.lpszClassName, L"NCAA 14 Launcher", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                             MulDiv(460, int(dpi), 96), MulDiv(712, int(dpi), 96), nullptr, nullptr, hi, nullptr);
    ShowWindow(wnd, show);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0))
    {
        if (ControlsKey(m)) continue;
        if (g_controls && IsDialogMessageW(g_controls, &m)) continue;
        if (g_host && IsDialogMessageW(g_host, &m)) continue;
        if (IsDialogMessageW(wnd, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
