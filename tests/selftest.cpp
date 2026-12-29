// Checks for src/core. Build and run:  g++ -std=c++17 -o selftest tests/selftest.cpp src/core/*.cpp && ./selftest
// It builds small jump lists in memory. With file names as arguments it reads those and then damaged copies of them.
#include "../src/core/compound.hpp"
#include "../src/core/hive.hpp"
#include "../src/core/jumplist.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <random>
using namespace jl;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); fails++; } } while (0)

static void u16(Bytes& b, uint32_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); }
static void u32(Bytes& b, uint32_t v) { u16(b, v & 0xFFFF); u16(b, v >> 16); }
static void u64(Bytes& b, uint64_t v) { u32(b, uint32_t(v)); u32(b, uint32_t(v >> 32)); }
static void wide(Bytes& b, const std::string& s) { for (char c : s) u16(b, uint8_t(c)); }
static void set32(Bytes& b, size_t at, uint32_t v) { for (int i = 0; i < 4; i++) b[at + size_t(i)] = uint8_t(v >> (i * 8)); }
static void append(Bytes& b, const Bytes& x) { b.insert(b.end(), x.begin(), x.end()); }
static int live(const List& l) { int n = 0; for (auto& e : l.entries) n += e.recovered.empty(); return n; }
static const uint64_t T0 = 134100000000000000ULL;        // some day in 2025
static const uint8_t CLSID[16] = { 1, 0x14, 2, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46 };

