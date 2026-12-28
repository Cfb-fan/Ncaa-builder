// NCAA Builder: the window. Asks for the disc image and a folder, gets Python, unpacks the source it carries (source.zip, resource 1) and lets
// builder\build.py do the work; see there. Built by build.py itself, with every update.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <bcrypt.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <string>
#include <thread>
#include <vector>

#ifndef BUILDER_VERSION
#define BUILDER_VERSION L"0"
#endif

namespace
{
    const wchar_t kTitle[] = L"NCAA Builder";
    // the Python that runs build.py: python.org's small package
    const wchar_t kPythonHost[] = L"www.python.org", kPythonPath[] = L"/ftp/python/3.13.17/python-3.13.17-embed-amd64.zip";
    const char kPythonHash[] = "9e35319bffedab8b36ad44d8f377cb4f1733bcec257a0b6d04d94f01486ddb38";

    enum { ID_ISO = 100, ID_ISO_PICK, ID_ROOT, ID_ROOT_PICK, ID_BUILD, ID_UPDATE, ID_PLAY, ID_LOG, ID_BAR, ID_STATUS, ID_LIST, ID_HEAD, ID_SUB, ID_LABEL1, ID_LABEL2, ID_NOTE, ID_MODS };
    enum { WM_LINE = WM_APP + 1, WM_ENDED };        // from the worker: a line of build.py (std::string*), its exit code

    HWND g_wnd;
    HFONT g_font, g_title;
    std::wstring g_exe, g_dir;                      // this program, its folder
    std::atomic<bool> g_busy{ false }, g_stop{ false };
    HANDLE g_job = nullptr;
    std::wstring g_result;                          // the last @error, @done, @latest or @new
    bool g_quiet = false;                           // looking for updates at the start: no message boxes
    bool g_adding = false;                          // mods, not the game

    HWND Item(int id) { return GetDlgItem(g_wnd, id); }
    std::wstring Text(int id)
    {
        std::wstring t(GetWindowTextLengthW(Item(id)) + 1, L'\0');
        t.resize(GetWindowTextW(Item(id), t.data(), int(t.size())));
        while (!t.empty() && (t.back() == L' ' || t.back() == L'"' || (t.back() == L'\\' && t.size() > 3))) t.pop_back();
        while (!t.empty() && (t.front() == L' ' || t.front() == L'"')) t.erase(0, 1);
        return t;
    }
    bool Exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
    std::wstring Wide(const std::string& s)
    {
        std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
        return w;
    }
    std::string ReadAll(const std::wstring& p)
    {
        std::string s;
        HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return s;
        char b[65536];
        DWORD n = 0;
        while (ReadFile(f, b, sizeof(b), &n, nullptr) && n) s.append(b, n);
        CloseHandle(f);
        return s;
    }
    bool WriteAll(const std::wstring& p, const void* data, size_t size)
    {
        HANDLE f = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return false;
        DWORD n = 0;
        const bool ok = WriteFile(f, data, DWORD(size), &n, nullptr) && n == size;
        CloseHandle(f);
        return ok;
    }
    int Say(const std::wstring& t, UINT kind) { return MessageBoxW(g_wnd, t.c_str(), kTitle, kind); }
    void Line(const std::string& s) { PostMessageW(g_wnd, WM_LINE, 0, LPARAM(new std::string(s))); }

    // the disc image a folder was built from ("iso" in build\state.json)
    std::wstring IsoOf(const std::wstring& root)
    {
        const std::string s = ReadAll(root + L"\\build\\state.json");
        size_t a = s.find("\"iso\"");
        if (a == std::string::npos || (a = s.find('"', s.find(':', a))) == std::string::npos) return L"";
        std::wstring out;
        for (a++; a < s.size() && s[a] != '"'; a++)
        {
            if (s[a] != '\\') { out += wchar_t((unsigned char)s[a]); continue; }
            if (++a >= s.size()) break;
            if (s[a] == 'u' && a + 4 < s.size()) { out += wchar_t(strtoul(s.substr(a + 1, 4).c_str(), nullptr, 16)); a += 4; }
            else out += wchar_t((unsigned char)s[a]);
        }
        return out;
    }

