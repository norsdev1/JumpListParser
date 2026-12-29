// "JumpList Bypass" checks: signs that the jump lists were deleted, emptied or kept from recording.
#pragma once
#include "common.h"
#include "../core/hive.hpp"
#include <winioctl.h>
#include <set>

struct Check { int status = 0; std::wstring name, result, detail; };   // status: 0 OK, 1 FAIL, 2 WARN
struct ListFact { std::wstring file, user, app, problem; int live = 0; bool custom = false, readOnly = false, emptied = false; ULONGLONG created = 0; };
struct RecordFacts { std::vector<ListFact> lists; int entries = 0; ULONGLONG oldest = 0, newest = 0; };   // from the loaded lists
static const ULONGLONG DAY = 864000000000ULL, MINUTE = 600000000ULL;   // in FILETIME units
static const wchar_t* TWEAK_NOTE = L"\nTweak, cleaning and debloat programs also do this, so it is not proof by itself.";

static bool RegDword(HKEY root, const std::wstring& key, const wchar_t* val, DWORD& out) {
    DWORD sz = sizeof(out);
    return RegGetValueW(root, key.c_str(), val, RRF_RT_REG_DWORD, nullptr, &out, &sz) == ERROR_SUCCESS;
}
static ULONGLONG WindowsInstallTime() {   // a big Windows update counts as an install too
    DWORD t = 0;
    return RegDword(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"InstallDate", t) && t ? (t + 11644473600ULL) * 10000000ULL : 0;
}
static ULONGLONG Now() { FILETIME f; GetSystemTimeAsFileTime(&f); return FtToU(f); }
static bool RealUser(const Profile& p) {   // not a service account
    return GetFileAttributesW((p.home + L"\\NTUSER.DAT").c_str()) != INVALID_FILE_ATTRIBUTES && Lower(p.home).find(L"\\windows\\") == std::wstring::npos;
}