static Bytes shortcut(const std::string& path, const std::string& args = "") {
    Bytes b; u32(b, 0x4C); b.insert(b.end(), CLSID, CLSID + 16);
    u32(b, 2 | 0x80 | (args.empty() ? 0 : 0x20)); u32(b, 0x20); u64(b, T0); u64(b, T0 + 1); u64(b, T0 + 2); u32(b, 1234); u32(b, 0); u32(b, 1); u16(b, 0); b.resize(76);
    Bytes l; u32(l, 0); u32(l, 0x1C); u32(l, 1); u32(l, 0x1C); u32(l, 0x1C + 0x15); u32(l, 0); u32(l, 0x1C + 0x15 + uint32_t(path.size()) + 1);
    u32(l, 0x15); u32(l, 2); u32(l, 0xCAFE1234); u32(l, 0x10); for (char c : std::string("USB")) l.push_back(uint8_t(c)); l.push_back(0); l.push_back(0);
    for (char c : path) l.push_back(uint8_t(c));
    l.push_back(0); l.push_back(0);
    set32(l, 0, uint32_t(l.size())); append(b, l);
    if (!args.empty()) { u16(b, uint32_t(args.size())); wide(b, args); }
    u32(b, 0x60); u32(b, 0xA0000003); u32(b, 0x58); u32(b, 0); for (char c : std::string("nors-pc")) b.push_back(uint8_t(c)); b.resize(b.size() + 9 + 64);
    u32(b, 0);
    return b;
}
static Bytes destList(uint32_t version, const std::vector<std::pair<uint32_t, std::string>>& entries) {
    Bytes b; u32(b, version); u32(b, uint32_t(entries.size())); u32(b, 1); u32(b, 0); u32(b, 9); u32(b, 0); u32(b, 0); u32(b, 0);
    int n = 0;
    for (auto& e : entries) {
        size_t at = b.size(); b.resize(at + 72); for (char c : std::string("nors-pc")) b.push_back(uint8_t(c)); b.resize(at + 88);
        u32(b, e.first); u32(b, 0); u32(b, 0x40000000); u64(b, T0 - uint64_t(n)); u32(b, n ? 0xFFFFFFFF : 0);
        if (version > 1) { u32(b, 0xFFFFFFFF); u32(b, 5 + uint32_t(n)); u32(b, 0); u32(b, 0); }
        u16(b, uint32_t(e.second.size())); wide(b, e.second);
        if (version > 1) { u32(b, 8); u64(b, 0); }          // property store: skipped by its size
        n++;
    }
    return b;
}
// compound file with 512-byte sectors; `gone` goes into free sectors. Every stream uses the big sectors (cutoff 0) unless small is set.
static Bytes compound(const std::vector<std::pair<std::string, Bytes>>& streams, const Bytes& gone, bool small) {
    std::vector<uint32_t> fat; Bytes body, mini; std::vector<uint32_t> miniFat;
    auto store = [&](const Bytes& d, bool used) {
        uint32_t first = uint32_t(fat.size()); size_t n = (d.size() + 511) / 512;
        for (size_t i = 0; i < n; i++) fat.push_back(!used ? 0xFFFFFFFF : i + 1 < n ? uint32_t(fat.size() + 1) : 0xFFFFFFFE);
        append(body, d); body.resize(fat.size() * 512); return n ? first : 0xFFFFFFFE;
    };
    Bytes dir;
    auto entry = [&](const std::string& name, uint8_t type, uint32_t start, uint32_t size) {
        size_t at = dir.size(); wide(dir, name); dir.resize(at + 64); u16(dir, uint32_t(name.size() * 2 + 2)); dir.push_back(type); dir.resize(at + 116); u32(dir, start); u32(dir, size); u32(dir, 0);
    };
    std::vector<uint32_t> starts;
    for (auto& s : streams) {
        if (!small) { starts.push_back(store(s.second, true)); continue; }
        starts.push_back(uint32_t(miniFat.size())); size_t n = (s.second.size() + 63) / 64;
        for (size_t i = 0; i < n; i++) miniFat.push_back(i + 1 < n ? uint32_t(miniFat.size() + 1) : 0xFFFFFFFE);
        append(mini, s.second); mini.resize(miniFat.size() * 64);
    }
    if (small) { for (size_t i = 0; i < (gone.size() + 63) / 64; i++) miniFat.push_back(0xFFFFFFFF); append(mini, gone); mini.resize(miniFat.size() * 64); }
    uint32_t root = store(mini, true), rootSize = uint32_t(mini.size());
    entry("Root Entry", 5, root, rootSize);
    for (size_t i = 0; i < streams.size(); i++) entry(streams[i].first, 2, starts[i], uint32_t(streams[i].second.size()));
    dir.resize((dir.size() + 511) / 512 * 512);
    uint32_t dirAt = store(dir, true);
    Bytes mf; for (uint32_t v : miniFat) u32(mf, v);
    while (mf.size() % 512) mf.push_back(0xFF);
    uint32_t miniAt = store(mf, true);
    if (!small) store(gone, false);
    uint32_t fatAt = uint32_t(fat.size()); fat.push_back(0xFFFFFFFD);
    Bytes ft; for (uint32_t v : fat) u32(ft, v);
    ft.resize(512, 0xFF);
    append(body, ft);
    Bytes h; u64(h, 0xE11AB1A1E011CFD0ULL); h.resize(24); u16(h, 0x3E); u16(h, 3); u16(h, 0xFFFE); u16(h, 9); u16(h, 6); h.resize(44); u32(h, 1); u32(h, dirAt); u32(h, 0);
    u32(h, small ? 4096 : 0); u32(h, miniAt); u32(h, 1); u32(h, 0xFFFFFFFE); u32(h, 0); u32(h, fatAt); h.resize(512, 0xFF);
    append(h, body); return h;
}

