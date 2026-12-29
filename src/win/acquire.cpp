#include "win.hpp"
#include "../core/hive.hpp"
#include <shlwapi.h>
#include <algorithm>
#include <filesystem>
#include <set>

std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n);
    return w;
}
std::string narrow(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}
static std::string fromAnsi(const char* p, size_t n) {
    int k = MultiByteToWideChar(CP_ACP, 0, p, int(n), nullptr, 0);
    std::wstring w(k, 0);
    MultiByteToWideChar(CP_ACP, 0, p, int(n), &w[0], k);
    return narrow(w);
}
static std::wstring low(std::wstring s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
static uint64_t u64(const FILETIME& f) { return (uint64_t)f.dwHighDateTime << 32 | f.dwLowDateTime; }
static bool ends(const std::wstring& s, const wchar_t* e) { size_t n = wcslen(e); return s.size() >= n && s.compare(s.size() - n, n, e) == 0; }
static std::wstring leaf(const std::wstring& p) { return p.substr(p.find_last_of(L"\\/") + 1); }

static bool readFile(const std::wstring& path, jl::Bytes& out, DWORD& error) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) { error = GetLastError(); return false; }
    LARGE_INTEGER size{}; GetFileSizeEx(h, &size);
    out.resize((size_t)std::min<LONGLONG>(size.QuadPart, 64u << 20));       // real ones are a few MB at most
    DWORD got = 0; size_t n = 0;
    while (n < out.size() && ReadFile(h, &out[n], DWORD(out.size() - n), &got, nullptr) && got) n += got;
    out.resize(n);
    CloseHandle(h);
    return true;
}
// Calls each(path, file) for the files under dir. Links are not followed.
template <class F> static void walk(const std::wstring& dir, int depth, F&& each) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::wstring n = fd.cFileName, p = dir + L"\\" + n;
        if (n == L"." || n == L"..") continue;
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) each(p, fd);
        else if (depth > 0 && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) walk(p, depth - 1, each);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

