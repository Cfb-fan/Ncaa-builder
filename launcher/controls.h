// The "Controls" window of the launcher: which button of the player's controller, and which key, is which button of the game. Included by
// launcher.cpp. It writes ncaa14_data\controls.txt, which the game reads (runtime_latest\controls.cpp), also while it runs.
#include "../runtime_latest/controls.h"
#include "../runtime_latest/dualsense.h"

namespace
{
    using controls::kCount;
    using controls::kControls;
    enum { ID_PADCELL = 300, ID_KEYCELL = 340, ID_MENUS = 380, ID_USUAL, ID_SAVE, ID_PADSTATE, ID_HINT };
    HWND g_controls;
    HFONT g_controlsFont, g_controlsBold;
    controls::Layout g_layout;                  // as shown
    int g_ask = -1;                             // the cell that waits for a button or key; -1: none
    uint32_t g_rest = 0;                        // what was already pressed then: counts after it was let go
    ULONGLONG g_askUntil = 0;
    bool g_padThere = false, g_sony = false;    // a controller is connected; and it is a DualSense: its buttons have other names

    // how the rows stand in the window: two columns, buttons left, sticks and D-pad right
    const int kRows[2][12] = {
        { controls::A, controls::B, controls::X, controls::Y, controls::LB, controls::RB, controls::LT, controls::RT, controls::START, controls::BACK, controls::LS, controls::RS },
        { controls::LSUP, controls::LSDOWN, controls::LSLEFT, controls::LSRIGHT, controls::RSUP, controls::RSDOWN, controls::RSLEFT, controls::RSRIGHT,
          controls::UP, controls::DOWN, controls::LEFT, controls::RIGHT },
    };

    std::wstring ControlsFile() { return Path(L"ncaa14_data\\controls.txt"); }
    std::wstring Wide(const char* s) { return std::wstring(s, s + strlen(s)); }

