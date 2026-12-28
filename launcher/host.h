// The "Host a league" window of the launcher: starts and stops online\server.py and makes, copies and removes join codes with
// online\accounts.py. Included by launcher.cpp. The server keeps running when the launcher closes (Play closes it), so its
// process number and start time are remembered in launcher.ini; only that very process is ever stopped.
namespace
{
    enum { ID_START = 200, ID_OPEN, ID_ME, ID_MAKEME, ID_FRIEND, ID_ADDR, ID_ADD, ID_CODES, ID_COPY, ID_REMOVE, ID_SRVLOG, ID_ROUTER };
    HWND g_host, g_state, g_start, g_open, g_router, g_me, g_friend, g_addr, g_codes;
    HFONT g_hostFont;
    std::vector<std::wstring> g_players;
    HANDLE g_started = nullptr;      // the server just started from here, watched until it listens
    int g_wait = 0;
    bool g_tell = false;             // say it when the router doesn't open the port (once per start)
    std::wstring g_home, g_public;   // this PC's address at home; the one from outside as last shown

    std::wstring ServerDir() { return Path(L"..\\online"); }
    std::wstring CodesDir() { return ServerDir() + L"\\data\\codes\\"; }
    std::wstring ServerLog() { return ServerDir() + L"\\data\\server.log"; }
    std::wstring Setting(const wchar_t* key)
    {
        wchar_t t[300] = {};
        GetPrivateProfileStringW(L"launcher", key, L"", t, 300, Ini().c_str());
        return t;
    }
    void Set(const wchar_t* key, const std::wstring& v) { WritePrivateProfileStringW(L"launcher", key, v.c_str(), Ini().c_str()); }
    std::wstring Text(HWND box)
    {
        wchar_t t[300] = {};
        GetWindowTextW(box, t, 300);
        std::wstring s = t;
        const size_t a = s.find_first_not_of(L" \t");
        return a == std::wstring::npos ? L"" : s.substr(a, s.find_last_not_of(L" \t") - a + 1);
    }
    int Say(const std::wstring& t, UINT kind = MB_ICONINFORMATION) { return MessageBoxW(g_host, t.c_str(), L"Host a league", kind); }

