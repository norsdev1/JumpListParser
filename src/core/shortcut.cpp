#include "shortcut.hpp"
#include <algorithm>

namespace jl {

static const uint8_t HEADER[20] = { 0x4C, 0, 0, 0, 0x01, 0x14, 0x02, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46 };
bool isShortcut(View v) { return v.has(0, 76) && memcmp(v.p, HEADER, 20) == 0; }

const char* driveTypeName(uint32_t t) {
    static const char* n[] = { "Unknown", "No root folder", "Removable (USB)", "Fixed", "Network", "CD/DVD", "RAM disk" };
    return n[t < 7 ? t : 0];
}
std::string attributeText(uint32_t a) {
    static const std::pair<uint32_t, const char*> n[] = { { 1, "Read-only" }, { 2, "Hidden" }, { 4, "System" }, { 0x10, "Folder" }, { 0x20, "Archive" }, { 0x80, "Normal" }, { 0x100, "Temporary" },
        { 0x200, "Sparse" }, { 0x400, "Reparse point" }, { 0x800, "Compressed" }, { 0x1000, "Offline" }, { 0x2000, "Not indexed" }, { 0x4000, "Encrypted" } };
    std::string s;
    for (auto& x : n) if (a & x.first) s += (s.empty() ? "" : ", ") + std::string(x.second);
    return s;
}
std::string folderName(const std::string& guid) {
    static const std::pair<const char*, const char*> n[] = {
        { "{20D04FE0-3AEA-1069-A2D8-08002B30309D}", "This PC" }, { "{645FF040-5081-101B-9F08-00AA002F954E}", "Recycle Bin" }, { "{F02C1A0D-BE21-4350-88B0-7367FC96EF3C}", "Network" },
        { "{59031A47-3F72-44A7-89C5-5595FE6B30EE}", "User folder" }, { "{679F85CB-0220-4080-B29B-5540CC05AAB6}", "Quick access" }, { "{F874310E-B6B7-47DC-BC84-B9E6B38F5903}", "Home" },
        { "{031E4825-7B94-4DC3-B131-E946B44C8DD5}", "Libraries" }, { "{018D5C66-4533-4307-9B53-224DE2ED1FE6}", "OneDrive" }, { "{E88865EA-0E1C-4E20-9AA6-EDCD0212C87C}", "Gallery" },
        { "{26EE0668-A00A-44D7-9371-BEB064C98683}", "Control Panel" }, { "{21EC2020-3AEA-1069-A2DD-08002B30309D}", "All Control Panel Items" }, { "{5399E694-6CE5-4D6C-8FCE-1D8870FDCBA0}", "Control Panel" },
        { "{871C5380-42A0-1069-A2EA-08002B30309D}", "Internet Explorer" }, { "{2559A1F3-21D7-11D4-BDAF-00C04F60B9F0}", "Run" },
        { "{22877A6D-37A1-461A-91B0-DBDA5AAEBC99}", "Recent folders" }, { "{3134EF9C-6B18-4996-AD04-ED5912E00EB5}", "Recent files" },
        { "{B4BFCC3A-DB2C-424C-B029-7FE99A87C641}", "Desktop" }, { "{374DE290-123F-4565-9164-39C4925E467B}", "Downloads" }, { "{088E3905-0323-4B02-9826-5D99428E115F}", "Downloads" },
        { "{FDD39AD0-238F-46AF-ADB4-6C85480369C7}", "Documents" }, { "{A8CDFF1C-4878-43BE-B5FD-F8091C1C60D0}", "Documents" }, { "{D3162B92-9365-467A-956B-92703ACA08AF}", "Documents" }, { "{450D8FBA-AD25-11D0-98A8-0800361B1103}", "Documents" },
        { "{33E28130-4E1E-4676-835A-98395C3BC3BB}", "Pictures" }, { "{3ADD1653-EB32-4CB0-BBD7-DFA0ABB5ACCA}", "Pictures" }, { "{24AD3AD4-A569-4530-98E1-AB02F9417AA8}", "Pictures" },
        { "{4BD8D571-6D19-48D3-BE97-422220080E43}", "Music" }, { "{1CF1260C-4DD0-4EBB-811F-33C572699FDE}", "Music" }, { "{3DFDF296-DBEC-4FB4-81D1-6A3438BCF4DE}", "Music" },
        { "{18989B1D-99B5-455B-841C-AB7C74E4DDFC}", "Videos" }, { "{A0953C92-50DC-43BF-BE83-3742FED03C9C}", "Videos" }, { "{F86FA3AB-70D2-4FC7-9C99-FCBF05467F3A}", "Videos" },
        { "{0DB7E03F-FC29-4DC6-9020-FF41B59E513A}", "3D Objects" }, { "{5E6C858F-0E22-4760-9AFE-EA3317B67173}", "User folder" } };
    std::string g = guid;
    for (char& c : g) if (c >= 'a' && c <= 'z') c -= 32;
    for (auto& x : n) if (g == x.first) return x.second;
    return "";
}
std::string namePath(const std::string& path) {
    std::string out;
    for (size_t s = 0; s <= path.size();) {
        size_t e = path.find('\\', s);
        if (e == std::string::npos) e = path.size();
        std::string part = path.substr(s, e - s);
        size_t g = part.find('{');
        if (g != std::string::npos && (g == 0 || part.compare(0, g, "::") == 0 || part.compare(0, g, "knownfolder:") == 0)) {
            std::string n = folderName(part.substr(g, 38));
            if (!n.empty()) part = n;
        }
        out += (s ? "\\" : "") + part;
        s = e + 1;
    }
    return out;
}

// ------------------------------------------------------------ shell items: the target as a chain of folders
struct Item { std::string name; bool root = false, id = false; };      // root: a drive or share, the path starts over; id: a shell folder

static std::string longestText(View v) {                               // for item types without a known layout
    size_t best = 0, at = 0;
    for (size_t i = 0; i + 1 < v.n; i++) {
        size_t n = 0;
        while (v.has(i + n * 2, 2) && v.u16(i + n * 2) >= 32 && v.u16(i + n * 2) < 0x0600) n++;
        if (n > best) { best = n; at = i; }
        if (n > 1) i += n * 2 - 1;
    }
    return best >= 3 ? utf16(v, at, best) : "";
}
static Item readItem(View v, Shortcut& s) {
    Item r; uint8_t type = v.u8(2), group = type & 0x70;
    if (type == 0x1F || type == 0x2E) {
        std::string g = guidAt(v, 4).text(); r.name = folderName(g); r.id = true;
        if (r.name.empty()) r.name = g;
        return r;
    }
    if (group == 0x20 && (type & 1)) { r.name = ansiz(v, 3, 20); r.root = true; return r; }
    if (group == 0x40) { r.name = ansiz(v, 5); r.root = r.name.compare(0, 2, "\\\\") == 0; return r; }
    if (type == 0x61) {
        size_t at = 6 + size_t(v.u16(4)); bool wide = v.u8(3) & 0x80;
        r.name = wide ? utf16z(v, at) : ansiz(v, at); r.root = true; s.url = r.name; return r;
    }
    if (type == 0x71 || type == 0x70) { std::string g = guidAt(v, 14).text(); r.name = folderName(g); if (r.name.empty()) r.name = g; return r; }
    // files and folders: the long name and the file record are in an extension block
    for (size_t at = 4; v.has(at, 20); at++) {
        if (v.u32(at + 4) != 0xBEEF0004) continue;
        uint16_t ver = v.u16(at + 2); size_t name = at + 18;
        if (ver >= 7) { uint64_t ref = v.u64(name + 2); s.fileRecord = ref & 0xFFFFFFFFFFFFULL; s.fileSequence = uint16_t(ref >> 48); name += 18; }
        if (ver >= 3) name += 2;
        if (ver >= 9) name += 4;
        if (ver >= 8) name += 4;
        if (ver >= 3) r.name = utf16z(v, name);
        break;
    }
    if (r.name.empty()) s.guessed = true;
    if (r.name.empty() && group == 0x30) r.name = type & 4 ? utf16z(v, 14) : ansiz(v, 14);
    if (r.name.empty()) r.name = longestText(v.sub(4));
    return r;
}
static void readItems(View v, Shortcut& s) {
    size_t at = 0;
    while (v.has(at, 2)) {
        size_t n = v.u16(at);
        if (n < 3 || !v.has(at, n)) break;
        s.fileRecord = 0; s.fileSequence = 0;                          // only the last item is the target
        Item it = readItem(v.sub(at, n), s);
        at += n;
        if (it.name.empty()) continue;
        if (it.root) s.shellPath = it.name;
        else {
            bool named = s.shellPath == "This PC" && !it.id;           // a drive follows as an unnamed type on some versions
            if (named && it.name.size() == 3 && it.name[1] == ':') s.shellPath = it.name;
            else s.shellPath += (s.shellPath.empty() || s.shellPath.back() == '\\' ? "" : "\\") + it.name;
        }
    }
    if (!v.has(at, 2) || v.u16(at)) { s.shellPath.clear(); s.url.clear(); s.fileRecord = 0; s.fileSequence = 0; }    // damaged: half a path is worse than none
    else if (at + 2 != v.n) s.guessed = true;                          // ends too early: harmless in a list, but a deleted one can be half overwritten
}

// ------------------------------------------------------------ stored properties
static void readProperties(View v, Shortcut& s) {
    static const struct { const char* set; uint32_t id; const char* name; } KNOWN[] = {
        { "{B725F130-47EF-101A-A5F1-02608C9EEBAC}", 4, "Type" }, { "{B725F130-47EF-101A-A5F1-02608C9EEBAC}", 10, "Item name" }, { "{B725F130-47EF-101A-A5F1-02608C9EEBAC}", 12, "Item size" },
        { "{B725F130-47EF-101A-A5F1-02608C9EEBAC}", 14, "Item changed" }, { "{B725F130-47EF-101A-A5F1-02608C9EEBAC}", 15, "Item created" },
        { "{28636AA6-953D-11D2-B5D6-00C04FD918D0}", 30, "Parsing path" }, { "{E3E0584C-B788-4A5A-BB20-7F5A44C9ACDD}", 6, "Item folder" }, { "{DABD30ED-0043-4789-A7F8-D013A4736622}", 100, "Item folder" },
        { "{46588AE2-4CBC-4338-BBFC-139326986DCE}", 4, "User SID" } };
    for (size_t at = 0; v.u32(at) >= 24 && v.has(at, 24);) {
        View st = v.sub(at, v.u32(at));
        at += st.n;
        if (st.u32(4) != 0x53505331) break;                            // "1SPS"
        std::string set = guidAt(st, 8).text();
        bool byName = set == "{D5CDD505-2E9C-101B-9397-08002B2CF9AE}";
        for (size_t p = 24; st.u32(p) >= 9 && st.has(p, 9);) {
            View val = st.sub(p, st.u32(p));
            p += val.n;
            uint32_t id = val.u32(4); size_t d = 9;
            if (byName) d += id;                                       // here it is the length of the name
            uint16_t type = val.u16(d); d += 4;
            std::string t;
            if (type == 31) t = utf16(val, d + 4, val.u32(d));
            else if (type == 19) t = std::to_string(val.u32(d));
            else if (type == 21) t = std::to_string(val.u64(d));
            else if (type == 64) t = "@" + std::to_string(val.u64(d)); // a time: the window formats it
            if (t.empty() || byName) continue;
            if (set == "{9F4C2855-9F79-4B39-A8D0-E1D42DE1D5F3}" && id == 5) s.appModelId = t;
            else if (set == "{F29F85E0-4FF9-1068-AB91-08002B27B3D9}" && id == 2) s.title = t;
            else for (auto& k : KNOWN) if (id == k.id && set == k.set) s.properties.push_back({ k.name, t });
        }
    }
}

bool readShortcut(View v, Shortcut& s) {
    if (!isShortcut(v)) return false;
    s = Shortcut();
    s.flags = v.u32(20); s.attributes = v.u32(24);
    s.created = v.u64(28); s.accessed = v.u64(36); s.modified = v.u64(44);
    for (uint64_t* t : { &s.created, &s.accessed, &s.modified }) if (!saneTime(*t)) *t = 0;
    s.size = v.u32(52); s.show = v.u32(60); s.hotKey = v.u16(64);
    size_t at = 76;
    if (s.flags & 1) { size_t n = v.u16(at); readItems(v.sub(at + 2, n), s); at += 2 + n; }
    if (s.flags & 2) {
        View l = v.sub(at, v.u32(at));
        uint32_t head = l.u32(4), what = l.u32(8);
        if (what & 1) {
            View vol = l.sub(l.u32(12));
            s.hasVolume = vol.n >= 16; s.driveType = vol.u32(4); s.serial = vol.u32(8);
            uint32_t lab = vol.u32(12);
            s.label = lab == 0x14 ? utf16z(vol, vol.u32(16)) : ansiz(vol, lab);
            uint32_t wide = head >= 0x24 ? l.u32(28) : 0;
            s.local = wide ? utf16z(l, wide) : ansiz(l, l.u32(16));
        }
        std::string tail = head >= 0x24 && l.u32(32) ? utf16z(l, l.u32(32)) : ansiz(l, l.u32(24));
        if (what & 2) {
            View net = l.sub(l.u32(20));
            uint32_t name = net.u32(8), dev = net.u32(12);
            s.share = name > 0x14 ? utf16z(net, net.u32(20)) : ansiz(net, name);
            if (net.u32(4) & 1) s.shareDrive = name > 0x14 ? utf16z(net, net.u32(24)) : ansiz(net, dev);
            if (!tail.empty() && !s.share.empty()) s.share += "\\" + tail;
        }
        if (!s.local.empty()) s.local += tail;
        if (l.n != v.u32(at) || head < 0x1C || head > l.n) { s.local.clear(); s.share.clear(); s.label.clear(); s.hasVolume = false; s.driveType = s.serial = 0; }
        at += std::max<size_t>(l.n, 4);
    }
    std::string* text[] = { &s.description, &s.relative, &s.workDir, &s.args, &s.icon };
    for (int i = 0; i < 5; i++) {
        if (!(s.flags & (4u << i))) continue;
        size_t n = v.u16(at); at += 2;
        *text[i] = s.flags & 0x80 ? utf16(v, at, n) : ansiz(v, at, n);
        at += s.flags & 0x80 ? n * 2 : n;
    }
    while (v.u32(at) >= 8 && v.has(at, v.u32(at))) {
        View x = v.sub(at, v.u32(at));
        uint32_t sig = x.u32(4);
        if (sig < 0xA0000000 || sig > 0xA00000FF) break;
        if (sig == 0xA0000001) { s.environment = utf16(x, 268, 260); if (s.environment.empty()) s.environment = ansiz(x, 8, 260); }
        else if (sig == 0xA0000003) {
            s.machine = ansiz(x, 16, 16);
            s.volumeId = guidAt(x, 32); s.fileId = guidAt(x, 48); s.birthFileId = guidAt(x, 80);
        }
        else if (sig == 0xA0000006) s.properties.push_back({ "Installer ID", ansiz(x, 8, 260) });
        else if (sig == 0xA0000008) s.properties.push_back({ "Compatibility", utf16z(x, 8) });
        else if (sig == 0xA0000009) readProperties(x.sub(8), s);
        at += x.n;
    }
    at += v.u32(at) < 4 ? 4 : 0;                                       // the end mark
    s.length = std::min(at, v.n);
    return true;
}
std::string Shortcut::path() const {
    if (!local.empty()) return local;
    if (!share.empty()) return share;
    if (!url.empty()) return url;
    if (shellPath.size() > 2 && (shellPath[1] == ':' || shellPath.compare(0, 2, "\\\\") == 0)) return shellPath;
    return !environment.empty() ? environment : shellPath;
}

}