// The change journal of the Windows drive. If it cannot be opened, the check says why.
static HANDLE OpenJournal(USN_JOURNAL_DATA& jd, Check& c) {
    wchar_t win[MAX_PATH] = L"C:\\Windows"; GetWindowsDirectoryW(win, MAX_PATH);
    HANDLE hv = CreateFileW((L"\\\\.\\" + std::wstring(win, 2)).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    DWORD br = 0;
    if (hv != INVALID_HANDLE_VALUE && DeviceIoControl(hv, FSCTL_QUERY_USN_JOURNAL, nullptr, 0, &jd, sizeof(jd), &br, nullptr)) return hv;
    DWORD e = GetLastError();
    if (hv != INVALID_HANDLE_VALUE) CloseHandle(hv);
    bool off = e == ERROR_JOURNAL_NOT_ACTIVE || e == ERROR_JOURNAL_DELETE_IN_PROGRESS;
    c.status = 2; c.result = off ? L"Journal is off" : L"Could not check";
    c.detail = off ? L"The change journal of the Windows drive was deleted or turned off, so deletions cannot be seen." : Fmt(L"The change journal could not be read (error %lu).", e);
    return INVALID_HANDLE_VALUE;
}

static Check DeletedCheck() {
    Check c; c.name = L"Jump lists deleted"; c.status = 2; c.result = L"Could not check";
    USN_JOURNAL_DATA jd{}; DWORD br = 0;
    HANDLE hv = OpenJournal(jd, c);
    if (hv == INVALID_HANDLE_VALUE) return c;
    READ_USN_JOURNAL_DATA rd{}; rd.StartUsn = jd.FirstUsn; rd.ReasonMask = 0xFFFFFFFF; rd.UsnJournalID = jd.UsnJournalID;
    std::vector<BYTE> buf(1 << 20);
    std::set<std::pair<ULONGLONG, bool>> seen;   // (file id, renamed): a delete is written more than once
    std::set<ULONGLONG> files; std::vector<ULONGLONG> times;      // one time for each file
    ULONGLONG first = 0; bool folder = false; int found = 0;
    std::wstring list;
    while (DeviceIoControl(hv, FSCTL_READ_USN_JOURNAL, &rd, sizeof(rd), buf.data(), (DWORD)buf.size(), &br, nullptr) && br > sizeof(USN)) {
        USN next = *(USN*)buf.data();
        for (DWORD off = sizeof(USN); off + sizeof(USN_RECORD) <= br;) {
            auto* r = (USN_RECORD*)(buf.data() + off);
            if (r->RecordLength == 0 || off + r->RecordLength > br) break;
            if (r->MajorVersion == 2) {
                if (!first) first = (ULONGLONG)r->TimeStamp.QuadPart;
                bool gone = r->Reason & USN_REASON_FILE_DELETE, moved = r->Reason & USN_REASON_RENAME_OLD_NAME;
                if (gone || moved) {
                    std::wstring name((const wchar_t*)((const BYTE*)r + r->FileNameOffset), r->FileNameLength / 2), n = Lower(name);
                    // custom lists are left out: Windows replaces those files all the time
                    static const std::wstring ext = L".automaticdestinations-ms";
                    bool dir = n == L"automaticdestinations", file = n.size() > ext.size() && n.compare(n.size() - ext.size(), ext.size(), ext) == 0;
                    if ((dir || file) && seen.insert({ r->FileReferenceNumber, moved }).second) {
                        folder = folder || dir;
                        if (files.insert(r->FileReferenceNumber).second) times.push_back((ULONGLONG)r->TimeStamp.QuadPart);
                        if (++found <= 200) list += L"    " + FmtTime((ULONGLONG)r->TimeStamp.QuadPart) + L"  " + name + (moved ? L" was renamed or moved away\n" : L" was deleted\n");
                    }
                }
            }
            off += r->RecordLength;
        }
        if (next == rd.StartUsn) break;
        rd.StartUsn = next;
    }
    DWORD end = GetLastError();
    CloseHandle(hv);
    if (!first) { c.detail = Fmt(L"The change journal could not be read (error %lu).", end); return c; }     // no records at all is not the same as no deletion
    bool bulk = false;                           // several at once: cleaned, not one app that was removed
    for (size_t i = 2; i < times.size(); i++) bulk = bulk || times[i] - times[i - 2] < MINUTE;
    c.status = bulk || folder ? 1 : found ? 2 : 0;
    c.result = folder ? L"The folder was deleted" : found ? Fmt(bulk ? L"%d found, several at once" : L"%d found", found) : L"No";
    c.detail = found ? list : L"The change journal has no deleted jump list.\n";
    if (found && !bulk && !folder) c.detail += L"\nA single deletion can be normal, for example when an app was removed.";
    if (bulk || folder) c.detail += TWEAK_NOTE;
    c.detail += L"\nThe journal goes back to " + FmtTime(first) + L". Older deletions are not visible.";
    return c;
}

static Check JournalCheck(ULONGLONG installed) {     // a deleted journal takes the traces of other deletions with it
    Check c; c.name = L"Journal reset";
    USN_JOURNAL_DATA jd{};
    HANDLE hv = OpenJournal(jd, c);
    if (hv == INVALID_HANDLE_VALUE) { if (c.result == L"Journal is off") c.status = 1; return c; }
    CloseHandle(hv);
    ULONGLONG made = jd.UsnJournalID, boot = Now() - GetTickCount64() * 10000ULL, mb = (ULONGLONG)jd.MaximumSize >> 20;      // its id is the time it was made
    bool late = !installed || made > installed + 3 * DAY, session = late && made > boot, small = mb < 32;
    c.status = session ? 1 : (late && installed) || small ? 2 : 0;
    c.result = session ? L"Made again since the last start" : late && installed ? L"Newer than Windows" : small ? Fmt(L"Only %llu MB", mb) : L"No";
    c.detail = L"Journal made: " + FmtTime(made) + L"\nPC started: " + FmtTime(boot) + L"\nWindows installed: " + (installed ? FmtTime(installed) : L"unknown") + Fmt(L"\nMaximum size: %llu MB", mb);
    if (session || (late && installed)) c.detail += L"\n\nWindows makes the journal when it is installed. A newer one means the old one was deleted,\nand with it the traces of files that were deleted before.\nRepairing the drive (chkdsk) can also do this.";
    if (small) c.detail += L"\n\nThe usual size is 32 MB. A smaller journal forgets old changes sooner.";
    return c;
}

static Check FolderCheck(const std::vector<Profile>& users) {
    Check c; c.name = L"Folder missing or made again"; int seen = 0;
    for (auto& p : users) {
        if (!RealUser(p)) continue;
        seen++;
        WIN32_FILE_ATTRIBUTE_DATA d{}, h{};
        std::wstring dir = p.recent + L"\\AutomaticDestinations";
        c.detail += p.user + L":\n";
        if (!GetFileAttributesExW(dir.c_str(), GetFileExInfoStandard, &d)) {
            DWORD e = GetLastError(); bool gone = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND;
            c.detail += gone ? L"    the folder is missing: " + dir + L"\n" : Fmt(L"    the folder could not be opened (error %lu)\n", e);
            if (gone && p.loaded) c.status = 1; else if (c.status == 0) c.status = 2;      // a user who never logged on again may have none
            continue;
        }
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { c.status = 1; c.detail += L"    a file has the name of the folder, so nothing can be recorded\n"; continue; }
        GetFileAttributesExW(p.home.c_str(), GetFileExInfoStandard, &h);
        ULONGLONG made = FtToU(d.ftCreationTime), user = FtToU(h.ftCreationTime);
        c.detail += L"    folder created " + FmtTime(made) + L", user created " + FmtTime(user) + L"\n";
        if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { c.detail += L"    the folder is a link to another place\n"; if (!c.status) c.status = 2; }
        if (user && made > user + 3 * DAY) { c.detail += L"    the folder is newer than the user: the old one was deleted\n"; if (!c.status) c.status = 2; }
    }
    if (!seen) { c.status = 2; c.detail = L"No user folder was found."; }
    c.result = c.status == 0 ? L"No" : c.status == 1 ? L"Missing" : L"Look closer";
    return c;
}

static Check SettingsCheck(const std::vector<Profile>& users) {
    Check c; c.name = L"Recording turned off"; int read = 0; std::wstring missed;
    const std::wstring exp = L"\\Software\\Microsoft\\Windows\\CurrentVersion\\";
    DWORD v;
    // number(key, value, out) reads the registry of the user, or the file of a user who is not logged on
    auto look = [&](auto number, const std::wstring& who) {
        if (number(L"Explorer\\Advanced", L"Start_TrackDocs") && !v) {
            c.status = 1; c.detail += who + L": \"Show recently opened items in Start, Jump Lists and File Explorer\" is off.\n    Turning it off also deletes the jump lists.\n";
        }
        for (const wchar_t* n : { L"NoRecentDocsHistory", L"ClearRecentDocsOnExit" })
            if (number(L"Policies\\Explorer", n) && v) { c.status = 1; c.detail += who + Fmt(L": policy %ls = %lu\n", n, v); }
    };
    look([&](const std::wstring& k, const wchar_t* n) { return RegDword(HKEY_LOCAL_MACHINE, exp.substr(1) + k, n, v); }, L"All users");
    for (auto& p : users) {
        if (!RealUser(p)) continue;
        if (p.loaded) { read++; look([&](const std::wstring& k, const wchar_t* n) { return RegDword(HKEY_USERS, p.sid + exp + k, n, v); }, p.user); continue; }
        jl::Bytes file;
        if (!readUserHive(p, file)) { missed += p.user + L": not logged on, and the settings file could not be read\n"; continue; }
        read++;
        look([&](const std::wstring& k, const wchar_t* n) { uint32_t x = 0; bool ok = jl::hiveNumber(file, narrow(exp.substr(1) + k), narrow(n), x); v = x; return ok; }, p.user + L" (not logged on)");
    }
    c.result = c.status ? L"Yes" : L"No";
    if (c.status) c.detail += TWEAK_NOTE;
    else c.detail = L"No setting or policy stops Windows from recording opened files.";
    if (!read && !c.status) { c.status = 2; c.result = L"Could not check"; }
    if (!missed.empty()) c.detail += L"\n\n" + missed;
    return c;
}

static Check EmptiedCheck(const RecordFacts& f) {
    Check c; c.name = L"Lists emptied"; int n = 0;
    for (auto& l : f.lists) if (l.emptied) { n++; c.detail += L"    " + l.app + L" (" + l.user + L")\n"; }
    c.status = n ? 2 : 0; c.result = n ? Fmt(L"%d found", n) : L"No";
    c.detail = n ? L"These lists had entries before, but have none now. Somebody removed all of them:\n" + c.detail : L"No list lost all of its entries.";
    return c;
}
static Check ReadOnlyCheck(const RecordFacts& f) {
    Check c; c.name = L"Files made read-only"; int n = 0;
    for (auto& l : f.lists) if (l.readOnly) { n++; c.detail += L"    " + l.app + L" (" + l.user + L")\n    " + l.file + L"\n"; }
    c.status = n ? 1 : 0; c.result = n ? Fmt(L"%d found", n) : L"No";
    c.detail = n ? L"Windows cannot write new entries to these lists. It never makes them read-only itself:\n" + c.detail : L"Windows can write to all lists.";
    return c;
}
static Check DamagedCheck(const RecordFacts& f) {
    Check c; c.name = L"Damaged lists"; int n = 0;
    for (auto& l : f.lists) if (!l.problem.empty()) { n++; c.detail += L"    " + l.app + L" (" + l.user + L"): " + l.problem + L"\n    " + l.file + L"\n"; }
    c.status = n ? 2 : 0; c.result = n ? Fmt(L"%d found", n) : L"No";
    c.detail = n ? L"These files are empty, damaged or were changed by something else than Windows:\n" + c.detail : L"All lists could be read completely.";
    return c;
}

static Check HistoryCheck(const RecordFacts& f, ULONGLONG installed) {
    Check c; c.name = L"Record history";
    ULONGLONG file = 0; int files = 0;
    for (auto& l : f.lists) if (!l.custom) { files++; if (l.created && (!file || l.created < file)) file = l.created; }
    c.detail = Fmt(L"Lists of opened files: %d, with %d entries\n", files, f.entries) + L"Oldest list file: " + FmtTime(file) + L"\nOldest entry: " + FmtTime(f.oldest) + L"\nWindows installed: " + (installed ? FmtTime(installed) : L"unknown");
    if (!f.entries) { c.status = 1; c.result = L"No records"; c.detail += TWEAK_NOTE; return c; }
    bool old = !installed || Now() > installed + 7 * DAY;                     // a fresh Windows has few records anyway
    bool few = old && f.entries < 15, late = installed && file > installed + 7 * DAY;
    c.status = few || late ? 2 : 0;
    c.result = few ? Fmt(L"Only %d entries", f.entries) : late ? L"Starts late" : L"Normal";
    if (few || late) c.detail += L"\n\nA Windows that has been in use for a while normally has many entries,\nand list files from around the day it was installed. The older ones may have been deleted.";
    return c;
}
static Check NewestCheck(const RecordFacts& f) {
    Check c; c.name = L"Recording stopped";
    bool stale = !f.newest || Now() > f.newest + 7 * DAY;
    c.status = stale ? 2 : 0; c.result = stale ? L"No new records" : L"No";
    c.detail = L"Newest entry: " + FmtTime(f.newest);
    if (stale) c.detail += L"\n\nNothing was recorded in the last 7 days. The PC was not used, or recording is turned off.";
    return c;
}

static std::vector<Check> RunChecks(const RecordFacts& f) {
    ULONGLONG installed = WindowsInstallTime(); auto users = profiles();
    return { DeletedCheck(), JournalCheck(installed), FolderCheck(users), SettingsCheck(users), EmptiedCheck(f), ReadOnlyCheck(f), DamagedCheck(f), HistoryCheck(f, installed), NewestCheck(f) };
}