    // Python from PATH; the WindowsApps one only opens the Store when Python isn't installed
    std::wstring Python()
    {
        if (const std::wstring own = Path(L"..\\build\\python\\python.exe"); Exists(own)) return own;      // the one NCAA Builder uses
        std::wstring path(32768, L'\0');
        path.resize(GetEnvironmentVariableW(L"PATH", path.data(), DWORD(path.size())));
        for (size_t a = 0; a < path.size();)
        {
            size_t b = path.find(L';', a);
            if (b == std::wstring::npos) b = path.size();
            std::wstring d = path.substr(a, b - a);
            a = b + 1;
            if (d.size() > 1 && d.front() == L'"' && d.back() == L'"') d = d.substr(1, d.size() - 2);
            if (d.empty() || d.find(L"\\WindowsApps") != std::wstring::npos) continue;
            if (Exists(d + L"\\python.exe")) return d + L"\\python.exe";
        }
        wchar_t local[MAX_PATH] = {};
        GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
        const std::wstring base = std::wstring(local) + L"\\Programs\\Python\\";
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((base + L"Python3*").c_str(), &fd);
        std::wstring best;
        if (h != INVALID_HANDLE_VALUE)
        {
            do if (Exists(base + fd.cFileName + L"\\python.exe")) best = base + fd.cFileName + L"\\python.exe"; while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        return best;
    }
    bool Ready(std::wstring& python)
    {
        python = Python();
        if (python.empty()) Say(L"Hosting needs Python 3. Install it from python.org, then open this window again.");
        else if (!Exists(ServerDir() + L"\\server.py")) Say(L"Can't find the league server (..\\online\\server.py) next to this folder.", MB_ICONERROR);
        else return true;
        return false;
    }

    // which process answers on the game's sign-in port; 0 = none
    DWORD Listening()
    {
        ULONG size = 0;
        GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
        std::vector<char> b(size + 4096);
        size = ULONG(b.size());
        if (GetExtendedTcpTable(b.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0) != NO_ERROR) return 0;
        auto* t = (MIB_TCPTABLE_OWNER_PID*)b.data();
        for (DWORD i = 0; i < t->dwNumEntries; i++)
            if (ntohs(u_short(t->table[i].dwLocalPort)) == 42124) return t->table[i].dwOwningPid;
        return 0;
    }
    std::wstring Born(HANDLE p)
    {
        FILETIME c{}, e, k, u;
        GetProcessTimes(p, &c, &e, &k, &u);
        return std::to_wstring((unsigned long long)c.dwHighDateTime << 32 | c.dwLowDateTime);
    }
    // the server if this launcher started it (now or earlier), else null
    HANDLE Ours(DWORD pid)
    {
        if (!pid || Setting(L"serverpid") != std::to_wstring(pid)) return nullptr;
        HANDLE p = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
        if (p && Born(p) != Setting(L"serverborn")) { CloseHandle(p); p = nullptr; }
        return p;
    }

    // an update came while the server was running: it reloads its other files by itself, but not these
    bool Outdated(HANDLE server)
    {
        FILETIME born{}, e, k, u;
        GetProcessTimes(server, &born, &e, &k, &u);
        for (const wchar_t* n : { L"server.py", L"tdf.py", L"accounts.py", L"gateway.py", L"router.py", L"store.py" })
        {
            WIN32_FILE_ATTRIBUTE_DATA a;
            if (GetFileAttributesExW((ServerDir() + L"\\" + n).c_str(), GetFileExInfoStandard, &a) && CompareFileTime(&a.ftLastWriteTime, &born) > 0) return true;
        }
        return false;
    }

    // this PC's address in the home network (asking for a route sends nothing)
    std::wstring HomeAddress()
    {
        std::wstring r;
        WSADATA w;
        if (WSAStartup(MAKEWORD(2, 2), &w)) return r;
        SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET; a.sin_port = htons(9); a.sin_addr.s_addr = htonl(0xC0000201); // 192.0.2.1, a documentation address
        int n = sizeof(a);
        if (s != INVALID_SOCKET && !connect(s, (sockaddr*)&a, n) && !getsockname(s, (sockaddr*)&a, &n))
        {
            const DWORD v = ntohl(a.sin_addr.s_addr);
            r = std::to_wstring(v >> 24) + L"." + std::to_wstring(v >> 16 & 255) + L"." + std::to_wstring(v >> 8 & 255) + L"." + std::to_wstring(v & 255);
        }
        if (s != INVALID_SOCKET) closesocket(s);
        WSACleanup();
        return r;
    }

    // The server asks the router to open the port (online\\router.py) and writes how that went into data\\router.txt:
    // "open ADDRESS", "shared", "none" or "no REASON". Empty: not asked, or no answer yet.
    std::wstring RouterFile() { return ServerDir() + L"\\data\\router.txt"; }
    std::wstring RouterSays()
    {
        return Setting(L"hostopen") == L"1" && Setting(L"hostrouter") == L"1" && Listening() ? ReadFirstLine(RouterFile()) : L"";
    }
    std::wstring PublicAddress()
    {
        const std::wstring r = RouterSays();
        return r.rfind(L"open ", 0) == 0 && AddressProblem(r.substr(5)).empty() ? r.substr(5) : L"";
    }
    // takes the port away from the router again; quick, because router.txt says whom to ask
    void ClosePort()
    {
        const std::wstring python = Python();
        if (!Exists(RouterFile()) || python.empty()) return;
        std::wstring cmd = L"\"" + python + L"\" -B router.py close";
        STARTUPINFOW si{ sizeof(si) };
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, ServerDir().c_str(), &si, &pi)) return;
        const HCURSOR was = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        WaitForSingleObject(pi.hProcess, 10000);
        SetCursor(was);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    void TellRouter(const std::wstring& r)
    {
        const std::wstring other = L"\n\nFriends in your home network can join. For a friend anywhere else, ";
        if (r == L"shared")
            Say(L"Your router has no public address of its own: your internet provider shares one between its customers, or there is a second router in front of it. "
                L"Nobody outside can reach this PC that way." + other + L"let them host the league instead, or connect both PCs with an app like Tailscale.");
        else
            Say(L"Your router didn't open port 33200" + (r == L"none" ? std::wstring(L"; none answered.") : L": " + r.substr(std::min<size_t>(3, r.size())) + L".") + other + L"do one of these:\n\n"
                L"- Turn on UPnP in your router's settings, then stop and start the server.\n"
                L"- Forward port 33200 (TCP and UDP) to " + (g_home.empty() ? L"this PC" : g_home) + L" on your router yourself.\n"
                L"- Let your friend host the league instead.");
    }