    controls::Layout ReadLayout()
    {
        controls::Layout l;
        const std::wstring f = ControlsFile();
        for (int i = 0; i < kCount; i++)
        {
            wchar_t t[40] = {};
            const std::wstring name = Wide(kControls[i].name);
            GetPrivateProfileStringW(L"controller", name.c_str(), name.c_str(), t, 40, f.c_str());
            if (!wcscmp(t, L"NONE")) l.pad[i] = -1;
            for (int j = 0; j < kCount; j++) if (Wide(kControls[j].name) == t) l.pad[i] = j;
            const int k = int(GetPrivateProfileIntW(L"keyboard", name.c_str(), kControls[i].key, f.c_str()));
            if (k >= 0 && k < 256) l.key[i] = k;
        }
        l.menus = GetPrivateProfileIntW(L"options", L"menus", 0, f.c_str()) != 0;
        return l;
    }
    // Only what differs from the usual is written; nothing does: no file
    bool WriteLayout(const controls::Layout& l)
    {
        std::string pad, key;
        for (int i = 0; i < kCount; i++)
        {
            if (l.pad[i] != i) pad += std::string(kControls[i].name) + "=" + (l.pad[i] < 0 ? "NONE" : kControls[l.pad[i]].name) + "\r\n";
            if (l.key[i] != kControls[i].key) key += std::string(kControls[i].name) + "=" + std::to_string(l.key[i]) + "\r\n";
        }
        if (pad.empty() && key.empty() && !l.menus) return DeleteFileW(ControlsFile().c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
        const std::string b = "; Made by \"Controls\" in the launcher: the game's button = yours\r\n[controller]\r\n" + pad + "[keyboard]\r\n" + key + "[options]\r\nmenus=" + (l.menus ? "1" : "0") + "\r\n";
        CreateDirectoryW(Path(L"ncaa14_data").c_str(), nullptr);
        HANDLE f = CreateFileW(ControlsFile().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return false;
        DWORD n = 0;
        const bool ok = WriteFile(f, b.data(), DWORD(b.size()), &n, nullptr) && n == b.size();
        CloseHandle(f);
        return ok;
    }

    // a key's name as it is printed on this keyboard
    std::wstring KeyName(int vk)
    {
        if (!vk) return L"-";
        switch (vk)         // Windows calls these by their numpad twins, or not at all
        {
        case VK_UP: return L"Arrow up"; case VK_DOWN: return L"Arrow down"; case VK_LEFT: return L"Arrow left"; case VK_RIGHT: return L"Arrow right";
        case VK_PRIOR: return L"Page up"; case VK_NEXT: return L"Page down"; case VK_HOME: return L"Home"; case VK_END: return L"End";
        case VK_INSERT: return L"Insert"; case VK_DELETE: return L"Delete"; case VK_RETURN: return L"Enter"; case VK_ESCAPE: return L"Esc";
        case VK_BACK: return L"Backspace"; case VK_TAB: return L"Tab"; case VK_SPACE: return L"Space"; case VK_SHIFT: return L"Shift"; case VK_CONTROL: return L"Ctrl";
        case VK_DIVIDE: return L"Num /"; case VK_PAUSE: return L"Pause";
        }
        if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return L"Num " + std::to_wstring(vk - VK_NUMPAD0);
        wchar_t t[64] = {};
        const UINT scan = MapVirtualKeyW(UINT(vk), MAPVK_VK_TO_VSC);
        if (scan && GetKeyNameTextW(LONG(scan << 16), t, 64) > 0) return t;
        return L"Key " + std::to_wstring(vk);
    }
    // Windows keeps these for itself, or the game does (F7 to F12, Alt+Enter)
    bool KeyAllowed(int vk) { return vk > 7 && vk < 256 && vk != VK_MENU && vk != VK_LWIN && vk != VK_RWIN && vk != VK_APPS && !(vk >= VK_F7 && vk <= VK_F12) && vk != VK_CAPITAL && vk != VK_NUMLOCK && vk != VK_SNAPSHOT; }

    // every connected controller counts, so the player can take any of them
    uint32_t PadDown()
    {
        typedef DWORD(WINAPI* GetState)(DWORD, void*);
        static const GetState get = []() -> GetState
        {
            for (const wchar_t* n : { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" })
                if (HMODULE m = LoadLibraryW(n)) if (auto f = (GetState)(void*)GetProcAddress(m, "XInputGetState")) return f;
            return nullptr;
        }();
        uint32_t down = 0;
        g_padThere = false;
        if (get) for (DWORD i = 0; i < 4; i++)
        {
            struct { DWORD packet; controls::Pad pad; } s{};
            if (get(i, &s)) continue;
            g_padThere = true;
            for (int c = 0; c < kCount; c++) if (controls::Down(s.pad, c)) down |= 1u << c;
        }
        g_sony = false;
        const bool xbox = g_padThere;
        dualsense::Start();
        for (int i = 0; i < dualsense::kMost; i++)
        {
            controls::Pad pad; uint32_t packet;
            if (!dualsense::Read(i, pad, packet)) continue;
            g_padThere = true; g_sony = !xbox;
            for (int c = 0; c < kCount; c++) if (controls::Down(pad, c)) down |= 1u << c;
        }
        return down;
    }

    void ShowCells()
    {
        for (int i = 0; i < kCount; i++)
        {
            SetDlgItemTextW(g_controls, ID_PADCELL + i, g_ask == ID_PADCELL + i ? L"Press..." : g_layout.pad[i] < 0 ? L"-" : g_sony ? dualsense::kNames[g_layout.pad[i]] : kControls[g_layout.pad[i]].text);
            SetDlgItemTextW(g_controls, ID_KEYCELL + i, g_ask == ID_KEYCELL + i ? L"Press..." : KeyName(g_layout.key[i]).c_str());
        }
        SendDlgItemMessageW(g_controls, ID_MENUS, BM_SETCHECK, g_layout.menus ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    void ShowPad()
    {
        static bool sony = false;
        if (sony != g_sony) { sony = g_sony; ShowCells(); }
        const wchar_t* t = g_sony ? L"DualSense connected." : g_padThere ? L"Controller connected." : L"No controller found. Connect it to change its buttons.";
        wchar_t now[100] = {};
        GetDlgItemTextW(g_controls, ID_PADSTATE, now, 100);
        if (wcscmp(now, t)) { SetDlgItemTextW(g_controls, ID_PADSTATE, t); InvalidateRect(g_controls, nullptr, TRUE); }
    }
    void Ask(int cell)
    {
        g_ask = cell;
        g_rest = PadDown();
        g_askUntil = GetTickCount64() + 8000;
        ShowCells();
        SetFocus(g_controls);
    }
    // What had this button or key until now gets the one that is given up for it, so none is lost and none does two things
    void Give(int (&map)[kCount], int cell, int value)
    {
        const int before = map[cell];
        for (int i = 0; i < kCount; i++) if (i != cell && map[i] == value) map[i] = before;
        map[cell] = value;
        g_ask = -1;
        ShowCells();
    }
    bool Changed() { const controls::Layout s = ReadLayout(); return memcmp(s.pad, g_layout.pad, sizeof(s.pad)) || memcmp(s.key, g_layout.key, sizeof(s.key)) || s.menus != g_layout.menus; }

    // Keys go to the waiting cell before the dialog takes Enter, Tab, Esc and the arrows for itself (called for every message of the launcher)
    bool ControlsKey(const MSG& m)
    {
        if (!g_controls || g_ask < 0 || (m.hwnd != g_controls && !IsChild(g_controls, m.hwnd))) return false;
        if (m.message == WM_KEYUP || m.message == WM_SYSKEYUP || m.message == WM_CHAR) return true;
        if (m.message != WM_KEYDOWN && m.message != WM_SYSKEYDOWN) return false;
        if (g_ask >= ID_KEYCELL && !(m.lParam & (1 << 30)) && KeyAllowed(int(m.wParam))) Give(g_layout.key, g_ask - ID_KEYCELL, int(m.wParam));
        else if (g_ask < ID_KEYCELL && m.wParam == VK_ESCAPE) { g_ask = -1; ShowCells(); }
        return m.message == WM_KEYDOWN;                 // (Alt+F4 still closes the window)
    }

    void ControlsLayout(HWND wnd)
    {
        const int dpi = int(GetDpiForWindow(wnd));
        auto S = [&](int v) { return MulDiv(v, dpi, 96); };
        auto At = [&](int id, int x, int y, int cx, int cy) { MoveWindow(GetDlgItem(wnd, id), S(x), S(y), S(cx), S(cy), TRUE); };
        At(ID_HINT, 16, 12, 688, 40);
        for (int c = 0; c < 2; c++)
        {
            const int x = 16 + c * 352;
            At(10 + c * 3, x, 60, 112, 20); At(11 + c * 3, x + 116, 60, 112, 20); At(12 + c * 3, x + 232, 60, 104, 20);
            for (int r = 0; r < 12; r++)
            {
                const int i = kRows[c][r], y = 82 + r * 29;
                At(20 + i, x, y + 5, 114, 20); At(ID_PADCELL + i, x + 116, y, 112, 27); At(ID_KEYCELL + i, x + 232, y, 104, 27);
            }
        }
        At(ID_MENUS, 16, 438, 688, 24);
        At(ID_PADSTATE, 16, 478, 330, 22);
        At(ID_USUAL, 352, 472, 130, 32); At(IDCANCEL, 490, 472, 100, 32); At(ID_SAVE, 598, 472, 106, 32);
    }
    void ControlsFonts(HWND wnd)
    {
        NONCLIENTMETRICSW nm{ sizeof(nm) };
        const UINT dpi = GetDpiForWindow(wnd);
        SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(nm), &nm, 0, dpi);
        nm.lfMessageFont.lfHeight = -MulDiv(10, int(dpi), 72);
        HFONT f = CreateFontIndirectW(&nm.lfMessageFont);
        nm.lfMessageFont.lfWeight = FW_SEMIBOLD;
        HFONT b = CreateFontIndirectW(&nm.lfMessageFont);
        for (HWND c = GetWindow(wnd, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) SendMessageW(c, WM_SETFONT, WPARAM(GetDlgCtrlID(c) >= 10 && GetDlgCtrlID(c) < 16 ? b : f), TRUE);
        if (g_controlsFont) { DeleteObject(g_controlsFont); DeleteObject(g_controlsBold); }
        g_controlsFont = f; g_controlsBold = b;
    }

    // right-click on a cell: nothing at all for this button
    LRESULT CALLBACK CellProc(HWND cell, UINT msg, WPARAM wp, LPARAM lp)
    {
        const int id = GetDlgCtrlID(cell);
        if (msg == WM_RBUTTONUP)
        {
            g_ask = -1;
            if (id >= ID_KEYCELL) g_layout.key[id - ID_KEYCELL] = 0; else g_layout.pad[id - ID_PADCELL] = -1;
            ShowCells();
            return 0;
        }
        return CallWindowProcW((WNDPROC)GetWindowLongPtrW(cell, GWLP_USERDATA), cell, msg, wp, lp);
    }

    LRESULT CALLBACK ControlsProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        switch (msg)
        {
        case WM_CREATE:
        {
            HINSTANCE hi = ((CREATESTRUCTW*)lp)->hInstance;
            g_controls = wnd;
            g_ask = -1;
            g_layout = ReadLayout();
            auto Add = [&](const wchar_t* cls, const wchar_t* t, DWORD style, int id)
            { return CreateWindowW(cls, t, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, wnd, HMENU(INT_PTR(id)), hi, nullptr); };
            Add(L"STATIC", L"Click a box, then press the button or key you want to use. If it already does something else, the two trade places. Right-click a box to empty it.", 0, ID_HINT);
            for (int c = 0; c < 2; c++)
            {
                Add(L"STATIC", L"In the game", 0, 10 + c * 3);
                Add(L"STATIC", L"Controller", 0, 11 + c * 3);
                Add(L"STATIC", L"Keyboard", 0, 12 + c * 3);
                for (int i : kRows[c])
                {
                    Add(L"STATIC", kControls[i].text, 0, 20 + i);
                    for (int id : { ID_PADCELL + i, ID_KEYCELL + i })
                    {
                        HWND b = Add(L"BUTTON", L"", WS_TABSTOP, id);
                        SetWindowLongPtrW(b, GWLP_USERDATA, GetWindowLongPtrW(b, GWLP_WNDPROC));
                        SetWindowLongPtrW(b, GWLP_WNDPROC, LONG_PTR(CellProc));
                    }
                }
            }
            Add(L"BUTTON", L"Use my controller buttons in the menus too (their pictures keep showing the usual ones)", WS_TABSTOP | BS_AUTOCHECKBOX, ID_MENUS);
            Add(L"STATIC", L"", 0, ID_PADSTATE);
            Add(L"BUTTON", L"Usual controls", WS_TABSTOP, ID_USUAL);
            Add(L"BUTTON", L"Cancel", WS_TABSTOP, IDCANCEL);
            Add(L"BUTTON", L"Save", WS_TABSTOP | BS_DEFPUSHBUTTON, ID_SAVE);
            ControlsFonts(wnd); ControlsLayout(wnd); PadDown(); ShowCells(); ShowPad();
            SetTimer(wnd, 1, 30, nullptr);
            return 0;
        }
        case WM_TIMER:
        {
            // (looking for a controller that isn't there takes Windows a moment: only once a second while nothing waits for it)
            static int n = 0;
            const bool pad = g_ask >= ID_PADCELL && g_ask < ID_KEYCELL;
            if (!pad && ++n % 33) return 0;
            const uint32_t down = PadDown();
            ShowPad();
            if (g_ask >= 0 && GetTickCount64() > g_askUntil) { g_ask = -1; ShowCells(); }
            else if (pad)
            {
                g_rest &= down;
                for (int i = 0; i < kCount; i++) if (down & ~g_rest & 1u << i) { Give(g_layout.pad, g_ask - ID_PADCELL, i); break; }
            }
            return 0;
        }
        case WM_COMMAND:
        {
            const int id = LOWORD(wp);
            if (id >= ID_PADCELL && id < ID_KEYCELL + kCount) { if (g_ask == id) { g_ask = -1; ShowCells(); } else Ask(id); }
            else if (id == ID_MENUS) { g_ask = -1; g_layout.menus = SendDlgItemMessageW(wnd, ID_MENUS, BM_GETCHECK, 0, 0) == BST_CHECKED; ShowCells(); }
            else if (id == ID_USUAL) { g_ask = -1; g_layout = {}; ShowCells(); }
            else if (id == ID_SAVE || id == IDOK)
            {
                // without these the menus can't be used at all
                std::wstring lost;
                for (int i : { controls::A, controls::B, controls::START })
                    if (!g_layout.key[i] && g_layout.menus && g_layout.pad[i] < 0) lost += (lost.empty() ? L"" : L", ") + std::wstring(kControls[i].text);
                if (!lost.empty() && MessageBoxW(wnd, (L"Nothing is set for: " + lost + L". The menus need it. Save anyway?").c_str(), L"Controls", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) != IDYES) return 0;
                if (WriteLayout(g_layout)) DestroyWindow(wnd);
                else MessageBoxW(wnd, L"Couldn't save ncaa14_data\\controls.txt.", L"Controls", MB_ICONERROR);
            }
            else if (id == IDCANCEL) SendMessageW(wnd, WM_CLOSE, 0, 0);
            return 0;
        }
        case WM_LBUTTONDOWN: g_ask = -1; ShowCells(); return 0;
        case WM_CLOSE:
            if (Changed() && MessageBoxW(wnd, L"Close without saving your changes?", L"Controls", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) != IDYES) return 0;
            DestroyWindow(wnd);
            return 0;
        case WM_DPICHANGED:
        {
            RECT* r = (RECT*)lp;
            SetWindowPos(wnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
            ControlsFonts(wnd); ControlsLayout(wnd);
            return 0;
        }
        case WM_CTLCOLORSTATIC:
            SetBkMode(HDC(wp), TRANSPARENT);
            return LRESULT(GetSysColorBrush(COLOR_WINDOW));
        case WM_DESTROY:
            KillTimer(wnd, 1);
            g_controls = nullptr;
            return 0;
        }
        return DefWindowProcW(wnd, msg, wp, lp);
    }

    void OpenControls(HWND owner)
    {
        if (g_controls) { SetForegroundWindow(g_controls); return; }
        HINSTANCE hi = GetModuleHandleW(nullptr);
        WNDCLASSW wc{};
        wc.lpfnWndProc = ControlsProc; wc.hInstance = hi; wc.lpszClassName = L"NCAA14Controls";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
        wc.hIcon = HICON(GetClassLongPtrW(owner, GCLP_HICON));
        RegisterClassW(&wc);
        const UINT dpi = GetDpiForWindow(owner);
        const DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        RECT r; GetWindowRect(owner, &r);
        RECT s{ 0, 0, MulDiv(720, int(dpi), 96), MulDiv(520, int(dpi), 96) };
        AdjustWindowRectExForDpi(&s, style, FALSE, 0, dpi);
        MONITORINFO mi{ sizeof(mi) };
        GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &mi);
        const int w = s.right - s.left, h = s.bottom - s.top;
        const int x = std::max(mi.rcWork.left, std::min(r.left + MulDiv(30, int(dpi), 96), mi.rcWork.right - w)), y = std::max(mi.rcWork.top, std::min(r.top + MulDiv(30, int(dpi), 96), mi.rcWork.bottom - h));
        CreateWindowW(wc.lpszClassName, L"Controls", style | WS_VISIBLE, x, y, w, h, owner, nullptr, hi, nullptr);
    }
}
