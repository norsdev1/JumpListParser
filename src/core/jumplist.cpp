#include "jumplist.hpp"
#include "compound.hpp"
#include <algorithm>
#include <set>

namespace jl {

bool isJumpListName(const std::string& name, bool& custom, uint64_t& appId) {
    std::string n = lower(name);
    size_t dot = n.find('.');
    if (dot == std::string::npos) return false;
    std::string ext = n.substr(dot);
    if (ext == ".automaticdestinations-ms") custom = false; else if (ext == ".customdestinations-ms") custom = true; else return false;
    appId = 0;
    bool ok = dot > 0 && dot <= 16;
    for (size_t i = 0; i < dot && ok; i++) {
        char c = n[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (d < 0) ok = false; else appId = appId << 4 | unsigned(d);
    }
    if (!ok) appId = 0;                                    // a renamed copy is still a jump list
    return true;
}

static bool realPath(const std::string& p) { return p.size() > 2 && ((p[1] == ':' && p[0] != ':') || p.compare(0, 2, "\\\\") == 0); }
static void choosePath(Entry& e, const std::string& recorded) {
    std::string link = e.hasShortcut ? e.link.path() : "";
    bool isUrl = recorded.find("://") != std::string::npos;
    e.path = realPath(recorded) || isUrl || link.empty() ? recorded : link;
    if (!realPath(e.path) && !isUrl) e.path = namePath(e.path);
    if (!recorded.empty() && recorded != e.path) e.recordedPath = recorded;
}

// The DestList stream: order and times of the entries. Their shortcuts are in streams named after the entry number.
static void readDestList(View d, List& l, std::map<uint32_t, const Stream*>& links) {
    l.version = d.u32(0); l.count = d.u32(4); l.lastNumber = d.u32(16);
    const bool old = l.version < 2;                        // Windows 7 and 8
    const size_t fixed = old ? 112 : 128;
    for (size_t at = 32; d.has(at, fixed + 2);) {
        View r = d.sub(at);
        size_t chars = r.u16(fixed), len = fixed + 2 + chars * 2;
        if (!r.has(0, len)) { l.notes.push_back("the entry table is cut off"); break; }
        if (!old) len += 4 + size_t(r.u32(len));
        Entry e;
        e.volumeId = guidAt(r, 8); e.fileId = guidAt(r, 24); e.birthFileId = guidAt(r, 56);
        e.host = r.u8(73) == 0 && r.u8(74) ? utf16(r, 72, 8) : ansiz(r, 72, 16);
        e.number = r.u32(88);
        e.opened = r.u64(100); if (!saneTime(e.opened)) e.opened = 0;
        e.position = int(l.entries.size()) + 1;
        auto s = links.find(e.number);
        if (s != links.end()) { e.hasShortcut = readShortcut(s->second->data, e.link); links.erase(s); }
        choosePath(e, utf16(r, fixed + 2, chars));
        l.entries.push_back(std::move(e));
        if (!r.has(0, len)) break;
        at += len;
    }
    if (l.entries.size() < l.count) l.notes.push_back("the list says " + std::to_string(l.count) + " entries, found " + std::to_string(l.entries.size()));
}

static List readAutomatic(View file) {
    List l; Compound c;
    if (!c.open(file, l.error)) return l;
    std::map<uint32_t, const Stream*> links; const Stream* dest = nullptr;
    for (auto& s : c.streams) {
        if (s.name == "DestList") dest = &s;
        else if (!s.name.empty() && s.name.size() <= 8 && s.name.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos) links[uint32_t(strtoul(s.name.c_str(), nullptr, 16))] = &s;
        if (s.cut) l.notes.push_back("stream " + s.name + " is cut off");
    }
    if (dest) readDestList(dest->data, l, links);
    else if (!links.empty()) l.notes.push_back("the entry table (DestList) is missing");      // no streams at all: a list Windows made but never used

    // what is left was deleted from the list: shortcuts without an entry, and shortcuts in unused space
    std::set<std::string> seen;
    for (auto& e : l.entries) { seen.insert(lower(e.path)); if (e.hasShortcut) seen.insert(lower(e.link.path())); }
    auto recover = [&](View v, uint32_t number, const char* how) {
        Entry e; e.number = number;
        if (!readShortcut(v, e.link)) return;
        e.hasShortcut = true; choosePath(e, "");
        if (e.path == e.link.shellPath && e.link.guessed) return;             // partly overwritten
        if (e.path.empty() || !seen.insert(lower(e.path)).second) return;      // an older copy of an entry that is still there
        e.host = e.link.machine; e.fileId = e.link.fileId; e.birthFileId = e.link.birthFileId; e.volumeId = e.link.volumeId;
        e.recovered = how;
        l.entries.push_back(std::move(e));
    };
    for (auto& s : links) recover(s.second->data, s.first, dest ? "Its shortcut is still in the file, but the list has no entry for it" : "The entry table is missing");
    for (auto& u : c.unused)
        for (size_t at = 0; at + 76 <= u.size(); at += 64)          // shortcuts start at a sector
            if (isShortcut(View(u).sub(at))) recover(View(u).sub(at), 0, "Found in unused space of the file");
    return l;
}

static List readCustom(View f) {
    List l; l.custom = true;
    if (f.n < 12) { l.error = f.n ? "Not a jump list file" : "The file is empty"; return l; }
    l.version = f.u32(0);
    uint32_t groups = f.u32(4);
    const uint32_t FOOTER = 0xBABFFBAB;
    auto isLink = [&](size_t at) { return f.has(at, 92) && memcmp(f.p + at, f.p + at + 20, 16) == 0 && isShortcut(f.sub(at + 16)); };
    size_t at = 12; std::string group; bool start = true;
    int position = 0;
    // The groups follow each other. After something unknown, go on at the next shortcut or footer.
    while (at + 4 <= f.n) {
        if (start) {
            start = false;
            uint32_t type = f.u32(at); group.clear();
            if (type == 0 && f.has(at + 4, 2)) { size_t n = f.u16(at + 4); group = utf16(f, at + 6, n); if (f.has(at + 6, n * 2 + 4)) at += 10 + n * 2; continue; }
            if (type == 1) { uint32_t k = f.u32(at + 4); group = k == 1 ? "Frequent" : k == 2 ? "Recent" : "Known"; at += 8; continue; }
            if (type == 2) { group = "Tasks"; at += 8; continue; }
        }
        if (f.u32(at) == FOOTER) { at += 4; start = true; continue; }
        if (!isLink(at)) { at++; continue; }
        Entry e; e.custom = true; e.category = group;
        size_t used = 76;
        if (readShortcut(f.sub(at + 16), e.link)) {
            used = std::max<size_t>(76, e.link.length);
            e.hasShortcut = true; choosePath(e, "");
            e.host = e.link.machine; e.fileId = e.link.fileId; e.birthFileId = e.link.birthFileId; e.volumeId = e.link.volumeId;
            e.position = ++position;
            if (!e.path.empty()) l.entries.push_back(std::move(e));
        }
        at += 16 + used;
    }
    l.count = uint32_t(l.entries.size());
    if (groups && l.entries.empty() && f.n > 24) l.notes.push_back("no readable entries");
    if (f.n >= 16 && f.u32(f.n - 4) != FOOTER) l.notes.push_back("the end of the file is missing");
    return l;
}
List readList(View file, bool custom) { return custom ? readCustom(file) : readAutomatic(file); }

// ------------------------------------------------------------ app ids: CRC-64 of the upper case UTF-16 text
uint64_t appIdOf(const std::string& s) {
    static const std::vector<uint64_t> table = [] {
        std::vector<uint64_t> t(256);
        for (uint64_t i = 0; i < 256; i++) { uint64_t c = i; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0x92C64265D32139A4ULL : 0); t[size_t(i)] = c; }
        return t;
    }();
    uint64_t c = ~0ULL;
    auto unit = [&](uint32_t u) { for (int k = 0; k < 2; k++, u >>= 8) c = c >> 8 ^ table[(c ^ u) & 255]; };
    for (size_t i = 0; i < s.size();) {
        uint8_t b = uint8_t(s[i]); int n = b < 0x80 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
        uint32_t u = n == 1 ? b : b & (0xFF >> (n + 1));
        for (int k = 1; k < n; k++) u = u << 6 | (i + size_t(k) < s.size() ? uint8_t(s[i + size_t(k)]) & 63 : 0);
        i += size_t(n);
        if ((u >= 'a' && u <= 'z') || (u >= 0xE0 && u < 0xFF && u != 0xF7) || (u >= 0x430 && u < 0x450)) u -= 32;
        else if (u >= 0x100 && u < 0x138 && (u & 1) && u != 0x131) u--;     // the dotless i stays as it is
        else if ((u >= 0x14A && u < 0x178) && (u & 1)) u--;
        if (u >= 0x10000) { u -= 0x10000; unit(0xD800 + (u >> 10)); unit(0xDC00 + (u & 0x3FF)); } else unit(u);
    }
    return c;
}
std::string prettyName(const std::string& s) {
    size_t slash = s.find_last_of('\\');
    std::string n = slash == std::string::npos ? s : s.substr(slash + 1);
    if (slash != std::string::npos) return n;
    size_t bang = n.find('!');                                         // store apps: Company.App_publisher!Entry
    if (bang != std::string::npos) n = n.substr(0, bang);
    size_t us = n.rfind('_');
    if (us != std::string::npos && n.size() - us == 14) n = n.substr(0, us);
    return n;
}
static const char *SYS = "{1AC14E77-02E7-4E5D-B744-2EB1AE5198B7}", *SYS32 = "{D65231B0-B2F1-4857-A4CE-A8E7C6EA7D27}", *WINDIR = "{F38BF404-1D43-42F2-9305-67DE0B28FC23}",
                  *PF = "{6D809377-6AF0-444B-8957-A3773F02200E}", *PF86 = "{7C5A40EF-A0FB-4BFC-874A-C0F2E0B9FA8E}";
AppNames::AppNames() {
    set(0x5F7B5F1E01B83767ULL, "Quick access");                        // made by Explorer itself, not from a model id
    static const std::pair<const char*, const char*> ids[] = {
        { "Microsoft.Windows.Explorer", "File Explorer" }, { "Microsoft.Windows.ControlPanel", "Control Panel" }, { "Microsoft.Windows.Shell.RunDialog", "Run dialog" },
        { "Microsoft.Windows.RemoteDesktop", "Remote Desktop" }, { "Microsoft.Windows.MediaPlayer32", "Windows Media Player" }, { "Microsoft.Windows.MediaPlayer64", "Windows Media Player" },
        { "Microsoft.InternetExplorer.Default", "Internet Explorer" }, { "Chrome", "Google Chrome" }, { "MSEdge", "Microsoft Edge" }, { "Microsoft.MicrosoftEdge_8wekyb3d8bbwe!MicrosoftEdge", "Microsoft Edge (old)" },
        { "Microsoft.VisualStudioCode", "Visual Studio Code" }, { "Valve.Steam.Client", "Steam" }, { "com.squirrel.Discord.Discord", "Discord" },
        { "Microsoft.WindowsNotepad_8wekyb3d8bbwe!App", "Notepad" }, { "Microsoft.Paint_8wekyb3d8bbwe!App", "Paint" }, { "Microsoft.Windows.Photos_8wekyb3d8bbwe!App", "Photos" },
        { "Microsoft.ScreenSketch_8wekyb3d8bbwe!App", "Snipping Tool" }, { "Microsoft.WindowsTerminal_8wekyb3d8bbwe!App", "Windows Terminal" }, { "Microsoft.WindowsStore_8wekyb3d8bbwe!App", "Microsoft Store" }, { "Microsoft.XboxGamingOverlay_8wekyb3d8bbwe!App", "Xbox Game Bar" }, { "Microsoft.GamingApp_8wekyb3d8bbwe!Microsoft.Xbox.App", "Xbox" }, { "Microsoft.WindowsCalculator_8wekyb3d8bbwe!App", "Calculator" }, { "Microsoft.WindowsCamera_8wekyb3d8bbwe!App", "Camera" },
        { "Microsoft.ZuneVideo_8wekyb3d8bbwe!Microsoft.ZuneVideo", "Movies & TV" }, { "Microsoft.ZuneMusic_8wekyb3d8bbwe!Microsoft.ZuneMusic", "Media Player" },
        { "windows.immersivecontrolpanel_cw5n1h2txyewy!microsoft.windows.immersivecontrolpanel", "Settings" },
        { "Microsoft.Office.WINWORD.EXE.15", "Word" }, { "Microsoft.Office.EXCEL.EXE.15", "Excel" }, { "Microsoft.Office.POWERPNT.EXE.15", "PowerPoint" }, { "Microsoft.Office.OUTLOOK.EXE.15", "Outlook" } };
    for (auto& i : ids) set(appIdOf(i.first), i.second);
    auto app = [&](std::initializer_list<const char*> roots, const char* rest, const char* name) { for (auto r : roots) set(appIdOf(std::string(r) + "\\" + rest), name); };
    app({ SYS, SYS32, WINDIR }, "notepad.exe", "Notepad"); app({ SYS, SYS32 }, "mspaint.exe", "Paint"); app({ SYS, SYS32 }, "cmd.exe", "Command Prompt");
    app({ SYS, SYS32 }, "WindowsPowerShell\\v1.0\\powershell.exe", "PowerShell"); app({ SYS, SYS32 }, "WindowsPowerShell\\v1.0\\powershell_ise.exe", "PowerShell ISE");
    app({ SYS, SYS32 }, "mmc.exe", "Management Console"); app({ SYS, SYS32 }, "wscript.exe", "Windows Script Host"); app({ SYS }, "Taskmgr.exe", "Task Manager"); app({ SYS }, "eventvwr.exe", "Event Viewer");
    app({ SYS, SYS32 }, "rundll32.exe", "rundll32.exe"); app({ SYS, SYS32 }, "msiexec.exe", "Windows Installer"); app({ SYS }, "OpenWith.exe", "Open with"); app({ SYS }, "PickerHost.exe", "File picker");
    app({ SYS }, "SnippingTool.exe", "Snipping Tool"); app({ SYS, SYS32 }, "calc.exe", "Calculator"); app({ SYS }, "msinfo32.exe", "System Information"); app({ SYS, SYS32 }, "mstsc.exe", "Remote Desktop");
    app({ WINDIR }, "explorer.exe", "File Explorer"); app({ WINDIR }, "regedit.exe", "Registry Editor"); app({ WINDIR }, "hh.exe", "Windows Help");
    app({ PF, PF86 }, "WinRAR\\WinRAR.exe", "WinRAR"); app({ PF, PF86 }, "7-Zip\\7zFM.exe", "7-Zip"); app({ PF, PF86 }, "VideoLAN\\VLC\\vlc.exe", "VLC"); app({ PF, PF86 }, "Notepad++\\notepad++.exe", "Notepad++");
    app({ PF, PF86 }, "Windows NT\\Accessories\\wordpad.exe", "WordPad"); app({ PF, PF86 }, "Windows Media Player\\wmplayer.exe", "Windows Media Player"); app({ PF86 }, "Steam\\steam.exe", "Steam");
    app({ PF }, "HxD\\HxD.exe", "HxD"); app({ PF }, "paint.net\\PaintDotNet.exe", "Paint.NET"); app({ PF, PF86 }, "TeamViewer\\TeamViewer.exe", "TeamViewer"); app({ PF, PF86 }, "Process Hacker 2\\ProcessHacker.exe", "Process Hacker");
    app({ PF }, "SystemInformer\\SystemInformer.exe", "System Informer"); app({ PF }, "Everything\\Everything.exe", "Everything"); app({ PF, PF86 }, "AutoHotkey\\AutoHotkey.exe", "AutoHotkey");
}
void AppNames::add(const std::string& s, const std::string& name) {
    if (s.empty()) return;
    std::string n = name.empty() ? prettyName(s) : name, l = lower(s);
    set(appIdOf(s), n);
    for (auto& f : folders) {
        std::string root = lower(f.second);
        if (!root.empty() && l.size() > root.size() && l.compare(0, root.size(), root) == 0 && s[root.size()] == '\\') set(appIdOf(f.first + s.substr(root.size())), n);
    }
}

}