    void Refresh()
    {
        const DWORD pid = Listening();
        HANDLE ours = Ours(pid);
        const bool open = Setting(L"hostopen") == L"1", asked = open && Setting(L"hostrouter") == L"1";
        const std::wstring says = RouterSays(), from = PublicAddress();
        std::wstring t = g_started && !pid ? L"Starting the server..." : !pid ? L"The server is off."
            : !ours ? L"The server is running (started outside this window; stop it there)."
            : Outdated(ours) ? L"The server is still the version from before the update. Stop it and start it again."
            : !from.empty() ? L"The server is on. Friends can join from anywhere: port 33200 is open on your router."
            : asked && says.empty() ? L"The server is on. Asking your router to open port 33200..."
            : asked ? L"The server is on, but your router didn't open port 33200 for friends outside your home."
            : open ? L"The server is on. Other PCs can join on port 33200." : L"The server is on, for this PC only.";
        if (Text(g_state) != t) SetWindowTextW(g_state, t.c_str());
        const bool on = pid || g_started;
        const std::wstring b = on ? L"Stop server" : L"Start server";
        if (Text(g_start) != b) SetWindowTextW(g_start, b.c_str());
        EnableWindow(g_start, !on || ours);
        EnableWindow(g_open, !on);
        EnableWindow(g_router, !on && SendMessageW(g_open, BM_GETCHECK, 0, 0) == BST_CHECKED);
        const std::wstring hint = L"Friend in your home network: " + (g_home.empty() ? L"this PC's local address" : g_home) + L"\r\nFriend anywhere else: "
            + (!from.empty() ? L"leave this empty. The router told us your address." : pid && !(asked && says.empty()) ? L"your public address (search the web for \"what is my IPv4\")."
                : L"start the server first, then leave this empty.");
        if (Text(GetDlgItem(g_host, 6)) != hint) SetWindowTextW(GetDlgItem(g_host, 6), hint.c_str());
        if (ours) CloseHandle(ours);
    }
    // where a code leads, for the list. A public address is not shown: people post pictures of this window
    std::wstring Joins(const std::wstring& where)
    {
        if (!AddressProblem(where).empty()) return L"wrong address " + where + L", make a new code";
        const std::wstring a = where.substr(0, where.find(L':'));
        int x = 0, y = 0;
        const bool number = a.find_first_not_of(L"0123456789.") == std::wstring::npos;
        if (!number || HomeOnly(a) || (swscanf(a.c_str(), L"%d.%d.", &x, &y) == 2 && x == 100 && y > 63 && y < 128)) return L"joins at " + where;
        return g_public.empty() || a == g_public ? L"joins over the internet" : L"your address has changed, make a new code";
    }
    void ListPlayers()
    {
        g_public = PublicAddress();
        const int old = int(SendMessageW(g_codes, LB_GETCURSEL, 0, 0));
        SendMessageW(g_codes, LB_RESETCONTENT, 0, 0);
        g_players.clear();
        const std::wstring me = Setting(L"hostname");
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((CodesDir() + L"*.txt").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE)
        {
            do
            {
                std::wstring n = fd.cFileName, c = ReadFirstLine(CodesDir() + fd.cFileName);
                if (!GoodCode(c)) continue;
                n.resize(n.size() - 4);
                const std::wstring where = CodeAddress(c);
                g_players.push_back(n);
                SendMessageW(g_codes, LB_ADDSTRING, 0, LPARAM((n + (_wcsicmp(n.c_str(), me.c_str()) ? L"   (" + Joins(where) + L")" : L"   (you)")).c_str()));
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        if (!g_players.empty()) SendMessageW(g_codes, LB_SETCURSEL, old >= 0 && old < int(g_players.size()) ? old : 0, 0);
        EnableWindow(GetDlgItem(g_host, ID_COPY), !g_players.empty());
        EnableWindow(GetDlgItem(g_host, ID_REMOVE), !g_players.empty());
    }

    // runs accounts.py; the arguments hold only checked characters. -> worked
    bool Accounts(const std::wstring& args)
    {
        std::wstring python;
        if (!Ready(python)) return false;
        SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
        HANDLE r, w;
        if (!CreatePipe(&r, &w, &sa, 0)) return false;
        SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOW si{ sizeof(si) };
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = si.hStdError = w;
        std::wstring cmd = L"\"" + python + L"\" -B accounts.py " + args;
        PROCESS_INFORMATION pi{};
        const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, ServerDir().c_str(), &si, &pi);
        CloseHandle(w);
        std::string out;
        char b[512];
        DWORD n = 0, code = 1;
        while (ok && ReadFile(r, b, sizeof(b), &n, nullptr) && n) out.append(b, n);
        CloseHandle(r);
        if (ok)
        {
            WaitForSingleObject(pi.hProcess, 10000);
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        }
        if (code) Say(L"That didn't work: " + (out.empty() ? L"Python couldn't be started." : std::wstring(out.begin(), out.end())), MB_ICONERROR);
        return !code;
    }
    bool GoodName(const std::wstring& n)
    {
        auto letter = [](wchar_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
        return !n.empty() && n.size() < 16 && letter(n[0]) &&
            std::all_of(n.begin(), n.end(), [&](wchar_t c) { return letter(c) || (c >= '0' && c <= '9') || c == '_' || c == '-'; });
    }
    bool GoodAddress(const std::wstring& a) // only characters that are safe on a command line; AddressProblem looks at the rest
    {
        return a.size() < 200 && a[0] != '-' && a.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-:") == std::wstring::npos;
    }
    bool CopyText(const std::wstring& t)
    {
        if (!OpenClipboard(g_host)) return false;
        EmptyClipboard();
        HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * sizeof(wchar_t));
        bool ok = false;
        if (m)
        {
            memcpy(GlobalLock(m), t.c_str(), (t.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(m);
            ok = SetClipboardData(CF_UNICODETEXT, m) != nullptr;
            if (!ok) GlobalFree(m);
        }
        CloseClipboard();
        return ok;
    }
    // makes a code; asks first when the name has one already
    bool Make(const std::wstring& name, const std::wstring& where)
    {
        if (!GoodName(name)) { Say(L"A name has 1 to 15 letters, digits, - or _, and starts with a letter."); return false; }
        const std::wstring wrong = !GoodAddress(where) ? L"An address has only letters, digits, dots and dashes." : where == L"127.0.0.1" ? L"" : AddressProblem(where);
        if (!wrong.empty())
        {
            Say(wrong + L"\n\nYour address tells your friend's game where to find this PC. It is four numbers with dots, like 203.0.113.5.\n\n"
                L"Friend anywhere else: " + (!PublicAddress().empty() ? L"leave it empty, the router told us your address.\n"
                    : L"your public address. Start the server with \"Open the port on my router\" ticked and leave the box empty, or search the web for \"what is my IPv4\" on this PC.\n") +
                L"Friend in your home network: " + (g_home.empty() ? L"this PC's local address" : g_home));
            return false;
        }
        if (Exists(CodesDir() + name + L".txt") && Say(name + L" already has a join code. Make a new one? The old code stops working.", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) != IDYES) return false;
        return Accounts(L"add " + name + L" " + where);
    }

    void StartServer()
    {
        std::wstring python;
        if (Listening() || !Ready(python)) { Refresh(); return; }
        const bool open = SendMessageW(g_open, BM_GETCHECK, 0, 0) == BST_CHECKED, router = SendMessageW(g_router, BM_GETCHECK, 0, 0) == BST_CHECKED;
        CreateDirectoryW((ServerDir() + L"\\data").c_str(), nullptr);
        ClosePort();    // left over when the server didn't end here
        SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
        HANDLE log = CreateFileW(ServerLog().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, nullptr);
        STARTUPINFOW si{ sizeof(si) };
        if (log != INVALID_HANDLE_VALUE) { si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = log; }
        std::wstring cmd = L"\"" + python + L"\" -B -u server.py " + (!open ? L"--listen 127.0.0.1" : router ? L"--internet --router" : L"--internet");
        PROCESS_INFORMATION pi{};
        const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, ServerDir().c_str(), &si, &pi);
        if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
        if (!ok) { Say(L"Couldn't start the server.", MB_ICONERROR); return; }
        Set(L"serverpid", std::to_wstring(pi.dwProcessId));
        Set(L"serverborn", Born(pi.hProcess));
        Set(L"hostopen", open ? L"1" : L"0");
        Set(L"hostrouter", router ? L"1" : L"0");
        g_tell = open && router;
        CloseHandle(pi.hThread);
        g_started = pi.hProcess; g_wait = 0;
        Refresh();
    }
    void StopServer()
    {
        HANDLE p = Ours(Listening());
        if (p && Say(L"Stop the league server? Anyone who is playing gets disconnected. Don't stop it while somebody advances a week.", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) == IDYES)
        {
            TerminateProcess(p, 0);
            WaitForSingleObject(p, 3000);
            ClosePort();
            if (g_started) { CloseHandle(g_started); g_started = nullptr; }
        }
        if (p) CloseHandle(p);
        Refresh();
    }

    void HostLayout(HWND wnd)
    {
        const int dpi = int(GetDpiForWindow(wnd));
        auto S = [&](int v) { return MulDiv(v, dpi, 96); };
        RECT r; GetClientRect(wnd, &r);
        const int w = r.right, p = S(16), bw = S(120), lab = S(110), in = w - 2 * p;
        auto At = [&](int id, int x, int y, int cx, int cy) { MoveWindow(GetDlgItem(wnd, id), x, S(y), cx, S(cy), TRUE); };
        At(1, p, 16, in - bw - S(8), 40);                 // server
        At(ID_START, w - p - bw, 14, bw, 32);
        At(ID_OPEN, p, 58, in, 24);
        At(ID_ROUTER, p, 82, in, 24);
        At(2, p + S(18), 107, in - S(18), 42);
        At(3, p, 157, lab, 22); At(ID_ME, p + lab, 154, in - lab - bw - S(8), 26); At(ID_MAKEME, w - p - bw, 152, bw, 30); // you
        At(4, p, 199, lab, 22); At(ID_FRIEND, p + lab, 196, in - lab - bw - S(8), 26); // a friend
        At(5, p, 231, lab, 22); At(ID_ADDR, p + lab, 228, in - lab - bw - S(8), 26); At(ID_ADD, w - p - bw, 226, bw, 30);
        At(6, p + lab, 258, in - lab, 60);
        At(7, p, 326, in, 22);
        const int top = S(350), low = r.bottom - p - S(32);
        MoveWindow(g_codes, p, top, in, low - S(10) - top, TRUE);
        MoveWindow(GetDlgItem(wnd, ID_COPY), p, low, bw, S(32), TRUE);
        MoveWindow(GetDlgItem(wnd, ID_REMOVE), p + bw + S(8), low, bw, S(32), TRUE);
        MoveWindow(GetDlgItem(wnd, ID_SRVLOG), w - p - bw, low, bw, S(32), TRUE);
    }
    void HostFonts(HWND wnd)
    {
        NONCLIENTMETRICSW nm{ sizeof(nm) };
        const UINT dpi = GetDpiForWindow(wnd);
        SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(nm), &nm, 0, dpi);
        nm.lfMessageFont.lfHeight = -MulDiv(10, int(dpi), 72);
        HFONT f = CreateFontIndirectW(&nm.lfMessageFont);
        for (HWND c = GetWindow(wnd, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) SendMessageW(c, WM_SETFONT, WPARAM(f), TRUE);
        if (g_hostFont) DeleteObject(g_hostFont);
        g_hostFont = f;
    }

    LRESULT CALLBACK HostProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        switch (msg)
        {
        case WM_CREATE:
        {
            HINSTANCE hi = ((CREATESTRUCTW*)lp)->hInstance;
            g_host = wnd;
            auto Add = [&](const wchar_t* cls, const std::wstring& t, DWORD style, int id)
            { return CreateWindowExW(!wcscmp(cls, L"EDIT") || !wcscmp(cls, L"LISTBOX") ? WS_EX_CLIENTEDGE : 0, cls, t.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, wnd, HMENU(INT_PTR(id)), hi, nullptr); };
            g_state = Add(L"STATIC", L"", 0, 1);
            g_start = Add(L"BUTTON", L"Start server", WS_TABSTOP, ID_START);
            g_open = Add(L"BUTTON", L"Let other PCs join", WS_TABSTOP | BS_AUTOCHECKBOX, ID_OPEN);
            g_router = Add(L"BUTTON", L"Open the port on my router, for friends outside my home", WS_TABSTOP | BS_AUTOCHECKBOX, ID_ROUTER);
            Add(L"STATIC", L"Only people with a join code get in (port 33200). Allow it if Windows Firewall asks. Stopping the server closes the port again.", 0, 2);
            Add(L"STATIC", L"Your name", 0, 3);
            g_me = Add(L"EDIT", Setting(L"hostname"), WS_TABSTOP | ES_AUTOHSCROLL, ID_ME);
            Add(L"BUTTON", L"Use as mine", WS_TABSTOP, ID_MAKEME);
            Add(L"STATIC", L"Friend's name", 0, 4);
            g_friend = Add(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, ID_FRIEND);
            Add(L"STATIC", L"Your address", 0, 5);
            const std::wstring before = Setting(L"hostaddress");
            g_addr = Add(L"EDIT", AddressProblem(before).empty() ? before : L"", WS_TABSTOP | ES_AUTOHSCROLL, ID_ADDR);
            Add(L"BUTTON", L"Make a code", WS_TABSTOP, ID_ADD);
            g_home = HomeAddress();
            Add(L"STATIC", L"", SS_NOPREFIX, 6);
            Add(L"STATIC", L"Players with a join code", 0, 7);
            g_codes = Add(L"LISTBOX", L"", WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, ID_CODES);
            Add(L"BUTTON", L"Copy code", WS_TABSTOP, ID_COPY);
            Add(L"BUTTON", L"Remove", WS_TABSTOP, ID_REMOVE);
            Add(L"BUTTON", L"Server log", WS_TABSTOP, ID_SRVLOG);
            SendMessageW(g_me, EM_SETLIMITTEXT, 15, 0);
            SendMessageW(g_friend, EM_SETLIMITTEXT, 15, 0);
            SendMessageW(g_addr, EM_SETLIMITTEXT, 200, 0);
            if (Setting(L"hostopen") == L"1") SendMessageW(g_open, BM_SETCHECK, BST_CHECKED, 0);
            // on unless it was turned off; a server from before this option runs without it
            if (const std::wstring v = Setting(L"hostrouter"); v == L"1" || (v.empty() && !Listening())) SendMessageW(g_router, BM_SETCHECK, BST_CHECKED, 0);
            HostFonts(wnd); HostLayout(wnd); ListPlayers(); Refresh();
            SetTimer(wnd, 1, 1000, nullptr);
            return 0;
        }
        case WM_TIMER:
            if (g_started)
            {
                const bool dead = WaitForSingleObject(g_started, 0) == WAIT_OBJECT_0;
                if (dead || Listening() || ++g_wait > 30)
                {
                    CloseHandle(g_started); g_started = nullptr;
                    Refresh();
                    if (dead) Say(L"The server stopped right away. The reason is in the server log.", MB_ICONERROR);
                }
            }
            Refresh();
            if (const std::wstring r = RouterSays(); !r.empty())
            {
                if (PublicAddress() != g_public) ListPlayers();
                if (std::exchange(g_tell, false) && r.rfind(L"open ", 0) != 0) TellRouter(r);
            }
            return 0;
        case WM_COMMAND:
        {
            const int sel = int(SendMessageW(g_codes, LB_GETCURSEL, 0, 0));
            const std::wstring who = sel >= 0 && sel < int(g_players.size()) ? g_players[sel] : L"";
            switch (LOWORD(wp))
            {
            case ID_OPEN: Refresh(); break;
            case ID_START: if (Listening()) StopServer(); else if (!g_started) StartServer(); break;
            case ID_MAKEME:
            {
                const std::wstring n = Text(g_me);
                // an existing code that already leads to this PC is simply used again
                std::wstring c = GoodName(n) ? ReadFirstLine(CodesDir() + n + L".txt") : L"";
                if (c.rfind(L"NCAA14/127.0.0.1:", 0) != 0) c = Make(n, L"127.0.0.1") ? ReadFirstLine(CodesDir() + n + L".txt") : L"";
                if (!GoodCode(c)) break;
                Set(L"hostname", n);
                SetWindowTextW(g_code, c.c_str());
                SendMessageW(g_online, BM_SETCHECK, BST_CHECKED, 0);
                EnableWindow(g_code, TRUE);
                ListPlayers();
                Say(L"You're set as " + n + L". Your join code is filled in and Play online is on. Start the server, then press Play.");
                break;
            }
            case ID_ADD:
            {
                const std::wstring n = Text(g_friend), typed = Text(g_addr), a = typed.empty() ? PublicAddress() : typed;
                if (!_wcsicmp(n.c_str(), Setting(L"hostname").c_str()) && !n.empty()) { Say(L"That's your own name. Pick another one for your friend."); break; }
                if (a == L"127.0.0.1") { Say(AddressProblem(a)); break; }   // allowed for the host's own code only
                if (!Make(n, a)) break;
                Set(L"hostaddress", typed);
                SetWindowTextW(g_friend, L"");
                ListPlayers();
                for (size_t i = 0; i < g_players.size(); i++) if (!_wcsicmp(g_players[i].c_str(), n.c_str())) SendMessageW(g_codes, LB_SETCURSEL, i, 0);
                if (CopyText(ReadFirstLine(CodesDir() + n + L".txt"))) Say(L"The join code for " + n + L" is copied. Send it to them privately; it works like a password."
                    + (HomeOnly(a) ? L"\n\n" + a + L" only works for a PC in your home network. A friend anywhere else needs a code with your public address." : L""));
                break;
            }
            case ID_COPY:
                if (!who.empty() && _wcsicmp(who.c_str(), Setting(L"hostname").c_str()))
                    if (const std::wstring w = AddressProblem(CodeAddress(ReadFirstLine(CodesDir() + who + L".txt"))); !w.empty())
                    {
                        Say(w + L"\n\nThe code for " + who + L" would lead nowhere. Type the name and your address above and make a new one.");
                        break;
                    }
                if (!who.empty() && CopyText(ReadFirstLine(CodesDir() + who + L".txt"))) Say(L"The join code for " + who + L" is copied. Send it only to them; it works like a password.");
                break;
            case ID_REMOVE:
                if (!who.empty() && Say(L"Remove " + who + L"? Their join code stops working. Their team in the league stays.", MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2) == IDYES && Accounts(L"remove " + who)) ListPlayers();
                break;
            case ID_SRVLOG:
                if (Exists(ServerLog())) ShellExecuteW(wnd, L"open", L"notepad.exe", (L"\"" + ServerLog() + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
                else Say(L"No log yet: it is written when the server runs.");
                break;
            case IDCANCEL: DestroyWindow(wnd); break;
            }
            return 0;
        }
        case WM_SIZE: HostLayout(wnd); return 0;
        case WM_DPICHANGED:
        {
            RECT* r = (RECT*)lp;
            SetWindowPos(wnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
            HostFonts(wnd); HostLayout(wnd);
            return 0;
        }
        case WM_GETMINMAXINFO:
            ((MINMAXINFO*)lp)->ptMinTrackSize = { MulDiv(480, int(GetDpiForWindow(wnd)), 96), MulDiv(540, int(GetDpiForWindow(wnd)), 96) };
            return 0;
        case WM_CTLCOLORSTATIC:
            SetBkMode(HDC(wp), TRANSPARENT);
            return LRESULT(GetSysColorBrush(COLOR_WINDOW));
        case WM_DESTROY:
            KillTimer(wnd, 1);
            if (g_started) { CloseHandle(g_started); g_started = nullptr; }
            g_host = nullptr;
            return 0;
        }
        return DefWindowProcW(wnd, msg, wp, lp);
    }

    void OpenHost(HWND owner)
    {
        if (g_host) { SetForegroundWindow(g_host); return; }
        HINSTANCE hi = GetModuleHandleW(nullptr);
        WNDCLASSW wc{};
        wc.lpfnWndProc = HostProc; wc.hInstance = hi; wc.lpszClassName = L"NCAA14Host";
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
        wc.hIcon = HICON(GetClassLongPtrW(owner, GCLP_HICON));
        RegisterClassW(&wc);
        const int dpi = int(GetDpiForWindow(owner));
        RECT r; GetWindowRect(owner, &r);
        CreateWindowW(wc.lpszClassName, L"Host a league", WS_OVERLAPPEDWINDOW | WS_VISIBLE, r.left + MulDiv(30, dpi, 96), r.top + MulDiv(30, dpi, 96),
                      MulDiv(520, dpi, 96), MulDiv(590, dpi, 96), owner, nullptr, hi, nullptr);
    }
}