    // --- the work ----------------------------------------------------------------------------------------------------------
    std::string Sha256(const std::string& data)
    {
        unsigned char h[32] = {};
        BCRYPT_ALG_HANDLE alg = nullptr;
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) return "";
        const bool ok = BCryptHash(alg, nullptr, 0, PUCHAR(data.data()), ULONG(data.size()), h, sizeof(h)) == 0;
        BCryptCloseAlgorithmProvider(alg, 0);
        std::string s;
        for (unsigned char c : h) { s += "0123456789abcdef"[c >> 4]; s += "0123456789abcdef"[c & 15]; }
        return ok ? s : "";
    }
    std::string Download(const wchar_t* host, const wchar_t* path)
    {
        std::string out;
        HINTERNET s = WinHttpOpen(L"ncaa-builder", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
        HINTERNET c = s ? WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
        HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
        DWORD code = 0, size = sizeof(code);
        if (r && WinHttpSendRequest(r, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr) &&
            WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &size, nullptr) && code == 200)
        {
            std::vector<char> b(1 << 16);
            DWORD n = 0;
            while (!g_stop && WinHttpReadData(r, b.data(), DWORD(b.size()), &n) && n) out.append(b.data(), n);
        }
        for (HINTERNET h : { r, c, s }) if (h) WinHttpCloseHandle(h);
        return out;
    }

    // Runs a program without a window and passes on its lines. Everything it starts ends with it (or with us).
    int Run(std::wstring command, const std::wstring& folder)
    {
        if (g_stop) return -1;
        SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
        HANDLE in = nullptr, out = nullptr;
        if (!CreatePipe(&in, &out, &sa, 0)) return -1;
        SetHandleInformation(in, HANDLE_FLAG_INHERIT, 0);
        HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
        STARTUPINFOW si{ sizeof(si) };
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = nul; si.hStdOutput = si.hStdError = out;
        PROCESS_INFORMATION pi{};
        for (const wchar_t* v : { L"PYTHONHOME", L"PYTHONPATH", L"PYTHONSTARTUP" }) SetEnvironmentVariableW(v, nullptr);     // another Python's
        const BOOL ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, folder.c_str(), &si, &pi);
        CloseHandle(out);
        CloseHandle(nul);
        if (!ok) { CloseHandle(in); return -1; }
        AssignProcessToJobObject(g_job, pi.hProcess);
        if (g_stop) TerminateProcess(pi.hProcess, 1);
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        std::string line;
        char b[4096];
        DWORD n = 0;
        while (ReadFile(in, b, sizeof(b), &n, nullptr) && n)
            for (DWORD i = 0; i < n; i++)
                if (b[i] == '\n') { Line(line); line.clear(); }
                else if (b[i] != '\r') line += b[i];
        if (!line.empty()) Line(line);
        CloseHandle(in);
        DWORD code = 1;
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hProcess);
        return int(code);
    }

    std::vector<int> Numbers(const std::wstring& v)
    {
        std::vector<int> n(1, 0);
        for (wchar_t c : v) if (c >= L'0' && c <= L'9') n.back() = n.back() * 10 + (c - L'0'); else n.push_back(0);
        return n;
    }
    // unpacks a zip with the tar that comes with Windows. -m: files get today's date, not the zip's, or ninja would take changed ones for old
    bool Unpack(const std::wstring& zip, const std::wstring& to)
    {
        CreateDirectoryW(to.c_str(), nullptr);
        wchar_t sys[MAX_PATH] = {};
        GetSystemDirectoryW(sys, MAX_PATH);
        return Run(L"\"" + std::wstring(sys) + L"\\tar.exe\" -xmf \"" + zip + L"\" -C \"" + to + L"\"", to) == 0;
    }

    void Work(std::wstring root, std::wstring iso, std::wstring what)
    {
        auto fail = [](const char* t) { Line(std::string("@error ") + t); PostMessageW(g_wnd, WM_ENDED, 1, 0); };
        const std::wstring build = root + L"\\build", python = build + L"\\python", source = build + L"\\source";
        if (what == L"--check")
        {
            if (!Exists(python + L"\\python.exe") || !Exists(source + L"\\builder\\build.py")) return fail("Press Build once first; some of the builder's parts are missing.");
        }
        else
        {
            CreateDirectoryW(root.c_str(), nullptr);
            CreateDirectoryW(build.c_str(), nullptr);
            if (!Exists(build)) return fail("That folder can't be made. Choose another one, like C:\\NCAA 14.");
        }
        if (!Exists(python + L"\\python.exe"))
        {
            Line("@p 0 Getting Python");
            const std::wstring zip = build + L"\\python.zip";
            std::string b = ReadAll(zip);
            if (Sha256(b) != kPythonHash) b = Download(kPythonHost, kPythonPath);
            if (g_stop) return fail("Stopped.");
            if (b.empty()) return fail("Couldn't download Python from python.org. Check the internet connection and press Build again.");
            if (Sha256(b) != kPythonHash) return fail("The Python download is not the file this builder expects, so it was not used.");
            if (!WriteAll(zip, b.data(), b.size()) || !Unpack(zip, python) || !Exists(python + L"\\python.exe")) return fail("Couldn't unpack Python. Is the drive full?");
            DeleteFileW((python + L"\\python313._pth").c_str());        // it would keep scripts from finding the files beside them
            DeleteFileW(zip.c_str());
        }
        // our source, unless the folder has the same or a newer one
        std::string have = ReadAll(source + L"\\VERSION");
        have = have.substr(0, have.find_first_of("\r\n"));
        if (what != L"--check" && (!Exists(source + L"\\builder\\build.py") || Numbers(Wide(have)) < Numbers(BUILDER_VERSION)))
        {
            HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(1), RT_RCDATA);
            const std::wstring zip = build + L"\\source.zip", part = source + L".part", old = source + L".old";
            if (!r || !WriteAll(zip, LockResource(LoadResource(nullptr, r)), SizeofResource(nullptr, r))) return fail("Couldn't write to that folder. Is the drive full?");
            const std::wstring clean = L"\"" + python + L"\\python.exe\" -c \"import shutil,sys; [shutil.rmtree(p, True) for p in sys.argv[1:]]\" ";
            Run(clean + L"\"" + part + L"\" \"" + old + L"\"", build);
            if (!Unpack(zip, part) || !Exists(part + L"\\builder\\build.py")) return fail("Couldn't unpack the source. Is the drive full?");
            if (Exists(source) && !MoveFileW(source.c_str(), old.c_str())) return fail("The folder build\\source is in use. Close what has it open and try again.");
            MoveFileW(part.c_str(), source.c_str());
            Run(clean + L"\"" + old + L"\"", build);
            DeleteFileW(zip.c_str());
        }
        std::wstring command = L"\"" + python + L"\\python.exe\" -B \"" + source + L"\\builder\\build.py\" --root \"" + root + L"\"";
        if (!iso.empty()) command += L" --iso \"" + iso + L"\"";
        if (!what.empty()) command += L" " + what;
        const int code = Run(command, build);
        PostMessageW(g_wnd, WM_ENDED, WPARAM(code), 0);
    }

    // The game is there, but without Revamped: the way to it stands in the window as long as that is so
    const wchar_t* const kFirst = L"The first build downloads about 300 MB of free tools and needs about 3 GB of space. It takes about ten minutes on a fast PC and "
                                  L"can take an hour on an old one; updates are much quicker. The disc image stays where it is.";
    const wchar_t* const kRevamped = L"This is the original game. For the 2026 season, rosters and FCS schools, download College Football Revamped V21 for Xbox 360 "
                                     L"(the set with the new ESPN scorebug), put all its files in one folder, press \"Add mods...\" and choose qkl_boot.ast there.";
    const wchar_t* const kPage = L"https://www.collegefootballrevamped.com/";
    bool Revamped() { return Exists(Text(ID_ROOT) + L"\\game\\ncaa14_data\\mods\\cfbr\\qkl_boot.ast"); }

    void Buttons()
    {
        const bool built = Exists(Text(ID_ROOT) + L"\\game\\NCAA14 Launcher.exe");
        if (const wchar_t* note = built && !Revamped() ? kRevamped : kFirst; Text(ID_NOTE) != note) SetWindowTextW(Item(ID_NOTE), note);
        for (int id : { ID_ISO, ID_ISO_PICK, ID_ROOT, ID_ROOT_PICK }) EnableWindow(Item(id), !g_busy);
        SetWindowTextW(Item(ID_BUILD), g_busy && !g_quiet ? L"Stop" : L"Build");
        EnableWindow(Item(ID_BUILD), !g_quiet);
        EnableWindow(Item(ID_UPDATE), !g_busy && built);
        EnableWindow(Item(ID_MODS), !g_busy && built);
        EnableWindow(Item(ID_PLAY), (!g_busy || g_quiet) && built);
    }
    void Start(const std::wstring& what, bool quiet = false)
    {
        g_busy = true; g_stop = false; g_quiet = quiet; g_result.clear();
        g_adding = what.rfind(L"--add", 0) == 0;
        if (!quiet)
        {
            SetWindowTextW(Item(ID_LIST), L"");
            SetWindowTextW(Item(ID_STATUS), what == L"--check" ? L"Looking for updates..." : L"Starting...");
            SendMessageW(Item(ID_BAR), PBM_SETPOS, 0, 0);
        }
        if (g_job) CloseHandle(g_job);
        g_job = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION l{};
        l.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &l, sizeof(l));
        SetThreadExecutionState(ES_CONTINUOUS | (what == L"--check" ? 0 : ES_SYSTEM_REQUIRED));    // the PC stays awake while it builds
        std::thread(Work, Text(ID_ROOT), what == L"--check" ? L"" : Text(ID_ISO), what).detach();
        Buttons();
    }

    void Log(const std::wstring& t)
    {
        HWND e = Item(ID_LIST);
        if (GetWindowTextLengthW(e) > 60000) { SendMessageW(e, EM_SETSEL, 0, 30000); SendMessageW(e, EM_REPLACESEL, FALSE, LPARAM(L"")); }
        SendMessageW(e, EM_SETSEL, WPARAM(-1), -1);
        SendMessageW(e, EM_REPLACESEL, FALSE, LPARAM((t + L"\r\n").c_str()));
    }
    void OnLine(const std::wstring& t)
    {
        if (t.rfind(L"@p ", 0) == 0)
        {
            SendMessageW(Item(ID_BAR), PBM_SETPOS, _wtoi(t.c_str() + 3), 0);
            const size_t at = t.find(L' ', 3);
            SetWindowTextW(Item(ID_STATUS), at == std::wstring::npos ? L"" : t.c_str() + at + 1);
        }
        else if (!t.empty() && t[0] == L'@') g_result = t;
        else if (!g_quiet) Log(t);
    }
    void OnEnded()
    {
        const std::wstring r = g_result, kind = r.substr(0, r.find(L' ')), rest = r.find(L' ') == std::wstring::npos ? L"" : r.substr(r.find(L' ') + 1);
        const bool quiet = g_quiet, stopped = g_stop;
        g_busy = false; g_quiet = false;
        SetThreadExecutionState(ES_CONTINUOUS);
        Buttons();
        if (kind == L"@new")
        {
            std::wstring v = rest.substr(0, rest.find(L'|')), notes = rest.find(L'|') == std::wstring::npos ? L"" : rest.substr(rest.find(L'|'));
            for (size_t i; (i = notes.find(L'|')) != std::wstring::npos;) notes.replace(i, 1, L"\n");
            SetWindowTextW(Item(ID_STATUS), (L"Version " + v + L" is available.").c_str());
            if (!quiet && Say(L"Version " + v + L" is available.\n" + notes + L"\n\nGet it and build it now? Your saves and mods stay as they are.", MB_YESNO | MB_ICONQUESTION) == IDYES)
                Start(L"--update");
        }
        else if (quiet) return;
        else if (kind == L"@latest")
        {
            SetWindowTextW(Item(ID_STATUS), L"You have the newest version.");
            Say(L"You have the newest version (" + rest + L").", MB_ICONINFORMATION);
        }
        else if (kind == L"@done")
        {
            SendMessageW(Item(ID_BAR), PBM_SETPOS, 1000, 0);
            SetWindowTextW(Item(ID_STATUS), (L"Ready to play (version " + rest + L").").c_str());
            const std::wstring built = L"The game is built. Press Play to start it.\n\nKeep your disc image where it is: the game reads it while you play.";
            if (Revamped()) Say(built, MB_ICONINFORMATION);
            else if (Say(built + L"\n\nThis is the original game. To get the 2026 season with real rosters, all FCS schools and the playoffs:\n\n"
                                 L"1. Download College Football Revamped V21 for Xbox 360, the set with the new ESPN scorebug. Put its six qkl_ files and DLC.rar in one folder.\n"
                                 L"2. Press \"Add mods...\" here and choose qkl_boot.ast in that folder.\n\nOpen the download page now?", MB_YESNO | MB_ICONINFORMATION) == IDYES)
                ShellExecuteW(g_wnd, L"open", kPage, nullptr, nullptr, SW_SHOWNORMAL);
        }
        else if (kind == L"@added")
        {
            std::wstring names = rest;
            for (size_t i; (i = names.find(L'|')) != std::wstring::npos;) names.replace(i, 1, L"\n");
            SendMessageW(Item(ID_BAR), PBM_SETPOS, 1000, 0);
            SetWindowTextW(Item(ID_STATUS), L"Added.");
            Say(L"Added:\n" + names + L"\n\nPress Play and choose it in the launcher's list.", MB_ICONINFORMATION);
        }
        else if (stopped)
        {
            SetWindowTextW(Item(ID_STATUS), g_adding ? L"Stopped. Add the mod again to finish it." : L"Stopped. Build goes on where it was.");
        }
        else
        {
            SetWindowTextW(Item(ID_STATUS), L"It didn't work.");
            Say(kind == L"@error" ? rest : L"The builder stopped unexpectedly. The end of build\\log.txt may say why.", MB_ICONERROR);
        }
    }

    bool Pick(bool folder, std::wstring& path)
    {
        IFileOpenDialog* d = nullptr;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return false;
        DWORD o = 0;
        d->GetOptions(&o);
        d->SetOptions(o | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
        const COMDLG_FILTERSPEC f[] = { { L"Disc images (*.iso)", L"*.iso" }, { L"All files", L"*.*" } };
        if (!folder) d->SetFileTypes(2, f);
        bool ok = false;
        IShellItem* i = nullptr;
        if (SUCCEEDED(d->Show(g_wnd)) && SUCCEEDED(d->GetResult(&i)))
        {
            PWSTR p = nullptr;
            if (SUCCEEDED(i->GetDisplayName(SIGDN_FILESYSPATH, &p))) { path = p; CoTaskMemFree(p); ok = true; }
            i->Release();
        }
        d->Release();
        return ok;
    }

    // the files of mods, each in quotes
    std::wstring PickMods()
    {
        std::wstring out;
        IFileOpenDialog* d = nullptr;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return out;
        DWORD o = 0;
        d->GetOptions(&o);
        d->SetOptions(o | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_ALLOWMULTISELECT);
        d->SetTitle(L"Choose what you downloaded: qkl_boot.ast in Revamped's folder, uniform packs, scorebugs");
        const COMDLG_FILTERSPEC f[] = { { L"Mods", L"*.zip;*.rar;*.7z;*.ast" }, { L"All files", L"*.*" } };
        d->SetFileTypes(2, f);
        IShellItemArray* a = nullptr;
        if (SUCCEEDED(d->Show(g_wnd)) && SUCCEEDED(d->GetResults(&a)))
        {
            DWORD n = 0;
            a->GetCount(&n);
            for (DWORD k = 0; k < n; k++)
            {
                IShellItem* i = nullptr;
                if (FAILED(a->GetItemAt(k, &i))) continue;
                PWSTR p = nullptr;
                if (SUCCEEDED(i->GetDisplayName(SIGDN_FILESYSPATH, &p))) { out += L" \"" + std::wstring(p) + L"\""; CoTaskMemFree(p); }
                i->Release();
            }
            a->Release();
        }
        d->Release();
        return out;
    }

    void Command(int id, int code)
    {
        std::wstring p;
        if (id == ID_ISO_PICK && Pick(false, p)) SetWindowTextW(Item(ID_ISO), p.c_str());
        else if (id == ID_ROOT_PICK && Pick(true, p))
        {
            // a folder with other things in it gets a folder of its own
            WIN32_FIND_DATAW fd;
            bool other = false;
            HANDLE h = Exists(p + L"\\build\\state.json") ? INVALID_HANDLE_VALUE : FindFirstFileW((p + L"\\*").c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE)
            {
                do other |= wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L".."); while (FindNextFileW(h, &fd));
                FindClose(h);
            }
            if (other) p += p.back() == L'\\' ? L"NCAA 14" : L"\\NCAA 14";
            SetWindowTextW(Item(ID_ROOT), p.c_str());
        }
        else if (id == ID_ROOT && code == EN_CHANGE)
        {
            if (const std::wstring i = IsoOf(Text(ID_ROOT)); !i.empty() && Text(ID_ISO).empty()) SetWindowTextW(Item(ID_ISO), i.c_str());
            Buttons();
        }
        else if (id == ID_BUILD && g_busy)
        {
            if (Say(g_adding ? L"Stop adding the mod?" : L"Stop building? What is done so far is kept.", MB_YESNO | MB_ICONQUESTION) == IDYES && g_busy) { g_stop = true; TerminateJobObject(g_job, 1); }
        }
        else if (id == ID_BUILD)
        {
            if (!Exists(Text(ID_ISO))) { Say(L"Choose your NCAA Football 14 disc image first.", MB_ICONINFORMATION); SetFocus(Item(ID_ISO)); }
            else if (Text(ID_ROOT).size() < 4) Say(L"Choose a folder for the game.", MB_ICONINFORMATION);
            else Start(L"");
        }
        else if (id == ID_UPDATE) Start(L"--check");
        else if (id == ID_MODS)
        {
            if (const std::wstring m = PickMods(); !m.empty()) Start(L"--add" + m);
        }
        else if (id == ID_PLAY)
        {
            const std::wstring g = Text(ID_ROOT) + L"\\game";
            if (INT_PTR(ShellExecuteW(g_wnd, L"open", (g + L"\\NCAA14 Launcher.exe").c_str(), nullptr, g.c_str(), SW_SHOWNORMAL)) > 32) DestroyWindow(g_wnd);
        }
        else if (id == ID_LOG)
        {
            const std::wstring l = Text(ID_ROOT) + L"\\build\\log.txt";
            if (Exists(l)) ShellExecuteW(g_wnd, L"open", l.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            else Say(L"There is no log yet.", MB_ICONINFORMATION);
        }
    }

    void Layout()
    {
        RECT r;
        GetClientRect(g_wnd, &r);
        const UINT dpi = GetDpiForWindow(g_wnd);
        auto S = [&](int v) { return MulDiv(v, int(dpi), 96); };
        const int pad = S(16), w = r.right - 2 * pad, b = S(100), h = S(28);
        int y = pad;
        auto at = [&](int id, int x, int width, int height) { MoveWindow(Item(id), pad + x, y, width, height, TRUE); };
        at(ID_HEAD, 0, w, S(30)); y += S(32);
        at(ID_SUB, 0, w, S(22)); y += S(32);
        at(ID_LABEL1, 0, w, S(20)); y += S(22);
        at(ID_ISO, 0, w - b - S(8), h); at(ID_ISO_PICK, w - b, b, h); y += S(38);
        at(ID_LABEL2, 0, w, S(20)); y += S(22);
        at(ID_ROOT, 0, w - b - S(8), h); at(ID_ROOT_PICK, w - b, b, h); y += S(38);
        at(ID_NOTE, 0, w, S(58)); y += S(64);
        at(ID_STATUS, 0, w, S(20)); y += S(22);
        at(ID_BAR, 0, w, S(16)); y += S(26);
        const int bottom = r.bottom - pad - S(34);
        at(ID_LIST, 0, w, std::max(S(40), bottom - y - S(12))); y = bottom;
        at(ID_LOG, 0, S(90), S(34)); at(ID_UPDATE, S(98), S(140), S(34)); at(ID_MODS, S(246), S(110), S(34));
        at(ID_PLAY, w - 2 * b - S(8), b, S(34)); at(ID_BUILD, w - b, b, S(34));
    }
    void Fonts()
    {
        if (g_font) DeleteObject(g_font);
        if (g_title) DeleteObject(g_title);
        const UINT dpi = GetDpiForWindow(g_wnd);
        NONCLIENTMETRICSW nm{ sizeof(nm) };
        SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(nm), &nm, 0, dpi);
        LOGFONTW lf = nm.lfMessageFont;
        lf.lfHeight = -MulDiv(10, int(dpi), 72);
        g_font = CreateFontIndirectW(&lf);
        lf.lfHeight = -MulDiv(16, int(dpi), 72); lf.lfWeight = FW_SEMIBOLD;
        g_title = CreateFontIndirectW(&lf);
        for (HWND c = GetWindow(g_wnd, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) SendMessageW(c, WM_SETFONT, WPARAM(GetDlgCtrlID(c) == ID_HEAD ? g_title : g_font), TRUE);
    }

    LRESULT CALLBACK WndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        switch (msg)
        {
        case WM_CREATE:
        {
            g_wnd = wnd;
            HINSTANCE hi = ((CREATESTRUCTW*)lp)->hInstance;
            auto make = [&](int id, const wchar_t* kind, const wchar_t* text, DWORD style, DWORD ex = 0) {
                return CreateWindowExW(ex, kind, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, wnd, HMENU(INT_PTR(id)), hi, nullptr); };
            // (in this order the Tab key goes through them)
            make(ID_HEAD, L"STATIC", L"NCAA Football 14 for Windows", 0);
            make(ID_SUB, L"STATIC", L"Builds the game for this PC from your own disc image.", 0);
            make(ID_LABEL1, L"STATIC", L"Your disc image (Xbox 360, .iso)", 0);
            make(ID_ISO, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE);
            make(ID_ISO_PICK, L"BUTTON", L"Browse...", WS_TABSTOP);
            make(ID_LABEL2, L"STATIC", L"Folder for the game", 0);
            make(ID_ROOT, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE);
            make(ID_ROOT_PICK, L"BUTTON", L"Browse...", WS_TABSTOP);
            make(ID_NOTE, L"STATIC", kFirst, SS_NOPREFIX);
            make(ID_STATUS, L"STATIC", L"Choose your disc image and press Build.", SS_ENDELLIPSIS);
            make(ID_BAR, PROGRESS_CLASSW, L"", 0);
            make(ID_LIST, L"EDIT", L"", WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, WS_EX_CLIENTEDGE);
            make(ID_LOG, L"BUTTON", L"Open log", WS_TABSTOP);
            make(ID_UPDATE, L"BUTTON", L"Check for updates", WS_TABSTOP);
            make(ID_MODS, L"BUTTON", L"Add mods...", WS_TABSTOP);
            make(ID_PLAY, L"BUTTON", L"Play", WS_TABSTOP);
            make(ID_BUILD, L"BUTTON", L"Build", WS_TABSTOP | BS_DEFPUSHBUTTON);
            SendMessageW(Item(ID_BAR), PBM_SETRANGE32, 0, 1000);
            SendMessageW(Item(ID_LIST), EM_SETLIMITTEXT, 0, 0);
            Fonts();
            // the builder in a game's folder belongs to that game
            SetWindowTextW(Item(ID_ROOT), Exists(g_dir + L"\\build\\state.json") ? g_dir.c_str() : L"C:\\NCAA 14");
            Buttons();
            if (IsWindowEnabled(Item(ID_PLAY)))
            {
                SetWindowTextW(Item(ID_STATUS), L"Ready to play.");
                Start(L"--check", true);
            }
            return 0;
        }
        case WM_LINE:
        {
            auto* s = (std::string*)lp;
            OnLine(Wide(*s));
            delete s;
            return 0;
        }
        case WM_ENDED: OnEnded(); return 0;
        case WM_COMMAND:
            if (LOWORD(wp) == IDOK) Command(ID_BUILD, 0);
            else if (LOWORD(wp) != IDCANCEL) Command(LOWORD(wp), HIWORD(wp));
            return 0;
        case WM_CLOSE:
            if (g_busy && !g_quiet && Say(L"Stop building and close? What is done so far is kept.", MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
            DestroyWindow(wnd);     // (the job ends what is still running)
            return 0;
        case WM_SIZE: Layout(); return 0;
        case WM_DPICHANGED:
        {
            RECT* r = (RECT*)lp;
            SetWindowPos(wnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
            Fonts(); Layout();
            return 0;
        }
        case WM_GETMINMAXINFO:
        {
            const UINT dpi = GetDpiForWindow(wnd);
            ((MINMAXINFO*)lp)->ptMinTrackSize = { MulDiv(620, int(dpi), 96), MulDiv(500, int(dpi), 96) };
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
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX cc{ sizeof(cc), ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&cc);
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    g_exe = exe;
    g_dir = g_exe.substr(0, g_exe.find_last_of(L"\\/"));

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc; wc.hInstance = hi; wc.lpszClassName = L"NCAABuilder";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassW(&wc);
    const UINT dpi = GetDpiForSystem();
    HWND wnd = CreateWindowW(wc.lpszClassName, kTitle, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                             MulDiv(640, int(dpi), 96), MulDiv(580, int(dpi), 96), nullptr, nullptr, hi, nullptr);
    ShowWindow(wnd, show);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0))
    {
        if (IsDialogMessageW(wnd, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