// ------------------------------------------------------------ registry and users
static std::wstring regText(HKEY root, const std::wstring& key, const wchar_t* val) {
    wchar_t b[2048]; DWORD sz = sizeof(b);
    return RegGetValueW(root, key.c_str(), val, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, b, &sz) == ERROR_SUCCESS ? b : L"";
}
template <class F> static void regKeys(HKEY root, const std::wstring& key, F&& each) {
    HKEY k; if (RegOpenKeyExW(root, key.c_str(), 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    wchar_t n[512]; DWORD len = 512;
    for (DWORD i = 0; RegEnumKeyExW(k, i, n, &len, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS; i++, len = 512) each(std::wstring(n));
    RegCloseKey(k);
}
template <class F> static void regValues(HKEY root, const std::wstring& key, F&& each) {      // each(name, text)
    HKEY k; if (RegOpenKeyExW(root, key.c_str(), 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    std::vector<wchar_t> n(16384), d(4097);
    for (DWORD i = 0;; i++) {
        DWORD len = (DWORD)n.size(), size = 8192, type = 0;
        LONG r = RegEnumValueW(k, i, n.data(), &len, nullptr, &type, (BYTE*)d.data(), &size);
        if (r != ERROR_SUCCESS && r != ERROR_MORE_DATA) break;
        d[r == ERROR_SUCCESS ? size / 2 : 0] = 0;
        each(std::wstring(n.data(), len), type == REG_SZ || type == REG_EXPAND_SZ ? std::wstring(d.data()) : std::wstring());
    }
    RegCloseKey(k);
}
static std::wstring expand(std::wstring s, const std::wstring& home) {
    static const std::wstring var = L"%userprofile%";
    size_t p = low(s).find(var);
    if (p != std::wstring::npos) s = s.substr(0, p) + home + s.substr(p + var.size());
    wchar_t b[2048]; DWORD n = ExpandEnvironmentStringsW(s.c_str(), b, 2048);
    return n && n <= 2048 ? b : s;
}
std::vector<Profile> profiles() {
    std::vector<Profile> out;
    const std::wstring list = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList";
    regKeys(HKEY_LOCAL_MACHINE, list, [&](const std::wstring& sid) {
        Profile p; p.sid = sid; p.home = expand(regText(HKEY_LOCAL_MACHINE, list + L"\\" + sid, L"ProfileImagePath"), L"");
        if (p.home.empty()) return;
        p.user = leaf(p.home);
        const std::wstring folders = sid + L"\\Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders";
        HKEY k; if (RegOpenKeyExW(HKEY_USERS, folders.c_str(), 0, KEY_READ, &k) == ERROR_SUCCESS) { p.loaded = true; RegCloseKey(k); }
        std::wstring r = regText(HKEY_USERS, folders, L"Recent");          // it can be moved
        p.recent = r.empty() || r.compare(0, 2, L"\\\\") == 0 ? p.home + L"\\AppData\\Roaming\\Microsoft\\Windows\\Recent" : expand(r, p.home);
        out.push_back(p);
    });
    return out;
}

bool readUserHive(const Profile& p, jl::Bytes& out) { DWORD e; return readFile(p.home + L"\\NTUSER.DAT", out, e) && jl::isHive(out); }

// ------------------------------------------------------------ names of the apps
// The file name of a jump list is a hash of the app's id or path. Hash every app this PC knows, then look the names up.
static void addShortcuts(const std::wstring& dir, jl::AppNames& names) {
    walk(dir, 6, [&](const std::wstring& p, const WIN32_FIND_DATAW&) {
        if (!ends(low(p), L".lnk")) return;
        jl::Bytes b; DWORD e; jl::Shortcut s;
        if (!readFile(p, b, e) || !jl::readShortcut(b, s)) return;
        std::wstring name = leaf(p);
        if (!s.appModelId.empty()) names.add(s.appModelId, narrow(name.substr(0, name.size() - 4)));
        names.add(s.path());
    });
}
static jl::AppNames knownApps(const std::vector<Profile>& users) {
    jl::AppNames names;
    wchar_t win[MAX_PATH] = L"C:\\Windows"; GetWindowsDirectoryW(win, MAX_PATH);
    auto env = [&](const wchar_t* v) { std::wstring s = expand(v, L""); return s[0] == L'%' ? std::string() : narrow(s); };
    names.folders = { { "{1AC14E77-02E7-4E5D-B744-2EB1AE5198B7}", narrow(win) + "\\System32" }, { "{D65231B0-B2F1-4857-A4CE-A8E7C6EA7D27}", narrow(win) + "\\SysWOW64" }, { "{F38BF404-1D43-42F2-9305-67DE0B28FC23}", narrow(win) },
                      { "{6D809377-6AF0-444B-8957-A3773F02200E}", env(L"%ProgramFiles%") }, { "{7C5A40EF-A0FB-4BFC-874A-C0F2E0B9FA8E}", env(L"%ProgramFiles(x86)%") } };
    const std::wstring cv = L"\\Software\\Microsoft\\Windows\\CurrentVersion";
    auto modelIds = [&](HKEY root, const std::wstring& key) {
        regKeys(root, key, [&](const std::wstring& id) {
            std::wstring n = resourceText(regText(root, key + L"\\" + id, L"DisplayName"));
            if (!n.empty() && (n[0] == L'@' || low(n).compare(0, 12, L"ms-resource:") == 0)) n.clear();     // a text that could not be looked up
            names.add(narrow(id), narrow(n));
        });
    };
    modelIds(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Classes\\AppUserModelId");
    addShortcuts(expand(L"%ProgramData%", L"") + L"\\Microsoft\\Windows\\Start Menu", names);
    for (auto& u : users) {
        std::wstring ms = u.home + L"\\AppData\\Roaming\\Microsoft\\";
        addShortcuts(ms + L"Windows\\Start Menu", names); addShortcuts(ms + L"Internet Explorer\\Quick Launch", names);
        if (!u.loaded) continue;
        modelIds(HKEY_USERS, u.sid + L"\\Software\\Classes\\AppUserModelId");
        regValues(HKEY_USERS, u.sid + L"_Classes\\Local Settings\\Software\\Microsoft\\Windows\\Shell\\MuiCache", [&](const std::wstring& n, const std::wstring& t) {
            static const wchar_t* tail = L".FriendlyAppName";
            if (ends(n, tail)) names.add(narrow(n.substr(0, n.size() - wcslen(tail))), narrow(t));
        });
        std::wstring ua = u.sid + cv + L"\\Explorer\\UserAssist";          // every program the user started, letters shifted by 13
        regKeys(HKEY_USERS, ua, [&](const std::wstring& g) {
            regValues(HKEY_USERS, ua + L"\\" + g + L"\\Count", [&](std::wstring n, const std::wstring&) {
                for (wchar_t& c : n) if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z')) c = ((c | 32) - L'a') < 13 ? c + 13 : c - 13;
                if (n.compare(0, 5, L"UEME_") != 0 && !ends(low(n), L".lnk")) names.add(narrow(n));
            });
        });
        regValues(HKEY_USERS, u.sid + cv + L"\\Search\\JumplistData", [&](const std::wstring& n, const std::wstring&) { names.add(narrow(n)); });
    }
    regKeys(HKEY_LOCAL_MACHINE, cv.substr(1) + L"\\App Paths", [&](const std::wstring& n) {
        std::wstring p = regText(HKEY_LOCAL_MACHINE, cv.substr(1) + L"\\App Paths\\" + n, nullptr);
        p.erase(std::remove(p.begin(), p.end(), L'"'), p.end());
        names.add(narrow(expand(p, L"")));
    });
    return names;
}
static void nameLists(Loaded& l, jl::AppNames names) {
    for (auto& f : l.lists) for (auto& e : f.list.entries) if (ends(low(widen(e.path)), L".exe")) names.add(e.path);      // programs in the lists
    for (auto& f : l.lists)                                                 // the tasks of an app start the app itself
        if (f.list.custom && f.list.appId) for (auto& e : f.list.entries) if (e.category == "Tasks" && !e.path.empty()) { names.set(f.list.appId, jl::prettyName(e.path)); break; }
    for (auto& f : l.lists) {
        std::string n = names.find(f.list.appId);
        f.app = !f.list.appId ? L"Unknown" : widen(n.empty() ? jl::hex(f.list.appId, 16) : n);
    }
}
std::wstring resourceText(const std::wstring& s) {
    if (s.empty() || s[0] != L'@') return s;
    std::wstring l = low(s);                                                // only from Windows itself or an installed store app
    wchar_t win[MAX_PATH] = L"C:\\Windows"; GetWindowsDirectoryW(win, MAX_PATH);
    if (l.compare(0, 2, L"@{") != 0 && l.compare(0, 13, L"@%systemroot%") != 0 && l.compare(0, 9, L"@%windir%") != 0 && l.compare(1, wcslen(win) + 1, low(win) + L"\\") != 0) return s;
    if (l.find(L"..") != std::wstring::npos) return s;
    wchar_t b[1024];
    return SUCCEEDED(SHLoadIndirectString(s.c_str(), b, 1024, nullptr)) && b[0] ? b : s;
}

std::wstring shellFolderName(const std::wstring& id) {
    std::wstring key = L"SOFTWARE\\Classes\\CLSID\\" + id, n = resourceText(regText(HKEY_LOCAL_MACHINE, key, L"LocalizedString"));
    if (n.empty() || n[0] == L'@') n = regText(HKEY_LOCAL_MACHINE, key, nullptr);
    return n;
}

// ------------------------------------------------------------ loading
static bool addList(const std::wstring& path, const WIN32_FIND_DATAW& fd, const std::wstring& user, Loaded& out, bool any = false) {
    ListFile f; bool custom = false; uint64_t id = 0;
    bool named = jl::isJumpListName(narrow(leaf(path)), custom, id);
    if (!named && !any) return false;
    f.file = path; f.user = user; f.created = u64(fd.ftCreationTime); f.written = u64(fd.ftLastWriteTime); f.readOnly = fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY;
    jl::Bytes b; DWORD e = 0;
    if (readFile(path, b, e)) f.list = jl::readList(b, named ? custom : jl::View(b).u64(0) != 0xE11AB1A1E011CFD0ULL);
    else { f.list.custom = custom; f.list.error = "Could not be opened (error " + std::to_string(e) + ")"; }
    f.list.appId = id;
    if (!f.list.error.empty()) out.notes.push_back(leaf(path) + L": " + widen(f.list.error));
    out.lists.push_back(std::move(f));
    return true;
}
Loaded loadPC() {
    jl::ansiDecoder = fromAnsi;
    Loaded l; auto users = profiles(); std::set<std::wstring> done;
    for (auto& u : users) for (const wchar_t* d : { L"\\AutomaticDestinations", L"\\CustomDestinations" })
        if (done.insert(low(u.recent + d)).second) walk(u.recent + d, 0, [&](const std::wstring& p, const WIN32_FIND_DATAW& fd) { addList(p, fd, u.user, l); });
    nameLists(l, knownApps(users));
    return l;
}
static bool unpack(const std::wstring& zip, const std::wstring& to, std::wstring& err) {     // tar.exe is part of Windows 10 and 11
    wchar_t sys[MAX_PATH] = L""; GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring exe = std::wstring(sys) + L"\\tar.exe", cmd = L"\"" + exe + L"\" -xf \"" + zip + L"\" -C \"" + to + L"\"";
    STARTUPINFOW si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) { err = L"The .zip could not be opened (error " + std::to_wstring(GetLastError()) + L")"; return false; }
    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return true;      // a damaged .zip can still give some files; an empty result is reported by the caller
}
static std::wstring userOf(const std::wstring& path) {                     // ...\Users\<name>\...
    size_t p = low(path).find(L"\\users\\");
    if (p == std::wstring::npos) return L"";
    return path.substr(p + 7, path.find(L'\\', p + 7) - p - 7);
}
Loaded loadPath(const std::wstring& path) {
    jl::ansiDecoder = fromAnsi;
    Loaded l; std::wstring root = path, temp; std::error_code ec;
    WIN32_FIND_DATAW fd{};
    DWORD at = GetFileAttributesW(path.c_str());
    if (at == INVALID_FILE_ATTRIBUTES) { l.error = L"Not found: " + path; return l; }
    if (ends(low(path), L".zip")) {
        wchar_t t[MAX_PATH] = L""; GetTempPathW(MAX_PATH, t);
        temp = std::wstring(t) + L"JumpListParser-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
        if (!CreateDirectoryW(temp.c_str(), nullptr) || !unpack(path, temp, l.error)) {
            if (l.error.empty()) l.error = L"The .zip could not be unpacked";
            std::filesystem::remove_all(temp, ec); return l;
        }
        root = temp; at = FILE_ATTRIBUTE_DIRECTORY;
    }
    if (at & FILE_ATTRIBUTE_DIRECTORY) walk(root, 24, [&](const std::wstring& p, const WIN32_FIND_DATAW& f) { addList(p, f, userOf(p.substr(root.size())), l); });
    else {
        HANDLE h = FindFirstFileW(path.c_str(), &fd); if (h != INVALID_HANDLE_VALUE) FindClose(h);
        addList(path, fd, L"", l, true);
    }
    if (l.lists.empty()) l.error = L"No jump lists were found there (*.automaticDestinations-ms, *.customDestinations-ms).";
    if (!temp.empty()) {
        for (auto& f : l.lists) if (f.file.compare(0, temp.size(), temp) == 0) f.file = path + f.file.substr(temp.size());
        std::filesystem::remove_all(temp, ec);
    }
    nameLists(l, knownApps(profiles()));
    return l;
}