int main(int argc, char** argv) {
    // app ids that are publicly known
    CHECK(appIdOf("{1AC14E77-02E7-4E5D-B744-2EB1AE5198B7}\\notepad.exe") == 0x9B9CDC69C1C24E2BULL);
    CHECK(appIdOf("Microsoft.Windows.Explorer") == 0xF01B4D95CF55D32AULL);
    CHECK(appIdOf("chrome") == 0x5D696D521DE238C3ULL);
    AppNames names; names.folders.push_back({ "{6D809377-6AF0-444B-8957-A3773F02200E}", "C:\\Program Files" });
    names.add("c:\\program files\\Paint.NET\\paintdotnet.exe");
    CHECK(names.find(0x3866FF352D7719E1ULL) == "Paint.NET");
    names.add("D:\\Tools\\Cheat.exe"); CHECK(names.find(appIdOf("d:\\tools\\cheat.EXE")) == "Cheat.exe");
    CHECK(prettyName("Microsoft.WindowsNotepad_8wekyb3d8bbwe!App") == "Microsoft.WindowsNotepad");

    bool custom = false; uint64_t id = 0;
    CHECK(isJumpListName("12dc1ea8e34b5a6.automaticDestinations-ms", custom, id) && !custom && id == 0x012DC1EA8E34B5A6ULL);
    CHECK(isJumpListName("copy (2).customDestinations-ms", custom, id) && custom && id == 0);
    CHECK(!isJumpListName("notes.txt", custom, id));

    for (int small = 0; small < 2; small++) for (uint32_t version : { 1u, 4u }) {
        // entry 1 and 10 are live, 11 has a shortcut but no entry, one more shortcut is only in free space, and a free copy of 1 is old
        Bytes gone = shortcut("E:\\loader.exe"); gone.resize((gone.size() + 511) / 512 * 512); append(gone, shortcut("E:\\one.exe"));
        List l = readList(compound({ { "1", shortcut("E:\\one.exe") }, { "a", shortcut("E:\\ten.txt") }, { "b", shortcut("E:\\eleven.dll") },
                                     { "DestList", destList(version, { { 10, "E:\\ten.txt" }, { 1, "E:\\one.exe" }, { 7, "E:\\seven.rar" } }) } }, gone, small), false);
        CHECK(l.error.empty() && l.notes.empty() && l.version == version && live(l) == 3 && l.entries.size() == 5);
        if (l.entries.size() != 5) { printf("got %zu %s\n", l.entries.size(), l.error.c_str()); for (auto& e : l.entries) printf("  %s\n", e.path.c_str()); continue; }
        const Entry &a = l.entries[0], &c = l.entries[2], &d = l.entries[3], &e = l.entries[4];
        CHECK(a.path == "E:\\ten.txt" && a.opened == T0 && a.host == "nors-pc" && a.position == 1 && a.hasShortcut);
        CHECK(a.link.serial == 0xCAFE1234 && a.link.driveType == 2 && a.link.label == "USB" && a.link.size == 1234 && a.link.modified == T0 + 2 && a.link.machine == "nors-pc");
        CHECK(!c.hasShortcut && c.path == "E:\\seven.rar");
        CHECK(d.path == "E:\\eleven.dll" && !d.recovered.empty() && d.opened == 0);
        CHECK(e.path == "E:\\loader.exe" && !e.recovered.empty());
    }
    {   // custom list: one named group with two entries, then the tasks
        Bytes b; u32(b, 2); u32(b, 2); u32(b, 0);
        u32(b, 0); u16(b, 6); wide(b, "Folder"); u32(b, 2);
        for (auto p : { "E:\\a.lua", "E:\\b.lua" }) { b.insert(b.end(), CLSID, CLSID + 16); append(b, shortcut(p, "-x")); }
        u32(b, 0xBABFFBAB); u32(b, 2); u32(b, 1); b.insert(b.end(), CLSID, CLSID + 16); append(b, shortcut("E:\\app.exe", "--new")); u32(b, 0xBABFFBAB);
        List l = readList(b, true);
        CHECK(l.error.empty() && l.notes.empty() && l.entries.size() == 3);
        if (l.entries.size() == 3) CHECK(l.entries[1].path == "E:\\b.lua" && l.entries[1].category == "Folder" && l.entries[2].category == "Tasks" && l.entries[2].link.args == "--new");
    }
    {   // files as Windows makes them: a last sector that is not full, and a new list without any stream
        Bytes b = compound({ { "1", shortcut("E:\\one.exe") }, { "DestList", destList(4, { { 1, "E:\\one.exe" } }) } }, Bytes(), false);
        for (uint32_t cut : { 0u, 300u }) { Bytes c = b; c.resize(c.size() - cut); List l = readList(c, false); CHECK(l.error.empty() && l.notes.empty() && live(l) == 1); }
        List l = readList(compound({}, Bytes(), false), false); CHECK(l.error.empty() && l.notes.empty() && l.entries.empty());
    }
    CHECK(!readList(Bytes(), false).error.empty() && !readList(Bytes(600, 7), false).error.empty() && !readList(Bytes(5), true).error.empty());
    CHECK(namePath("::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\C:") == "This PC\\C:");

    {   // a deleted shortcut that is half overwritten must not give half a path
        Bytes g = shortcut("E:\\loader.exe"); for (size_t i = 76; i < 90; i++) g[i] = 0xEE;
        List l = readList(compound({ { "1", shortcut("E:\\one.exe") }, { "DestList", destList(4, { { 1, "E:\\one.exe" } }) } }, g, true), false); CHECK(l.entries.size() == 1);
    }

    {   // a shortcut with only shell items; extra bytes after them do no harm, a missing end does
        for (int extra : { 0, 4, -2 }) {
            Bytes b = shortcut("x"); b.resize(76); set32(b, 20, 1);
            Bytes ids; u16(ids, 25); ids.push_back(0x2F); for (char c : std::string("E:\\")) ids.push_back(uint8_t(c)); ids.resize(25); u16(ids, 0); ids.resize(size_t(int(ids.size()) + extra));
            u16(b, uint32_t(ids.size())); append(b, ids); u32(b, 0);
            Shortcut s; CHECK(readShortcut(b, s) && s.path() == (extra < 0 ? "" : "E:\\") && s.guessed == (extra > 0));
        }
    }

    {   // registry file: root key with the key "Advanced", which has the number Start_TrackDocs = 0
        Bytes h; u32(h, 0x66676572); h.resize(4096 + 32);
        auto cell = [&](const Bytes& d) { uint32_t at = uint32_t(h.size() - 4096); u32(h, uint32_t(-int32_t(d.size() + 4))); append(h, d); return at; };
        auto node = [&](const std::string& n, uint32_t keys, uint32_t count, uint32_t values) {
            Bytes d; d.push_back('n'); d.push_back('k'); u16(d, 0x20); d.resize(28); u32(d, keys); d.resize(36); u32(d, count); u32(d, values); d.resize(72); u32(d, uint32_t(n.size())); for (char c : n) d.push_back(uint8_t(c)); return cell(d);
        };
        Bytes v; v.push_back('v'); v.push_back('k'); u16(v, 15); u32(v, 0x80000004); u32(v, 0); u32(v, 4); u32(v, 1); for (char c : std::string("Start_TrackDocs")) v.push_back(uint8_t(c));
        Bytes values; u32(values, cell(v)); uint32_t adv = node("Advanced", 0xFFFFFFFF, 1, cell(values));
        Bytes keys; keys.push_back('l'); keys.push_back('h'); u16(keys, 1); u32(keys, adv); u32(keys, 0);
        set32(h, 36, node("ROOT", cell(keys), 0, 0xFFFFFFFF));
        uint32_t x = 9;
        CHECK(isHive(h) && hiveNumber(h, "advanced", "start_trackdocs", x) && x == 0 && !hiveNumber(h, "Advanced", "Other", x) && !hiveNumber(h, "Missing", "x", x) && !hiveNumber(Bytes(5000), "a", "b", x));
        for (size_t i = 4096; i < h.size(); i++) for (uint8_t b : { 0, 0x7F, 0xFF }) { Bytes d = h; d[i] = b; hiveNumber(d, "Advanced", "Start_TrackDocs", x); }
    }

    // damaged files must never crash or hang
    std::vector<std::pair<Bytes, bool>> files = { { compound({ { "1", shortcut("E:\\one.exe") }, { "DestList", destList(4, { { 1, "E:\\one.exe" } }) } }, shortcut("E:\\x.exe"), true), false } };
    for (int i = 1; i < argc; i++) {
        std::ifstream f(argv[i], std::ios::binary); std::string n = argv[i]; bool c = n.find("customDest") != std::string::npos;
        files.push_back({ Bytes(std::istreambuf_iterator<char>(f), {}), c });
        List l = readList(files.back().first, c); printf("%s: %zu entries %s\n", argv[i], l.entries.size(), l.error.c_str());
    }
    std::mt19937 rnd(1); size_t total = 0;
    for (auto& f : files) for (int round = 0; round < 3000 && !f.first.empty(); round++) {
        Bytes b = f.first;
        for (unsigned k = 0, n = 1 + rnd() % 12; k < n; k++) { size_t at = rnd() % b.size(); static const uint8_t odd[] = { 0, 1, 0x7F, 0x80, 0xFF, 0xFE }; b[at] = rnd() % 2 ? uint8_t(rnd()) : odd[rnd() % 6]; }
        if (rnd() % 4 == 0) b.resize(rnd() % b.size());
        total += readList(b, f.second).entries.size();
    }
    printf("%s (%zu entries read from damaged files)\n", fails ? "SOME CHECKS FAILED" : "All checks passed", total);
    return fails != 0;
}
